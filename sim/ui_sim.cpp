// ═══════════════════════════════════════════════════════════════════════════════
//  Teljes rendszer-szimuláció hoston: a VALÓDI AnyTx-motor (src/engine) + a VALÓDI kezelőfelület
//  (src/ui, LVGL 480x800) a memórián belüli linken (src/hw/loopback_link.h) – ugyanaz, ami a lapon fut.
//  A vasat a sim/engine_hal_sim.cpp pótolja: szimulált ELRS TX modul és USB gamepad.
//  Képernyőképeket ment (shots/*.raw -> raw2png.py) és ellenőrzi a végponttól végpontig tartó működést.
// ═══════════════════════════════════════════════════════════════════════════════
#include <lvgl.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <string>
#include <vector>
#include <sys/stat.h>
#include "../src/hw/loopback_link.h"
#include "../src/ui/ui.h"
#include "../src/ui/home.h"
#include "../src/app/home_layout.h"
#include "../src/net/tunnel_bridge.h"
#include "../src/app/panel_prefs_cmd.h"
#include "../src/ui/model_image.h"
#include "../src/ui/wizard.h"
#include "../src/ui/sf.h"
#include "../src/ui/telem.h"
#include "../src/ui/logic.h"
#include "../src/ui/gpslog.h"
#include "../src/ui/findmodel.h"
#include "../src/ui/mixes.h"
#include "../src/ui/curve.h"
#include "test_images.h"
#include "../src/ui/pio.h"
#include "../src/ui/fx.h"
#include "../src/ui/output.h"
#include "../src/audio/sound_catalog.h"
#include "../src/audio/edgetx_ids.h"
#include "../src/ui/widgets.h"
#include "../src/ui/theme.h"
#include "../src/ui/sound.h"
#include "../src/ui/soundpick.h"
#include "../src/ui/elrs.h"
#include "../src/ui/profiles.h"
#include "../src/ui/textkb.h"
#include "../src/ui/timers.h"
#include "../src/ui/nav.h"
#include "../src/audio/sound_index.h"
#include "fake_wifi.h"
#include "sim_engine.h"
#include "../src/engine/crsf.h"
extern CRSFEngine g_crsf;
#include "../src/engine/link.h"
extern LinkServer g_link;

static uint16_t g_fb[480 * 800];
static struct { int x = 0, y = 0; bool down = false; } g_touch;
static int fails = 0, checks = 0;
#define CHECK(c) do{ checks++; if(!(c)){ printf("  FAIL line %d: %s\n",__LINE__,#c); fails++; } }while(0)
static const char* g_tag = "";

static uint64_t g_flushPx = 0;                     // kirajzolt pixelek (az effekt költségének méréséhez)
static void flush_cb(lv_display_t* d, const lv_area_t* a, uint8_t* px) {
    int w = lv_area_get_width(a); g_flushPx += (uint64_t)w * lv_area_get_height(a);
    for (int y = a->y1; y <= a->y2; y++) memcpy(&g_fb[y * 480 + a->x1], px + (y - a->y1) * w * 2, w * 2);
    lv_display_flush_ready(d);
}
static void touch_cb(lv_indev_t*, lv_indev_data_t* d) {
    d->point.x = g_touch.x; d->point.y = g_touch.y; d->state = g_touch.down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

static uint32_t ms_now() { return sim_ms; }
static LoopbackLink* g_pipe; static Model model; static LinkClient* cl;
struct Sink : LinkEventSink { int plays = 0; uint16_t lastTrack = 0; std::vector<uint16_t> hist, beeps;
    void onEvent(uint8_t e, uint16_t a) override { if (e == EV_PLAY_TRACK) { plays++; lastTrack = a; hist.push_back(a); } else if (e == EV_BEEP) beeps.push_back(a); else if (e != EV_SET_VOLUME) ui::onEvent(e, a); } } sink;

static void step(int ms) {
    for (int i = 0; i < ms; i++) {
        sim_ms++;
        sim_engine_step();
        cl->poll();
        if (sim_ms % 33 == 0) ui::update();
        if (sim_ms % 4 == 0) lv_timer_handler();
    }
}
static void snap(const char* name) {
    step(60);
    char p[160]; snprintf(p, sizeof p, "shots/%s%s.raw", g_tag, name);
    FILE* f = fopen(p, "wb"); fwrite(g_fb, 2, 480 * 800, f); fclose(f);
}
static void center(lv_obj_t* o, int* x, int* y) { lv_area_t a; lv_obj_get_coords(o, &a); *x = (a.x1 + a.x2) / 2; *y = (a.y1 + a.y2) / 2; }
static void press(int x, int y) { g_touch.x = x; g_touch.y = y; g_touch.down = true; }
static void release() { g_touch.down = false; }
static void tap(int x, int y, int hold = 90) { press(x, y); step(hold); release(); step(80); }
static void tap_obj(lv_obj_t* o) { lv_obj_scroll_to_view_recursive(o, LV_ANIM_OFF); step(30); int x, y; center(o, &x, &y); tap(x, y); }
static void scroll_list(lv_obj_t* list, int y) { lv_obj_scroll_to_y(list, y, LV_ANIM_OFF); step(60); }
static void choose(const char* field, int item) {
    lv_obj_t* f = ui::dbg_find_field(field); CHECK(f); if (!f) return;
    tap_obj(f); step(250);
    lv_obj_t* it = ui::choice_dbg_item(item); CHECK(it);
    if (it) { lv_obj_scroll_to_view_recursive(it, LV_ANIM_OFF); step(30); tap_obj(it); step(200); }
}
static void kb_type(const char* s) { for (; *s; s++) { char k[2] = { *s, 0 }; lv_obj_t* b = ui::textkb_dbg_key(*s == ' ' ? "SPACE" : k); CHECK(b); if (b) tap_obj(b); } }
static bool file_exists(const char* p) { struct stat st; return stat(p, &st) == 0; }
static int pct_of(uint16_t crsf) { return ((int)crsf - 992) * 100 / 819; }

int main(int argc, char** argv) {
    system("mkdir -p shots");
    int theme = argc > 1 ? atoi(argv[1]) : 1;
    static char tag[16]; snprintf(tag, sizeof tag, "t%d_", theme); g_tag = tag;
    const bool full = theme == 1;                     // a teljes tesztsor az alapértelmezett témán; a többin csak képek

    lv_init(); lv_tick_set_cb([]() -> uint32_t { return sim_ms; });
    lv_display_t* d = lv_display_create(480, 800);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
    static uint16_t buf[480 * 80]; lv_display_set_buffers(d, buf, nullptr, sizeof buf, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d, flush_cb);
    lv_indev_t* in = lv_indev_create(); lv_indev_set_type(in, LV_INDEV_TYPE_POINTER); lv_indev_set_read_cb(in, touch_cb);

    g_pipe = new LoopbackLink(ms_now, nullptr);
    cl = new LinkClient(g_pipe->ui, model); cl->setEventSink(&sink);
    { // az SD-kártyán a teljes EdgeTX angol hangcsomag (SOUNDS/en) + egy saját fájl
      static SoundIndex cat; static const char* sys[EDGETX_EN_COUNT]; static const char* root[EDGETX_EN_COUNT + 1]; int ns = 0, nr = 0;
      for (int i = 0; i < EDGETX_EN_COUNT; i++) { const char* f = EDGETX_EN[i].file; if (!strncmp(f, "SYSTEM/", 7)) sys[ns++] = f + 7; else root[nr++] = f; }
      root[nr++] = "mysound.wav";
      sound_catalog::buildEdgeTx(cat, sys, ns, root, nr); ui::sound_set_catalog(&cat); }
    static PanelPrefs prefs; prefs.theme = (uint8_t)theme; ui::theme_apply(prefs.theme); ui::set_prefs(&prefs, []() {});
    if (ui::fx_enabled()) { printf("FAIL: menu animations must be off by default\n"); fails++; } checks++;
    ui::fx_enable(true);                              // a teszt végig bekapcsolt effektekkel fut (a kód útjai így is lefutnak)
    ui::fx_set_grabber([](uint16_t* dst, int y1, int y2) -> bool { memcpy(dst + y1 * 480, g_fb + y1 * 480, (size_t)(y2 - y1 + 1) * 960); return true; });
    static FakeWifi wifi; ui::set_wifi(&wifi);
    ui::set_storage_info("SD card  -  /anytx  (settings + 2 models)");
    ui::init(&model, cl);

    printf("[1] boot: overlay, then the engine connects and the config loads\n");
    step(5); snap("01_boot");
    sim_engine_begin(&g_pipe->eng, "/tmp/anytx_sim_fs");
    static HomeStore homeStore; homeStore.begin("/tmp/anytx_sim_fs"); ui::home_set_store(&homeStore);
    mkdir("/tmp/anytx_sim_fs/images", 0775); ui::home_set_image_dir("/tmp/anytx_sim_fs/images"); ui::gpslog_begin("/tmp/anytx_sim_fs", &prefs);   // profilonkénti kezdőképernyő
    step(2500); CHECK(model.linked); CHECK(model.synced);
    CHECK(file_exists("/tmp/anytx_sim_fs/settings.bin"));          // a motor létrehozta az alapbeállításokat

    printf("[2] ELRS module found over CRSF, RC frames flowing\n");
    step(3000); CHECK(model.flag(LF_MODULE)); CHECK(sim_elrs_rc_frames() > 100);
    printf("    rc frames: %u, module flag %d, link ok %d\n", sim_elrs_rc_frames(), model.flag(LF_MODULE), model.flag(LF_LINK_OK));

    printf("[3] USB gamepad plugged in, sticks drive the channels end to end\n");
    sim_pad_plug(true); step(400);
    sim_pad_axis(0, 16000); sim_pad_axis(1, -24000); sim_pad_axis(2, 9000); sim_pad_axis(3, -32767);   // alap-kiosztás: CH3 (gáz) = 4. tengely, lent: a gázzár nyit
    step(600);
    CHECK(model.flag(LF_CONNECTED));
    printf("    CH1 %d%%  CH2 %d%%  CH3 %d%%  CH4 %d%%\n", pct_of(model.fast.ch[0]), pct_of(model.fast.ch[1]), pct_of(model.fast.ch[2]), pct_of(model.fast.ch[3]));
    CHECK(pct_of(model.fast.ch[0]) > 40);                           // axis0 -> CH1 (+)
    CHECK(pct_of(model.fast.ch[1]) > 60);                           // axis1 -> CH2, alapból fordítva (-100%)
    CHECK(!model.flag(LF_THR_WARN));
    sim_pad_axis(3, -12000); step(300);
    snap("02_home");
    printf("    default page: %d units, overflow %d px\n", home_page_units(*ui::home_layout(), 0, 4), ui::home_dbg_overflow(0));
    CHECK(home_page_units(*ui::home_layout(), 0, 4) == HOME_PAGE_UNITS && ui::home_dbg_overflow(0) <= 0);   // 7 egység: görgetés nélkül kifér

    printf("[4] channels: all 16 on one screen, source summaries\n");
    ui::goto_tab(ui::TAB_CHANNELS); step(300); snap("03_channels");
    CHECK(strstr(lv_label_get_text(ui::dbg_channel_hint(0)), "Axis") != nullptr);

    printf("[5] channel editor, weight via keypad -> engine applies it\n");
    tap_obj(ui::dbg_channel_row(0)); step(300); snap("04_edit");
    if (full) {
        tap_obj(ui::dbg_sub_btn(8)); step(300); snap("04b_rates");     // Rates almenü: súly, expo, görbe, dual rate
        lv_obj_t* wf = ui::dbg_find_field("Weight"); CHECK(wf);
        if (wf) { ui::num_field_keypad(wf); step(200); snap("05_keypad"); }
        ui::num_field_set(wf, 50);
        { WireChannel c = model.ch[0]; c.weight = 50; cl->setChannel(0, c); }   // a keypad OK-ja ugyanezt hívja
        lv_obj_t* bd = lv_obj_get_child(lv_layer_top(), 0); if (bd) lv_obj_delete(bd);
        step(600);
        int p = pct_of(model.fast.ch[0]); printf("    CH1 after weight 50: %d%%\n", p);
        CHECK(p > 15 && p < 35);                                    // 16000/32767*50% ≈ 24%
    }
    ui::goto_tab(ui::TAB_HOME); step(200);

    printf("[6] model tab and system tab\n");
    ui::goto_tab(ui::TAB_MODEL); step(300); snap("06_model");
    tap_obj(ui::dbg_sub_btn(9)); step(400); CHECK(ui::dbg_sub_open()); snap("06b_model_settings");
    tap_obj(ui::dbg_sub_back()); step(300); CHECK(!ui::dbg_sub_open());
    ui::goto_tab(ui::TAB_SYSTEM); step(300); snap("07_system");
    scroll_list(ui::dbg_settings_list(ui::TAB_SYSTEM), 600); snap("08_system_scrolled");
    scroll_list(ui::dbg_settings_list(ui::TAB_SYSTEM), 2000); snap("08b_system_bottom");

    printf("[7] ELRS setup: live parameter tree from the module, change Packet Rate\n");
    ui::goto_tab(ui::TAB_SYSTEM); step(100);
    tap_obj(ui::dbg_elrs_button()); step(6000);
    printf("    elrs rows: %d, slow count %d/%d\n", ui::elrs_dbg_rows(), model.slow.elrs_count, model.slow.elrs_total); printf("    engine: busy %d done %d total %d live %d\n", g_crsf.discoveryBusy(), g_crsf.discoveryDone(), g_crsf.discoveryTotal(), g_crsf.liveCount()); printf("    link: txdrop %u, ui lq %d, elrs_total %d count %d\n", g_link.txDropped(), model.slow.link.lq, model.slow.elrs_total, model.slow.elrs_count); step(500); printf("    500ms later: count %d/%d lq %d\n", model.slow.elrs_count, model.slow.elrs_total, model.slow.link.lq);
    for (int i = 0; i < MODEL_MAX_ELRS; i++) if (model.elrs_valid[i]) printf("      [%d] id %d parent %d type %d hidden %d '%s' '%s'\n", i, model.elrs[i].field_id, model.elrs[i].parent, model.elrs[i].type, model.elrs[i].hidden, model.elrs[i].name, model.elrs[i].text);
    CHECK(ui::elrs_dbg_rows() >= 8);
    snap("09_elrs");
    if (full) {
        lv_obj_t* r1 = ui::elrs_dbg_row_button(1); CHECK(r1);
        if (r1) { tap_obj(r1); step(300); snap("10_elrs_choice"); lv_obj_t* it = ui::choice_dbg_item(5); CHECK(it); if (it) { tap_obj(it); step(1500); } }
        snap("11_elrs_after");
        printf("    Packet Rate after change: %d (%s)\n", model.elrs[1].value, model.elrs[1].text);
        CHECK(model.elrs[1].value == 5);                                // a modul visszaigazolta az új értéket
    }
    ui::goto_tab(ui::TAB_HOME); step(200);

    printf("[8] timers: add a countdown, it shows and runs on Home\n");
    ui::goto_tab(ui::TAB_MODEL); step(100);
    tap_obj(ui::dbg_timers_button()); step(300);
    lv_obj_t* tb = ui::timers_dbg_row_button(0); CHECK(tb); if (tb) { tap_obj(tb); step(400); }
    snap("12_timer_edit");
    CHECK(model.tm[0].enabled);
    ui::goto_tab(ui::TAB_HOME); step(1500); snap("13_home_timer");

    printf("[9] profiles: save as a new named model, file on the storage\n");
    ui::goto_tab(ui::TAB_MODEL); step(100);
    tap_obj(ui::dbg_profiles_button()); step(800); snap("14_profiles");
    if (full) {
        lv_obj_t* nb = ui::profiles_dbg_new(); CHECK(nb);
        if (nb) { tap_obj(nb); step(300); kb_type("QUAD X"); snap("15_keyboard"); lv_obj_t* ok = ui::textkb_dbg_key("OK"); CHECK(ok); if (ok) tap_obj(ok); step(1500); }
        snap("16_profiles_after");
        bool any = false;
        for (int i = 0; i < 4; i++) { char p[64]; snprintf(p, sizeof p, "/tmp/anytx_sim_fs/p/FFF0%04X", i); if (file_exists(p)) any = true; }
        CHECK(any);
        printf("    profiles in model: %d\n", model.prof_count);
        CHECK(model.prof_count >= 1);
    }

    printf("[10] other screens\n");
    ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_cal_button()); step(400); snap("17_calibration");
    ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_sf_button()); step(400); snap("18_special_functions");
    ui::goto_tab(ui::TAB_SYSTEM); step(100); tap_obj(ui::dbg_sound_button()); step(400); snap("19_sound");
    ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_wizard_button()); step(400); snap("20_wizard");
    ui::goto_tab(ui::TAB_SYSTEM); step(100); tap_obj(ui::dbg_output_button()); step(400); snap("21_output");
    ui::goto_tab(ui::TAB_SYSTEM); step(100); tap_obj(ui::dbg_diag_button()); step(600); snap("22_input_info");
    ui::goto_tab(ui::TAB_SYSTEM); step(100); tap_obj(ui::dbg_wifi_button()); step(400); snap("23_wireless");
    {   // jelszó-billentyűzet: csillagozva, a "szem" gombbal megmutatható / elrejthető
        ui::textkb_open_ex("Password for HomeNet", "", 63, ui::TK_FULL | ui::TK_MASK, [](bool, const char*, void*) {}, nullptr); step(300);
        for (const char* ch : { "s", "e", "c", "r", "e", "t" }) { lv_obj_t* kk = ui::textkb_dbg_key(ch); CHECK(kk != nullptr); if (kk) tap_obj(kk); step(60); }
        CHECK(!strcmp(ui::textkb_dbg_shown(), "******")); snap("23b_password_masked");
        CHECK(ui::textkb_dbg_eye() != nullptr); if (ui::textkb_dbg_eye()) tap_obj(ui::textkb_dbg_eye()); step(200);
        CHECK(!strcmp(ui::textkb_dbg_shown(), "secret")); snap("23c_password_shown");
        if (ui::textkb_dbg_eye()) tap_obj(ui::textkb_dbg_eye()); step(200); CHECK(!strcmp(ui::textkb_dbg_shown(), "******"));
        lv_obj_t* cc = ui::textkb_dbg_key("Cancel"); if (cc) tap_obj(cc); step(300); CHECK(!ui::textkb_is_open());
    }
    ui::goto_tab(ui::TAB_SYSTEM); step(100); tap_obj(ui::dbg_sub_btn(4)); step(400); snap("24_device");
    tap_obj(ui::dbg_reset_button()); step(300); snap("25_dialog");
    { lv_obj_t* c = ui::dbg_dialog_cancel(); if (c) tap_obj(c); step(300); }
    ui::goto_tab(ui::TAB_CHANNELS); step(100); tap_obj(ui::dbg_channel_row(2)); step(300); tap_obj(ui::dbg_sub_btn(8)); step(300); tap_obj(ui::dbg_curve_button()); step(400); snap("26_curve");

    printf("[11] save: settings committed to storage\n");
    ui::goto_tab(ui::TAB_HOME); step(100);
    cl->commit(false); step(500);
    CHECK(!model.flag(LF_DIRTY));

    printf("[12] throttle safety: throttle high at plug-in -> warning screen\n");
    if (full) {
        sim_pad_plug(false); step(4000);
        sim_pad_axis(3, 30000); sim_pad_plug(true); step(800);
        printf("    thr warn flag %d, CH3 %d%%\n", model.flag(LF_THR_WARN), pct_of(model.fast.ch[2]));
        CHECK(model.flag(LF_THR_WARN)); CHECK(pct_of(model.fast.ch[2]) <= -95);
        snap("27_throttle_warning");
        sim_pad_axis(3, -32767); step(500); CHECK(!model.flag(LF_THR_WARN));
    }

    printf("[13] input lost -> failsafe in the status bar\n");
    if (full) {
        sim_pad_plug(false); step(2500); snap("28_failsafe");
        CHECK(model.flag(LF_FAILSAFE) || model.flag(LF_TX_CUT));
    }

    printf("[14] home screen: virtual buttons, a second page with widgets\n");
    if (full) { sim_pad_axis(3, -32767); sim_pad_plug(true); step(1500); }
    ui::goto_tab(ui::TAB_MODEL); step(100);
    CHECK(ui::dbg_home_cfg_button()); if (ui::dbg_home_cfg_button()) tap_obj(ui::dbg_home_cfg_button()); step(300);
    CHECK(ui::homecfg_is_open());
    { lv_obj_t* ap = ui::homecfg_dbg_btn("addpage", 0); CHECK(ap); if (ap) tap_obj(ap); step(300); }
    CHECK(ui::home_layout()->pages == 2);
    static const uint8_t add[] = { HW_VIRT, HW_TRIMS, HW_LINK_BAR, HW_TIMERS, HW_CH9_16, HW_MODEL };
    for (uint8_t t : add) {
        lv_obj_t* aw = ui::homecfg_dbg_btn("addw", 0); CHECK(aw); if (!aw) break;
        tap_obj(aw); step(250); lv_obj_t* it = ui::choice_dbg_item(ui::homecfg_add_index(t)); CHECK(it); if (it) { tap_obj(it); step(250); }
    }
    CHECK(home_page_widgets(*ui::home_layout(), 1) == 6);
    CHECK(ui::home_layout()->wcount[1][0] == 4);                     // új gomb-widget: 4 gomb (Virt 1-4)
    { lv_obj_t* dn = ui::homecfg_dbg_btn("down", 4); CHECK(dn); if (dn) tap_obj(dn); step(250); }   // a csatornák a modell alá
    CHECK(ui::home_layout()->w[1][5] == HW_CH9_16);
    snap("30_homecfg_page");
    tap_obj(ui::homecfg_dbg_back()); step(300);                      // vissza a főnézetbe: a Virt 1-4 sorai
    choose("Virt 2 mode", 1); step(200);                              // a Virt 2 reteszelő
    CHECK(ui::home_layout()->virt_toggle == 0x02);
    { lv_obj_t* rb = ui::homecfg_dbg_btn("rename", 0); CHECK(rb); if (rb) { tap_obj(rb); step(300); kb_type("gear"); lv_obj_t* ok = ui::textkb_dbg_key("OK"); CHECK(ok); if (ok) tap_obj(ok); step(300); } }
    printf("    Virt 1 name: '%s'\n", ui::home_layout()->virt_name[0]);
    CHECK(strcmp(ui::home_layout()->virt_name[0], "gear") == 0);
    snap("29_homecfg");

    // CH5 = Virt 1 (a forrás-szerkesztőben), CH1 trim fel = Virt 3
    ui::goto_tab(ui::TAB_CHANNELS); step(100); tap_obj(ui::dbg_channel_row(4)); step(300);
    tap_obj(ui::dbg_src_card(0)); step(300);
    choose("Input type", 3); step(300);
    choose("Virtual button", 0); step(300);
    choose("Button action", 0); step(300);                           // momentán (a korábbi forrás reteszelő volt)
    snap("31_source_virtual");
    printf("    CH5 source: type %d index %d\n", model.ch[4].src[0].type, model.ch[4].src[0].index);
    CHECK(model.ch[4].src[0].type == SRC_VIRT && model.ch[4].src[0].index == 0);
    ui::goto_tab(ui::TAB_CHANNELS); step(100); tap_obj(ui::dbg_channel_row(0)); step(300);
    tap_obj(ui::dbg_sub_btn(0)); step(300);
    { lv_obj_t* vb = ui::dbg_edit_btn(7); CHECK(vb); if (vb) { tap_obj(vb); step(300); lv_obj_t* it = ui::choice_dbg_item(2); CHECK(it); if (it) tap_obj(it); step(400); } }
    CHECK(model.ch[0].trim_up == LINK_TRIM_VIRT0 + 2);
    snap("32_trim_virtual");
    ui::goto_tab(ui::TAB_CHANNELS); step(300); snap("33_channels_virtual");
    CHECK(strstr(lv_label_get_text(ui::dbg_channel_hint(4)), "Virt 1") != nullptr);

    ui::goto_tab(ui::TAB_HOME); step(300);
    CHECK(ui::home_dbg_pages() == 2);
    ui::home_dbg_goto(1); step(400); snap("34_home_page2");
    {   int before = pct_of(model.fast.ch[4]);
        lv_obj_t* v1 = ui::home_dbg_virt(0); CHECK(v1);
        if (v1) { int x, y; center(v1, &x, &y); press(x, y); step(400); }
        int during = pct_of(model.fast.ch[4]); snap("35_virt_pressed");
        release(); step(400); int after = pct_of(model.fast.ch[4]);
        printf("    CH5 with Virt 1: %d%% -> %d%% -> %d%%\n", before, during, after);
        CHECK(during > before + 40); CHECK(after == before);
        int t0 = model.ch[0].trim; lv_obj_t* v3 = ui::home_dbg_virt(2); CHECK(v3);
        if (v3) { tap_obj(v3); step(300); tap_obj(v3); step(600); }
        printf("    CH1 trim with Virt 3 as trim up: %d -> %d\n", t0, model.ch[0].trim);
        CHECK(model.ch[0].trim == t0 + 2 * model.ch[0].trim_step);
        lv_obj_t* v2 = ui::home_dbg_virt(1); CHECK(v2);
        if (v2) { tap_obj(v2); step(300); CHECK(ui::home_virt_mask() == 0x02); step(1500); CHECK(g_link.virtMask() == 0x02);   // reteszelve marad, a motor is látja
                  tap_obj(v2); step(400); CHECK(ui::home_virt_mask() == 0); CHECK(g_link.virtMask() == 0); }
    }
    // harmadik oldal: 4 nagy gomb (Virt 1-től: ugyanaz a készlet nagyban) és alatta 8 kicsi, amely a nagyok után folytatódik (Virt 5-12)
    ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_home_cfg_button()); step(300);
    { lv_obj_t* ap = ui::homecfg_dbg_btn("addpage", 0); CHECK(ap); if (ap) tap_obj(ap); step(300); }
    for (uint8_t t : { (uint8_t)HW_VIRT_BIG, (uint8_t)HW_VIRT, (uint8_t)HW_LINK_BAR }) {
        lv_obj_t* aw = ui::homecfg_dbg_btn("addw", 0); CHECK(aw); if (!aw) break;
        tap_obj(aw); step(250); lv_obj_t* it = ui::choice_dbg_item(ui::homecfg_add_index(t)); CHECK(it); if (it) { tap_obj(it); step(250); }
    }
    {   int f, c; home_virt_range(*ui::home_layout(), 2, 0, &f, &c); printf("    big widget before setup: Virt %d-%d\n", f + 1, f + c); CHECK(f == 4 && c == 4); }   // folytatás a 2. oldal után
    { lv_obj_t* we = ui::homecfg_dbg_btn("wedit", 0); CHECK(we); if (we) tap_obj(we); step(300); }
    choose("First button", 1); step(250);                             // a nagyok a Virt 1-től
    tap_obj(ui::homecfg_dbg_back()); step(300);
    { lv_obj_t* we = ui::homecfg_dbg_btn("wedit", 1); CHECK(we); if (we) tap_obj(we); step(300); }
    choose("Buttons in widget", 3); step(250);                        // 8 kicsi
    snap("41_homecfg_wsetup");
    tap_obj(ui::homecfg_dbg_back()); step(300); snap("42_homecfg_page3");
    {   int f, c; home_virt_range(*ui::home_layout(), 2, 0, &f, &c); CHECK(f == 0 && c == 4);
        home_virt_range(*ui::home_layout(), 2, 1, &f, &c); printf("    small widget: Virt %d-%d\n", f + 1, f + c); CHECK(f == 4 && c == 8); }
    CHECK(ui::home_layout()->pages == 3 && ui::home_layout()->w[2][0] == HW_VIRT_BIG);
    ui::goto_tab(ui::TAB_HOME); step(300); ui::home_dbg_goto(2); step(400);
    {   lv_obj_t* b1 = ui::home_dbg_virt_big(0); CHECK(b1);
        if (b1) { lv_area_t a; lv_obj_get_coords(b1, &a); printf("    big button: %dx%d\n", (int)(a.x2 - a.x1 + 1), (int)(a.y2 - a.y1 + 1)); CHECK(a.y2 - a.y1 + 1 >= 140);
                  int before = pct_of(model.fast.ch[4]); int x, y; center(b1, &x, &y); press(x, y); step(400);
                  int during = pct_of(model.fast.ch[4]); snap("37_home_big_virt"); release(); step(400);
                  printf("    CH5 with big Virt 1: %d%% -> %d%% -> %d%%\n", before, during, pct_of(model.fast.ch[4]));
                  CHECK(during > before + 40); CHECK(pct_of(model.fast.ch[4]) == before); }
    }
    {   lv_obj_t* v5 = ui::home_dbg_virt(4); CHECK(v5); CHECK(ui::home_dbg_virt_big(4) == nullptr);   // a Virt 5 a kis widget első gombja
        if (v5) { int x, y; center(v5, &x, &y); press(x, y); step(300); printf("    Virt 5 pressed: mask %04X, engine %04X\n", ui::home_virt_mask(), g_link.virtMask());
                  CHECK(ui::home_virt_mask() == 0x0010); CHECK(g_link.virtMask() == 0x0010); release(); step(300); CHECK(g_link.virtMask() == 0); }
        lv_obj_t* v12 = ui::home_dbg_virt(11); CHECK(v12);
        if (v12) { int x, y; center(v12, &x, &y); press(x, y); step(300); CHECK(g_link.virtMask() == 0x0800); release(); step(300); }
        CHECK(ui::home_dbg_virt(12) == nullptr);
    }
    ui::home_dbg_goto(1); step(300);
    // lapozás húzással vissza az első oldalra
    { press(100, 400); step(30); for (int x = 100; x <= 420; x += 20) { g_touch.x = x; step(16); } release(); step(800); }
    printf("    page after swipe: %d\n", ui::home_dbg_page());
    CHECK(ui::home_dbg_page() == 0);
    snap("36_home_page1_dots");
    printf("    page 1 with page dots: overflow %d px\n", ui::home_dbg_overflow(0)); CHECK(ui::home_dbg_overflow(0) == 0);   // pöttyökkel is pont kitölti

    printf("[15] virtual axes: a 6-position switch and a slider, each its own widget, as channel sources\n");
    ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_home_cfg_button()); step(300);
    { lv_obj_t* ap = ui::homecfg_dbg_btn("addpage", 0); CHECK(ap); if (ap) tap_obj(ap); step(300); }
    for (uint8_t t : { (uint8_t)HW_VAX1, (uint8_t)(HW_VAX1 + 1), (uint8_t)HW_CH5_12 }) {
        lv_obj_t* aw = ui::homecfg_dbg_btn("addw", 0); CHECK(aw); if (!aw) break;
        tap_obj(aw); step(250); lv_obj_t* it = ui::choice_dbg_item(ui::homecfg_add_index(t)); CHECK(it); if (it) { lv_obj_scroll_to_view_recursive(it, LV_ANIM_OFF); step(30); tap_obj(it); step(250); }
    }
    CHECK(ui::home_layout()->pages == 4 && ui::home_layout()->w[3][0] == HW_VAX1 && ui::home_layout()->w[3][1] == HW_VAX1 + 1);
    tap_obj(ui::homecfg_dbg_back()); step(300);                         // a főnézetben csak a kirakott tengelyek (VAxis 1, 2)
    CHECK(ui::homecfg_dbg_btn("renax", 0) && ui::homecfg_dbg_btn("renax", 1) && !ui::homecfg_dbg_btn("renax", 2));
    choose("VAxis 1 type", 2); step(200);                                 // 6 állású kapcsoló
    CHECK(ui::home_layout()->vax_kind[0] == VAX_SW6);
    { lv_obj_t* rb = ui::homecfg_dbg_btn("renax", 0); CHECK(rb); if (rb) { tap_obj(rb); step(300); kb_type("mode"); lv_obj_t* ok = ui::textkb_dbg_key("OK"); CHECK(ok); if (ok) tap_obj(ok); step(300); } }
    CHECK(strcmp(ui::home_layout()->vax_name[0], "mode") == 0);
    scroll_list(ui::homecfg_dbg_list(), 700); snap("38_homecfg_axes");
    // CH6 = VAxis 1, CH7 = VAxis 2 (a forrás-szerkesztőben)
    for (int ch = 5; ch <= 6; ch++) {
        ui::goto_tab(ui::TAB_CHANNELS); step(100); tap_obj(ui::dbg_channel_row(ch)); step(300);
        tap_obj(ui::dbg_src_card(0)); step(300);
        choose("Input type", 4); step(300);
        choose("Virtual axis", ch - 5); step(300);
        if (ch == 5) snap("39_source_vaxis");
    }
    printf("    CH6 src type %d idx %d, CH7 src type %d idx %d\n", model.ch[5].src[0].type, model.ch[5].src[0].index, model.ch[6].src[0].type, model.ch[6].src[0].index);
    CHECK(model.ch[5].src[0].type == SRC_VAXIS && model.ch[5].src[0].index == 0);
    CHECK(model.ch[6].src[0].type == SRC_VAXIS && model.ch[6].src[0].index == 1);
    ui::goto_tab(ui::TAB_HOME); step(300); ui::home_dbg_goto(3); step(400);
    {   int want[6] = { -100, -60, -20, 20, 60, 100 };
        for (int k : { 3, 5, 0, 1 }) {
            lv_obj_t* b = ui::home_dbg_vax(0, k); CHECK(b); if (!b) break;
            tap_obj(b); step(400);
            int p = pct_of(model.fast.ch[5]); printf("    6-pos switch -> position %d: CH6 %d%%\n", k + 1, p);
            CHECK(p >= want[k] - 2 && p <= want[k] + 2);
        }
        lv_obj_t* sl = ui::home_dbg_vax(1, -1); CHECK(sl);
        if (sl) {
            lv_area_t a; lv_obj_get_coords(sl, &a); int y = (a.y1 + a.y2) / 2, cx = (a.x1 + a.x2) / 2;
            press(cx, y); step(60); for (int x = cx; x <= a.x2 - (a.x2 - a.x1) / 10; x += 10) { g_touch.x = x; step(16); } step(300);
            int p = pct_of(model.fast.ch[6]); snap("40_home_vaxis"); release(); step(400);
            printf("    slider dragged right: CH7 %d%%, page %d\n", p, ui::home_dbg_page());
            CHECK(p > 60); CHECK(ui::home_dbg_page() == 3);              // a csúszka húzása nem lapoz
            CHECK(pct_of(model.fast.ch[6]) == p);                         // elengedve a helyén marad (nem rugós)
            CHECK(ui::home_vax_value(1) > 60);
        }
    }

    printf("[15b] timer widgets: compact and large\n");
    ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_home_cfg_button()); step(300);
    { lv_obj_t* ap = ui::homecfg_dbg_btn("addpage", 0); CHECK(ap); if (ap) tap_obj(ap); step(300); }
    for (uint8_t t : { (uint8_t)HW_TIMER_SLIM, (uint8_t)HW_TIMER_HUGE, (uint8_t)HW_TIMER }) {
        lv_obj_t* aw = ui::homecfg_dbg_btn("addw", 0); CHECK(aw); if (!aw) break;
        tap_obj(aw); step(250); lv_obj_t* it = ui::choice_dbg_item(ui::homecfg_add_index(t)); CHECK(it); if (it) { lv_obj_scroll_to_view_recursive(it, LV_ANIM_OFF); step(30); tap_obj(it); step(250); }
    }
    { int lp = ui::home_layout()->pages - 1; CHECK(ui::home_layout()->w[lp][0] == HW_TIMER_SLIM && ui::home_layout()->w[lp][1] == HW_TIMER_HUGE);
      ui::homecfg_close(); ui::goto_tab(ui::TAB_HOME); step(300); ui::home_dbg_goto(lp); step(1500); snap("44_home_timers");
      ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_home_cfg_button()); step(300);                 // az oldal törlése (a [16] 4 oldallal számol)
      lv_obj_t* e = ui::homecfg_dbg_btn("edit", lp); CHECK(e); if (e) tap_obj(e); step(300);
      lv_obj_t* dp = ui::homecfg_dbg_btn("delpage", 0); CHECK(dp); if (dp) { tap_obj(dp); step(300); lv_obj_t* okb = ui::dbg_dialog_ok(); CHECK(okb); if (okb) tap_obj(okb); step(300); }
      CHECK(ui::home_layout()->pages == lp); ui::homecfg_close(); ui::goto_tab(ui::TAB_HOME); step(300); }

    if (full) {
        printf("[16] home screen per model: own layout per profile, default, new profile inherits, reset, delete\n");
        const char* q = "/tmp/anytx_sim_fs/home/FFF00000.bin";                 // QUAD X ([9]); a vezérlő újracsatlakozása NEM vált profilt
        step(1500);
        printf("    active profile %04X:%04X, pages %d\n", model.slow.prof_vid, model.slow.prof_pid, ui::home_layout()->pages);
        CHECK(model.slow.prof_vid == 0xFFF0 && model.slow.prof_pid == 0);      // a [12]-[13] kihúzás/bedugás után is QUAD X az aktív
        CHECK(ui::home_layout()->pages == 4); CHECK(file_exists(q));          // a [14]-[15] szerkesztései a QUAD X-é
        ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_home_cfg_button()); step(300);
        { lv_obj_t* sd = ui::homecfg_dbg_btn("savedef", 0); CHECK(sd); if (sd) tap_obj(sd); step(300); }   // a 4 oldal lesz az alap
        CHECK(file_exists("/tmp/anytx_sim_fs/home.bin"));
        ui::goto_tab(ui::TAB_MODEL); step(100);
        tap_obj(ui::dbg_profiles_button()); step(800);
        lv_obj_t* nb = ui::profiles_dbg_new(); CHECK(nb);
        if (nb) { tap_obj(nb); step(300); kb_type("PLANE"); lv_obj_t* ok = ui::textkb_dbg_key("OK"); CHECK(ok); if (ok) tap_obj(ok); step(2000); }
        uint16_t pp = model.slow.prof_pid; char pf[64]; snprintf(pf, sizeof pf, "/tmp/anytx_sim_fs/home/%04X%04X.bin", model.slow.prof_vid, pp);
        printf("    new profile %04X:%04X '%s', pages %d\n", model.slow.prof_vid, pp, model.slow.prof_name, ui::home_layout()->pages);
        CHECK(model.slow.prof_vid == 0xFFF0 && pp != 0); CHECK(file_exists(pf)); CHECK(ui::home_layout()->pages == 4);   // a mostanit kapta
        // PLANE: a 4. oldal törlése (csak a PLANE-é)
        ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_home_cfg_button()); step(300); snap("43_homecfg_model");
        { lv_obj_t* e = ui::homecfg_dbg_btn("edit", 3); CHECK(e); if (e) tap_obj(e); step(300);
          lv_obj_t* dp = ui::homecfg_dbg_btn("delpage", 0); CHECK(dp); if (dp) { tap_obj(dp); step(300); lv_obj_t* okb = ui::dbg_dialog_ok(); CHECK(okb); if (okb) tap_obj(okb); step(300); } }
        CHECK(ui::home_layout()->pages == 3); step(1500);
        WireProfCmd c = {}; c.op = PROF_LOAD; c.vid = 0xFFF0; c.pid = 0; cl->profileCmd(c); step(1500);
        printf("    QUAD X: pages %d\n", ui::home_layout()->pages); CHECK(ui::home_layout()->pages == 4);
        c.pid = pp; cl->profileCmd(c); step(1500);
        printf("    PLANE: pages %d\n", ui::home_layout()->pages); CHECK(ui::home_layout()->pages == 3);
        // PLANE: vissza az alapra (4 oldal), majd egy új oldallal mentés alapként
        ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_home_cfg_button()); step(300);
        { lv_obj_t* ud = ui::homecfg_dbg_btn("usedef", 0); CHECK(ud); if (ud) { tap_obj(ud); step(300); lv_obj_t* okb = ui::dbg_dialog_ok(); CHECK(okb); if (okb) tap_obj(okb); step(400); } }
        CHECK(!file_exists(pf)); CHECK(ui::home_layout()->pages == 4);
        { lv_obj_t* ap = ui::homecfg_dbg_btn("addpage", 0); CHECK(ap); if (ap) tap_obj(ap); step(300); tap_obj(ui::homecfg_dbg_back()); step(300); }
        CHECK(ui::home_layout()->pages == 5); step(1500); CHECK(file_exists(pf));
        { lv_obj_t* sd = ui::homecfg_dbg_btn("savedef", 0); CHECK(sd); if (sd) tap_obj(sd); step(300); }
        // QUAD X: a saját (4 oldalas) eldobása -> az új alap (5 oldal)
        c.pid = 0; cl->profileCmd(c); step(1500); CHECK(ui::home_layout()->pages == 4);
        ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_home_cfg_button()); step(300);
        { lv_obj_t* ud = ui::homecfg_dbg_btn("usedef", 0); CHECK(ud); if (ud) { tap_obj(ud); step(300); lv_obj_t* okb = ui::dbg_dialog_ok(); CHECK(okb); if (okb) tap_obj(okb); step(400); } }
        printf("    QUAD X on the default: pages %d\n", ui::home_layout()->pages); CHECK(ui::home_layout()->pages == 5); CHECK(!file_exists(q));
        ui::home_profile_deleted(0xFFF0, pp); CHECK(!file_exists(pf));         // a törölt profil elrendezése is megy
        ui::homecfg_close(); ui::goto_tab(ui::TAB_HOME); step(300);
    }

    if (full) {
        printf("[17] panel I/O: pins as buttons / pots, per-model switch, calibration, channel source, trim\n");
        ui::goto_tab(ui::TAB_SYSTEM); step(100);
        CHECK(ui::dbg_pio_button()); tap_obj(ui::dbg_pio_button()); step(300);
        CHECK(ui::pio_is_open());
        choose("IO49 function", 2); step(300);                    // IO49 potméter
        choose("IO28 function", 1); step(300);                    // IO28 gomb (GND-re)
        choose("IO29 function", 1); step(300);                    // IO29 gomb (trimhez)
        CHECK(model.pio[3].func == PF_AXIS && model.pio[0].func == PF_BUTTON && model.pio[1].func == PF_BUTTON);
        sim_pio_set(49, 3000); sim_pio_set(28, 1); sim_pio_set(29, 1); step(300);
        printf("    live IO49: '%s', IO28: '%s'\n", lv_label_get_text(ui::pio_dbg_live(3)), lv_label_get_text(ui::pio_dbg_live(0)));
        CHECK(model.fast.pio_raw[3] == 3000); CHECK(strstr(lv_label_get_text(ui::pio_dbg_live(0)), "released") != nullptr);
        snap("45_pio_main");
        // IO49 kalibrálása: végállások 300 / 3800, közép 2050
        { lv_obj_t* e = ui::pio_dbg_btn("edit", 3); CHECK(e); if (e) tap_obj(e); step(300); }
        lv_obj_t* cb = ui::pio_dbg_btn("calstart", 0); CHECK(cb);
        if (cb) { tap_obj(cb); step(100);
                  for (int v : { 2000, 300, 1200, 3800, 2600 }) { sim_pio_set(49, v); step(120); }
                  tap_obj(ui::pio_dbg_btn("calnext", 0)); step(100); sim_pio_set(49, 2050); step(200);
                  snap("46_pio_cal"); tap_obj(ui::pio_dbg_btn("calnext", 0)); step(400); }
        printf("    IO49 calibration: %d / %d / %d\n", model.pio[3].min, model.pio[3].center, model.pio[3].max);
        CHECK(model.pio[3].min <= 310 && model.pio[3].min >= 290 && model.pio[3].max >= 3790 && model.pio[3].max <= 3810);
        CHECK(model.pio[3].center >= 2040 && model.pio[3].center <= 2060);
        tap_obj(ui::pio_dbg_back()); step(300); tap_obj(ui::pio_dbg_back()); step(300);
        // CH7 = panel pot IO49, CH8 = panel button IO28
        ui::goto_tab(ui::TAB_CHANNELS); step(100); tap_obj(ui::dbg_channel_row(6)); step(300);
        tap_obj(ui::dbg_src_card(0)); step(300); choose("Input type", 5); step(300); choose("Panel pot", 3); step(300);
        snap("47_source_panel");
        ui::goto_tab(ui::TAB_CHANNELS); step(100); tap_obj(ui::dbg_channel_row(7)); step(300);
        tap_obj(ui::dbg_src_card(0)); step(300); choose("Input type", 6); step(300); choose("Panel pin", 0); step(300); choose("Button action", 0); step(300);
        CHECK(model.ch[6].src[0].type == SRC_PAXIS && model.ch[6].src[0].index == 3);
        CHECK(model.ch[7].src[0].type == SRC_PBTN && model.ch[7].src[0].index == 0);
        sim_pio_set(49, 3800); step(300);
        int offv = pct_of(model.fast.ch[6]); printf("    panel off in this model: CH7 %d%%\n", offv);
        CHECK(!model.prof.panel_io);
        // bekapcsolás a modellben (Model fül)
        ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_sub_btn(9)); step(300); CHECK(ui::dbg_pio_use()); tap_obj(ui::dbg_pio_use()); step(400);
        CHECK(model.prof.panel_io == 1);
        printf("    panel on: CH7 %d%% (pot at max)\n", pct_of(model.fast.ch[6])); CHECK(pct_of(model.fast.ch[6]) >= 98);
        sim_pio_set(49, 2050); step(300); printf("    pot at centre: CH7 %d%%\n", pct_of(model.fast.ch[6])); CHECK(abs(pct_of(model.fast.ch[6])) <= 2);
        sim_pio_set(49, 300); step(300); CHECK(pct_of(model.fast.ch[6]) <= -98);
        int b0 = pct_of(model.fast.ch[7]);
        sim_pio_set(28, 0); step(200); int b1 = pct_of(model.fast.ch[7]);
        sim_pio_set(28, 1); step(3); sim_pio_set(28, 0); step(3); sim_pio_set(28, 1); step(200); int b2 = pct_of(model.fast.ch[7]);
        printf("    panel button: CH8 %d%% -> %d%% -> %d%% (with bounce)\n", b0, b1, b2);
        CHECK(b1 > b0 + 40); CHECK(b2 == b0);
        // trim fel: IO29 (a "More" lista 17. eleme)
        ui::goto_tab(ui::TAB_CHANNELS); step(100); tap_obj(ui::dbg_channel_row(0)); step(300); tap_obj(ui::dbg_sub_btn(0)); step(300);
        { lv_obj_t* mb = ui::dbg_edit_btn(7); CHECK(mb); if (mb) { tap_obj(mb); step(300); lv_obj_t* it = ui::choice_dbg_item(LINK_MAX_VIRT + 1); CHECK(it); if (it) { lv_obj_scroll_to_view_recursive(it, LV_ANIM_OFF); step(30); tap_obj(it); } step(400); } }
        CHECK(model.ch[0].trim_up == LINK_TRIM_PANEL0 + 1);
        int t0 = model.ch[0].trim; sim_pio_set(29, 0); step(100); sim_pio_set(29, 1); step(400);
        printf("    CH1 trim with panel IO29: %d -> %d\n", t0, model.ch[0].trim); CHECK(model.ch[0].trim == t0 + model.ch[0].trim_step);
        ui::goto_tab(ui::TAB_CHANNELS); step(300); snap("48_channels_panel");
        // kikapcsolva a modellben: a pot nem hat
        ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_sub_btn(9)); step(300); tap_obj(ui::dbg_pio_use()); step(400);
        CHECK(model.prof.panel_io == 0); printf("    panel off again: CH7 %d%%\n", pct_of(model.fast.ch[6])); CHECK(pct_of(model.fast.ch[6]) == offv);
        ui::goto_tab(ui::TAB_HOME); step(300);
    }

    if (full) {
        printf("[18] web editor protocol through the Wi-Fi tunnel: panel I/O keys\n");
        struct Sink : TunnelSink { std::string got; void onTunnel(const uint8_t* d, uint8_t n) override { got.append((const char*)d, n); } } sink;
        cl->setTunnelSink(&sink);
        auto say = [&](const char* t) { cl->tunnelSend((const uint8_t*)t, strlen(t)); for (int i = 0; i < 200 && sink.got.find("\nOK") == std::string::npos && sink.got.find("ERR") == std::string::npos; i++) step(5); };
        say("HELLO\n"); step(200); sink.got.clear();
        say("GET\n"); step(300);
        printf("    GET has pin.3: %s\n", sink.got.find("pin.3=49,2,0,300,2050,3800,0,1") != std::string::npos ? "yes" : "no");
        CHECK(sink.got.find("pin.3=49,2,0,300,2050,3800,0,1") != std::string::npos); CHECK(sink.got.find("pio=0") != std::string::npos);
        CHECK(sink.got.find("ch.6.s0=6,3,100") != std::string::npos);
        sink.got.clear(); say("SET pin.2=34,1,1,100,2048,3995,0,0\n"); CHECK(sink.got.find("OK") != std::string::npos);
        sink.got.clear(); say("SET pin.0=28,2,0,100,2048,3995,0,0\n"); CHECK(sink.got.find("ERR") != std::string::npos);   // digitális lábon nincs potméter
        sink.got.clear(); say("SET pio=1\n"); CHECK(sink.got.find("OK") != std::string::npos);
        sink.got.clear(); say("SET ch.9.s0=7,2,100,2,0\n"); CHECK(sink.got.find("OK") != std::string::npos);
        sink.got.clear(); say("SET ch.9=1,0,0,100,0,0,0,82,255,1\n"); CHECK(sink.got.find("OK") != std::string::npos);   // trim fel: panel IO34
        sink.got.clear(); say("APPLY\n"); step(1500);
        printf("    after APPLY: pin2 func %d inv %d, panel_io %d, ch10 src %d/%d trim_up %02X\n", model.pio[2].func, model.pio[2].invert, model.prof.panel_io,
               model.ch[9].src[0].type, model.ch[9].src[0].index, model.ch[9].trim_up);
        CHECK(model.pio[2].func == PF_BUTTON && model.pio[2].invert == 1); CHECK(model.prof.panel_io == 1);
        CHECK(model.ch[9].src[0].type == SRC_PBTN && model.ch[9].src[0].index == 2 && model.ch[9].trim_up == 0x52);
        sim_pio_set(34, 1); step(200);                        // 3V3-ra kapcsoló gomb: magas = lenyomva
        printf("    IO34 (to 3V3) pressed: CH10 %d%%\n", pct_of(model.fast.ch[9])); CHECK(pct_of(model.fast.ch[9]) >= 98);
        sim_pio_set(34, 0); step(200); CHECK(abs(pct_of(model.fast.ch[9])) <= 2);
        say("LIVE 1\n"); sink.got.clear(); step(400);
        CHECK(sink.got.find("LP ") != std::string::npos); say("LIVE 0\n"); say("BYE\n");
        cl->setTunnelSink(nullptr);
    }

    if (full) {
        printf("[19] ADS1115 on I2C: 4 extra pots, missing chip, calibration, channel source, web keys\n");
        sim_ads_present(false);
        ui::goto_tab(ui::TAB_SYSTEM); step(100); tap_obj(ui::dbg_pio_button()); step(300); CHECK(ui::pio_is_open());
        lv_obj_scroll_to_view_recursive(ui::pio_dbg_ads_state(), LV_ANIM_OFF); step(50);
        printf("    nothing set: '%s'\n", lv_label_get_text(ui::pio_dbg_ads_state())); CHECK(model.fast.ads_addr == 0);
        choose("ADS A1 function", 1); step(400);
        CHECK(model.pio[8].func == PF_AXIS); CHECK(model.fast.ads_addr == 1);
        printf("    A1 on, no chip: '%s' / A1 '%s'\n", lv_label_get_text(ui::pio_dbg_ads_state()), lv_label_get_text(ui::pio_dbg_live(8)));
        CHECK(strstr(lv_label_get_text(ui::pio_dbg_ads_state()), "Not found") != nullptr);
        sim_ads_present(true, 0x49); sim_ads_set(1, 20000); step(300);
        printf("    chip at 0x49: '%s' / A1 '%s'\n", lv_label_get_text(ui::pio_dbg_ads_state()), lv_label_get_text(ui::pio_dbg_live(8)));
        CHECK(model.fast.ads_addr == 0x49 && model.fast.pio_raw[8] == 20000);
        CHECK(strstr(lv_label_get_text(ui::pio_dbg_ads_state()), "0x49") != nullptr);
        snap("49_pio_ads");
        { lv_obj_t* e = ui::pio_dbg_btn("edit", 8); CHECK(e); if (e) { lv_obj_scroll_to_view_recursive(e, LV_ANIM_OFF); step(30); tap_obj(e); } step(300); }
        lv_obj_t* cb = ui::pio_dbg_btn("calstart", 0); CHECK(cb);
        if (cb) { tap_obj(cb); step(100);
                  for (int v : { 13000, 500, 9000, 26000, 15000 }) { sim_ads_set(1, v); step(120); }
                  tap_obj(ui::pio_dbg_btn("calnext", 0)); step(100); sim_ads_set(1, 13100); step(200);
                  snap("50_pio_ads_cal"); tap_obj(ui::pio_dbg_btn("calnext", 0)); step(400); }
        printf("    A1 calibration: %d / %d / %d\n", model.pio[8].min, model.pio[8].center, model.pio[8].max);
        CHECK(model.pio[8].min == 500 && model.pio[8].max == 26000 && model.pio[8].center == 13100);
        tap_obj(ui::pio_dbg_back()); step(300); tap_obj(ui::pio_dbg_back()); step(300);
        // CH11 = ADS A1 ("Panel pot" lista 9. eleme)
        ui::goto_tab(ui::TAB_CHANNELS); step(100); tap_obj(ui::dbg_channel_row(10)); step(300);
        tap_obj(ui::dbg_src_card(0)); step(300); choose("Input type", 5); step(300); choose("Panel pot", 8); step(300);
        CHECK(model.ch[10].src[0].type == SRC_PAXIS && model.ch[10].src[0].index == 8);
        snap("51_source_ads");
        CHECK(model.prof.panel_io == 1);
        sim_ads_set(1, 26000); step(300); int hi = pct_of(model.fast.ch[10]);
        sim_ads_set(1, 13100); step(300); int mid = pct_of(model.fast.ch[10]);
        sim_ads_set(1, 500);   step(300); int lo = pct_of(model.fast.ch[10]);
        printf("    CH11 from ADS A1: max %d%%, centre %d%%, min %d%%\n", hi, mid, lo);
        CHECK(hi >= 98 && abs(mid) <= 2 && lo <= -98);
        sim_ads_present(false); step(300);
        printf("    chip unplugged: CH11 %d%%, ads %d\n", pct_of(model.fast.ch[10]), model.fast.ads_addr);
        CHECK(abs(pct_of(model.fast.ch[10])) <= 2 && model.fast.ads_addr == 1);
        sim_ads_present(true, 0x48); step(200);
        // a webes szerkesztő kulcsai
        struct Sink : TunnelSink { std::string got; void onTunnel(const uint8_t* d, uint8_t n) override { got.append((const char*)d, n); } } sink;
        cl->setTunnelSink(&sink);
        auto say = [&](const char* t) { cl->tunnelSend((const uint8_t*)t, strlen(t)); for (int i = 0; i < 200 && sink.got.find("\nOK") == std::string::npos && sink.got.find("ERR") == std::string::npos; i++) step(5); };
        say("HELLO\n"); step(200); sink.got.clear(); say("GET\n"); step(300);
        CHECK(sink.got.find("pin.8=1,2,0,500,13100,26000,0,2") != std::string::npos);
        CHECK(sink.got.find("pin.10=3,0,0,200,13200,26200,0,2") != std::string::npos);
        sink.got.clear(); say("SET pin.9=2,1,0,200,13200,26200,0,2\n"); CHECK(sink.got.find("ERR") != std::string::npos);   // ADS-en nincs gomb
        sink.got.clear(); say("SET pin.9=2,2,1,1000,15000,30000,5,2\n"); CHECK(sink.got.find("OK") != std::string::npos);
        sink.got.clear(); say("APPLY\n"); step(1500);
        CHECK(model.pio[9].func == PF_AXIS && model.pio[9].invert == 1 && model.pio[9].max == 30000 && model.pio[9].deadband == 5);
        say("LIVE 1\n"); sink.got.clear(); step(400);
        size_t lp = sink.got.find("LP "); CHECK(lp != std::string::npos);
        if (lp != std::string::npos) { std::string l = sink.got.substr(lp, sink.got.find('\n', lp) - lp); printf("    %s\n", l.c_str());
            int commas = 0; for (char ch : l) commas += ch == ','; CHECK(commas == 12); CHECK(l.substr(l.rfind(',') + 1) == "72"); }
        say("LIVE 0\n"); say("BYE\n"); cl->setTunnelSink(nullptr);
        ui::goto_tab(ui::TAB_HOME); step(300);
    }

    {
        printf("[20] menu transitions: glitch scan frames, redraw cost, title decode, switch off\n");
        ui::goto_tab(ui::TAB_HOME); step(400);
        // költség: a váltás első képkockája (az új oldal teljes kirajzolása) után képkockánként mennyi rajzolódik újra,
        // összevetve ugyanannyi idővel az effekt nélkül (a Model fül statikus)
        ui::goto_tab(ui::TAB_MODEL); step(400);
        ui::fx_enable(false); ui::goto_tab(ui::TAB_SYSTEM); step(20); g_flushPx = 0; step(190); uint64_t base = g_flushPx;
        ui::fx_enable(true);  ui::goto_tab(ui::TAB_MODEL); step(400);
        uint32_t f0 = ui::fx_dbg_frames();
        ui::goto_tab(ui::TAB_SYSTEM); step(12); CHECK(ui::fx_busy()); g_flushPx = 0;
        snap("60_fx_tab_a"); step(25); snap("60_fx_tab_b");
        step(153); uint64_t fxpx = g_flushPx; step(200); CHECK(!ui::fx_busy());
        uint32_t nf = ui::fx_dbg_frames() - f0;
        double per = (double)(fxpx > base ? fxpx - base : 0) / (nf ? nf : 1) / (480.0 * 800.0);
        printf("    tab switch: %u effect frames, extra redraw %.1f%% of the screen per frame (baseline %.1f%% in total)\n", nf, per * 100.0, base / 3840.0);
        CHECK(nf >= 6 && nf <= 16); CHECK(per < 0.25);
        // belépés (csatorna) és vissza
        ui::goto_tab(ui::TAB_CHANNELS); step(400);
        { lv_obj_t* r0 = ui::dbg_channel_row(0); int x, y; center(r0, &x, &y); press(x, y); step(90); release(); step(20); }
        { int a = ui::fx_dbg_scan(); step(40); int b = ui::fx_dbg_scan();
          printf("    enter: line x %d -> %d (left to right)\n", a, b); CHECK(a >= 0 && b > a); }
        snap("61_fx_fwd"); step(300);
        ui::goto_tab(ui::TAB_SYSTEM); step(300);
        tap_obj(ui::dbg_pio_button()); step(8);
        printf("    title while decoding: '%s'\n", lv_label_get_text(ui::pio_dbg_title()));
        CHECK(strcmp(lv_label_get_text(ui::pio_dbg_title()), "PANEL I/O") != 0);
        step(12); snap("62_fx_fwd_title"); step(300);
        printf("    title after: '%s'\n", lv_label_get_text(ui::pio_dbg_title()));
        CHECK(!strcmp(lv_label_get_text(ui::pio_dbg_title()), "PANEL I/O"));
        { int x, y; center(ui::pio_dbg_back(), &x, &y); press(x, y); step(90); release(); step(20); }
        { int a = ui::fx_dbg_scan(); step(40); int b = ui::fx_dbg_scan();
          printf("    back: line x %d -> %d (right to left)\n", a, b); CHECK(a >= 0 && b >= 0 && b < a); }
        snap("63_fx_back"); step(300);
        if (getenv("ANYTX_FX_FRAMES") && full) {            // képkockák egy bemutató-animációhoz (tools: sim/fx_gif.py)
            int fn = 0;
            auto rec = [&](int ms) { for (int t = 0; t < ms; t += 20) { step(20); char p[64]; snprintf(p, sizeof p, "shots/fxf_%03d.raw", fn++); FILE* f = fopen(p, "wb"); fwrite(g_fb, 2, 480 * 800, f); fclose(f); } };
            ui::goto_tab(ui::TAB_HOME); step(400); rec(300);
            ui::goto_tab(ui::TAB_CHANNELS); rec(500);
            { lv_obj_t* r0 = ui::dbg_channel_row(0); int x, y; center(r0, &x, &y); press(x, y); step(90); release(); } rec(500);
            ui::goto_tab(ui::TAB_CHANNELS); rec(500);
            ui::goto_tab(ui::TAB_SYSTEM); rec(500);
            { lv_obj_t* b = ui::dbg_pio_button(); lv_obj_scroll_to_view_recursive(b, LV_ANIM_OFF); step(30); int x, y; center(b, &x, &y); press(x, y); step(90); release(); } rec(500);
            { int x, y; center(ui::pio_dbg_back(), &x, &y); press(x, y); step(90); release(); } rec(500);
            ui::goto_tab(ui::TAB_HOME); rec(600);
            printf("    %d frames for the demo\n", fn);
        }
        // kikapcsolva: nincs effekt
        ui::fx_enable(false); f0 = ui::fx_dbg_frames();
        ui::goto_tab(ui::TAB_MODEL); step(300); CHECK(ui::fx_dbg_frames() == f0);
        ui::fx_enable(true); ui::goto_tab(ui::TAB_HOME); step(400);
    }

    if (full) {
        printf("[21] EdgeTX voice pack: catalog, event sounds, per-timer announcements\n");
        const SoundIndex* cat = ui::sound_dbg_catalog();
        auto file = [&](uint16_t id) { const char* f = cat ? cat->find(id) : nullptr; return f ? f : "(none)"; };
        printf("    catalog: %d sounds; 114=%s 116=%s 113=%s 1188=%s 1+5=%s 2xxx=%s\n", cat ? cat->count() : 0, file(114), file(116), file(113), file(1188), file(6),
               file(sound_catalog::fnv("mysound.wav") % 1000 + 2000));
        CHECK(cat && cat->count() == EDGETX_EN_COUNT + 1);
        CHECK(!strcmp(file(114), "SYSTEM/hello.wav") && !strcmp(file(6), "SYSTEM/0005.wav") && !strcmp(file(ETX_TIMER2_OVER), "SYSTEM/timovr2.wav"));
        // az első kapcsolódás "telemetry connected", nem "recovered"
        int iConn = -1, iOk = -1; for (int i = 0; i < (int)sink.hist.size(); i++) { if (sink.hist[i] == ETX_TELEM_CONN && iConn < 0) iConn = i; if (sink.hist[i] == ETX_TELEM_OK && iOk < 0) iOk = i; }
        printf("    first link-up sound: %s (index %d), 'recovered' first at %d\n", file(iConn >= 0 ? sink.hist[iConn] : 0), iConn, iOk);
        CHECK(iConn >= 0 && (iOk < 0 || iOk > iConn)); CHECK(sink.hist.size() && sink.hist[0] == ETX_HELLO);
        // 4 visszaszámláló (2 s), mindegyiket egy-egy mindig aktív "Run timer" SF futtatja
        WireTimer wt{ 1, 0, 2, 0 };
        for (int i = 0; i < 4; i++) cl->setTimer(i, wt);
        for (int i = 0; i < 4; i++) { WireSF f{}; f.type = SF_TIMER_RUN; f.trig_type = SRC_NONE; f.fire_active = 0; f.timer_idx = (uint8_t)i; cl->setSF(8 + i, f); }
        step(200); size_t h0 = sink.hist.size(); step(3200);
        std::vector<uint16_t> got(sink.hist.begin() + h0, sink.hist.end());
        printf("    timers elapsed:"); for (uint16_t t : got) printf(" %u(%s)", t, file(t)); printf("\n");
        auto has = [&](uint16_t t) { for (uint16_t x : got) if (x == t) return true; return false; };
        CHECK(has(ETX_TIMER1_OVER) && has(ETX_TIMER2_OVER) && has(ETX_TIMER3_OVER) && has(ETX_WARNING));
        // "Reset timer 2" SF a panel IO28 gombjára -> "timer 2 reset"
        { WirePanelPin w = model.pio[0]; w.func = PF_BUTTON; w.invert = 0; cl->setPanelPin(0, w); sim_pio_set(28, 1); }
        CHECK(model.prof.panel_io == 1);
        { WireSF f{}; f.type = SF_TIMER_RESET; f.trig_type = SRC_PBTN; f.trig_index = 0; f.fire_active = 1; f.timer_idx = 1; cl->setSF(7, f); }
        step(300); h0 = sink.hist.size(); sim_pio_set(28, 0); step(300);
        sim_pio_set(28, 1); step(200);
        bool rs = false; for (size_t i = h0; i < sink.hist.size(); i++) rs |= sink.hist[i] == ETX_TIMER2_RESET;
        printf("    reset timer 2: %s\n", rs ? file(ETX_TIMER2_RESET) : "(nothing)"); CHECK(rs);
        // egyedi hangra cserélt "timer over": azt játssza minden időzítőnél (nem írjuk felül)
        { WireSound ws = model.sound; ws.event_track[SE_TIMER_OVER] = 1217; cl->setSound(ws); }
        for (int i = 0; i < 4; i++) { WireSF f{}; cl->setSF(8 + i, f); }
        { WireSF f{}; cl->setSF(7, f); }
        for (int i = 0; i < 2; i++) cl->setTimer(i, wt);
        for (int i = 0; i < 2; i++) { WireSF f{}; f.type = SF_TIMER_RUN; f.trig_type = SRC_NONE; f.fire_active = 0; f.timer_idx = (uint8_t)i; cl->setSF(8 + i, f); }
        step(200); h0 = sink.hist.size(); step(3200);
        int n1217 = 0; for (size_t i = h0; i < sink.hist.size(); i++) n1217 += sink.hist[i] == 1217;
        printf("    custom timer-over sound (%s) played %d times\n", file(1217), n1217); CHECK(n1217 == 2);
        // perc-bemondás: 61 s-ról indított visszaszámláló 1 s múlva -> "1" + "minute"
        { WireSF f{}; cl->setSF(9, f); WireTimer m{ 1, 0, 61, 1 }; cl->setTimer(0, m); step(300); h0 = sink.hist.size(); step(1400);
          printf("    minute call:"); for (size_t i = h0; i < sink.hist.size(); i++) printf(" %s", file(sink.hist[i])); printf("\n");
          CHECK(sink.hist.size() >= h0 + 2 && sink.hist[h0] == SPOKEN_NUMBER_BASE + 1 && sink.hist[h0 + 1] == ETX_MINUTE);
          CHECK(!strcmp(file(SPOKEN_NUMBER_BASE + 1), "SYSTEM/0001.wav") && !strcmp(file(ETX_MINUTE), "SYSTEM/minute0.wav")); }
        // képek: eseményhangok, hangválasztó keresővel
        ui::goto_tab(ui::TAB_SYSTEM); step(100); tap_obj(ui::dbg_sound_button()); step(400);
        tap_obj(ui::sound_dbg_events()); step(400); snap("70_sound_events_edgetx");
        { lv_obj_t* f = ui::dbg_find_field("Track: Startup"); CHECK(f); if (f) { tap_obj(f); step(400); snap("71_soundpick_edgetx");
            CHECK(ui::soundpick_is_open()); tap_obj(ui::soundpick_dbg_cancel()); step(300); } }
        tap_obj(ui::sound_dbg_back()); step(300); tap_obj(ui::sound_dbg_back()); step(300);
        // takarítás
        for (int i = 0; i < 2; i++) { WireSF f{}; cl->setSF(8 + i, f); }
        WireTimer off{ 0, 0, 0, 0 }; for (int i = 0; i < 4; i++) cl->setTimer(i, off);
        { WireSound ws = model.sound; ws.event_track[SE_TIMER_OVER] = ETX_TIMER1_OVER; cl->setSound(ws); }
        step(500);
    }

    if (full) {
        printf("[22] USB joystick output: choose it, restart, PC enumerates, channels -> HID report\n");
        ui::goto_tab(ui::TAB_SYSTEM); step(100); tap_obj(ui::dbg_output_button()); step(400);
        cl->commit(true); step(800);                       // a profil (benne a panel I/O bekapcsolása) mentve: újraindítás után is él
        int rb0 = sim_reboots();
        choose("Output type", 2); step(300); tap_obj(ui::dbg_dialog_ok()); step(1500);
        printf("    out_mode %d, reboot requested %d\n", model.global.out_mode, sim_reboots() - rb0);
        CHECK(model.global.out_mode == 2 && sim_reboots() > rb0);
        sim_engine_reboot(&g_pipe->eng); step(2500);
        CHECK(sim_joy_started()); CHECK(!model.flag(LF_MODULE));
        printf("    before plugging in: pill '%s'\n", lv_label_get_text(ui::dbg_status_pill()));
        CHECK(!strcmp(lv_label_get_text(ui::dbg_status_pill()), "NO PC (USB)"));
        sim_joy_plug(true); step(800);
        CHECK(model.flag(LF_MODULE));
        tap_obj(ui::output_dbg_back()); step(300); tap_obj(ui::dbg_output_button()); step(400);
        printf("    plugged in: '%s'\n", lv_label_get_text(ui::output_dbg_status()));
        CHECK(strstr(lv_label_get_text(ui::output_dbg_status()), "PC connected") != nullptr);
        CHECK(ui::output_dbg_visible("Axes") && !ui::output_dbg_visible("Wiring") && !ui::output_dbg_visible("PPM channels"));
        snap("80_output_joystick");
        // CH7 = IO49 potméter, CH11 = ADS A1 (a korábbi lépésekből)
        sim_pio_set(49, 3800); sim_ads_set(1, 26000); step(400);
        JoyReport want; joyFromChannels(model.fast.ch, want); const JoyReport& got = sim_joy_report();
        printf("    CH7 %d%% -> Slider %d, CH11 %d%% -> buttons %08X\n", pct_of(model.fast.ch[6]), got.axis[6], pct_of(model.fast.ch[10]), got.buttons);
        CHECK(!memcmp(&want, &got, sizeof want)); CHECK(got.axis[6] > 32000); CHECK(got.buttons & (1u << 2));
        sim_ads_set(1, 500); step(400);
        printf("    CH11 low -> buttons %08X\n", sim_joy_report().buttons);
        CHECK((sim_joy_report().buttons & (1u << 10)) && !(sim_joy_report().buttons & (1u << 2)));
        sim_pio_set(49, 300); step(400); CHECK(sim_joy_report().axis[6] < -32000);
        CHECK(sim_joy_reports() > 3);
        sim_joy_plug(false); step(800); CHECK(!model.flag(LF_MODULE));
        // vissza CRSF-re
        { WireGlobal g = model.global; g.out_mode = 0; cl->setGlobal(g); } step(1500);
        sim_engine_reboot(&g_pipe->eng); step(2500);
        CHECK(model.global.out_mode == 0);
        printf("    back to CRSF: module %d\n", model.flag(LF_MODULE));
        tap_obj(ui::output_dbg_back()); step(300);
    }

    if (full) {
        printf("[23] output per profile: joystick profile restarts, same output does not, no auto-load on plug-in\n");
        auto active = [&]() { char n[LINK_PROFILE_NAME + 1] = {}; memcpy(n, model.slow.prof_name, LINK_PROFILE_NAME); return std::string(n); };
        printf("    start: '%s' running %s, device default %s\n", active().c_str(), ui::out_name(model.slow.out_mode), ui::out_name(model.global.out_mode));
        CHECK(model.slow.out_mode == 0 && model.global.out_mode == 0);
        uint16_t qv = model.slow.prof_vid, qp = model.slow.prof_pid;
        // 1. az aktív profil kimenete = USB joystick -> megerősítés, újraindítás, utána joystick fut, az alap CRSF marad
        int rb = sim_reboots();
        ui::goto_tab(ui::TAB_MODEL); step(300); tap_obj(ui::dbg_sub_btn(9)); step(300);
        choose("Profile output", 3); step(300); CHECK(sim_reboots() == rb); CHECK(ui::dbg_dialog_ok()); if (ui::dbg_dialog_ok()) tap_obj(ui::dbg_dialog_ok()); step(1500);
        CHECK(sim_reboots() > rb);                         // (hoston a "reboot" visszatér, ezért ismétlődhet)
        sim_engine_reboot(&g_pipe->eng); step(2500);
        printf("    after restart: '%s' running %s, default %s, out_sel %d\n", active().c_str(), ui::out_name(model.slow.out_mode), ui::out_name(model.global.out_mode), model.prof.out_sel);
        CHECK(model.slow.out_mode == 2 && model.global.out_mode == 0 && model.prof.out_sel == 3 && model.slow.prof_vid == qv && model.slow.prof_pid == qp);
        CHECK(!strcmp(lv_label_get_text(ui::dbg_status_pill()), "NO PC (USB)"));
        // 2. egy készülék-alapú (CRSF) profil betöltése: újraindítás CRSF-fel
        int plane = -1; for (int i = 0; i < model.prof_count; i++) if (strstr(model.prof_list[i].name, "PLANE")) plane = i;
        CHECK(plane >= 0);
        if (plane >= 0) {
            ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_profiles_button()); step(800);
            tap_obj(ui::profiles_dbg_row(plane)); step(400); snap("81_profile_load_restart");
            rb = sim_reboots(); tap_obj(ui::profiles_dbg_load()); step(300); tap_obj(ui::dbg_dialog_ok()); step(1500);
            CHECK(sim_reboots() > rb);
            sim_engine_reboot(&g_pipe->eng); step(2500);
            printf("    loaded '%s': running %s\n", active().c_str(), ui::out_name(model.slow.out_mode));
            CHECK(active().find("PLANE") != std::string::npos && model.slow.out_mode == 0);
        }
        // 3. ugyanolyan kimenet: nincs újraindítás (PLANE kifejezetten CRSF lesz, ebből egy új "CAR" profil, oda-vissza)
        rb = sim_reboots();
        ui::profiles_close(); ui::goto_tab(ui::TAB_MODEL); step(300); tap_obj(ui::dbg_sub_btn(9)); step(300);
        choose("Profile output", 1); step(500); CHECK(ui::dbg_dialog_ok() == nullptr);
        CHECK(model.prof.out_sel == 1 && sim_reboots() == rb);
        printf("    Model settings row: %s\n", lv_label_get_text(ui::dbg_model_set_hint()));
        CHECK(!strcmp(lv_label_get_text(ui::dbg_model_set_hint()), "CRSF (ELRS)") || strstr(lv_label_get_text(ui::dbg_model_set_hint()), "CRSF (ELRS),") != nullptr);
        tap_obj(ui::dbg_sub_back()); step(300);
        cl->commit(true); step(800);
        tap_obj(ui::dbg_profiles_button()); step(800);
        { lv_obj_t* nb = ui::profiles_dbg_new(); if (nb) { tap_obj(nb); step(300); kb_type("CAR"); lv_obj_t* ok = ui::textkb_dbg_key("OK"); if (ok) tap_obj(ok); step(2000); } }
        std::string car = active(); uint16_t cv = model.slow.prof_vid, cp = model.slow.prof_pid;
        { WireProfCmd c = {}; c.op = PROF_LOAD; c.vid = 0xFFF0; c.pid = model.prof_list[plane].pid; cl->profileCmd(c); step(1500); }
        printf("    '%s' -> '%s' (both CRSF): restarts %d\n", car.c_str(), active().c_str(), sim_reboots() - rb);
        CHECK(active().find("PLANE") != std::string::npos && sim_reboots() == rb);
        { WireProfCmd c = {}; c.op = PROF_LOAD; c.vid = cv; c.pid = cp; cl->profileCmd(c); step(1500); }
        CHECK(active() == car && sim_reboots() == rb);
        // 4. a vezérlő kihúzása / bedugása nem tölt be profilt
        sim_pad_plug(false); step(1500); sim_pad_plug(true); step(2500);
        printf("    after re-plugging the controller: '%s'\n", active().c_str());
        CHECK(active() == car && sim_reboots() == rb);
        // a listában látszik a profilok kimenete
        bool seen = false; for (int i = 0; i < model.prof_count; i++) if (model.prof_list[i].vid == qv && model.prof_list[i].pid == qp) seen = model.prof_list[i].out_sel == 3;
        CHECK(seen);
        ui::profiles_close(); ui::goto_tab(ui::TAB_HOME); step(300);
    }

    if (full) {
        printf("[25] web backup / restore of the home screen layout (HGET / HBEGIN / HDATA / HEND / HDEL)\n");
        struct Sink : TunnelSink { std::string got; void onTunnel(const uint8_t* d, uint8_t n) override { got.append((const char*)d, n); } } sink;
        cl->setTunnelSink(&sink);
        auto say = [&](const std::string& t) { sink.got.clear(); cl->tunnelSend((const uint8_t*)t.data(), t.size());
            for (int i = 0; i < 400 && sink.got.find("OK") == std::string::npos && sink.got.find("ERR") == std::string::npos; i++) step(5); step(20); };
        auto hexof = [](const void* p, size_t n) { static const char* X = "0123456789ABCDEF"; std::string o; for (size_t i = 0; i < n; i++) { uint8_t b = ((const uint8_t*)p)[i]; o += X[b >> 4]; o += X[b & 15]; } return o; };
        auto hget = [&](const std::string& id) { say("HGET " + id + "\n"); std::string hx; size_t at = 0;
            while ((at = sink.got.find("h=", at)) != std::string::npos) { size_t e = sink.got.find('\n', at); hx += sink.got.substr(at + 2, e - at - 2); at = e; }
            return sink.got.find("none") != std::string::npos ? std::string("none") : hx; };
        say("HELLO\n"); step(200);
        ui::goto_tab(ui::TAB_HOME); step(300);
        char id[16]; snprintf(id, sizeof id, "%04X %04X", model.slow.prof_vid, model.slow.prof_pid);
        int pages0 = ui::home_dbg_pages();
        std::string before = hget(id);
        printf("    active %s: %d page(s), own layout: %s\n", id, pages0, before == "none" ? "no (uses the default)" : "yes");
        CHECK(!before.empty());
        // visszaállítás: 3 oldalas elrendezés, a második oldalon nagy gombokkal
        HomeLayout L; L.pages = 3; L.w[1][0] = HW_VIRT_BIG; L.wcount[1][0] = 4; L.w[2][0] = HW_TIMER; snprintf(L.virt_name[0], HOME_VIRT_NAME, "HORN"); home_sanitize(L);
        std::string hx = hexof(&L, sizeof L);
        say(std::string("HBEGIN ") + id + "\n"); CHECK(sink.got.find("OK") != std::string::npos);
        for (size_t i = 0; i < hx.size(); i += 128) { say("HDATA " + hx.substr(i, 128) + "\n"); CHECK(sink.got.find("OK") != std::string::npos); }
        say("HEND\n"); CHECK(sink.got.find("OK") != std::string::npos); step(600);
        printf("    after restore: %d page(s) on the panel, page 2 widget %d\n", ui::home_dbg_pages(), ui::home_dbg_widget_type(1, 0));
        CHECK(ui::home_dbg_pages() == 3 && ui::home_dbg_widget_type(1, 0) == HW_VIRT_BIG);
        CHECK(hget(id) == hx);                                                     // a mentés ugyanazt adja vissza
        snap("90_home_restored");
        // hibás adat: elutasítja, a panel marad
        say(std::string("HBEGIN ") + id + "\n"); say("HDATA A7ZZ\n"); CHECK(sink.got.find("ERR") != std::string::npos);
        say("HEND\n"); CHECK(sink.got.find("ERR") != std::string::npos); step(300); CHECK(ui::home_dbg_pages() == 3);
        // a mentésben nincs saját elrendezés: törlés, a profil az alapot használja
        say(std::string("HDEL ") + id + "\n"); CHECK(sink.got.find("OK") != std::string::npos); step(600);
        CHECK(hget(id) == "none");
        printf("    after HDEL: %d page(s) (default layout)\n", ui::home_dbg_pages());
        CHECK(ui::home_dbg_pages() != 3 || before != "none");
        // az eredeti visszaállítása (ha volt saját)
        if (before != "none") { say(std::string("HBEGIN ") + id + "\n"); for (size_t i = 0; i < before.size(); i += 128) say("HDATA " + before.substr(i, 128) + "\n"); say("HEND\n"); step(600); }
        CHECK(ui::home_dbg_pages() == pages0);
        say("BYE\n"); cl->setTunnelSink(nullptr);
    }

    if (full) {
        printf("[26] Wi-Fi bridge: panel settings (UGET / USET) answered by the panel, everything else goes to the engine\n");
        struct Port : TunnelBridge::Port { std::string got; bool send(uint32_t, const uint8_t* d, size_t n) override { got.append((const char*)d, n); return true; } void close(uint32_t) override {} } port;
        static PanelPrefs pp; pp = PanelPrefs{}; pp.brightness = 61;
        TunnelBridge br; br.begin(cl, &model, &port); br.setKey("ABCD2345");
        br.setLocal([](void*, const char* l, char* out, size_t cap) -> size_t { size_t n = 0; PanelCmdResult r = panel_prefs_cmd(pp, l, out, cap, &n); return r.handled ? n : 0; }, nullptr);
        uint32_t t = 1000;
        auto pump = [&](const char* until) { for (int i = 0; i < 400 && port.got.find(until) == std::string::npos; i++) { br.poll(t += 5); step(5); } };
        br.onConnect(7, t);
        const char* a1 = "AUTH ABCD2345\nHELLO\n"; br.onData(7, (const uint8_t*)a1, strlen(a1), t);   // mint a weboldal: válaszra vár
        pump("AnyTxCompanion");
        const char* a1b = "UGET\n"; br.onData(7, (const uint8_t*)a1b, strlen(a1b), t);
        pump("u.fx=");
        printf("    reply: %s", port.got.c_str());
        CHECK(port.got.find("OK AUTH") != std::string::npos && port.got.find("AnyTxCompanion") != std::string::npos);
        CHECK(port.got.find("u.bright=61\n") != std::string::npos && port.got.find("ERR") == std::string::npos);
        port.got.clear();
        const char* a2 = "USET u.bright=33\r\nPI"; br.onData(7, (const uint8_t*)a2, strlen(a2), t);   // a sor darabokban is érkezhet
        const char* a3 = "NG\n"; br.onData(7, (const uint8_t*)a3, strlen(a3), t);
        pump("OK\nOK"); for (int i = 0; i < 40; i++) { br.poll(t += 5); step(5); }
        printf("    USET + PING: '%s'\n", port.got.c_str());
        CHECK(pp.brightness == 33); CHECK(port.got.find("ERR") == std::string::npos);
        size_t k = 0, oks = 0; while ((k = port.got.find("OK", k)) != std::string::npos) { oks++; k += 2; } CHECK(oks == 2);   // USET a paneltől, PING a motortól
        port.got.clear();
        const char* a4 = "USET u.theme=9\nUNKNOWN\n"; br.onData(7, (const uint8_t*)a4, strlen(a4), t); pump("unknown command");
        CHECK(port.got.find("ERR bad key or value") != std::string::npos && port.got.find("ERR unknown command") != std::string::npos);
        // a szervó- és riasztás-kulcsok a webes szerkesztőnek: GET / SET, érvénytelen elutasítva
        port.got.clear();
        const char* a5 = "GET\n"; br.onData(7, (const uint8_t*)a5, strlen(a5), t); pump("\nOK\n");
        CHECK(port.got.find("ch.0.out=-100,100,0,0,0\n") != std::string::npos && port.got.find("ta.3=0,0,0,0\n") != std::string::npos);
        port.got.clear();
        const char* a6 = "SET ch.2.out=-80,90,-25,15,0\nSET ta.1=1,0,110,5\nSET ta.2=18,0,0,0\nSET ch.3.out=50,40,0,0,0\nSET ta.0=4,0,150,0\nAPPLY\n";
        for (const char* q = a6; *q; ) { const char* e = strchr(q, '\n'); size_t before = port.got.size(); br.onData(7, (const uint8_t*)q, e - q + 1, t); q = e + 1;
            for (int i = 0; i < 200 && port.got.size() == before; i++) { br.poll(t += 5); step(5); } }
        for (int i = 0; i < 60; i++) { br.poll(t += 5); step(5); }
        printf("    servo/alarm SET: '%s'\n", port.got.c_str());
        size_t errs = 0; k = 0; while ((k = port.got.find("ERR", k)) != std::string::npos) { errs++; k += 3; }
        CHECK(errs == 2);                                                      // szöveges szenzor, 150 % (a végkitérés a tartományába vágva)
        CHECK(model.ch[2].lim_min == -80 && model.ch[2].lim_max == 90 && model.ch[2].subtrim == -25 && model.ch[2].slow_up == 15);
        CHECK(model.talarm[1].sensor == TS_VOLT && model.talarm[1].value == 110 && model.talarm[1].track == 5 && model.talarm[2].sensor == 0);
        CHECK(model.ch[3].lim_min == 0 && model.ch[3].lim_max == 40);
        port.got.clear();
        const char* a7 = "SET ch.2.out=-100,100,0,0,0\nSET ch.3.out=-100,100,0,0,0\nSET ta.1=0,0,0,0\nAPPLY\n";
        for (const char* q = a7; *q; ) { const char* e = strchr(q, '\n'); size_t before = port.got.size(); br.onData(7, (const uint8_t*)q, e - q + 1, t); q = e + 1;
            for (int i = 0; i < 200 && port.got.size() == before; i++) { br.poll(t += 5); step(5); } }
        for (int i = 0; i < 60; i++) { br.poll(t += 5); step(5); }
        CHECK(model.ch[2].lim_min == -100 && model.talarm[1].sensor == 0);
        // logikai kapcsoló és keverősor a webes szerkesztőnek
        port.got.clear();
        const char* a8 = "SET ls.4=2,9,1,0,0,0,2,3,105,0,10,0\nSET mx.3=7,3,0,50,-10,8,4,1\nSET ls.5=1,2,0,0,0,0,0,0,50,0,0,0\nSET mx.4=20,1,0,50,0,0,0,0\nAPPLY\n";
        for (const char* q = a8; *q; ) { const char* e = strchr(q, '\n'); size_t before = port.got.size(); br.onData(7, (const uint8_t*)q, e - q + 1, t); q = e + 1;
            for (int i = 0; i < 200 && port.got.size() == before; i++) { br.poll(t += 5); step(5); } }
        for (int i = 0; i < 60; i++) { br.poll(t += 5); step(5); }
        { size_t e2 = 0, kk = 0; while ((kk = port.got.find("ERR", kk)) != std::string::npos) { e2++; kk += 3; } CHECK(e2 == 2); }   // gomb analóg helyett, 20-as csatorna
        CHECK(model.ls[4].func == LS_A_LT_X && model.ls[4].a_type == LSO_TELEM && model.ls[4].x == 105 && model.ls[4].and_type == LSO_BUTTON && model.ls[4].delay == 10);
        CHECK(model.mixl[3].dest == 7 && model.mixl[3].src_type == LSO_CHANNEL && model.mixl[3].offset == -10 && model.mixl[3].sw_type == LSO_LOGIC && model.mixl[3].flags == 1);
        port.got.clear();
        { const char* g8 = "GET\n"; br.onData(7, (const uint8_t*)g8, strlen(g8), t); pump("\nOK\n"); }
        CHECK(port.got.find("ls.4=2,9,1,0,0,0,2,3,105,0,10,0\n") != std::string::npos && port.got.find("mx.3=7,3,0,50,-10,8,4,1\n") != std::string::npos);
        cl->setLogic(4, WireLogic{}); cl->setMixLine(3, WireMixLine{}); step(300);
        br.onDisconnect(7); for (int i = 0; i < 20; i++) { br.poll(t += 5); step(5); }
        cl->setTunnelSink(nullptr);
    }

    if (full) {
        printf("[27] Model image widget: a chosen picture from the SD card next to the preset name\n");
        auto put = [](const char* path, const unsigned char* d, size_t n) { FILE* f = fopen(path, "wb"); if (f) { fwrite(d, 1, n, f); fclose(f); } };
        const char* dir = "/tmp/anytx_sim_fs/images";
        if (system("rm -rf /tmp/anytx_sim_fs/images/* /tmp/anytx_sim_fs/images/.[!.]*")) {}
        auto fpath = [&](const char* n) { static char b[256]; snprintf(b, sizeof b, "%s/%s", dir, n); return b; };
        put(fpath("plane.png"), TEST_PNG, sizeof TEST_PNG);
        put(fpath("Car 1.JPG"), TEST_JPG, sizeof TEST_JPG);
        put(fpath("prog.jpg"), TEST_PJPG, sizeof TEST_PJPG);
        put(fpath("junk.png"), (const unsigned char*)"this is not a picture, honestly", 31);
        put(fpath("notes.txt"), (const unsigned char*)"x", 1);
        put(fpath(".hidden.png"), TEST_PNG, sizeof TEST_PNG);
        // a választó listája: csak a képek, ábécérendben (kis/nagybetű nem számít), rejtett és más fájl nélkül
        static char names[16][ui::MODEL_IMAGE_NAME]; int nn = ui::model_image_list(dir, names, 16);
        printf("    images folder: %d pictures (%s, %s, %s, %s)\n", nn, nn > 0 ? names[0] : "", nn > 1 ? names[1] : "", nn > 2 ? names[2] : "", nn > 3 ? names[3] : "");
        CHECK(nn == 4 && !strcmp(names[0], "Car 1.JPG") && !strcmp(names[1], "junk.png") && !strcmp(names[2], "plane.png") && !strcmp(names[3], "prog.jpg"));
        // a widget az 1. oldal elejére, kép nélkül
        HomeLayout& L = homeStore.layout();
        for (int i = HOME_MAX_WIDGETS - 1; i > 0; i--) { L.w[0][i] = L.w[0][i - 1]; L.wcount[0][i] = L.wcount[0][i - 1]; L.wstart[0][i] = L.wstart[0][i - 1]; }
        L.w[0][0] = HW_IMAGE; L.wcount[0][0] = 0; L.wstart[0][0] = 0;
        ui::goto_tab(ui::TAB_HOME); ui::home_rebuild(); ui::home_dbg_goto(0); step(400);
        CHECK(ui::home_dbg_widget_type(0, 0) == HW_IMAGE);
        int iw = 0, ih = 0; const char* ie = "";
        CHECK(!ui::home_dbg_image(&iw, &ih, &ie));
        CHECK(ui::home_dbg_image_hint() && strstr(lv_label_get_text(ui::home_dbg_image_hint()), "No image chosen") != nullptr);
        snap("91_model_image_none");
        // képválasztás a szerkesztőben: Model > Home screen > Page 1 > a widget ✎ gombja
        int pics = 4;                                                             // képek a mappában
        auto pick = [&](int item) {
            ui::goto_tab(ui::TAB_MODEL); step(100);
            if (ui::dbg_home_cfg_button()) tap_obj(ui::dbg_home_cfg_button()); step(300);
            lv_obj_t* e = ui::homecfg_dbg_btn("edit", 0); CHECK(e); if (e) tap_obj(e); step(300);
            lv_obj_t* we = ui::homecfg_dbg_btn("wedit", 0); CHECK(we); if (we) tap_obj(we); step(300);
            int ni = 0; while (ui::choice_dbg_item(ni)) ni++;
            if (ni != 5) printf("    picker for item %d: %d entries, wedit %p, editor open %d\n", item, ni, (void*)we, ui::homecfg_is_open());
            CHECK(ni == pics + 1);                                                // "No image" + a képek
            if (item == 2) snap("91_model_image_picker");
            lv_obj_t* it = ui::choice_dbg_item(item); CHECK(it); if (it) tap_obj(it); step(300);
            if (item == 2) snap("91_model_image_editor");
            ui::homecfg_close(); ui::goto_tab(ui::TAB_HOME); ui::home_dbg_goto(0); step(400);
        };
        // 1) PNG (átlátszó háttér, 300x200 -> arányosan a dobozba)
        pick(3);
        CHECK(!strcmp(home_image_of(*ui::home_layout(), 0, 0), "plane.png"));
        bool ok = ui::home_dbg_image(&iw, &ih, &ie);
        printf("    PNG: %s, %dx%d %s\n", ok ? "loaded" : "FAILED", iw, ih, ie);
        CHECK(ok && iw > 0 && ih > 0 && iw <= 211 && ih <= 162 && (iw == 211 || ih == 162));   // a 2 egységes widget képdoboza: 211 x 162
        CHECK(abs(iw * 200 - ih * 300) <= 300);
        snap("91_model_image_png");
        // 2) JPEG, szóközzel és nagybetűs kiterjesztéssel a nevében; a PNG felszabadul
        pick(1);
        ok = ui::home_dbg_image(&iw, &ih, &ie);
        printf("    JPEG: %s, %dx%d %s\n", ok ? "loaded" : "FAILED", iw, ih, ie);
        CHECK(ok && iw <= 211 && ih <= 162 && (iw == 211 || ih == 162) && abs(iw * 480 - ih * 640) <= 640 && ui::home_dbg_image_loaded() == 1);
        snap("91_model_image_jpg");
        // 3) második képes widget más képpel: két kép egyszerre; aztán ugyanazzal: egy marad
        for (int i = HOME_MAX_WIDGETS - 1; i > 1; i--) { L.w[0][i] = L.w[0][i - 1]; L.wcount[0][i] = L.wcount[0][i - 1]; L.wstart[0][i] = L.wstart[0][i - 1]; }
        L.w[0][1] = HW_IMAGE; L.wcount[0][1] = 0; L.wstart[0][1] = 0;
        CHECK(home_image_set(L, 0, 1, "plane.png") && L.wstart[0][1] != L.wstart[0][0]);
        home_sanitize(L); ui::home_rebuild(); step(400);
        printf("    two widgets: %d pictures loaded\n", ui::home_dbg_image_loaded());
        CHECK(ui::home_dbg_image(&iw, &ih, &ie, 0) && (iw == 211 || ih == 162) && ui::home_dbg_image(&iw, &ih, &ie, 1) && ui::home_dbg_image_loaded() == 2);
        snap("91_model_image_two");
        CHECK(home_image_set(L, 0, 1, "Car 1.JPG")); home_sanitize(L); ui::home_rebuild(); step(400);
        CHECK(ui::home_dbg_image(&iw, &ih, &ie, 1) && ui::home_dbg_image_loaded() == 1);
        for (int i = 1; i < HOME_MAX_WIDGETS - 1; i++) { L.w[0][i] = L.w[0][i + 1]; L.wcount[0][i] = L.wcount[0][i + 1]; L.wstart[0][i] = L.wstart[0][i + 1]; }
        L.w[0][HOME_MAX_WIDGETS - 1] = HW_NONE; home_sanitize(L); ui::home_rebuild(); step(300);
        // 4) progresszív JPEG: érthető hibaüzenet, nem omlik össze
        pick(4);
        ok = ui::home_dbg_image(&iw, &ih, &ie);
        printf("    progressive JPEG: %s ('%s')\n", ok ? "loaded" : "refused", ie);
        CHECK(!ok && strstr(ie, "progressive") != nullptr);
        CHECK(strstr(lv_label_get_text(ui::home_dbg_image_hint()), "Image error") != nullptr);
        snap("91_model_image_error");
        // 5) nem kép, csak .png a neve
        pick(2);
        ok = ui::home_dbg_image(&iw, &ih, &ie); CHECK(!ok && ie[0]);
        // 6) a fájl eltűnt (pl. másik kártya): "not found"; ha visszakerül, magától betölti
        CHECK(home_image_set(L, 0, 0, "gone.png")); ui::home_rebuild(); step(400);
        CHECK(!ui::home_dbg_image(&iw, &ih, &ie) && strstr(lv_label_get_text(ui::home_dbg_image_hint()), "not found") != nullptr);
        put(fpath("gone.png"), TEST_PNG, sizeof TEST_PNG); pics++; step(5600);
        CHECK(ui::home_dbg_image(&iw, &ih, &ie));
        // 7) "No image": nincs betöltött kép
        pick(0);
        CHECK(!ui::home_dbg_image(&iw, &ih, &ie) && ui::home_dbg_image_loaded() == 0 && L.wstart[0][0] == 0);
        // takarítás: a widget ki, a képek törölve
        for (int i = 0; i < HOME_MAX_WIDGETS - 1; i++) { L.w[0][i] = L.w[0][i + 1]; L.wcount[0][i] = L.wcount[0][i + 1]; L.wstart[0][i] = L.wstart[0][i + 1]; }
        L.w[0][HOME_MAX_WIDGETS - 1] = HW_NONE; home_sanitize(L);
        ui::home_rebuild(); step(300);
        if (system("rm -rf /tmp/anytx_sim_fs/images/* /tmp/anytx_sim_fs/images/.[!.]*")) {}
    }


    if (full) {
        printf("[28] setup wizard: car (crawler) and twin-motor boat\n");
        WireChannel saved[6]; for (int i = 0; i < 6; i++) saved[i] = model.ch[i];
        WireGlobal savedG = model.global;
        auto next_to = [&](const char* name) {
            for (int k = 0; k < 10 && strcmp(ui::wizard_dbg_step_name(), name); k++) { tap_obj(ui::wizard_dbg_next()); step(250); }
            CHECK(!strcmp(ui::wizard_dbg_step_name(), name));
        };
        auto apply = [&]() {
            next_to("Review"); tap_obj(ui::wizard_dbg_next()); step(300);
            lv_obj_t* ok = ui::dbg_dialog_ok(); CHECK(ok); if (ok) tap_obj(ok); step(600);
            CHECK(!ui::wizard_is_open());
        };
        // ── autó, crawler: CH1 kormány, CH2 gáz (középen semleges, rugós) ──
        ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_wizard_button()); step(400);
        choose("Vehicle", 1); step(200);
        CHECK(ui::dbg_find_field("Type") && ui::dbg_find_field("Driving style"));
        choose("Driving style", 3); step(200);
        snap("92_wizard_car_model");
        ui::wizard_dbg_assign(0, 0); ui::wizard_dbg_assign(3, 3);
        next_to("Motor and ESC"); snap("92_wizard_car_motor");
        next_to("Feel and safety"); snap("92_wizard_car_feel");
        next_to("Switches"); choose("Extra channels", 2); ui::wizard_dbg_aux(0, SRC_BUTTON, 0); ui::wizard_dbg_aux(1, SRC_BUTTON, 1); step(200); snap("92_wizard_car_aux");
        next_to("Review"); snap("92_wizard_car_review");
        apply();
        const WireChannel& st = model.ch[0]; const WireChannel& th = model.ch[1];
        printf("    car: CH1 src axis%d w%d expo %d fs %d/%d | CH2 curve %d/%d/%d/%d/%d fs %d/%d | thr check CH%d | CH3 src %d\n",
               st.src[0].index, st.src[0].weight, st.expo, st.fs_mode, st.fs_value, th.curve[0], th.curve[1], th.curve[2], th.curve[3], th.curve[4], th.fs_mode, th.fs_value,
               model.global.thr_ch + 1, model.ch[2].src[0].type);
        CHECK(st.src[0].type == SRC_AXIS && st.src[0].index == 0 && st.weight == 100 && st.expo == 0 && st.fs_mode == 1 && st.fs_value == 0);
        CHECK(th.curve_on && th.curve[0] == -100 && th.curve[2] == 0 && th.curve[4] == 100 && th.curve[3] > 25 && th.curve[3] < 40 && th.fs_mode == 1 && th.fs_value == 0);
        CHECK(model.global.thr_ch == 1 && model.ch[2].src[0].type == SRC_BUTTON && model.ch[3].src[0].type == SRC_BUTTON);
        sim_pad_axis(3, 0); step(300);       CHECK(abs(pct_of(model.fast.ch[1])) <= 2);            // középen: áll
        sim_pad_axis(3, 32767); step(300);   CHECK(pct_of(model.fast.ch[1]) >= 97);                // teljes gáz
        sim_pad_axis(3, -32767); step(300);  CHECK(pct_of(model.fast.ch[1]) <= -97);               // fék / hátra (crawler: 100%)
        // induláskori gázellenőrzés: a semlegest (0%) várja, addig ott tartja (nem a minimumon: az teljes fék / hátramenet volna)
        sim_pad_plug(false); step(3000); sim_pad_axis(3, 30000); sim_pad_plug(true); step(900);
        printf("    plug-in with throttle up: warn %d, CH2 %d%%\n", model.flag(LF_THR_WARN), pct_of(model.fast.ch[1]));
        CHECK(model.flag(LF_THR_WARN) && abs(pct_of(model.fast.ch[1])) <= 2);
        ui::goto_tab(ui::TAB_HOME); step(300); snap("92_throttle_neutral_warning");
        sim_pad_axis(3, 0); step(500); CHECK(!model.flag(LF_THR_WARN));
        // ── hajó, két motor, repülős (csak előre) ESC, megálló gázkar ──
        ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_wizard_button()); step(400);
        choose("Vehicle", 2); step(200); choose("Type", 1); step(200);
        ui::wizard_dbg_assign(0, 0); ui::wizard_dbg_assign(3, 3);
        next_to("Mixer"); snap("93_wizard_boat_mixer");
        next_to("Motor and ESC"); choose("ESC type", 1); step(200); choose("Throttle control", 1); step(200);
        CHECK(!ui::dbg_find_field("Brake / reverse limit"));
        snap("93_wizard_boat_motor");
        next_to("Switches"); choose("Extra channels", 0);
        next_to("Review"); snap("93_wizard_boat_review");
        apply();
        const WireChannel& ru = model.ch[0]; const WireChannel& ml = model.ch[1]; const WireChannel& mr = model.ch[2];
        printf("    boat: CH1 rudder expo %d w%d | CH2 %d/%d/%d/%d/%d fs %d | CH3 src w %d,%d | thr check CH%d\n",
               ru.expo, ru.weight, ml.curve[0], ml.curve[1], ml.curve[2], ml.curve[3], ml.curve[4], ml.fs_value, mr.src[0].weight, mr.src[1].weight, model.global.thr_ch + 1);
        CHECK(ru.src[0].index == 0 && ru.expo == 30 && ru.weight == 90);
        CHECK(ml.curve_on && ml.curve[0] == -100 && ml.curve[4] == 100 && ml.fs_value == -100 && mr.fs_value == -100 && model.global.thr_ch == 1);
        CHECK(ml.src[1].weight == -mr.src[1].weight && ml.src[1].weight != 0);
        sim_pad_axis(3, -32767); sim_pad_axis(0, 0); step(300);
        CHECK(pct_of(model.fast.ch[1]) <= -97 && pct_of(model.fast.ch[2]) <= -97);                 // kar alul: mindkét motor áll
        sim_pad_axis(3, 0); step(300); int l0 = pct_of(model.fast.ch[1]), r0 = pct_of(model.fast.ch[2]);
        sim_pad_axis(0, 32767); step(300); int l1 = pct_of(model.fast.ch[1]), r1 = pct_of(model.fast.ch[2]);
        printf("    half throttle: L %d%% R %d%%, steering right: L %d%% R %d%%\n", l0, r0, l1, r1);
        CHECK(abs(l0 - r0) <= 2 && l0 > -60 && l0 < 40 && l1 > l0 + 10 && r1 < r0 - 10);          // jobbra: a bal motor gyorsul
        sim_pad_axis(0, 16000); sim_pad_axis(3, -32767); step(300);
        // visszaállítás
        for (int i = 0; i < 6; i++) cl->setChannel((uint8_t)i, saved[i]);
        cl->setGlobal(savedG); step(400);
    }

    if (full) {
        printf("[29] dual rate: per-channel second rate, switched by a special function\n");
        WireChannel saved0 = model.ch[0]; WireSF savedSf[LINK_MAX_SF]; memcpy(savedSf, model.sf, sizeof savedSf);
        { WireChannel c = model.ch[0];                                    // CH1 = 1. tengely, 100%, lineáris
          c.src[0].type = SRC_AXIS; c.src[0].index = 0; c.src[0].weight = 100; c.src[1].type = SRC_NONE; c.src[2].type = SRC_NONE;
          c.weight = 100; c.expo = 0; c.curve_on = 0; c.trim = 0; c.dr_on = 0; c.dr_weight = 100; c.dr_expo = 0; c.dr_curve_on = 0;
          cl->setChannel(0, c); }
        for (int i = 0; i < LINK_MAX_SF; i++) cl->setSF((uint8_t)i, WireSF{});
        sim_pad_axis(0, 32767); sim_pad_buttons(0); step(300);
        // 1) a csatorna-szerkesztőben: a kapcsoló ki -> a rate 2 sorai rejtve; be -> látszanak
        ui::goto_tab(ui::TAB_CHANNELS); step(100); tap_obj(ui::dbg_channel_row(0)); step(300);
        CHECK(strstr(lv_label_get_text(ui::dbg_rate_hint()), "100%") != nullptr);
        tap_obj(ui::dbg_sub_btn(8)); step(300);
        CHECK(ui::dbg_dr_switch() && !ui::dbg_dr_rows_visible());
        snap("94_dr_off");
        tap_obj(ui::dbg_dr_switch()); step(300);
        CHECK(model.ch[0].dr_on == 1 && ui::dbg_dr_rows_visible());
        { WireChannel c = model.ch[0]; c.dr_weight = 50; cl->setChannel(0, c); } step(300);
        { lv_obj_t* fw = ui::dbg_find_field("Rate 2 weight"); CHECK(fw && !ui::num_field_busy(fw) && ui::num_field_get(fw) == 50); }   // a mező követi a modellt
        snap("94_dr_on");
        // a rate 2 görbéje a görbeszerkesztőben (külön a csatorna saját görbéjétől)
        tap_obj(ui::dbg_dr_curve_button()); step(400);
        CHECK(ui::curve_dbg_switch()); if (ui::curve_dbg_switch()) tap_obj(ui::curve_dbg_switch()); step(300);
        CHECK(model.ch[0].dr_curve_on == 1 && model.ch[0].curve_on == 0);
        tap_obj(ui::curve_dbg_switch()); step(300); CHECK(model.ch[0].dr_curve_on == 0);
        snap("94_dr_curve");
        tap_obj(ui::curve_dbg_back()); step(300);
        CHECK(ui::dbg_sub_open() && ui::dbg_visible(ui::dbg_dr_switch()));          // a görbéből a Rates almenübe tér vissza
        tap_obj(ui::dbg_sub_back()); step(300);
        printf("    Rates row: %s\n", lv_label_get_text(ui::dbg_rate_hint()));
        CHECK(strstr(lv_label_get_text(ui::dbg_rate_hint()), "dual rate 50% (no switch)") != nullptr);
        // 2) a Dual rate special function az 1. gombra, CH1-re
        ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_sf_button()); step(400);
        tap_obj(ui::sf_dbg_add()); step(400); CHECK(ui::sf_dbg_in_edit());
        int slot = ui::sf_dbg_selected();
        choose("Function", 1); step(300);
        CHECK(model.sf[slot].type == SF_DUAL_RATE);
        choose("Dual rate channel", 1); step(300);
        CHECK(model.sf[slot].override_ch == 0);
        { WireSF f = model.sf[slot]; f.trig_type = SRC_BUTTON; f.trig_index = 0; f.fire_active = 1; cl->setSF((uint8_t)slot, f); } step(300);
        snap("95_sf_dual_rate");
        tap_obj(ui::sf_dbg_back()); step(300); snap("95_sf_list");
        // 3) a kimenet: gomb fel 100%, gomb le 50% (rate 2), a fast-keretben jelezve
        int hi = pct_of(model.fast.ch[0]);
        sim_pad_buttons(1); step(300);
        int lo = pct_of(model.fast.ch[0]); bool act = (model.fast.dr_active & 1) != 0;
        sim_pad_buttons(0); step(300);
        int back = pct_of(model.fast.ch[0]);
        printf("    CH1: rate 1 %d%%, rate 2 %d%% (flag %d), released %d%%\n", hi, lo, act, back);
        CHECK(hi >= 98 && lo >= 48 && lo <= 52 && act && back >= 98 && !(model.fast.dr_active & 1));
        // a csatornalista jelzi: "CH1  R2"
        sim_pad_buttons(1); ui::goto_tab(ui::TAB_CHANNELS); step(400); snap("96_channels_rate2");
        // 4) rate 2 görbével: a 100% bemenet a görbe utolsó pontjára kerül
        { WireChannel c = model.ch[0]; c.dr_curve_on = 1; c.dr_curve[0] = -40; c.dr_curve[1] = -20; c.dr_curve[2] = 0; c.dr_curve[3] = 20; c.dr_curve[4] = 40; c.dr_weight = 100; cl->setChannel(0, c); }
        step(300); int cv = pct_of(model.fast.ch[0]); CHECK(cv >= 38 && cv <= 42);
        // 5) a csatornán kikapcsolt dual rate: a kapcsoló nem hat rá
        { WireChannel c = model.ch[0]; c.dr_on = 0; cl->setChannel(0, c); } step(300);
        CHECK(pct_of(model.fast.ch[0]) >= 98 && !(model.fast.dr_active & 1));
        // 6) "minden csatorna": csak a bekapcsolt dual rate-ű csatornák váltanak
        { WireChannel c = model.ch[0]; c.dr_on = 1; c.dr_curve_on = 0; c.dr_weight = 30; cl->setChannel(0, c); }
        { WireSF f = model.sf[slot]; f.override_ch = LINK_DR_ALL; cl->setSF((uint8_t)slot, f); } step(300);
        printf("    all channels: CH1 %d%%, active mask 0x%04X\n", pct_of(model.fast.ch[0]), model.fast.dr_active);
        CHECK(model.sf[slot].override_ch == LINK_DR_ALL && pct_of(model.fast.ch[0]) >= 28 && pct_of(model.fast.ch[0]) <= 32 && model.fast.dr_active == 1);
        // a link elutasítja a hibás értéket (17. csatorna)
        { WireSF f = model.sf[slot]; f.override_ch = 17; cl->setSF((uint8_t)slot, f); } step(300);
        CHECK(model.sf[slot].override_ch == LINK_DR_ALL || model.err_count > 0);
        // visszaállítás
        sim_pad_buttons(0); sim_pad_axis(0, 16000);
        cl->setChannel(0, saved0); for (int i = 0; i < LINK_MAX_SF; i++) cl->setSF((uint8_t)i, savedSf[i]); step(400);
        ui::goto_tab(ui::TAB_HOME); step(200);
    }

    if (full) {
        printf("[30] trim: held virtual button stops at centre, continues after a pause; trim beeps\n");
        ui::goto_tab(ui::TAB_HOME); ui::home_dbg_goto(1); step(400);
        lv_obj_t* v3 = ui::home_dbg_virt(2); CHECK(v3);
        WireChannel savedT = model.ch[0];
        CHECK(savedT.trim_up == TRIM_BTN_VIRT0 + 2);                       // a [6]-os tesztből: Virt 3 = CH1 trim fel
        { WireChannel c = model.ch[0]; c.trim = -3; c.trim_step = 1; cl->setChannel(0, c); } step(300);
        sink.beeps.clear();
        int x = 0, y = 0; if (v3) center(v3, &x, &y);
        press(x, y);
        int t_zero = -1, t_left = -1, maxT = -100;
        for (int ms = 0; ms < 2500; ms += 10) {
            step(10); int t = model.ch[0].trim; if (t > maxT) maxT = t;
            if (t == 0 && t_zero < 0) t_zero = ms;
            if (t_zero >= 0 && t > 0 && t_left < 0) t_left = ms;
        }
        release(); step(300);
        printf("    held from -3: reached 0 at %d ms, moved on at %d ms (pause %d ms), ended at %+d\n", t_zero, t_left, t_left - t_zero, model.ch[0].trim);
        CHECK(t_zero >= 0 && t_left > t_zero && t_left - t_zero >= 750 && t_left - t_zero <= 1000);
        CHECK(model.ch[0].trim > 0);
        // a csipogások: lépésenként egy, középen a külön jelzés, magasság a helyzet szerint
        int nTrim = 0, nCenter = 0; bool rising = true; int lastP = -1;
        for (uint16_t b : sink.beeps) {
            uint8_t k = b >> 8, p = b & 0xFF;
            if (k == BEEP_TRIM) { nTrim++; if (lastP >= 0 && p < lastP) rising = false; lastP = p; }
            if (k == BEEP_TRIM_CENTER) nCenter++;
        }
        printf("    beeps: %zu (trim %d, centre %d)\n", sink.beeps.size(), nTrim, nCenter);
        CHECK(nCenter == 1 && nTrim >= 3 && rising);
        // átugrás: 3-as lépésközzel -2-ről nem megy át +1-re, hanem 0-n megáll
        { WireChannel c = model.ch[0]; c.trim = -2; c.trim_step = 3; cl->setChannel(0, c); } step(300);
        tap_obj(v3); step(300);
        CHECK(model.ch[0].trim == 0);
        tap_obj(v3); step(300);
        CHECK(model.ch[0].trim == 3);                                       // egy új nyomás azonnal továbbvisz
        cl->setChannel(0, savedT); step(400);
        // a hangbeállítások: a Beeps kapcsoló kikapcsolva elrejti a sorait
        ui::goto_tab(ui::TAB_SYSTEM); step(100); tap_obj(ui::dbg_sound_button()); step(400);
        tap_obj(ui::sound_dbg_beeps()); step(400); CHECK(ui::sound_dbg_view() == 4);
        CHECK(ui::sound_is_open() && ui::sound_dbg_beep_switch() && ui::sound_dbg_beep_rows_visible());
        snap("97_sound_beeps");
        tap_obj(ui::sound_dbg_beep_switch()); step(300);
        CHECK(prefs.beep_on == 0);
        CHECK(!ui::sound_dbg_beep_rows_visible());
        tap_obj(ui::sound_dbg_beep_switch()); step(300);
        CHECK(ui::sound_dbg_beep_rows_visible());
        tap_obj(ui::sound_dbg_back()); step(300); CHECK(ui::sound_dbg_view() == 0);
        tap_obj(ui::sound_dbg_back()); step(300);
        ui::goto_tab(ui::TAB_HOME); step(200);
    }

    if (full) {
        printf("[31] servo layer: limits, subtrim, slow\n");
        WireChannel saved0 = model.ch[0];
        { WireChannel c = model.ch[0];
          c.src[0].type = SRC_AXIS; c.src[0].index = 0; c.src[0].weight = 100; c.src[1].type = SRC_NONE; c.src[2].type = SRC_NONE;
          c.weight = 100; c.expo = 0; c.curve_on = 0; c.trim = 0; c.dr_on = 0; c.lim_min = -100; c.lim_max = 100; c.subtrim = 0; c.slow_up = 0; c.slow_dn = 0;
          cl->setChannel(0, c); }
        sim_pad_axis(0, 32767); step(300); int full_ = pct_of(model.fast.ch[0]);
        { WireChannel c = model.ch[0]; c.lim_max = 60; c.lim_min = -40; cl->setChannel(0, c); } step(300);
        int hi = pct_of(model.fast.ch[0]); sim_pad_axis(0, -32767); step(300); int lo = pct_of(model.fast.ch[0]);
        printf("    limits -40/+60: full %d%% -> %d%%, low %d%%\n", full_, hi, lo);
        CHECK(full_ >= 99 && hi >= 59 && hi <= 61 && lo <= -39 && lo >= -41);
        { WireChannel c = model.ch[0]; c.lim_min = -100; c.lim_max = 100; c.subtrim = 55; cl->setChannel(0, c); }
        sim_pad_axis(0, 0); step(300); int st = pct_of(model.fast.ch[0]);
        printf("    subtrim +5.5%%: centre %d%%\n", st); CHECK(st >= 5 && st <= 6);
        // lassítás: fel 1,0 s a teljes útra, le azonnal
        { WireChannel c = model.ch[0]; c.subtrim = 0; c.slow_up = 10; c.slow_dn = 0; cl->setChannel(0, c); }
        sim_pad_axis(0, -32767); step(300);
        sim_pad_axis(0, 32767); step(250); int a250 = pct_of(model.fast.ch[0]); step(250); int a500 = pct_of(model.fast.ch[0]); step(700); int a1200 = pct_of(model.fast.ch[0]);
        sim_pad_axis(0, -32767); step(60); int down = pct_of(model.fast.ch[0]);
        printf("    slow up 1.0 s: %d%% @250 ms, %d%% @500 ms, %d%% @1200 ms; down (instant) %d%%\n", a250, a500, a1200, down);
        CHECK(a250 > -70 && a250 < -30 && a500 > -20 && a500 < 20 && a1200 >= 99 && down <= -99);
        // a kijelzős aloldal
        ui::goto_tab(ui::TAB_CHANNELS); step(100); tap_obj(ui::dbg_channel_row(0)); step(300);
        tap_obj(ui::dbg_sub_btn(7)); step(400); snap("98_servo");
        { lv_obj_t* f = ui::dbg_find_field("Lower limit"); CHECK(f && ui::num_field_get(f) == -100); }
        { lv_obj_t* f = ui::dbg_find_field("Slow"); CHECK(f); }
        // a varázsló nem írja felül a szervóbeállításokat
        cl->setChannel(0, saved0); sim_pad_axis(0, 16000); step(300);
        ui::goto_tab(ui::TAB_HOME); step(200);
    }

    if (full) {
        printf("[32] telemetry: CRSF sensors, telemetry page, alarm, widget\n");
        sim_telem_batt(118); sim_telem_enable(true); step(1500);
        const WireTelem& t = model.telem;
        char b[48];
        auto fmt = [&](uint8_t s) { static char x[48]; telem_format(t, s, x, sizeof x); return x; };
        printf("    fresh 0x%02X:", t.fresh); for (uint8_t s = 1; s < TS_COUNT; s++) printf(" %s=%s;", TELEM_SENSORS[s].name, fmt(s)); printf("\n");
        CHECK(model.have_telem && (t.fresh & (TG_BAT | TG_GPS | TG_BARO | TG_VARIO | TG_ATT | TG_FMODE | TG_LINK)) == (TG_BAT | TG_GPS | TG_BARO | TG_VARIO | TG_ATT | TG_FMODE | TG_LINK));
        CHECK(!strcmp(fmt(TS_VOLT), "11.8 V") && !strcmp(fmt(TS_CURR), "12.3 A") && !strcmp(fmt(TS_USED), "1234 mAh") && !strcmp(fmt(TS_BATPCT), "76 %"));
        CHECK(!strcmp(fmt(TS_ALT), "123.4 m") && !strcmp(fmt(TS_VSPD), "-1.5 m/s") && !strcmp(fmt(TS_GSPD), "45.2 km/h") && !strcmp(fmt(TS_SATS), "11"));
        CHECK(!strcmp(fmt(TS_GALT), "132 m") && !strcmp(fmt(TS_PITCH), "10.0 \xC2\xB0") && !strcmp(fmt(TS_ROLL), "-20.0 \xC2\xB0") && !strcmp(fmt(TS_FMODE), "ACRO"));
        CHECK(!strcmp(fmt(TS_GPS), "47.50123, 19.04020") && !strcmp(fmt(TS_HDG), "270 \xC2\xB0"));
        // a telemetria-oldal: csak a látott szenzorok, élő értékkel
        ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_telem_button()); step(500);
        CHECK(ui::telem_is_open() && !strcmp(ui::telem_dbg_value(TS_VOLT), "11.8 V") && !strcmp(ui::telem_dbg_value(TS_FMODE), "ACRO"));
        CHECK(!strcmp(ui::telem_dbg_value(TS_ASPD), ""));                     // légsebesség nem jött: nem látszik
        snap("99_telemetry");
        // riasztás: akku 10,5 V alá -> riasztó csipogás
        tap_obj(ui::telem_dbg_alarm_row(0)); step(300); CHECK(ui::telem_dbg_in_edit());
        choose("Alarm sensor", 1); step(400);                                // a lista: None, Battery, ...
        printf("    alarm 1: sensor %d above %d value %ld track %d\n", model.talarm[0].sensor, model.talarm[0].above, (long)model.talarm[0].value, model.talarm[0].track);
        CHECK(model.talarm[0].sensor == TS_VOLT && model.talarm[0].above == 0 && model.talarm[0].value == 105 && model.talarm[0].track == 0);
        snap("99b_telemetry_alarm");
        tap_obj(ui::telem_dbg_back()); step(300);
        printf("    alarm row: %s\n", ui::telem_dbg_alarm_hint(0));
        CHECK(strstr(ui::telem_dbg_alarm_hint(0), "Battery < 10.5 V") != nullptr);
        sink.beeps.clear(); step(2000);
        auto alerts = [&]() { int n = 0; for (uint16_t x : sink.beeps) if ((x >> 8) == BEEP_ALERT) n++; return n; };
        CHECK(alerts() == 0);                                                // 11,8 V: nincs riasztás
        sim_telem_batt(100); step(800); int a08 = alerts(); step(800); int a16 = alerts(); step(10000); int a116 = alerts(); step(5000); int a166 = alerts();
        printf("    battery 10.0 V: alerts %d @0.8 s, %d @1.6 s, %d @11.6 s, %d @16.6 s\n", a08, a16, a116, a166);
        CHECK(a08 == 0 && a16 == 1 && a116 == 1 && a166 == 2);              // 1 s után, majd 15 s-onként
        sim_telem_batt(118); step(1500); int back = alerts(); step(16000); CHECK(alerts() == back);   // vissza: csend
        // a kezdőképernyő-widget
        HomeLayout& L = homeStore.layout();
        for (int i = HOME_MAX_WIDGETS - 1; i > 0; i--) { L.w[0][i] = L.w[0][i - 1]; L.wcount[0][i] = L.wcount[0][i - 1]; L.wstart[0][i] = L.wstart[0][i - 1]; }
        L.w[0][0] = HW_TELEM; L.wcount[0][0] = 0; L.wstart[0][0] = TS_VOLT; home_sanitize(L);
        ui::goto_tab(ui::TAB_HOME); ui::home_rebuild(); ui::home_dbg_goto(0); step(600);
        snap("99c_telemetry_widget");
        CHECK(ui::home_dbg_widget_type(0, 0) == HW_TELEM);
        CHECK(!strcmp(ui::home_dbg_telem_text(0, 0, 0), "11.8 V"));
        // 2-3 érték egy sorban: a widget beállító nézete (✎) a szerkesztőben
        ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_home_cfg_button()); step(400); tap_obj(ui::homecfg_dbg_btn("edit", 0)); step(300);
        CHECK(ui::homecfg_dbg_btn("wedit", 0)); tap_obj(ui::homecfg_dbg_btn("wedit", 0)); step(300);
        choose("Telemetry sensor 2", TS_ALT); step(200); choose("Telemetry sensor 3", TS_FMODE); step(300);
        CHECK(L.wstart[0][0] == TS_VOLT && L.tsens[0][0][0] == TS_ALT && L.tsens[0][0][1] == TS_FMODE);
        step(800); snap("99d_telemetry_setup");
        tap_obj(ui::homecfg_dbg_back()); step(300); tap_obj(ui::homecfg_dbg_back()); step(300); tap_obj(ui::homecfg_dbg_back()); step(300); ui::goto_tab(ui::TAB_HOME); ui::home_rebuild(); ui::home_dbg_goto(0); step(600);
        printf("    three values: '%s' '%s' '%s'\n", ui::home_dbg_telem_text(0, 0, 0), ui::home_dbg_telem_text(0, 0, 1), ui::home_dbg_telem_text(0, 0, 2));
        CHECK(!strcmp(ui::home_dbg_telem_text(0, 0, 0), "11.8 V") && !strcmp(ui::home_dbg_telem_text(0, 0, 1), "123.4 m") && !strcmp(ui::home_dbg_telem_text(0, 0, 2), "ACRO"));
        CHECK(home_widget_units(L, 0, 0, 4) == 1);
        snap("99e_telemetry_three");
        L.tsens[0][0][0] = TS_GPS; L.tsens[0][0][1] = 0; ui::home_rebuild(); step(600);            // két érték, a GPS két sorban
        printf("    two values: '%s' / '%s'\n", ui::home_dbg_telem_text(0, 0, 0), ui::home_dbg_telem_text(0, 0, 1));
        CHECK(!strcmp(ui::home_dbg_telem_text(0, 0, 1), "47.50123,\n19.04020") && !strcmp(ui::home_dbg_telem_text(0, 0, 2), ""));
        snap("99f_telemetry_two");
        // a mozgatás a 2-3. szenzort is viszi
        home_widget_swap(L, 0, 0, 1); CHECK(L.w[0][1] == HW_TELEM && L.tsens[0][1][0] == TS_GPS && L.tsens[0][0][0] == 0);
        home_widget_swap(L, 0, 0, 1); L.tsens[0][0][0] = L.tsens[0][0][1] = 0; ui::home_rebuild(); step(300);
        // elavult adat: a vevő elhallgat -> "--"
        sim_telem_enable(false); step(3800);
        CHECK(!(model.telem.fresh & TG_BAT) && (model.telem.seen & TG_BAT));
        telem_format(model.telem, TS_VOLT, b, sizeof b); CHECK(!strcmp(b, "--"));
        for (int i = 0; i < HOME_MAX_WIDGETS - 1; i++) { L.w[0][i] = L.w[0][i + 1]; L.wcount[0][i] = L.wcount[0][i + 1]; L.wstart[0][i] = L.wstart[0][i + 1]; }
        L.w[0][HOME_MAX_WIDGETS - 1] = HW_NONE; home_sanitize(L); ui::home_rebuild(); step(300);
        cl->setTAlarm(0, WireTAlarm{}); step(300);
    }

    if (full) {
        printf("[33] logic switches: editor, evaluation, SF trigger, channel source\n");
        sim_telem_enable(true); sim_telem_batt(118); step(800);
        ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_logic_button()); step(400);
        CHECK(ui::logic_is_open()); snap("A0_logic_list_empty");
        tap_obj(ui::logic_dbg_row(0)); step(400); CHECK(ui::logic_dbg_in_edit());
        choose("Logic function", 2); step(300);                               // a < x
        choose("Logic A source", 4); step(300);                               // Telemetry -> Battery, 10.5 V
        const WireLogic& l0 = model.ls[0];
        printf("    L1: func %u a %u/%u x %ld\n", l0.func, l0.a_type, l0.a_idx, (long)l0.x);
        CHECK(l0.func == LS_A_LT_X && l0.a_type == LSO_TELEM && l0.a_idx == TS_VOLT && l0.x == 105);
        CHECK(!(model.fast.ls_state & 1));
        snap("A1_logic_edit");
        sim_telem_batt(100); step(500);
        CHECK(model.fast.ls_state & 1); CHECK(ui::logic_dbg_on(0));
        tap_obj(ui::logic_dbg_back()); step(300);
        printf("    L1 row: %s\n", ui::logic_dbg_hint(0));
        CHECK(!strcmp(ui::logic_dbg_hint(0), "Battery < 10.5 V"));
        // L2 = Button 2 AND L1
        tap_obj(ui::logic_dbg_row(1)); step(400);
        choose("Logic function", 7); step(300);                               // a AND b: alapból Button 1, Button 2
        choose("Logic A", 1); step(200);                                      // Button 2
        choose("Logic B source", 3); step(300); choose("Logic B", 0); step(300);   // Logic switch L1
        const WireLogic& l1 = model.ls[1];
        CHECK(l1.func == LS_AND && l1.a_type == LSO_BUTTON && l1.a_idx == 1 && l1.b_type == LSO_LOGIC && l1.b_idx == 0);
        sim_pad_buttons(0x2); step(300); CHECK(model.fast.ls_state & 2);
        sim_pad_buttons(0); step(300); CHECK(!(model.fast.ls_state & 2));
        snap("A2_logic_and");
        tap_obj(ui::logic_dbg_back()); step(300);
        // L3 = timer 0.2 s / 0.3 s, csak amíg L2 áll (ÉS-feltétel)
        { WireLogic t{}; t.func = LS_TIMER; t.x = 2; t.x2 = 3; t.and_type = LSO_LOGIC; t.and_idx = 1; cl->setLogic(2, t); step(200); }
        sim_pad_buttons(0x2); int on = 0, off = 0; for (int i = 0; i < 100; i++) { step(10); if (model.fast.ls_state & 4) on++; else off++; }
        printf("    L3 timer over 1 s: on %d, off %d samples\n", on, off);
        CHECK(on > 25 && on < 55 && off > 45);
        snap("A3_logic_list");
        // speciális funkció L2-re: CH5 felülírva +40 %-ra; csatornaforrás L1: CH6 magasra
        { WireSF f{}; f.type = SF_OVERRIDE; f.trig_type = SRC_LOGIC; f.trig_index = 1; f.override_pct = 0; f.fire_active = 1; f.override_ch = 4; f.override_pct = 40; cl->setSF(11, f); }
        WireChannel orig6 = model.ch[5];
        { WireChannel w = model.ch[5]; for (auto& m : w.src) m = WireMix{}; w.src[0].type = SRC_LOGIC; w.src[0].index = 0; w.src[0].weight = 100; w.src[0].target = TGT_HIGH; w.base = TGT_LOW; cl->setChannel(5, w); }
        step(400);
        printf("    with L2 on: CH5 %d%%, CH6 %d%%\n", pct_of(model.fast.ch[4]), pct_of(model.fast.ch[5]));
        CHECK(abs(pct_of(model.fast.ch[4]) - 40) <= 1 && pct_of(model.fast.ch[5]) >= 99);
        sim_pad_buttons(0); sim_telem_batt(118); step(500);
        printf("    with L1 and L2 off: CH5 %d%%, CH6 %d%%\n", pct_of(model.fast.ch[4]), pct_of(model.fast.ch[5]));
        CHECK(abs(pct_of(model.fast.ch[4]) - 40) > 5 && pct_of(model.fast.ch[5]) <= -99);
        // az SF-szerkesztő mutatja a logikai kapcsolót
        { char b[64]; CHECK(!strcmp(ui::sf_trigger_text(model.sf[11], b, sizeof b), "L2 on")); }
        tap_obj(ui::logic_dbg_back()); step(300);
        ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_sf_button()); step(300); tap_obj(ui::sf_dbg_row(11)); step(400); snap("A4_sf_logic");
        tap_obj(ui::sf_dbg_back()); step(200); tap_obj(ui::sf_dbg_back()); step(200);
        // takarítás
        cl->setSF(11, WireSF{}); for (int i = 0; i < 3; i++) cl->setLogic((uint8_t)i, WireLogic{});
        cl->setChannel(5, orig6);
        sim_telem_enable(false); step(400);
    }

    if (full) {
        printf("[34] telemetry readout, flight log, last GPS position (Find model, QR, widget)\n");
        // Say value: Button 4 -> az akkufeszültség felolvasása; ismétlés 2 s-onként, amíg nyomva
        sim_telem_enable(true); sim_telem_batt(118); step(1500);
        { WireSF f{}; f.type = SF_SAY_VALUE; f.trig_type = SRC_BUTTON; f.trig_index = 3; f.fire_active = 1; f.trig_rising = 1; f.override_ch = TS_VOLT; f.timer_set_s = 0; cl->setSF(10, f); step(200); }
        sink.hist.clear(); sim_pad_buttons(0x8); step(300); sim_pad_buttons(0); step(300);
        printf("    say battery:"); for (uint16_t t : sink.hist) printf(" %u", t); printf("\n");
        CHECK((sink.hist == std::vector<uint16_t>{ 12, 1182, 1115 }));        // "eleven" "point eight" "volts"
        { WireSF f = model.sf[10]; f.timer_set_s = 2; cl->setSF(10, f); step(200); }
        sink.hist.clear(); sim_pad_buttons(0x8); step(4500); sim_pad_buttons(0); step(200);
        printf("    repeat every 2 s for 4.5 s: %zu tracks\n", sink.hist.size());
        CHECK(sink.hist.size() == 9);                                          // 3 x 3 sáv
        { char b[64]; CHECK(!strcmp(ui::sf_function_text(model.sf[10], b, sizeof b), "Say Battery, every 2 s")); }
        // a napló és az utolsó pozíció
        const ui::LastPos& lp = ui::gpslog_last();
        printf("    last position: valid %d live %d %ld,%ld sats %u, log %s (%lu rows)\n", lp.valid, lp.live, (long)lp.lat, (long)lp.lon, lp.sats, ui::gpslog_file(), (unsigned long)ui::gpslog_lines());
        CHECK(lp.valid && lp.live && lp.lat == 475012345 && lp.lon == 190402030 && lp.sats == 11);
        CHECK(ui::gpslog_logging() && ui::gpslog_lines() >= 5);
        std::string logName = ui::gpslog_file();
        ui::goto_tab(ui::TAB_MODEL); step(1200); CHECK(ui::dbg_find_button()); tap_obj(ui::dbg_find_button()); step(800);
        CHECK(ui::findmodel_is_open());
        printf("    QR: %s, age %s\n", ui::findmodel_dbg_url(), ui::findmodel_dbg_age());
        CHECK(!strcmp(ui::findmodel_dbg_url(), "https://maps.google.com/?q=47.5012345,19.0402030") && !strcmp(ui::findmodel_dbg_age(), "Live"));
        snap("B0_find_model");
        // a jel elveszik: a pozíció megmarad, a kor nő, a fájlba kerül
        sim_telem_enable(false); step(9000);
        printf("    after signal loss: age %s, logging %d\n", ui::findmodel_dbg_age(), ui::gpslog_logging());
        CHECK(lp.valid && !lp.live && strstr(ui::findmodel_dbg_age(), "s ago") && !ui::gpslog_logging());
        snap("B1_find_model_lost");
        {   FILE* f = fopen("/tmp/anytx_sim_fs/lastpos.txt", "r"); CHECK(f); char b[128] = ""; if (f) { if (!fgets(b, sizeof b, f)) b[0] = 0; fclose(f); }
            printf("    lastpos.txt: %s", b); CHECK(!strncmp(b, "475012345 190402030 132 11", 26)); }
        {   std::string p = "/tmp/anytx_sim_fs/logs/" + logName; FILE* f = fopen(p.c_str(), "r"); CHECK(f);
            char hdr[512] = "", row[512] = ""; int rows = 0;
            if (f) { if (!fgets(hdr, sizeof hdr, f)) hdr[0] = 0; char b[512]; while (fgets(b, sizeof b, f)) { if (!rows) strcpy(row, b); rows++; } fclose(f); }
            printf("    %s: %d rows\n      %.120s      %.160s\n", logName.c_str(), rows, hdr, row);
            CHECK(!strncmp(hdr, "time_s,lat,lon,gps_alt_m", 24) && rows >= 5 && strstr(row, ",47.5012345,19.0402030,132,45.2,") && strstr(row, ",11.8,12.3,1234,76,") && strstr(row, ",ACRO,")); }
        tap_obj(ui::findmodel_dbg_back()); step(300);
        // a GPS-widget a kezdőképernyőn
        HomeLayout& L = homeStore.layout();
        for (int i = HOME_MAX_WIDGETS - 1; i > 0; i--) home_widget_swap(L, 0, i, i - 1);
        L.w[0][0] = HW_GPS; L.wcount[0][0] = 0; L.wstart[0][0] = 0; home_sanitize(L);
        ui::goto_tab(ui::TAB_HOME); ui::home_rebuild(); ui::home_dbg_goto(0); step(800);
        CHECK(ui::home_dbg_widget_type(0, 0) == HW_GPS && home_widget_units(L, 0, 0, 4) == 2);
        snap("B2_gps_widget");
        home_widget_remove(L, 0, 0); home_sanitize(L); ui::home_rebuild(); step(300);
        // újraindítás után a fájlból jön vissza
        ui::gpslog_begin("/tmp/anytx_sim_fs", nullptr);
        CHECK(ui::gpslog_last().valid && ui::gpslog_last().from_file && ui::gpslog_last().lat == 475012345);
        CHECK(!strcmp(ui::gpslog_last().model, "SLOT 3CAR"));
        { char b[40]; CHECK(!strcmp(ui::gps_age_text(ui::gpslog_last(), 0, b, sizeof b), "Before the last restart")); }
        cl->setSF(10, WireSF{}); step(200);
    }

    if (full) {
        printf("[35] free mixes: CH1 into CH8, switch, replace, editor\n");
        sim_pad_axis(0, 16384); step(300);
        int ch1 = pct_of(model.fast.ch[0]), ch8 = pct_of(model.fast.ch[7]);
        ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_mixes_button()); step(400); CHECK(ui::mixes_is_open());
        tap_obj(ui::mixes_dbg_row(0)); step(400); CHECK(ui::mixes_dbg_in_edit());
        choose("Mix source", 3); step(300);                                    // Channel (before mixes): CH1
        choose("Mix destination", 7); step(300);                               // CH8
        const WireMixLine& x = model.mixl[0];
        CHECK(x.src_type == LSO_CHANNEL && x.src_idx == 0 && x.dest == 7 && x.weight == 100);
        { WireMixLine l = x; l.weight = 50; cl->setMixLine(0, l); } step(400);
        int after = pct_of(model.fast.ch[7]);
        printf("    CH1 %d%%, CH8 %d%% -> %d%% with CH8 += CH1 x 50%%\n", ch1, ch8, after);
        CHECK(abs(after - (ch8 + ch1 / 2)) <= 2);
        snap("C0_mix_edit");
        // csak amíg a Button 5 nyomva
        choose("Mix switch source", 1); step(300); choose("Mix switch", 4); step(300);
        CHECK(model.mixl[0].sw_type == LSO_BUTTON && model.mixl[0].sw_idx == 4);
        step(300); CHECK(abs(pct_of(model.fast.ch[7]) - ch8) <= 1);
        sim_pad_buttons(0x10); step(300); CHECK(abs(pct_of(model.fast.ch[7]) - after) <= 2);
        sim_pad_buttons(0); step(200);
        tap_obj(ui::mixes_dbg_back()); step(300);
        printf("    row: %s\n", ui::mixes_dbg_hint(0));
        CHECK(!strcmp(ui::mixes_dbg_hint(0), "CH8 += CH1 x 50%  (when Button 5)"));
        // 2. sor: fix 30 %, csere-módban, mindig -> CH8 = 30 %, a mix 1 előtte hatástalan
        { WireMixLine l{}; l.dest = 7; l.src_type = MIXL_SRC_MAX; l.weight = 30; l.flags = MIXL_REPLACE; cl->setMixLine(1, l); } step(400);
        printf("    replace: CH8 %d%%\n", pct_of(model.fast.ch[7])); CHECK(abs(pct_of(model.fast.ch[7]) - 30) <= 1);
        // érvénytelen sor: elutasítva
        { WireMixLine l{}; l.dest = 20; l.src_type = LSO_AXIS; l.weight = 50; cl->setMixLine(2, l); } step(400);
        CHECK(model.mixl[2].src_type == LSO_NONE || model.mixl[2].dest < 16);
        snap("C1_mix_list");
        tap_obj(ui::mixes_dbg_back()); step(200);
        ui::goto_tab(ui::TAB_CHANNELS); step(300);
        printf("    CH8 hint: %s\n", lv_label_get_text(ui::dbg_channel_hint(7)));
        CHECK(strstr(lv_label_get_text(ui::dbg_channel_hint(7)), "+2 mix") != nullptr);
        for (int i = 0; i < 3; i++) cl->setMixLine((uint8_t)i, WireMixLine{});
        sim_pad_axis(0, 0); step(400);
        CHECK(abs(pct_of(model.fast.ch[7]) - ch8) <= 1);
    }

    printf("\n%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
