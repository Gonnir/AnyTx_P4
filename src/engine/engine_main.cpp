// ═══════════════════════════════════════════════════════════════════════════════
//  AnyTx motor – az RP2040-es AnyTx.ino megfelelője az ESP32-P4-en
//
//  Ugyanaz a ciklus, mint az RP2040 Core0-ján: USB-report dekódolás → kiegészítő bemenetek →
//  trim-gombok → keverés → override-ok → gázzár → linkvesztés → CRSF/PPM kimenet → Engine
//  (timerek, Special Functions, hangesemények) → LinkServer (a kezelőfelület felé) → Companion.
//  A különbség:
//    - a "panel-UART" helyett memórián belüli cső (hw/loopback_link.h) köti a UI-hoz;
//    - a USB host az ESP-IDF USB Host Library (hw/usb_host_esp.cpp), a TinyUSB callbackek helyett
//      az usbcb_* függvények érkeznek ide;
//    - a hardverfüggő részek a hal.h mögött vannak (UART, időzítő, watchdog, RTC-memória).
//  Az engine_setup()/engine_loop() hoston is fut (sim/), ott a HAL szimulált.
// ═══════════════════════════════════════════════════════════════════════════════
#include <Arduino.h>
#include "engine_main.h"
#include "hal.h"
#include "config.h"
#include "storage.h"
#include "config_manager.h"
#include "profiles.h"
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

// ─── GLOBÁLIS OBJEKTUMOK ─────────────────────────────────────────────────────
ConfigManager     g_cfg;
CRSFEngine        g_crsf;
InputManager      g_input;
ChannelMixer      g_mixer;
PanelIO           g_pio;            // a JP1-re közvetlenül kötött gombok / potméterek
static int16_t    g_pio_raw[PANEL_SLOTS] = {};     // a Companion LIVE folyamához
static uint16_t   g_pio_btn = 0;
static uint8_t    g_pio_ads = 0;
Engine            g_engine;       // timerek, Special Functions, hangesemények, profilok
LinkServer        g_link;         // a kezelőfelület kapcsolata (egyben a hangkimenet is)
HIDReportMap      g_hid_map;
HIDReportMap      g_hid_saved;    // a kiválasztott interfész leírója
PPMOut            g_ppm_out;
PPMOut*           PPMOut::_self = nullptr;
ProfileStore      g_profiles;
UsbDiag           g_diag;
Companion         g_companion;       // AnyTxCompanion, kizárólagos: USB-soros adapter a CRSF-UART-on
Companion         g_companion_wifi;  // AnyTxCompanion a Wi-Fi-n át (MSG_TUNNEL), nem kizárólagos: az RC közben is megy
static SerialCompIO* g_comp_serial_io = nullptr;
static TunnelCompIO  g_comp_tunnel_io(&g_link);
static void companionChanged() { g_link.notifyProfileChanged(); }   // mentés/profilváltás után a UI újraolvas mindent

uint16_t g_ch[CRSF_NUM_CHANNELS];

// ─── Platform-műveletek a link számára ───────────────────────────────────────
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
static volatile bool     g_dev_new = false;
static OutputMode g_run_out = OutputMode::CRSF;   // az induláskor elindított kimenet (a profilé, vagy a készülék alapértéke)
static bool g_safe_mode = false;

// ─── HID állapot (a USB-taszk írja) ──────────────────────────────────────────
static volatile uint8_t  g_hid_addr = 0, g_hid_inst = 0;
static volatile bool     g_hid_up = false, g_hid_adopted = false;
static volatile uint32_t g_hid_last = 0;
static volatile uint8_t  g_ps_type = PS_NONE;
static volatile uint8_t  g_axis_itf = 0;

// ─── STÁTUSZ-LED (opcionális, PIN_LED) ───────────────────────────────────────
static void ledSet(uint8_t r, uint8_t g, uint8_t b) {
    hal_led((uint32_t)r * LED_BRIGHT / 255, (uint32_t)g * LED_BRIGHT / 255, (uint32_t)b * LED_BRIGHT / 255);
}
static void ledUpdate(const InputState& in) {
    static uint32_t last = 0;
    if (PIN_LED < 0 || millis() - last < 100) return;
    last = millis();
    if (g_safe_mode) { ledSet(80, 0, 80); return; }
    LinkStats lk = g_crsf.linkStats();
    if (!g_crsf.deviceFound())        ledSet(80,  0,  0);   // piros     - nincs ELRS modul
    else if (in.failsafe)             ledSet(80, 40,  0);   // narancs   - failsafe
    else if (!in.connected)           ledSet( 0,  0, 80);   // kék       - nincs bemenet
    else if (lk.valid && lk.lq < 40)  ledSet(80, 40,  0);   // narancs   - gyenge link
    else                              ledSet( 0, 80,  0);   // zöld      - minden rendben
}

// ═══════════════════════════════════════════════════════════════════════════════
void engine_setup(LinkIO* ui_link, bool start_usb) {
    // Safe mode: a kezelőfelület kérésére (CMD_REBOOT_SAFE), vagy magától 3 egymás utáni összeomlás után.
    // Safe mode-ban a USB host nem indul el, a kezelőfelület és a beállítások viszont elérhetők.
    uint8_t crashes = 0;
    g_safe_mode = anytxBootSafeDecision(&crashes);
    if (crashes) for (uint8_t i = 0; i < 3; i++) { ledSet(255, 0, 0); delay(100); ledSet(0, 0, 0); delay(100); }
    ledSet(0, 0, 20);

    for (auto& c : g_ch) c = CRSF_CHANNEL_MID;

    g_cfg.begin();
    g_profiles.begin();

    g_input.begin(g_cfg.cfg.mode);
    g_input.setHIDMap(&g_hid_map);
    g_input.setCalibration(g_cfg.cfg.cal);
    g_thr_ok = !g_cfg.cfg.thr_check;

    g_engine.begin(&g_cfg, &g_crsf, &g_input, &g_profiles, &g_mixer, &g_link);
    uint32_t boot_id = hal_random32(); if (!boot_id) boot_id = 1;
    g_link.begin(ui_link, &g_platform, &g_cfg, &g_crsf, &g_input, &g_mixer, &g_engine, &g_diag, boot_id);
    g_link.queueStartup(g_cfg.cfg.sound.event_track[SE_STARTUP], millis());   // a UI csatlakozásakor szólal meg
    g_companion_wifi.begin(&g_comp_tunnel_io, &g_cfg, &g_profiles, &g_crsf, &g_engine, &g_link, g_ch, false, companionChanged);
    g_companion_wifi.setPanelLive(g_pio_raw, &g_pio_btn, &g_pio_ads);

    // Az utoljára használt profil betöltése (flash-írás és Model ID küldése nélkül; a modul később kerül elő).
    // A kimenet előtt: a profil dönti el, melyik kimenet induljon (CRSF / PPM / USB joystick).
    if (g_cfg.cfg.last_profile_valid && g_profiles.available())
        g_engine.loadProfile(g_cfg.cfg.last_profile_vid, g_cfg.cfg.last_profile_pid, false, false);
    g_run_out = effectiveOut(g_cfg.cfg);
    g_link.setRunningOutput(g_run_out);

    CrsfPort& port = hal_crsf_port();
    if (g_run_out == OutputMode::CRSF) {
        g_crsf.begin(port, CRSF_BAUDRATE, g_cfg.cfg.crsf_invert, g_cfg.cfg.crsf_half_duplex, g_cfg.cfg.crsf_single_pin);
        g_crsf.setAutoPolarity(g_cfg.cfg.crsf_auto_pol);
        // AnyTxCompanion: ha az ELRS modul helyett USB-soros adapter van a CRSF lábakon, a weboldal "HELLO"-ja átveszi az UART-ot.
        static SerialCompIO io(&port); g_comp_serial_io = &io;
        g_companion.begin(g_comp_serial_io, &g_cfg, &g_profiles, &g_crsf, &g_engine, &g_link, g_ch, true, companionChanged);
        g_companion.setPanelLive(g_pio_raw, &g_pio_btn, &g_pio_ads);
    } else if (g_run_out == OutputMode::USB_JOY) {
        hal_joy_begin();                               // a nagysebességű USB-C port HID joystick lesz (a USB host nem indul)
    } else {
        g_ppm_out.begin(PIN_PPM_OUT, g_cfg.cfg.ppm);   // a CRSF TX láb a trainer PPM-jelet adja
    }

    if (g_cfg.cfg.mode == DeviceMode::PPM_INPUT) hal_ppm_in_begin(PIN_PPM_IN, ppm_isr);

    g_engine.setSafeMode(g_safe_mode);

    usbh_set_stall_recovery(g_cfg.cfg.stall_recovery);
    if (start_usb && !g_safe_mode && g_run_out != OutputMode::USB_JOY) usbh_begin();   // joystick módban a port eszköz

    // 5 s-os ablak, mint az RP2040-en: egy nehéz eszköz felismerése plusz egy flash-mentés sokáig tarthat.
    hal_wdt_begin(5000);
}

// Új vezérlő csatlakozott.
static void handleDeviceChange() {
    if (!g_dev_new) return;
    uint16_t vid = g_new_vid, pid = g_new_pid;
    g_dev_new = false;

    g_engine.setDevice(vid, pid);
    // A profilok nem töltődnek be maguktól (a vezérlő bedugására sem): az aktív profil és a beállítások
    // maradnak, profilt csak a felhasználó választ (Model > Profiles, vagy a webes szerkesztő).
    // A gázellenőrzést csak valóban új csatlakozásnál kapcsoljuk újra élesre (egy kis zavar után nyitva marad).
    bool blip = (millis() - g_input.lastPresentMs()) < 3000;
    if (!blip) g_thr_ok = !g_cfg.cfg.thr_check;
}

// Ha a USB-taszk leáll, a vezérlő fagyottnak látszik, miközben minden más él. Ilyenkor nem etetjük
// a watchdogot, így a lap újraindul (mint az RP2040-en a Core1-figyelés).
static bool usbAlive() {
    static uint32_t last_beat = 0, last_ms = 0; static bool in_stall = false;
    if (g_safe_mode) return true;
    uint32_t now = millis(), beat = usbh_heartbeat();
    if (beat != last_beat) { last_beat = beat; last_ms = now; in_stall = false; return true; }
    if (last_ms == 0) { last_ms = now; return true; }
    if (now - last_ms > 1500) {
        if (!in_stall) { in_stall = true; g_diag.core1_stall++; }
        return false;
    }
    return true;
}

void engine_loop() {
    if (usbAlive()) hal_wdt_feed();
    g_diag.core1_beat = usbh_heartbeat();
    g_diag.report_age_ms = g_hid_up ? (millis() - g_hid_last) : 0;

    handleDeviceChange();
    hal_wdt_feed();
    usbh_set_stall_recovery(g_cfg.cfg.stall_recovery);
    g_input.setForceRaw(g_cfg.cfg.force_raw_hid);
    g_input.processUSB();
    g_input.pollAux();
    g_input.update();

    InputState in = g_input.snapshot();

    // A kijelző virtuális gombjai: állapot a UI-tól, a "sticky" mód élre billen (mint a fizikai gomboknál).
    static uint16_t v_prev = 0; static bool v_tgl[MAX_VIRT_BUTTONS] = {};
    in.virt = g_link.virtMask();
    for (uint8_t i = 0; i < MAX_VIRT_BUTTONS; i++) if ((uint16_t)(in.virt & ~v_prev) & (1u << i)) v_tgl[i] = !v_tgl[i];
    v_prev = in.virt;
    for (uint8_t i = 0; i < MAX_VIRT_BUTTONS; i++) in.vtoggles[i] = v_tgl[i];
    for (uint8_t i = 0; i < MAX_VIRT_AXES; i++) in.vaxes[i] = g_link.virtAxis(i);

    // A panelre közvetlenül kötött gombok / tengelyek (a lábak funkciója globális, a használatuk profilonként)
    g_pio.configure(g_cfg.cfg);
    g_pio.sample(millis());
    in.panel_on = g_cfg.cfg.panel_io_on;
    in.pbtn_live = g_pio.buttons();
    in.ads_addr = hal_ads_addr(); g_pio_ads = in.ads_addr;
    for (uint8_t i = 0; i < PANEL_SLOTS; i++) {
        in.praw[i] = g_pio.raw(i); in.pval[i] = g_pio.value(i); g_pio_raw[i] = in.praw[i];
        in.pax[i] = in.panel_on ? g_pio.value(i) : 0;
        in.ptoggles[i] = in.panel_on && g_pio.toggle(i);
    }
    in.pbtn = in.panel_on ? g_pio.buttons() : 0;
    g_pio_btn = g_pio.buttons();

    {   int8_t tr[CRSF_NUM_CHANNELS]; for (uint8_t i = 0; i < CRSF_NUM_CHANNELS; i++) tr[i] = g_cfg.cfg.channels[i].trim;
        if (g_mixer.applyTrimButtons(g_cfg.cfg.channels, in)) {
            g_cfg.markDirty();
            for (uint8_t i = 0; i < CRSF_NUM_CHANNELS; i++) if (tr[i] != g_cfg.cfg.channels[i].trim) g_link.notifyChannel(i);   // a kijelző trim-sávjai kövessék
        }
    }

    // logikai kapcsolók: a keverés előtt, az előző ciklus kimenetével (g_ch még azt tartja)
    g_engine.updateLogic(in, g_ch, millis());
    // dual rate: the Dual rate functions' channel triggers see the previous cycle's output (g_ch still holds it)
    g_mixer.mix(g_cfg.cfg.channels, in, g_ch, g_cfg.cfg.rate2, g_engine.dualRateMask(in, g_ch), g_cfg.cfg.chout, g_cfg.cfg.mixl);
    g_engine.applyOverrides(g_ch, in);

    // ── Indulási gázbiztonság ───────────────────────────────────────────────
    if (!g_cfg.cfg.thr_check) g_thr_ok = true;
    if (!g_thr_ok) {
        uint8_t t = g_cfg.cfg.thr_ch;
        if (t < CRSF_NUM_CHANNELS) {
            // A nyugalmi állás: a csatorna failsafe-értéke, ha van (autó / hajó: középen a semleges), különben
            // a csatorna alja (repülő). Az elfogadási sáv a teljes út 10%-a; addig a csatorna a nyugalmi állásban marad.
            const ChannelConfig& tc = g_cfg.cfg.channels[t];
            const int32_t span = CRSF_CHANNEL_MAX - CRSF_CHANNEL_MIN;
            int32_t rest = (tc.fs_mode == FailsafeMode::VALUE)
                         ? constrain(map((int32_t)tc.fs_value, -100, 100, CRSF_CHANNEL_MIN, CRSF_CHANNEL_MAX), (long)CRSF_CHANNEL_MIN, (long)CRSF_CHANNEL_MAX)
                         : (int32_t)CRSF_CHANNEL_MIN;
            int32_t d = (int32_t)g_ch[t] - rest; if (d < 0) d = -d;
            if (in.connected && d <= span / 10) g_thr_ok = true;
            else                                g_ch[t] = (uint16_t)rest;
        } else {
            g_thr_ok = true;
        }
    }
    g_engine.setThrottleWarn(!g_thr_ok);

    // ── Linkvesztés ─────────────────────────────────────────────────────────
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
        g_companion.service();
        if (!g_companion.active()) {
            g_crsf.setRCEnabled(!g_tx_cut);
            g_crsf.setChannels(g_ch);
            g_crsf.update();
        }
    } else if (g_run_out == OutputMode::USB_JOY) {
        JoyReport r; joyFromChannels(g_ch, r);
        hal_joy_send(r);                               // csak átadja: a küldést a USB-taszk végzi (1 ms-os ütem)
    } else {
        g_ppm_out.setEnabled(!g_tx_cut);
        g_ppm_out.setChannels(g_ch);
    }

    uint32_t now = millis();
    g_engine.update(g_ch, in, now);
    g_link.service(g_ch, in, now);
    g_companion_wifi.service();
    ledUpdate(in);

    g_cfg.maybeCommit(2000);

    static bool stable = false;
    if (!stable && now > 10000) { stable = true; anytxBootStable(); }
}

// ═══════════════════════════════════════════════════════════════════════════════
//  USB callbackek (a USB-taszkból). Csak állapotot rögzítenek és "színpadra tesznek".
// ═══════════════════════════════════════════════════════════════════════════════
void usbcb_mount(uint8_t dev, uint16_t vid, uint16_t pid) {
    (void)dev;
    g_diag.last_vid = vid; g_diag.last_pid = pid;
    g_diag.mounts++;
    g_new_vid = vid; g_new_pid = pid;
    g_dev_new = true;
}
void usbcb_umount(uint8_t) {}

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

// A UI ezen át látja a motor biztonsági módját és állapotát (diagnosztika).
bool engine_safe_mode() { return g_safe_mode; }
