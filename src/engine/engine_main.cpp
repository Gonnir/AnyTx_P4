// ═══════════════════════════════════════════════════════════════════════════════
//  AnyTx engine – the counterpart of the RP2040's AnyTx.ino on the ESP32-P4
//
//  The same loop as on the RP2040's Core0: USB report decoding → auxiliary inputs →
//  trim buttons → mixing → overrides → throttle lock → link loss → CRSF/PPM output → Engine
//  (timers, Special Functions, sound events) → LinkServer (towards the user interface) → Companion.
//  The differences:
//    - instead of the "panel UART" an in-memory pipe (hw/loopback_link.h) connects it to the UI;
//    - the USB host is the ESP-IDF USB Host Library (hw/usb_host_esp.cpp), and instead of the TinyUSB callbacks
//      the usbcb_* functions arrive here;
//    - the hardware-dependent parts are behind hal.h (UART, timer, watchdog, RTC memory).
//  engine_setup()/engine_loop() also run on the host (sim/), with a simulated HAL.
// ═══════════════════════════════════════════════════════════════════════════════
#include <Arduino.h>
#include "../app/psram.h"
#include "engine_main.h"
#include "hal.h"
#include "config.h"
#include "storage.h"
#include "config_manager.h"
#include "library.h"
#include "crsf.h"
#include "ppm_out.h"
#include "panel_io.h"
#include "hid_parser.h"
#include "ps_host.h"
#include "input.h"
#include "usb_diag.h"
#include "usb_host_if.h"
#include "reboot_guard.h"
#include "engine.h"
#include "link.h"
#include "companion.h"

// ─── GLOBAL OBJECTS ─────────────────────────────────────────────────────
ConfigManager     g_cfg;
CRSFEngine        g_crsf;
InputManager      g_input;
ChannelMixer      g_mixer;
PanelIO           g_pio;            // the buttons / potentiometers wired directly to JP1
static int16_t    g_pio_raw[PANEL_SLOTS] = {};     // for the Companion's LIVE stream
static uint32_t   g_pio_btn = 0;
static uint8_t    g_pio_ads = 0, g_pio_iox = 0;
Engine            g_engine;       // timers, Special Functions, sound events, profiles
LinkServer&       g_link = *psram_new<LinkServer>();   // the connection of the user interface (also the sound output); 8.5 KB, hence PSRAM
HIDReportMap      g_hid_map;
HIDReportMap      g_hid_saved;    // descriptor of the selected interface
PPMOut            g_ppm_out;
Library           g_library;
UsbDiag           g_diag;
Companion&        g_companion = *psram_new<Companion>();        // AnyTxCompanion, exclusive: USB serial adapter on the CRSF UART
Companion&        g_companion_wifi = *psram_new<Companion>();   // AnyTxCompanion over Wi-Fi (MSG_TUNNEL), not exclusive: RC keeps going meanwhile
static SerialCompIO* g_comp_serial_io = nullptr;
static TunnelCompIO  g_comp_tunnel_io(&g_link);
static void companionChanged() { g_link.notifyProfileChanged(); }   // after saving / a profile change the UI reads everything again

uint16_t g_ch[CRSF_NUM_CHANNELS];

// ─── Platform operations for the link ───────────────────────────────────────
struct HwPlatform : LinkPlatform {
    void reboot(bool safe) override { if (safe) anytxRebootSafe(); else anytxRebootDeliberate(); }
    void ppmApply(const PPMConfig& c) override { g_ppm_out.begin(PIN_PPM_OUT, c); }
} g_platform;

// ─── Startup throttle gate ───────────────────────────────────────────────────
// Output on the throttle channel is pinned to minimum until the stick has
// actually been seen at idle, so a resting trigger cannot spin a motor the
// moment the board powers on. Latches open for the rest of the session.
static bool g_thr_ok = false;

// ─── Link-loss handling ──────────────────────────────────────────────────────
static uint32_t g_loss_since = 0;
static bool     g_tx_cut     = false;

// ─── Device-change signal (USB task -> engine task) ─────────────────────────
static volatile uint16_t g_new_vid = 0, g_new_pid = 0;
static volatile bool     g_dev_new = false, g_dev_gone = false;
static OutputMode g_run_out = OutputMode::CRSF;   // the output started at start-up (the profile's, or the device default)
static bool g_safe_mode = false;
static bool g_usb_host  = false;   // in this run the USB port belongs to the controller

// ─── HID state (written by the USB task) ──────────────────────────────────────────
static volatile uint8_t  g_hid_addr = 0, g_hid_inst = 0;
static volatile bool     g_hid_up = false, g_hid_adopted = false;
static volatile uint32_t g_hid_last = 0;
static volatile uint8_t  g_ps_type = PS_NONE;
static volatile uint8_t  g_axis_itf = 0;

// ─── STATUS LED (optional, PIN_LED) ───────────────────────────────────────
static void ledSet(uint8_t r, uint8_t g, uint8_t b) {
    hal_led((uint32_t)r * LED_BRIGHT / 255, (uint32_t)g * LED_BRIGHT / 255, (uint32_t)b * LED_BRIGHT / 255);
}
static void ledUpdate(const InputState& in) {
    static uint32_t last = 0;
    if (PIN_LED < 0 || millis() - last < 100) return;
    last = millis();
    if (g_safe_mode) { ledSet(80, 0, 80); return; }
    LinkStats lk = g_crsf.linkStats();
    if (!g_crsf.deviceFound())        ledSet(80,  0,  0);   // red       - no ELRS module
    else if (in.failsafe)             ledSet(80, 40,  0);   // orange    - failsafe
    else if (!in.connected)           ledSet( 0,  0, 80);   // blue      - no input
    else if (lk.valid && lk.lq < 40)  ledSet(80, 40,  0);   // orange    - weak link
    else                              ledSet( 0, 80,  0);   // green     - everything is fine
}

// ═══════════════════════════════════════════════════════════════════════════════
static void fsPump();
void engine_setup(LinkIO* ui_link) {
    // Safe mode: on request of the user interface (CMD_REBOOT_SAFE), or by itself after 3 consecutive crashes.
    // In safe mode the USB host does not start, but the user interface and the settings are available.
    uint8_t crashes = 0;
    g_safe_mode = anytxBootSafeDecision(&crashes);
    bool boot_btn = hal_boot_button();
    if (crashes) for (uint8_t i = 0; i < 3; i++) { ledSet(255, 0, 0); delay(100); ledSet(0, 0, 0); delay(100); }
    ledSet(0, 0, 20);

    for (auto& c : g_ch) c = CRSF_CHANNEL_MID;

    hal_fs_set_pump(nullptr);                          // the start-up operations run in place
    g_cfg.begin();
    g_library.begin();

    g_mixer = decltype(g_mixer){};                      // a clean state for the simulated restart too (on the board it is clean anyway)
    g_input.begin(g_cfg.cfg.mode);
    g_input.setHIDMap(&g_hid_map);
    g_input.setCalibration(g_cfg.cfg.rd.cal);
    g_thr_ok = !g_cfg.cfg.thr_check;

    g_engine.begin(&g_cfg, &g_crsf, &g_input, &g_library, &g_mixer, &g_link);
    uint32_t boot_id = hal_random32(); if (!boot_id) boot_id = 1;
    g_link.begin(ui_link, &g_platform, &g_cfg, &g_crsf, &g_input, &g_mixer, &g_engine, &g_diag, boot_id);
    g_link.queueStartup(g_cfg.cfg.sound.event_track[SE_STARTUP], millis());   // it sounds when the UI connects
    g_companion_wifi.begin(&g_comp_tunnel_io, &g_cfg, &g_library, &g_crsf, &g_engine, &g_link, g_ch, false, companionChanged);
    g_companion_wifi.setPanelLive(g_pio_raw, &g_pio_btn, &g_pio_ads, &g_pio_iox);

    // Loading the most recently used profile (without writing flash and sending the Model ID; the module turns up later).
    // Before the output: the profile decides which output should start (CRSF / PPM / USB joystick).
    g_engine.ensureBuiltinRadio();
    if (g_cfg.cfg.last_radio && g_library.available()) {
        uint16_t lm = g_cfg.cfg.last_model;
        if (g_engine.loadRadio(g_cfg.cfg.last_radio, false, false) && lm && lm != g_engine.curModel()) g_engine.loadModel(lm, false, false);
    }
    g_run_out = effectiveOut(g_cfg.cfg);
    g_link.setRunningOutput(g_run_out);

    // Who owns the USB port? In safe mode and with the BOOT button pressed always the PC, and the joystick does not start either: uploading cannot be locked out.
    boot_btn |= hal_boot_button();
    const bool usb_plain = g_safe_mode || boot_btn;
    // The setting matters only for a shared port; with separate ports (P4) it stays with the controller, not even a file brought from an S3 takes it away.
    g_usb_host = !usb_plain && g_run_out != OutputMode::USB_JOY && (!BOARD_USB_SHARED || g_cfg.cfg.usb_port == (uint8_t)UsbPort::HOST);
    g_link.setRunningUsb(g_usb_host ? UsbPort::HOST : UsbPort::PC, g_cfg.cfg.usb_port);

    CrsfPort& port = hal_crsf_port();
    if (g_run_out == OutputMode::CRSF) {
        g_crsf.begin(port, CRSF_BAUDRATE, g_cfg.cfg.crsf_invert, g_cfg.cfg.crsf_half_duplex, g_cfg.cfg.crsf_single_pin);
        g_crsf.setAutoPolarity(g_cfg.cfg.crsf_auto_pol);
        // AnyTxCompanion: if there is a USB serial adapter on the CRSF pins instead of the ELRS module, the web page's "HELLO" takes over the UART.
        static SerialCompIO io(&port); g_comp_serial_io = &io;
        g_companion.begin(g_comp_serial_io, &g_cfg, &g_library, &g_crsf, &g_engine, &g_link, g_ch, true, companionChanged);
        g_companion.setPanelLive(g_pio_raw, &g_pio_btn, &g_pio_ads, &g_pio_iox);
    } else if (g_run_out == OutputMode::USB_JOY) {
        if (!usb_plain) hal_joy_begin();                               // the high-speed USB-C port becomes a HID joystick (the USB host does not start)
    } else {
        g_ppm_out.begin(PIN_PPM_OUT, g_cfg.cfg.ppm);   // the CRSF TX pin gives the trainer PPM signal
    }

    if (g_cfg.cfg.mode == DeviceMode::PPM_INPUT) hal_ppm_in_begin(PIN_PPM_IN, ppm_isr);

    g_engine.setSafeMode(g_safe_mode);

    usbh_set_stall_recovery(g_cfg.cfg.stall_recovery);
    if (g_usb_host) usbh_begin();

    // A 5 s window, as on the RP2040: recognising a difficult device plus saving to flash can take long.
    hal_wdt_begin(5000);
    hal_fs_set_pump(fsPump);                           // from here on the control loop runs during file operations too
}

// A new controller has connected.
static void handleDeviceChange() {
    if (g_dev_gone && !g_dev_new) { g_dev_gone = false; g_engine.setUnplugged(); }
    if (!g_dev_new) return;
    FsHold hold;                                       // the new controller may control only after its model is loaded and the throttle check is armed
    uint16_t vid = g_new_vid, pid = g_new_pid;
    g_dev_new = false;

    g_engine.setDevice(vid, pid);
    // The radio bound to the device (if there is one) is loaded with its most recent model; if not, the current one stays
    // (e.g. the radio using the built-in buttons).
    if (g_engine.onDeviceConnected(vid, pid)) g_link.notifyProfileChanged();      // it was bound to a waiting input device: the list changed
    // The throttle check is armed again only on a truly new connection (it stays open after a small disturbance).
    bool blip = g_input.lastPresentMs() && (millis() - g_input.lastPresentMs()) < 3000;   // 0: there has been no controller yet
    if (!blip) g_thr_ok = !g_cfg.cfg.thr_check;
}

// If the USB task stops, the controller looks frozen while everything else is alive. In that case we do not feed
// the watchdog, so the board restarts (like the Core1 supervision on the RP2040).
static bool usbAlive() {
    static uint32_t last_beat = 0, last_ms = 0; static bool in_stall = false;
    if (!g_usb_host) return true;
    uint32_t now = millis(), beat = usbh_heartbeat();
    if (beat != last_beat) { last_beat = beat; last_ms = now; in_stall = false; return true; }
    if (last_ms == 0) { last_ms = now; return true; }
    if (now - last_ms > 1500) {
        if (!in_stall) { in_stall = true; g_diag.core1_stall++; }
        return false;
    }
    return true;
}

// Does the model have an input or mix line whose source is the RP2040 I/O expander?
static bool usesExpander(const ModelData& md) {
    auto ext = [](uint8_t t, uint8_t i) { return (t == LSO_PAXIS && i >= PANEL_IOX0) || (t == LSO_PBTN && i >= PANEL_IO_PINS); };
    for (const auto& e : md.expo) if (ext(e.src_type, e.src_idx) || (e.src_type != LSO_NONE && ext(e.sw_type, e.sw_idx))) return true;
    for (const auto& m : md.mixl) if (ext(m.src_type, m.src_idx) || (m.src_type != LSO_NONE && ext(m.sw_type, m.sw_idx))) return true;
    return false;
}

const IoxLink& engine_iox() { return g_input.iox(); }

static EngineTiming g_timing;                          // the most recently closed window (the logger only reads it)
uint8_t engine_companion_lines() { return g_companion_wifi.dumpLines(); }
EngineTiming engine_timing() { return g_timing; }
static void timeLoop(uint32_t start) {
    static uint32_t prev = 0, win = 0; static EngineTiming w;
    if ((int32_t)(start - prev) <= 0) start = prev;        // the outer loop that contained a file operation: the loops of the waiting have already been counted
    else { if (prev && start - prev > w.gap_max) w.gap_max = start - prev; prev = start; }
    w.loops++;
    uint32_t busy = micros() - start; w.busy_sum += busy; if (busy > w.busy_max) w.busy_max = busy;
    if (start - win < 2000000) return;
    win = start;
    CrsfTiming t = g_crsf.takeTiming();
    w.crsf = g_run_out == OutputMode::CRSF; w.module = g_crsf.deviceFound();
    w.rc = t.frames; w.rc_min = t.frames ? t.gap_min : 0; w.rc_max = t.gap_max; w.rc_avg = t.frames ? t.gap_sum / t.frames : 0;
    w.sent = t.sent; w.echo_ok = t.echo_ok; w.rx_frames = g_crsf.rxFrames(); w.rx_bad = g_crsf.rxBad();
    if (g_cfg.cfg.mode != DeviceMode::USB_INPUT) {        // serial / PPM input: accepted frames in this window
        static uint32_t f0 = 0, b0 = 0; const uint32_t f = g_input.frames(), b = g_input.sbusBad();
        w.in_mode = deviceModeName(g_cfg.cfg.mode); w.in_frames = f - f0; w.in_bad = b - b0; f0 = f; b0 = b;
    }
    g_timing = w; w = EngineTiming{};
}

// One round of control: inputs -> mixing -> output. waiting: runs during a file operation (fsPump), it does not touch the settings then.
static InputState controlStep(bool waiting) {
    usbh_set_stall_recovery(g_cfg.cfg.stall_recovery);
    g_input.setForceRaw(g_cfg.cfg.force_raw_hid);
    g_input.processUSB();
    g_input.pollAux();
    g_input.update();

    InputState in = g_input.snapshot();

    // The display's virtual buttons: state from the UI, "sticky" mode toggles on the edge (as with physical buttons).
    static uint16_t v_prev = 0; static bool v_tgl[MAX_VIRT_BUTTONS] = {};
    in.virt = g_link.virtMask();
    for (uint8_t i = 0; i < MAX_VIRT_BUTTONS; i++) if ((uint16_t)(in.virt & ~v_prev) & (1u << i)) v_tgl[i] = !v_tgl[i];
    v_prev = in.virt;
    for (uint8_t i = 0; i < MAX_VIRT_BUTTONS; i++) in.vtoggles[i] = v_tgl[i];
    for (uint8_t i = 0; i < MAX_VIRT_AXES; i++) in.vaxes[i] = g_link.virtAxis(i);

    // The buttons / axes wired directly to the panel (the function of the pins is global, their use is per profile)
    g_pio.configure(g_cfg.cfg);
    g_pio.sample(millis(), g_input.iox());
    in.panel_on = g_cfg.cfg.rd.panel_io_on;
    in.pbtn_live = g_pio.buttons();
    in.ads_addr = hal_ads_addr(); g_pio_ads = in.ads_addr;
    for (uint8_t i = 0; i < PANEL_SLOTS; i++) {
        in.praw[i] = g_pio.raw(i); in.pval[i] = g_pio.value(i); g_pio_raw[i] = in.praw[i];
        in.pax[i] = in.panel_on ? g_pio.value(i) : 0;
    }
    for (uint8_t i = 0; i < PANEL_BTNS; i++) in.ptoggles[i] = in.panel_on && g_pio.toggle(i);
    in.iox = g_pio_iox = g_input.iox().status();
    // If the model uses the expander but it does not answer, the channels go to failsafe (a throttle pot jumping to the centre would give half throttle).
    // After a longer dropout the throttle check applies again, as with a controller plugged in again.
    static uint32_t iox_lost_at = 0;
    in.iox_lost = in.iox == IOX_SEARCHING && in.panel_on && usesExpander(g_cfg.cfg.md);
    if (in.iox_lost) { in.failsafe = true; if (!iox_lost_at) iox_lost_at = millis() | 1; if (millis() - iox_lost_at > 3000) g_thr_ok = !g_cfg.cfg.thr_check; }
    else iox_lost_at = 0;
    in.pbtn = in.panel_on ? g_pio.buttons() : 0;
    g_pio_btn = g_pio.buttons();

    if (!waiting && g_mixer.applyTrimButtons(g_cfg.cfg.md.trims, g_cfg.cfg.rd.tbtn, in)) {
        g_cfg.markDirty();
        g_link.notifyTrims();                          // the display's trim bars should follow
    }

    // logic switches: before mixing, with the output of the previous cycle (g_ch still holds that)
    g_engine.updateLogic(in, g_ch, millis());
    g_mixer.mix(g_cfg.cfg.md, in, g_ch);
    if (!waiting) for (uint16_t m = g_engine.takeGvChanged(), i = 0; m; m >>= 1, i++) if (m & 1u) g_link.notifyGVar((uint8_t)i);   // Adjust GV: the panel should follow
    g_engine.applyOverrides(g_ch, in);

    // ── Start-up throttle safety ───────────────────────────────────────────────
    if (!g_cfg.cfg.thr_check) g_thr_ok = true;
    if (!g_thr_ok) {
        uint8_t t = g_cfg.cfg.thr_ch;
        if (t < CRSF_NUM_CHANNELS) {
            // The rest position: the channel's failsafe value if there is one (car / boat: neutral in the middle), otherwise
            // the bottom of the channel (aircraft). The acceptance band is 10% of the full travel; until then the channel stays at rest.
            const WireOutput& tc = g_cfg.cfg.md.out[t];
            const int32_t span = CRSF_CHANNEL_MAX - CRSF_CHANNEL_MIN;
            int32_t rest = (tc.fs_mode == 1)
                         ? constrain(map((int32_t)tc.fs_value, -100, 100, CRSF_CHANNEL_MIN, CRSF_CHANNEL_MAX), (long)CRSF_CHANNEL_MIN, (long)CRSF_CHANNEL_MAX)
                         : (int32_t)CRSF_CHANNEL_MIN;
            int32_t d = (int32_t)g_ch[t] - rest; if (d < 0) d = -d;
            // It is accepted from the panel's own pots without a USB controller too; a controller plugged in later arms it again (handleDeviceChange).
            if ((in.connected || in.panel_on) && !in.iox_lost && d <= span / 10) g_thr_ok = true;
            else                                g_ch[t] = (uint16_t)rest;
        } else {
            g_thr_ok = true;
        }
    }
    g_engine.setThrottleWarn(!g_thr_ok);

    // ── Link loss ─────────────────────────────────────────────────────────
    if (g_mixer.inFailsafe()) {
        if (g_loss_since == 0) g_loss_since = millis();
        bool past_grace = (millis() - g_loss_since) >= g_cfg.cfg.loss_grace_ms;
        g_tx_cut = past_grace && (g_cfg.cfg.loss_action == LinkLossAction::CUT_TX);
    } else {
        g_loss_since = 0;
        g_tx_cut     = false;
    }
    g_engine.setTxCut(g_tx_cut);

    if (g_run_out == OutputMode::CRSF) {
        if (!waiting) g_companion.service();
        if (!g_companion.active()) {
            g_crsf.setRCEnabled(!g_tx_cut);
            g_crsf.setChannels(g_ch);
            g_crsf.update();
        }
    } else if (g_run_out == OutputMode::USB_JOY) {
        JoyReport r; joyFromChannels(g_ch, r);
        hal_joy_send(r);                               // only hands it over: sending is done by the USB task (1 ms tick)
    } else {
        g_ppm_out.setEnabled(!g_tx_cut);
        g_ppm_out.setChannels(g_ch);
    }
    return in;
}

// While the background task writes to or reads from the SD card, the engine runs this: the RC frames and the sticks are alive, the link and the Companion wait.
// It does not feed the watchdog: after a card operation stuck for good the board restarts, as before.
static void fsPump() {
    const uint32_t t0 = micros();
    if (fsHoldCount()) {                               // the settings are mixed at the moment: the last channel values keep going out
        if (g_run_out == OutputMode::CRSF && !g_companion.active()) g_crsf.update();
    } else controlStep(true);
    timeLoop(t0);
}

void engine_loop() {
    const uint32_t loop_t0 = micros();
    if (usbAlive()) hal_wdt_feed();
    g_diag.core1_beat = usbh_heartbeat();
    g_diag.report_age_ms = g_hid_up ? (millis() - g_hid_last) : 0;

    handleDeviceChange();
    hal_wdt_feed();
    InputState in = controlStep(false);

    uint32_t now = millis();
    g_engine.update(g_ch, in, now);
    g_link.service(g_ch, in, now);
    g_companion_wifi.service();
    ledUpdate(in);

    g_cfg.maybeCommit(2000);

    timeLoop(loop_t0);
    static bool stable = false;
    if (!stable && now > 10000) { stable = true; anytxBootStable(); }
}

// ═══════════════════════════════════════════════════════════════════════════════
//  USB callbacks (from the USB task). They only record the state and "stage" it.
// ═══════════════════════════════════════════════════════════════════════════════
void usbcb_mount(uint8_t dev, uint16_t vid, uint16_t pid) {
    (void)dev;
    g_diag.last_vid = vid; g_diag.last_pid = pid;
    g_diag.mounts++;
    g_new_vid = vid; g_new_pid = pid;
    g_dev_gone = false; g_dev_new = true;
}
void usbcb_umount(uint8_t) { g_dev_gone = true; }

void usbcb_hid_mount(uint8_t dev, uint8_t inst, const uint8_t* desc, uint16_t len) {
    // PlayStation pads get their own decoding (their descriptors describe one big blob).
    PSType ps = psIdentify(g_diag.last_vid, g_diag.last_pid);
    g_ps_type = ps;
    if (ps == PS_DS3) {
        // A DualShock 3 enumerates and then says nothing until it is sent this feature report.
        usbh_hid_set_report(dev, inst, DS3_ENABLE_REPORT_ID, USB_HID_REPORT_TYPE_FEATURE, DS3_ENABLE, sizeof(DS3_ENABLE));
    }

    // desc is null when the descriptor could not be read; parse() falls back to raw byte mode then.
    g_hid_map.parse(desc, (desc && len < 2048) ? len : 0);
    if (g_cfg.cfg.force_raw_hid || !g_hid_map.valid()) g_hid_map.forceRaw();

    bool has_axes = (g_hid_map.axisCount() > 0);
    // Two-port adapters present one HID interface per controller port: adopt the one AppConfig.hid_port selects.
    if (has_axes) {
        if (g_axis_itf == g_cfg.cfg.hid_port && !g_hid_adopted) {
            g_hid_addr = dev; g_hid_inst = inst; g_hid_up = true; g_hid_last = millis(); g_hid_adopted = true;
            g_hid_saved = g_hid_map;
            g_diag.desc_len = len;
            g_diag.map_axes = g_hid_map.axisCount();
            g_diag.map_btns = g_hid_map.buttonCount();
            g_diag.raw_mode = (g_hid_map.mode() == HIDMode::RAW);
            g_diag.ps_type  = (uint8_t)ps;
        } else {
            g_hid_map = g_hid_saved;      // keep the one already chosen
        }
        g_axis_itf++;
    } else if (!g_hid_up) {
        g_hid_addr = dev; g_hid_inst = inst; g_hid_up = true; g_hid_last = millis();
    }
    g_diag.hid_itf = g_axis_itf;
    g_input.setPresent(true);
    g_diag.hid_mounts++;
}

void usbcb_hid_umount(uint8_t dev, uint8_t) {
    if (g_hid_addr == dev) { g_hid_up = false; g_hid_adopted = false; g_ps_type = PS_NONE; g_axis_itf = 0; }
    g_hid_map.reset();
    g_input.notifyDisconnect();
}

void usbcb_hid_report(uint8_t dev, uint8_t inst, const uint8_t* report, uint16_t len) {
    g_diag.reports++;
    g_diag.last_rpt_len = (uint8_t)len;
    g_hid_last = millis();
    { uint8_t n = (len > 16) ? 16 : (uint8_t)len;
      for (uint8_t i = 0; i < n; i++) g_diag.raw[i] = report[i];
      g_diag.raw_len = n; }
    bool mine = (dev == g_hid_addr && inst == g_hid_inst);
    if (mine && !usbh_xinput_active()) {
        uint8_t rt = InputManager::RPT_HID;
        switch (g_ps_type) {
            case PS_DS3: rt = InputManager::RPT_DS3; break;
            case PS_DS4: rt = InputManager::RPT_DS4; break;
            case PS_DS5: rt = InputManager::RPT_DS5; break;
            default: break;
        }
        g_input.submitReport(rt, report, len);
    }
}

void usbcb_xinput_mount(uint8_t, bool) { g_input.setPresent(true); }
void usbcb_xinput_umount(uint8_t)      { g_input.notifyDisconnect(); }
void usbcb_xinput_report(uint8_t, bool gip, const uint8_t* r, uint16_t len) {
    g_diag.xinput_rpts++;
    g_diag.last_rpt_len = (uint8_t)len;
    if (gip) { if (r[0] == 0x20) g_input.submitReport(InputManager::RPT_GIP, r, len); }     // 0x20 = input report
    else     { if (r[0] == 0x00 && r[1] == 0x14) g_input.submitReport(InputManager::RPT_XINPUT, r, len); }
}

void usbcb_cdc_mount(uint8_t)  { g_diag.cdc_mounts++; g_input.setPresent(true); }
void usbcb_cdc_umount(uint8_t) { g_input.notifyDisconnect(); }
void usbcb_cdc_rx(const uint8_t* d, uint32_t n) { g_input.submitCDC(d, n); }

// Through this the UI sees the engine's safe mode and state (diagnostics).
bool engine_safe_mode() { return g_safe_mode; }
