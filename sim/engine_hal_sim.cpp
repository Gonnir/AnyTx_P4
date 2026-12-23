// ═══════════════════════════════════════════════════════════════════════════════
//  The engine's HAL on the host + simulated peripherals
//    - simulated ELRS TX module on the CRSF port (DEVICE_INFO, parameter tree, writing, Bind command, link statistics),
//      with its own echo in half duplex, like a real single-wire connection;
//    - simulated USB gamepad (with a real HID report descriptor, through the engine's own HID parser);
//    - the file system is a temporary folder.
//  So the simulator runs the real engine code with the real UI, only the hardware is missing.
// ═══════════════════════════════════════════════════════════════════════════════
#include <Arduino.h>
#include <sys/stat.h>
#include <string>
#include <deque>
#include <vector>
#include "../src/engine/hal.h"
#include "../src/engine/usb_host_if.h"
#include "../src/engine/engine_main.h"
#include "../src/engine/crsf.h"
#include "sim_engine.h"
#include "iox.h"

uint32_t sim_ms = 0, sim_us_extra = 0;

// ── simulated ELRS module ─────────────────────────────────────────────────────────
namespace {
struct Field { uint8_t id, parent, type; const char* name; std::string opts; uint8_t value, vmin, vmax; const char* units; };
std::vector<Field> fields = {
    { 1, 0, 9,  "Packet Rate", "50Hz;100Hz Full;150Hz;250Hz;333Hz Full;500Hz", 3, 0, 5, "" },
    { 2, 0, 9,  "Telem Ratio", "Std;Off;1:128;1:64;1:32;1:16;1:8;1:4;1:2", 0, 0, 8, "" },
    { 3, 0, 9,  "Switch Mode", "Hybrid;Wide", 0, 0, 1, "" },
    { 4, 0, 11, "TX Power", "", 0, 0, 0, "" },
    { 5, 4, 9,  "Max Power", "10;25;50;100;250", 2, 0, 4, "mW" },
    { 6, 4, 9,  "Dynamic", "Off;On;AUX9;AUX10", 0, 0, 3, "" },
    { 7, 0, 9,  "Model Match", "Off;On", 0, 0, 1, "" },
    { 8, 0, 13, "Bind", "", 0, 0, 0, "" },
    { 9, 0, 11, "WiFi Connectivity", "", 0, 0, 0, "" },
    {10, 9, 13, "Enable WiFi", "", 0, 0, 0, "" },
    {11, 0, 12, "Bad/Good", "0/250", 0, 0, 0, "" },
    {12, 0, 12, "Version", "3.5.3 SIM", 0, 0, 0, "" },
};

class SimCrsfPort : public CrsfPort {
public:
    bool elrs = true;                   // false: no module on the line
    bool telem = false;                 // telemetry of the receiver / FC (sim_telem_enable)
    uint16_t batt_dv = 118;             // battery voltage, 0.1 V (sim_telem_batt)
    uint32_t _lastTelem = 0;
    void begin(uint32_t, bool single) override { _single = single; }
    void setInvert(bool tx, bool rx) override { _txi = tx; _rxi = rx; }
    void driveTx(bool drive, bool) override { _half = _half || !drive; }
    size_t write(const uint8_t* d, size_t n) override {
        for (size_t i = 0; i < n; i++) {
            if (_half && _txi == _rxi) _rx.push_back(d[i]);   // single-wire echo (readable only with matching polarity)
            feed(d[i]);
        }
        return n;
    }
    void flush() override {}
    int available() override { tick(); return (int)_rx.size(); }
    int read() override { tick(); if (_rx.empty()) return -1; uint8_t b = _rx.front(); _rx.pop_front(); return b; }
    uint32_t rcFrames = 0, rcLast = 0, rcGap = 0, rcChanges = 0; uint8_t rcData[26] = {};
    void sync(uint32_t us) { uint32_t t = us * 10; reply(0x3A, { 0xEA, 0xEE, 0x10, (uint8_t)(t >> 24), (uint8_t)(t >> 16), (uint8_t)(t >> 8), (uint8_t)t, 0, 0, 0, 0 }); }   // the interval requested by the module
private:
    bool _single = false, _half = false, _txi = false, _rxi = false;
    std::deque<uint8_t> _rx; uint8_t _f[80]; int _fn = 0; uint32_t _lastStats = 0, _cmdAt = 0; uint8_t _cmdField = 0;
    void reply(uint8_t type, const std::vector<uint8_t>& pl) {
        if (!elrs) return;
        std::vector<uint8_t> f = { 0xEA, (uint8_t)(pl.size() + 2), type };
        f.insert(f.end(), pl.begin(), pl.end());
        f.push_back(crsfCRC8(&f[2], (uint8_t)(pl.size() + 1)));
        uint8_t inv = (_txi != _rxi) ? 0xFF : 0;                // with the wrong receive polarity garbage arrives (the search finds it)
        for (uint8_t b : f) _rx.push_back(b ^ inv);
    }
    // A CRSF frame is at most 64 bytes: a longer entry goes in chunks (chunks_remaining), as with the real module.
    void entry(const Field& fd, uint8_t chunk = 0) {
        std::vector<uint8_t> p = { fd.parent, fd.type };
        for (const char* c = fd.name; *c; c++) p.push_back((uint8_t)*c); p.push_back(0);
        if (fd.type == 9) { for (char c : fd.opts) p.push_back((uint8_t)c); p.push_back(0); p.push_back(fd.value); p.push_back(fd.vmin); p.push_back(fd.vmax); p.push_back(0);
                            for (const char* c = fd.units; *c; c++) p.push_back((uint8_t)*c); p.push_back(0); }
        else if (fd.type == 13) { p.push_back(fd.value); p.push_back(20); const char* st = fd.value == 2 ? "Binding..." : fd.value == 3 ? "Confirm?" : ""; for (const char* c = st; *c; c++) p.push_back((uint8_t)*c); p.push_back(0); }
        else if (fd.type == 12) { for (char c : fd.opts) p.push_back((uint8_t)c); p.push_back(0); }
        const size_t CH = 56;
        uint8_t nchunks = (uint8_t)((p.size() + CH - 1) / CH);
        if (chunk >= nchunks) return;
        std::vector<uint8_t> q = { 0xEA, 0xEE, fd.id, (uint8_t)(nchunks - 1 - chunk) };
        q.insert(q.end(), p.begin() + chunk * CH, p.begin() + std::min(p.size(), (size_t)(chunk + 1) * CH));
        reply(0x2B, q);
    }
    void frame(const uint8_t* f, int n) {
        uint8_t type = f[2];
        if (type == 0x16) {
            rcFrames++;
            if (rcLast && millis() - rcLast > rcGap) rcGap = millis() - rcLast;
            rcLast = millis();
            if (memcmp(rcData, f, sizeof rcData)) { memcpy(rcData, f, sizeof rcData); rcChanges++; }
            return;
        }
        if (type == 0x28) {                                        // DEVICE_PING -> DEVICE_INFO
            std::vector<uint8_t> p = { 0xEA, 0xEE };
            for (const char* c = "ELRS SIM TX"; *c; c++) p.push_back((uint8_t)*c); p.push_back(0);
            const uint8_t tail[14] = { 'E','L','R','S', 0,0,0,1, 0,3,5,3, (uint8_t)fields.size(), 0 };
            p.insert(p.end(), tail, tail + 14);
            reply(0x29, p);
        } else if (type == 0x2C && n >= 8) {                       // PARAM_READ
            for (auto& fd : fields) if (fd.id == f[5]) entry(fd, f[6]);
        } else if (type == 0x2D && n >= 8) {                       // PARAM_WRITE
            uint8_t id = f[5], v = f[6];
            for (auto& fd : fields) if (fd.id == id) {
                if (fd.type == 9 && v <= fd.vmax) fd.value = v;
                if (fd.type == 13 && v == 1) { fd.value = 2; _cmdField = id; _cmdAt = millis(); }
                if (fd.type == 13 && v == 5) fd.value = 0;          // cancel
                entry(fd);
            }
        }
    }
    void feed(uint8_t b) {
        if (_fn == 0 && b != 0xEE && b != 0xEA && b != 0xC8) return;
        _f[_fn++] = b;
        if (_fn >= 2) {
            int need = _f[1] + 2; if (need < 4 || need > 64) { _fn = 0; return; }
            if (_fn >= need) { if (crsfCRC8(&_f[2], _f[1] - 1) == _f[need - 1]) frame(_f, need); _fn = 0; }
        }
    }
    void tick() {
        uint32_t now = millis();
        if (elrs && rcFrames && now - _lastStats >= 250) {     // link statistics, once it receives RC frames
            _lastStats = now;
            int lq = 92 + (int)((now / 700) % 9) - 4; if (lq > 100) lq = 100;
            uint8_t r1 = (uint8_t)(58 + (now / 900) % 6);
            reply(0x14, { r1, (uint8_t)(r1 + 3), (uint8_t)lq, (uint8_t)(int8_t)9, 0, 5, 2, 61, (uint8_t)(lq - 3), (uint8_t)(int8_t)7 });
        }
        if (elrs && telem && rcFrames && now - _lastTelem >= 100) {      // telemetry at 10 Hz, like an FC
            _lastTelem = now;
            auto b16 = [](std::vector<uint8_t>& v, uint16_t x) { v.push_back((uint8_t)(x >> 8)); v.push_back((uint8_t)x); };
            auto b32 = [](std::vector<uint8_t>& v, uint32_t x) { for (int k = 3; k >= 0; k--) v.push_back((uint8_t)(x >> (8 * k))); };
            std::vector<uint8_t> bat; b16(bat, batt_dv); b16(bat, 123); bat.push_back(0); bat.push_back(0x04); bat.push_back(0xD2); bat.push_back(76);   // 12,3 A, 1234 mAh, 76 %
            reply(0x08, bat);
            std::vector<uint8_t> gps; b32(gps, (uint32_t)475012345); b32(gps, (uint32_t)190402030); b16(gps, 452); b16(gps, 27050); b16(gps, 1000 + 132); gps.push_back(11);
            reply(0x02, gps);                                           // near Budapest, 45.2 km/h, 270.5°, 132 m, 11 satellites
            std::vector<uint8_t> baro; b16(baro, (uint16_t)(10000 + 1234)); b16(baro, (uint16_t)(int16_t)-150);
            reply(0x09, baro);                                          // 123,4 m, -1,5 m/s
            std::vector<uint8_t> att; b16(att, (uint16_t)(int16_t)1745); b16(att, (uint16_t)(int16_t)-3491); b16(att, 0);
            reply(0x1E, att);                                           // 10,0° pitch, -20,0° roll
            reply(0x21, { 'A', 'C', 'R', 'O', 0 });
        }
        if (_cmdField && now - _cmdAt > 1500) {                     // the Bind command "runs"
            for (auto& fd : fields) if (fd.id == _cmdField) { fd.value = 0; entry(fd); }
            _cmdField = 0;
        }
    }
};
// AUX: there is something at the other end only in the RP2040 I/O expander's format: a real frame every 5 ms (sim_iox_*)
bool g_iox_here = false; IoxState g_iox;
struct SimAux : AuxPort {
    bool on = false; uint32_t last = 0; std::deque<uint8_t> q;
    void begin(uint32_t, AuxFormat f) override { on = f == AuxFormat::IOX_8N1; q.clear(); }
    void end() override { on = false; q.clear(); }
    int available() override {
        if (on && g_iox_here && sim_ms - last >= 5) { last = sim_ms; g_iox.seq++; g_iox.fw = IOX_FW; uint8_t f[IOX_FRAME_LEN]; size_t n = iox_encode(g_iox, f); q.insert(q.end(), f, f + n); }
        return (int)q.size();
    }
    int read() override { if (q.empty()) return -1; uint8_t b = q.front(); q.pop_front(); return b; }
};

SimCrsfPort g_port; SimAux g_aux, g_iox_own;
uint32_t g_noinit[4];
uint32_t g_beat = 0;
std::string g_root;
} // namespace

CrsfPort& hal_crsf_port() { return g_port; }
AuxPort&  hal_aux_port()  { return g_aux; }
AuxPort&  hal_iox_port()  { return BOARD_IOX_UART0 ? g_iox_own : g_aux; }
void hal_ppm_in_begin(int, void (*)(uint32_t)) {}
void hal_ppm_out_begin(int, bool, int (*)(void*, uint32_t*), void*) {}
void hal_ppm_out_end() {}
void hal_crit_enter() {} void hal_crit_exit() {} void hal_crit_enter_isr() {} void hal_crit_exit_isr() {}
void hal_led(uint8_t, uint8_t, uint8_t) {}
// Panel I/O: the test sets the level / ADC value of the pins (sim_pio_set)
int  g_sim_pio[64] = {}; uint8_t g_sim_pio_func[64] = {}; bool g_sim_pio_pd[64] = {};
void sim_pio_set(int gpio, int v) { if (gpio >= 0 && gpio < 64) g_sim_pio[gpio] = v; }
void hal_pio_setup(int gpio, uint8_t func, bool pd) {
    if (gpio < 0 || gpio >= 64) return;
    g_sim_pio_func[gpio] = func; g_sim_pio_pd[gpio] = pd;
    if (func == 1 && g_sim_pio[gpio] == 0) g_sim_pio[gpio] = pd ? 0 : 1;   // idle level of the pull (released button)
}
int hal_pio_read(int gpio, uint8_t func) {
    if (gpio < 0 || gpio >= 64 || func == 0 || g_sim_pio_func[gpio] != func) return -1;
    return g_sim_pio[gpio];
}
void sim_iox_present(bool on) { g_iox_here = on; }
void sim_iox_button(int gp, bool down) { uint16_t b = (uint16_t)(1u << (gp - IOX_BTN_GPIO0)); if (down) g_iox.buttons |= b; else g_iox.buttons &= (uint16_t)~b; }
void sim_iox_pot(int gp, int v) { g_iox.adc[gp - IOX_ADC_GPIO0] = (uint16_t)v; }
// ADS1115: the test decides whether it is on the bus (sim_ads_present) and what it measures (sim_ads_set)
static int g_sim_ads[4] = { 13200, 13200, 13200, 13200 }; static uint8_t g_sim_ads_mask = 0, g_sim_ads_at = 0x48; static bool g_sim_ads_here = true;
void sim_ads_set(int ch, int v) { if (ch >= 0 && ch < 4) g_sim_ads[ch] = v; }
void sim_ads_present(bool on, uint8_t addr) { g_sim_ads_here = on; g_sim_ads_at = addr; }
void hal_ads_config(uint8_t mask) { g_sim_ads_mask = mask & 0x0F; }
uint8_t hal_ads_addr() { return !g_sim_ads_mask ? 0 : (g_sim_ads_here ? g_sim_ads_at : 1); }
int hal_ads_read(uint8_t ch) { return (ch < 4 && (g_sim_ads_mask >> ch) & 1u && g_sim_ads_here) ? g_sim_ads[ch] : -1; }
// USB joystick: the test "plugs it" into the PC (sim_joy_plug), the latest report can be read here
static bool g_joy_on = false, g_joy_pc = false; static JoyReport g_joy = {}; static uint32_t g_joy_n = 0;
bool hal_joy_begin() { g_joy_on = true; return true; }
void hal_joy_send(const JoyReport& r) { if (g_joy_on && g_joy_pc) { if (memcmp(&r, &g_joy, sizeof r)) g_joy_n++; g_joy = r; } }
bool hal_joy_mounted() { return g_joy_on && g_joy_pc; }
void sim_joy_plug(bool pc) { g_joy_pc = pc; }
bool sim_joy_started() { return g_joy_on; }
const JoyReport& sim_joy_report() { return g_joy; }
uint32_t sim_joy_reports() { return g_joy_n; }
static bool g_host = false, g_boot_btn = false;                  // USB port: the host is running / the BOOT button is pressed
bool hal_boot_button() { return g_boot_btn; }
void hal_wdt_begin(uint32_t) {}
void hal_wdt_feed() {}
uint32_t hal_random32() { return 0x12345678u; }
static int g_reboots = 0;
void hal_reboot() { hal_fs_save_wait(); g_reboots++; }
HalBootInfo hal_boot_info() { return HalBootInfo{ false }; }
uint32_t* hal_noinit_words() { return g_noinit; }
const char* hal_fs_root() { return g_root.c_str(); }
bool hal_fs_mount() { mkdir(g_root.c_str(), 0777); return true; }
void hal_fs_set_sd(bool) {}
bool hal_fs_on_sd() { return false; }
// On the host a background write "takes" 40 ms (it writes a snapshot of the moment of the request); until then the next request gets 0.
#include "../src/engine/storage.h"
#include <vector>
uint32_t sim_async_saves = 0;
static std::vector<uint8_t> g_sv; static std::string g_sv_rel, g_sv_tmp; static uint32_t g_sv_at = 0; static bool g_sv_busy = false;
void hal_fs_save_wait() { if (g_sv_busy) { g_sv_busy = false; fsWriteFile(g_sv_rel.c_str(), g_sv_tmp.c_str(), g_sv.data(), g_sv.size()); } }
// Slow card: every file operation takes sim_fs_ms, meanwhile the engine runs the control loop (as on the board next to the background task)
uint32_t sim_fs_ms = 0, sim_fs_calls = 0; bool sim_fs_wiggle = false; uint32_t sim_fs_live = 0; static void (*g_pump)() = nullptr; static bool g_in_call = false;
void hal_fs_set_pump(void (*p)()) { g_pump = p; }
static void pad_report();
void hal_fs_run(void (*fn)(void*), void* arg) {
    if (g_pump && !g_in_call && sim_fs_ms) {
        g_in_call = true; sim_fs_calls++; const uint32_t ch0 = g_port.rcChanges;
        for (uint32_t i = 0; i < sim_fs_ms; i++) {
            sim_ms++;
            if (sim_fs_wiggle) for (int a = 0; a < 4; a++) sim_pad_axis(a, (int16_t)((i % 40) * 500 - 10000));   // the sticks move meanwhile
            pad_report(); g_pump();
        }
        fn(arg); g_in_call = false; sim_fs_live += g_port.rcChanges - ch0;
    } else fn(arg);
}
void sim_save_poll() { if (g_sv_busy && millis() - g_sv_at >= 40) hal_fs_save_wait(); }
int hal_fs_save_async(const char* rel, const char* tmp_rel, const void* d, size_t n) {
    sim_save_poll(); if (g_sv_busy) return 0;
    g_sv.assign((const uint8_t*)d, (const uint8_t*)d + n); g_sv_rel = rel; g_sv_tmp = tmp_rel; g_sv_at = millis(); g_sv_busy = true; sim_async_saves++; return 1;
}

// ── USB host: the "stack" here is the simulated gamepad ──────────────────────────────────
bool     usbh_begin() { g_host = true; return true; }
bool     usbh_hid_set_report(uint8_t, uint8_t, uint8_t, uint8_t, const uint8_t*, uint16_t) { return true; }
void     usbh_set_stall_recovery(bool) {}
bool     usbh_xinput_active() { return false; }
uint32_t usbh_heartbeat() { return ++g_beat; }

// Gamepad: 8 axes (16 bit, signed) + 16 buttons, without a report ID.
static const uint8_t PAD_DESC[] = {
    0x05,0x01, 0x09,0x05, 0xA1,0x01,
      0x05,0x01, 0x09,0x30, 0x09,0x31, 0x09,0x32, 0x09,0x33, 0x09,0x34, 0x09,0x35, 0x09,0x36, 0x09,0x37,
      0x16,0x01,0x80, 0x26,0xFF,0x7F, 0x75,0x10, 0x95,0x08, 0x81,0x02,
      0x05,0x09, 0x19,0x01, 0x29,0x10, 0x15,0x00, 0x25,0x01, 0x75,0x01, 0x95,0x10, 0x81,0x02,
    0xC0 };
static bool g_started = false;
static bool g_pad = false; static int16_t g_axes[8] = {}; static uint16_t g_btn = 0; static uint32_t g_lastRpt = 0;

static bool g_plug = false;                                      // plugged in; the engine sees it only in host mode (g_pad)
static void pad_sync() {
    bool on = g_plug && g_host;
    if (on == g_pad) return;
    g_pad = on;
    if (on) { usbcb_mount(1, 0x1209, 0xA7A1); usbcb_hid_mount(1, 0, PAD_DESC, sizeof PAD_DESC); }
    else    { usbcb_hid_umount(1, 0); usbcb_umount(1); }
}
void sim_pad_plug(bool on) { g_plug = on; pad_sync(); }
bool sim_usb_host() { return g_host; }
void sim_boot_button(bool down) { g_boot_btn = down; }
void sim_pad_axis(int i, int16_t v) { if (i >= 0 && i < 8) g_axes[i] = v; }
void sim_pad_buttons(uint16_t b) { g_btn = b; }
void sim_elrs_present(bool on) { g_port.elrs = on; }
void sim_telem_enable(bool on) { g_port.telem = on; }
void sim_telem_batt(uint16_t dv) { g_port.batt_dv = dv; }
uint32_t sim_elrs_rc_frames() { return g_port.rcFrames; }
void sim_elrs_sync(uint32_t us) { g_port.sync(us); }
uint32_t sim_elrs_rc_gap() { uint32_t g = g_port.rcGap; g_port.rcGap = 0; return g; }
int sim_reboots() { return g_reboots; }

void sim_engine_begin(LinkIO* io, const char* fsdir, bool keep) {
    g_root = fsdir;
    if (!keep) { char cmd[256]; snprintf(cmd, sizeof cmd, "rm -rf '%s'", fsdir); system(cmd); }
    engine_setup(io);
    g_started = true;
}
// "Restart": engine_setup runs again with the saved settings (the storage is kept)
void sim_engine_reboot(LinkIO* io) { g_host = g_joy_on = false; pad_sync(); engine_setup(io); pad_sync(); }
void sim_engine_step() {
    if (!g_started) return;
    pad_report();
    sim_save_poll();
    engine_loop();
}
static void pad_report() {
    if (g_pad && sim_ms - g_lastRpt >= 4) {                       // 250 Hz reports
        g_lastRpt = sim_ms;
        uint8_t r[18];
        for (int i = 0; i < 8; i++) { r[i * 2] = (uint8_t)g_axes[i]; r[i * 2 + 1] = (uint8_t)((uint16_t)g_axes[i] >> 8); }
        r[16] = (uint8_t)g_btn; r[17] = (uint8_t)(g_btn >> 8);
        usbcb_hid_report(1, 0, r, sizeof r);
    }
}
