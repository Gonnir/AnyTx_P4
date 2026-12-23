// ═══════════════════════════════════════════════════════════════════════════════
//  AnyTx – egyetlen ESP32-P4-en (Guition JC4880P443C-I-W, 4,3" 480x800)
//
//  Az RP2040 + ESP32-S3 panel felállás helyett mindkét rész ezen a chipen fut, két taszkban:
//    motor (core 1, magas prioritás): USB host → keverő → CRSF/PPM kimenet, Engine, LinkServer
//    kezelőfelület (core 0): LVGL, érintés, hang (SD), Wi-Fi companion, LinkClient
//  A kettőt a régi link-protokoll köti össze, memórián belüli csövön (hw/loopback_link.h).
//  A motor a UI nélkül is teljes értékűen működik (ahogy az RP2040 a panel nélkül).
// ═══════════════════════════════════════════════════════════════════════════════
#include "hw/log.h"
#include "engine/iox_link.h"
#include <Arduino.h>
#include "hw/i2c_bus.h"
#include "ui/fx.h"
#include <esp_system.h>
#include <esp_timer.h>
#include <esp_heap_caps.h>
#include <Preferences.h>
#include <lvgl.h>
#include "anytx_link.h"
#include "app/model.h"
#include "app/link_client.h"
#include "app/psram.h"
#include "audio/sound_index.h"
#include "ui/gpslog.h"
#include "ui/ui.h"
#include "ui/theme.h"
#include "ui/sound.h"
#include "ui/soundpick.h"
#include "ui/home.h"
#include <stdio.h>
#include "hw/board.h"
#include "board_pins.h"
#include "app/panel_prefs_cmd.h"
#include <sys/stat.h>
#include "hw/display.h"
#include "hw/sdcard.h"
#include "hw/audio.h"
#include "hw/hwinput.h"
#include "hw/battery.h"
#include "hw/loopback_link.h"
#include "app/battery.h"
#include "net/wifi_manager.h"
#include "engine/engine_main.h"
#include "engine/hal.h"
#include "engine/storage.h"

static uint32_t ms_now() { return millis(); }
static void     yield_1ms() { vTaskDelay(1); }

// A nagy, nem időkritikus objektumok (~125 KB) a PSRAM-ban: a setup() hozza létre, a taszkok indulása előtt.
struct App {
    LoopbackLink pipe{ms_now, yield_1ms};
    Model        model;
    LinkClient   anytx{pipe.ui, model};
    WifiManager  wifi;                        // Wi-Fi + webszerver a companion oldalhoz; alapból KI
    SoundIndex   catalog;                     // ~32 KB
};
static App* app = nullptr;

static void on_beep(uint16_t arg);            // a beállítások szerint szűrve (lent, a prefs után)
// Motor -> UI események: a hangot itt játsszuk, a többit a UI kapja.
struct Sink : LinkEventSink {
    void onEvent(uint8_t ev, uint16_t arg) override {
        switch (ev) {
            case EV_PLAY_TRACK: if (app->model.sound.enabled) audio_enqueue(arg); break;
            case EV_SET_VOLUME: audio_set_volume((uint8_t)arg); app->model.sound.volume = (uint8_t)(arg > 30 ? 30 : arg); app->model.rev++; break;
            case EV_BEEP:       if (app->model.sound.enabled) on_beep(arg); break;
            default: ui::onEvent(ev, arg); break;
        }
    }
} sink;

// ── a kezelőfelület saját beállításai (fényerő, halványítás, téma, akku): NVS, változás után 1 s-cal mentve ──
static PanelPrefs prefs;
static void on_beep(uint16_t arg) {
    uint8_t kind = (uint8_t)(arg >> 8), param = (uint8_t)arg;
    if (beep_allowed(prefs, kind, param)) audio_beep(kind, param);
}
static bool       prefsDirty = false;
static uint32_t   prefsChangedAt = 0;
static void prefs_load() {
    Preferences p; p.begin("panel", true);
    prefs.brightness = p.getUChar("bright", prefs.brightness); prefs.dim_brightness = p.getUChar("dimlvl", prefs.dim_brightness); prefs.dim_minutes = p.getUChar("dimmin", prefs.dim_minutes); prefs.theme = p.getUChar("theme", prefs.theme);
    prefs.bat_cells = p.getUChar("bcells", prefs.bat_cells); prefs.bat_warn_mv = p.getUShort("bwarn", prefs.bat_warn_mv); prefs.bat_crit_mv = p.getUShort("bcrit", prefs.bat_crit_mv); prefs.bat_cal = p.getUShort("bcal", prefs.bat_cal); prefs.bat_snd_low = p.getUShort("bsndl", prefs.bat_snd_low); prefs.bat_snd_crit = p.getUShort("bsndc", prefs.bat_snd_crit);
    prefs.menu_fx = p.getUChar("fx", prefs.menu_fx);
    prefs.beep_on = p.getUChar("bpon", prefs.beep_on); prefs.beep_level = p.getUChar("bplvl", prefs.beep_level); prefs.beep_trim = p.getUChar("bptrim", prefs.beep_trim);
    prefs.beep_countdown = p.getUChar("bpcd", prefs.beep_countdown); prefs.beep_fallback = p.getUChar("bpfb", prefs.beep_fallback);
    prefs.snd_defaults = p.isKey("bsndl") ? p.getUChar("sndv", 0) : prefs.snd_defaults;   // régi mentés: 0 -> frissítés
    p.end(); prefs_migrate(prefs); prefs_sanitize(prefs);
}
static void prefs_save() {
    Preferences p; p.begin("panel", false);
    p.putUChar("bright", prefs.brightness); p.putUChar("dimlvl", prefs.dim_brightness); p.putUChar("dimmin", prefs.dim_minutes); p.putUChar("theme", prefs.theme);
    p.putUChar("bcells", prefs.bat_cells); p.putUShort("bwarn", prefs.bat_warn_mv); p.putUShort("bcrit", prefs.bat_crit_mv); p.putUShort("bcal", prefs.bat_cal); p.putUShort("bsndl", prefs.bat_snd_low); p.putUShort("bsndc", prefs.bat_snd_crit);
    p.putUChar("fx", prefs.menu_fx);
    p.putUChar("bpon", prefs.beep_on); p.putUChar("bplvl", prefs.beep_level); p.putUChar("bptrim", prefs.beep_trim);
    p.putUChar("bpcd", prefs.beep_countdown); p.putUChar("bpfb", prefs.beep_fallback);
    p.putUChar("sndv", prefs.snd_defaults);
    p.end();
}
static void prefs_changed() { prefsDirty = true; prefsChangedAt = millis(); }

// A webes szerkesztő (Wi-Fi) panel-parancsai: a panel saját beállításainak mentése / visszaállítása (app/panel_prefs_cmd.h).
// A Wi-Fi-híd a fő (UI) szálon hívja, így a prefs biztonságosan írható.
static size_t panel_local_cmd(void*, const char* line, char* out, size_t cap) {
    size_t n = 0; PanelCmdResult r = panel_prefs_cmd(prefs, line, out, cap, &n);
    if (!r.handled) return 0;
    if (r.fx) ui::fx_enable(prefs.menu_fx != 0);
    if (r.changed) prefs_changed();                   // 1 s múlva NVS-be; a fényerő a következő körben érvényes, a téma újraindítás után
    return n;
}

// A kezdőképernyő elrendezése profilonként: <tároló>/home.bin (alap) és <tároló>/home/VVVVPPPP.bin (SD-n, ha van).
// A betöltést / mentést a UI (home_tick) végzi a betöltött profil szerint.
static HomeStore homeStore;

// ── motor-taszk: 2 kHz-es ütemezés (0,5 ms-os esp_timer ébreszti), így 500 Hz-es ELRS-nél is pontos ──
static TaskHandle_t engineTask = nullptr;
static void engine_tick(void*) { if (engineTask) xTaskNotifyGive(engineTask); }
static void engine_task(void*) {
    engine_setup(&app->pipe.eng);
    esp_timer_handle_t t = nullptr;
    esp_timer_create_args_t a = {}; a.callback = engine_tick; a.name = "engine";
    esp_timer_create(&a, &t); esp_timer_start_periodic(t, 500);
    for (;;) {
        engine_loop();
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(2));
    }
}

static void heap_log(const char* at) {
    Log.printf("heap (%s): internal free %u, largest %u, largest DMA %u, min ever %u; PSRAM free %u\n", at,
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA),
                  (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    // a vermek legkisebb szabad tartaléka eddig (bájt): ha valamelyik 1-2 KB alá megy, a veremméretet növelni kell
    Log.printf("stack low-water: engine %u of 12288, ui %u of 16384\n",
                  engineTask ? (unsigned)uxTaskGetStackHighWaterMark(engineTask) : 0u, (unsigned)uxTaskGetStackHighWaterMark(nullptr));
}

// ── kezelőfelület-taszk ──
static void ui_task(void*) {
    lv_init();
    lv_tick_set_cb([]() -> uint32_t { return millis(); });
    display_begin();
    lv_mem_attach(lv_display_get_default());
    prefs_load();
    ui::theme_apply(prefs.theme);
    ui::boot_begin();                          // innen kép van; a menük mögötte épülnek fel
    backlight_set(prefs.brightness);

    char dir[48] = "/";
    if (sd_present()) { sd_scan(app->catalog, dir, sizeof dir); Log.printf("SD: %d sound files in %s\n", app->catalog.count(), dir); }
    ui::sound_set_catalog(&app->catalog);
    audio_begin(&app->catalog, dir);
    ui::sound_set_preview([](uint16_t t) { audio_play(t); });
    ui::sound_set_beep_preview([](uint8_t k, uint8_t p) { if (prefs.beep_on) audio_beep(k, p); });

    app->anytx.setEventSink(&sink);
    app->wifi.begin(&app->anytx, &app->model);               // a kulcsot és a mentett hálózatot betölti; a Wi-Fi-t nem indítja el
    ui::set_wifi(&app->wifi);
    app->wifi.setLocalCmd(panel_local_cmd, nullptr);
    ui::set_restart([] { prefs_save(); ui::gpslog_flush(); delay(150); ESP.restart(); });
    ui::set_prefs(&prefs, prefs_changed);
    ui::fx_set_grabber(display_grab);              // a menüváltási effekt a DPI framebufferből veszi a régi képet
    homeStore.begin(hal_fs_root()); ui::home_set_store(&homeStore);
    { char d[160]; snprintf(d, sizeof d, "%s/images", hal_fs_root()); mkdir(d, 0775); ui::home_set_image_dir(d); }   // modellképek (SD: /anytx/images)
    ui::gpslog_begin(hal_fs_root(), &prefs);                                       // utolsó GPS-pozíció + repülési napló (SD: /anytx/logs)
    ui::set_storage_info(sd_present() ? "SD card  -  /anytx  (settings and models)" : "Internal flash  -  no SD card inserted");
    static uint32_t t0, tl; t0 = tl = millis();
    ui::set_init_step([](const char* what) {
        uint32_t n = millis(); if (n - tl >= 50) Log.printf("ui: %s %u ms\n", what, (unsigned)(n - tl));
        vTaskDelay(10); tl = millis();            // az IDLE0 és a háttérmentés is szóhoz jut: különben a taszk-watchdog újraindítaná a lapot
    });
    ui::set_page_built([](int p, uint32_t ms) { Log.printf("ui: page %d built in %u ms\n", p, (unsigned)ms); });
    ui::init(&app->model, &app->anytx);
    ui::boot_build();
    Log.printf("ui: built in %u ms\n", (unsigned)(millis() - t0));
    battery_begin();
    hwinput_begin();
    // A beállítások betöltése még az indítóképernyő mögött; ha a motor nem válaszol, 5 mp után a kezdőképernyő jelzi
    for (uint32_t t = millis(); millis() - t < 5000 && !app->model.synced && !app->model.proto_mismatch; ) { app->anytx.poll(); vTaskDelay(1); }
    ui::update(); ui::boot_end();
    lv_refr_now(nullptr);
    Log.printf("ui: ready at %u ms\n", (unsigned)millis());
    heap_log("ui ready");

    uint32_t lastUi = 0, lastVol = 0xFFFFFFFF;
    for (;;) {
        uint32_t now = millis();
        app->anytx.poll();
        // Beállítások betöltése (indulás, modellváltás): ~300 kérés-válasz. Képkockánként egy 15 mp lenne, ezért ilyenkor
        // körönként legfeljebb 40 ms-ig ezredmásodpercenként fordulunk a motorhoz.
        while (app->model.linked && !app->model.synced && !app->model.proto_mismatch && millis() - now < 40) { vTaskDelay(1); app->anytx.poll(); }
        { static uint8_t st = 0;                  // az indulás mérföldkövei a naplóban
          if (st == 0 && app->model.linked) { st = 1; Log.printf("link: up at %u ms\n", (unsigned)now); }
          if (st == 1 && app->model.synced) { st = 2; Log.printf("link: synced at %u ms\n", (unsigned)now); } }
        app->wifi.loop();
        hwinput_poll();
        if (battery_present()) {
            static uint32_t lastBat = 0; static BatMonitor bm;
            if (now - lastBat >= 200) {
                lastBat = now;
                BatCfg bc; bc.cells = prefs.bat_cells; bc.warn_mv = prefs.bat_warn_mv; bc.crit_mv = prefs.bat_crit_mv;
                bm.feed(bat_pack_mv(battery_read_adc_mv(), VBAT_R_TOP, VBAT_R_BOT, prefs.bat_cal), now, bc);
                ui::set_battery(true, bm.mv, bm.level);
            }
        }
        if (now - lastUi >= 33) { lastUi = now; ui::update(); }
        {   // memória-kapu: a szabad és az eddigi legkisebb szabad belső RAM / PSRAM, 2 mp-enként
            static uint32_t lastMem = 0;
            if (now - lastMem >= 2000) {
                lastMem = now;
                ui::MemInfo mi;
                mi.internal = heap_caps_get_free_size(MALLOC_CAP_INTERNAL); mi.internal_min = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
                mi.psram = heap_caps_get_free_size(MALLOC_CAP_SPIRAM); mi.psram_min = heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM);
                ui::set_memory(mi);
                Log.printf("mem: internal %u (min %u, largest %u), PSRAM %u (min %u)\n", (unsigned)mi.internal, (unsigned)mi.internal_min,
                              (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL), (unsigned)mi.psram, (unsigned)mi.psram_min);
                const EngineTiming t = engine_timing();
                Log.printf("engine: %u loops, longest gap %u us, busy avg %u max %u us\n", (unsigned)t.loops, (unsigned)t.gap_max, (unsigned)(t.loops ? t.busy_sum / t.loops : 0), (unsigned)t.busy_max);
                if (t.crsf) Log.printf("crsf: module %s, RC gap %u / %u / %u us (min/avg/max, %u frames), echo %u of %u, rx %u ok %u bad\n", t.module ? "found" : "NOT FOUND",
                                       (unsigned)t.rc_min, (unsigned)t.rc_avg, (unsigned)t.rc_max, (unsigned)t.rc, (unsigned)t.echo_ok, (unsigned)t.sent, (unsigned)t.rx_frames, (unsigned)t.rx_bad);
                if (t.in_mode) Log.printf("input: %s, %u frames, %u bad\n", t.in_mode, (unsigned)t.in_frames, (unsigned)t.in_bad);
                const IoxLink& x = engine_iox();
                if (x.frames()) Log.printf("expander: %s, %u frames, %u bad, buttons %04X, pots %u %u %u %u\n", x.ok() ? "ok" : "LOST", (unsigned)x.frames(), (unsigned)x.errors(),
                                           x.state().buttons, x.state().adc[0], x.state().adc[1], x.state().adc[2], x.state().adc[3]);
            }
        }
        { static uint8_t hl = 0; if (hl < 3 && now > 5000u + hl * 10000u) { hl++; heap_log("running"); } }   // 5, 15, 25 s
        if (app->model.sound.volume != lastVol) { lastVol = app->model.sound.volume; audio_set_volume(app->model.sound.volume); }
        audio_set_beep(prefs.beep_on ? prefs.beep_level : 0, prefs.beep_on && prefs.beep_fallback);
        {
            static int lastBl = -1; int bl = backlight_percent(prefs, lv_display_get_inactive_time(nullptr));
            if (bl != lastBl) { lastBl = bl; backlight_set((uint8_t)bl); }
            if (prefsDirty && now - prefsChangedAt >= 1000) { prefsDirty = false; prefs_save(); }
        }
        uint32_t wait = lv_timer_handler();
        vTaskDelay(pdMS_TO_TICKS(wait > 4 ? 4 : (wait ? wait : 1)));
    }
}

void setup() {
    // A gyári beállítás minden 4 KB alatti malloc-ot a belső RAM-ba tesz; az SD (FAT-ablakok, fájlpufferek), a hanglista
    // és a többi apró foglalás így elfogyasztotta a Wi-Fi / SD-DMA számára kellő belső memóriát.
    // 256 bájt fölött inkább a PSRAM-ot használjuk (a DMA-t igénylő meghajtók úgyis kifejezetten belső RAM-ot kérnek).
    heap_caps_malloc_extmem_enable(256);
    board_early_init();
    app = psram_new<App>();
    Log.begin();
    delay(200);
    board_early_log();
    Log.printf("AnyTx (%s) starting\n", board_name());
    Log.printf("reset reason %d, chip rev %d, free internal %u, free PSRAM %u\n", (int)esp_reset_reason(), ESP.getChipRevision(),
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));

    // Az SD-t a motor előtt csatoljuk: ha van kártya, a beállítások és a modellek rajta vannak (/anytx).
    hal_fs_set_sd(sd_begin());
    if (!sd_present()) Log.println("SD: no card - settings in internal flash, no sounds");
    fsMount();                                 // a tároló a két taszk indulása előtt csatolva (a UI is olvas róla: home.bin)

    i2c_bus();                                 // a közös I2C-busz a taszkok előtt (érintés, kodek, ADS1115 osztozik rajta)
    xTaskCreatePinnedToCore(engine_task, "engine", 12288, nullptr, 5, &engineTask, 1);
    xTaskCreatePinnedToCore(ui_task, "ui", 16384, nullptr, 2, nullptr, 0);
}

void loop() { vTaskDelete(nullptr); }        // minden a két taszkban fut
