// ═══════════════════════════════════════════════════════════════════════════════
//  Full system simulation on the host: the REAL AnyTx engine (src/engine) + the REAL user interface
//  (src/ui, LVGL 480x800) over the in-memory link (src/hw/loopback_link.h) – the same that runs on the board.
//  The hardware is replaced by sim/engine_hal_sim.cpp: simulated ELRS TX module and USB gamepad.
//  Saves screenshots (shots/*.raw -> raw2png.py) and checks end-to-end operation.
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
#include "../src/ui/curvemini.h"
#include "../src/ui/srcpick.h"
#include "../src/ui/inputs.h"
#include "../src/ui/learn.h"
#include "../src/ui/gvars.h"
#include "../src/ui/controls.h"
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
#include "../src/engine/engine_main.h"
extern LinkServer& g_link;
using ui::SCR_W; using ui::SCR_H;

static uint16_t g_fb[SCR_W * SCR_H];
static struct { int x = 0, y = 0; bool down = false; } g_touch;
static int fails = 0, checks = 0;
#define CHECK(c) do{ checks++; if(!(c)){ printf("  FAIL line %d: %s\n",__LINE__,#c); fails++; } }while(0)
static const char* g_tag = "";

static uint64_t g_flushPx = 0;                     // pixels drawn (to measure the cost of the effect)
static void flush_cb(lv_display_t* d, const lv_area_t* a, uint8_t* px) {
    int w = lv_area_get_width(a); g_flushPx += (uint64_t)w * lv_area_get_height(a);
    for (int y = a->y1; y <= a->y2; y++) memcpy(&g_fb[y * SCR_W + a->x1], px + (y - a->y1) * w * 2, w * 2);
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
// A label of nothing but "...": the text was shortened without a width (the page layout was completed after setting the text)
static int only_dots(lv_obj_t* o) {
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return 0;
    int n = 0;
    if (lv_obj_check_type(o, &lv_label_class) && !strcmp(lv_label_get_text(o), "...")) { n = 1; printf("    dots only: parent width %d\n", (int)lv_obj_get_width(lv_obj_get_parent(o))); }
    for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) n += only_dots(lv_obj_get_child(o, (int32_t)i));
    return n;
}
static void snap(const char* name) {
    step(60);
    CHECK(only_dots(lv_screen_active()) == 0);
    char p[160]; snprintf(p, sizeof p, "shots/%s%s.raw", g_tag, name);
    FILE* f = fopen(p, "wb"); fwrite(g_fb, 2, SCR_W * SCR_H, f); fclose(f);
}
static void center(lv_obj_t* o, int* x, int* y) { lv_area_t a; lv_obj_get_coords(o, &a); *x = (a.x1 + a.x2) / 2; *y = (a.y1 + a.y2) / 2; }
static void press(int x, int y) { g_touch.x = x; g_touch.y = y; g_touch.down = true; }
static void release() { g_touch.down = false; }
static void tap(int x, int y, int hold = 90) { press(x, y); step(hold); release(); step(80); }
static int pgpio(int slot) { static const int8_t G[] = BOARD_PANEL_GPIO; return G[slot]; }      // the pin of one panel slot; -1: not present on this board
static const char* pin_t(int slot, const char* what) { static char b[4][32]; static int k = 0; k = (k + 1) & 3; snprintf(b[k], sizeof b[0], "IO%d %s", pgpio(slot), what); return b[k]; }
static bool has_pin(int slot) { return pgpio(slot) >= 0; }
constexpr int BXPAD = HOME_UNIT_PX < 64 ? 5 : 8, BXW = 227 - 2 * BXPAD, BXH = home_units_px(2) - 2 * BXPAD;   // the box of the picture widget
static void tap_obj(lv_obj_t* o) { lv_obj_scroll_to_view_recursive(o, LV_ANIM_OFF); step(30); int x, y; center(o, &x, &y); tap(x, y); }
static void scroll_list(lv_obj_t* list, int y) { lv_obj_scroll_to_y(list, y, LV_ANIM_OFF); step(60); }
static void choose(const char* field, int item) {
    lv_obj_t* f = ui::dbg_find_field(field); CHECK(f); if (!f) return;
    int n0 = ui::choice_dbg_count(f);
    tap_obj(f); step(250);
    if (!ui::choice_dbg_item(0)) printf("    choose('%s'): %d items before the tap, level %d, valid %d\n", field, n0, ui::mixes_dbg_level(), lv_obj_is_valid(f));
    lv_obj_t* it = ui::choice_dbg_item(item); CHECK(it);
    if (!it) printf("    choose('%s', %d): %d items, sheet item 0 %p\n", field, item, ui::choice_dbg_count(f), (void*)ui::choice_dbg_item(0));
    if (it) { lv_obj_scroll_to_view_recursive(it, LV_ANIM_OFF); step(30); tap_obj(it); step(200); }
}
static void kb_type(const char* s) { for (; *s; s++) { char k[2] = { *s, 0 }; lv_obj_t* b = ui::textkb_dbg_key(*s == ' ' ? "SPACE" : k); CHECK(b); if (b) tap_obj(b); } }
static bool file_exists(const char* p) { struct stat st; return stat(p, &st) == 0; }
// source picker: the (type, index) source in the field's list
static void choose_src(const char* field, uint8_t t, uint8_t i) {
    lv_obj_t* f = ui::dbg_find_field(field); CHECK(f); if (!f) return;
    int k = ui::src_dbg_index(f, t, i); CHECK(k >= 0); if (k < 0) return;
    choose(field, k);
}
static int mix_to(int ch, int nth = 0) { for (int k = 0; k < MIXL_MAX; k++) if (model.mixl[k].src_type && model.mixl[k].dest == ch && nth-- == 0) return k; return -1; }
static int expo_of(int in, int nth = 0) { for (int k = 0; k < EXPO_MAX; k++) if (model.expo[k].src_type && model.expo[k].chn == in && nth-- == 0) return k; return -1; }
static int free_mix() { for (int k = 0; k < MIXL_MAX; k++) if (!model.mixl[k].src_type) return k; return -1; }
static WireMixLine mixline(uint8_t dest, uint8_t st, uint8_t si, int w = 100, uint8_t flags = 0) {
    WireMixLine l{}; l.dest = dest; l.src_type = st; l.src_idx = si; l.weight = (int16_t)w; l.flags = flags; l.curve = { CURVE_DIFF, 0 }; return l;
}
// Saving and restoring the mixing layers of the model (only the changed items go over the link)
struct MixSnap { WireExpo e[EXPO_MAX]; WireMixLine x[MIXL_MAX]; WireOutput o[NUM_OUTPUTS]; WireName n[NUM_INPUTS]; WireCurve c[CURVE_MAX]; WireTrims t; WireTrimBtns b; WireGVar g[GVAR_MAX]; WireSF sf[LINK_MAX_SF]; WireGlobal gl; };
// Is this exact text on a label under o?
static bool has_text(lv_obj_t* o, const char* t) {
    if (lv_obj_check_type(o, &lv_label_class) && !strcmp(lv_label_get_text(o), t)) return true;
    for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) if (has_text(lv_obj_get_child(o, (int32_t)i), t)) return true;
    return false;
}
static void mix_snap(MixSnap& s) {
    memcpy(s.e, model.expo, sizeof s.e); memcpy(s.x, model.mixl, sizeof s.x); memcpy(s.o, model.out, sizeof s.o); memcpy(s.n, model.in_name, sizeof s.n);
    memcpy(s.c, model.curve, sizeof s.c); s.t = model.trims; s.b = model.tbtn; memcpy(s.g, model.gv, sizeof s.g); memcpy(s.sf, model.sf, sizeof s.sf); s.gl = model.global;
}
static void mix_restore(const MixSnap& s) {
    for (int k = 0; k < EXPO_MAX; k++) if (memcmp(&s.e[k], &model.expo[k], sizeof s.e[k])) cl->setExpo((uint8_t)k, s.e[k]);
    for (int k = 0; k < MIXL_MAX; k++) if (memcmp(&s.x[k], &model.mixl[k], sizeof s.x[k])) cl->setMixLine((uint8_t)k, s.x[k]);
    for (int k = 0; k < NUM_OUTPUTS; k++) if (memcmp(&s.o[k], &model.out[k], sizeof s.o[k])) cl->setOutput((uint8_t)k, s.o[k]);
    for (int k = 0; k < NUM_INPUTS; k++) if (memcmp(&s.n[k], &model.in_name[k], sizeof s.n[k])) cl->setInputName((uint8_t)k, s.n[k]);
    for (int k = 0; k < CURVE_MAX; k++) if (memcmp(&s.c[k], &model.curve[k], sizeof s.c[k])) cl->setCurve((uint8_t)k, s.c[k]);
    for (int k = 0; k < GVAR_MAX; k++) if (memcmp(&s.g[k], &model.gv[k], sizeof s.g[k])) cl->setGVar((uint8_t)k, s.g[k]);
    for (int k = 0; k < LINK_MAX_SF; k++) if (memcmp(&s.sf[k], &model.sf[k], sizeof s.sf[k])) cl->setSF((uint8_t)k, s.sf[k]);
    if (memcmp(&s.t, &model.trims, sizeof s.t)) cl->setTrims(s.t);
    if (memcmp(&s.b, &model.tbtn, sizeof s.b)) cl->setTrimBtns(s.b);
    if (memcmp(&s.gl, &model.global, sizeof s.gl)) cl->setGlobal(s.gl);
}
static void lib_cmd(uint8_t op, uint16_t r, uint16_t m, uint8_t arg = 0, const char* name = nullptr) {
    WireProfCmd c{}; c.op = op; c.radio = r; c.model = m; c.arg = arg; if (name) strncpy(c.name, name, sizeof c.name - 1); cl->profileCmd(c);
}
static int pct_of(uint16_t crsf) { return ((int)crsf - 992) * 100 / 819; }

#include "xchg.h"
int main(int argc, char** argv) {
    const char* xchg = argc > 1 && argv[1][0] == 'x' ? argv[1] : nullptr;     // card exchange between the boards (xchg.h)
    system("mkdir -p shots");
    int theme = argc > 1 && !xchg ? atoi(argv[1]) : 1;
    static char tag[16]; snprintf(tag, sizeof tag, "t%d_", theme); g_tag = tag;
    const bool full = theme == 1;                     // the full test series on the default theme; only screenshots on the others

    lv_init(); lv_tick_set_cb([]() -> uint32_t { return sim_ms; });
    lv_display_t* d = lv_display_create(SCR_W, SCR_H);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
    static uint16_t buf[SCR_W * 80]; lv_display_set_buffers(d, buf, nullptr, sizeof buf, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d, flush_cb);
    lv_indev_t* in = lv_indev_create(); lv_indev_set_type(in, LV_INDEV_TYPE_POINTER); lv_indev_set_read_cb(in, touch_cb);

    g_pipe = new LoopbackLink(ms_now, nullptr);
    cl = new LinkClient(g_pipe->ui, model); cl->setEventSink(&sink);
    { // the full EdgeTX English sound pack (SOUNDS/en) + one own file on the SD card
      static SoundIndex cat; static const char* sys[EDGETX_EN_COUNT]; static const char* root[EDGETX_EN_COUNT + 1]; int ns = 0, nr = 0;
      for (int i = 0; i < EDGETX_EN_COUNT; i++) { const char* f = EDGETX_EN[i].file; if (!strncmp(f, "SYSTEM/", 7)) sys[ns++] = f + 7; else root[nr++] = f; }
      root[nr++] = "mysound.wav";
      sound_catalog::buildEdgeTx(cat, sys, ns, root, nr); ui::sound_set_catalog(&cat); }
    static PanelPrefs prefs; prefs.theme = (uint8_t)theme; ui::theme_apply(prefs.theme); ui::set_prefs(&prefs, []() {});
    if (ui::fx_enabled()) { printf("FAIL: menu animations must be off by default\n"); fails++; } checks++;
    ui::fx_enable(true);                              // the test runs with the effects on all along (so those code paths are run too)
    ui::fx_set_grabber([](uint16_t* dst, int y1, int y2) -> bool { memcpy(dst + y1 * SCR_W, g_fb + y1 * SCR_W, (size_t)(y2 - y1 + 1) * SCR_W * 2); return true; });
    static FakeWifi wifi; ui::set_wifi(&wifi);
    ui::set_storage_info("SD card  -  /anytx  (settings + 2 models)");
    // boot screen: every menu is built behind a separate screen, and the home screen comes at the end
    { lv_obj_t* home = lv_screen_active(); static int pages = 0; ui::set_page_built([](int, uint32_t) { pages++; });
      ui::boot_begin(); CHECK(ui::boot_active() && lv_screen_active() != home);
      ui::init(&model, cl); CHECK(lv_screen_active() != home);
      ui::boot_build(); snap("00_boot"); printf("    boot screen: %d pages built\n", pages); CHECK(pages == 22);
      ui::boot_end(); CHECK(!ui::boot_active() && lv_screen_active() == home); ui::set_page_built(nullptr); }

    printf("[1] boot: overlay, then the engine connects and the config loads\n");
    step(5); snap("01_boot");
    sim_engine_begin(&g_pipe->eng, "anytx_sim_fs", xchg && strcmp(xchg, "xsave"));
    static HomeStore homeStore; homeStore.begin("anytx_sim_fs"); ui::home_set_store(&homeStore);
    mkdir("anytx_sim_fs/images", 0775); ui::home_set_image_dir("anytx_sim_fs/images"); ui::gpslog_begin("anytx_sim_fs", &prefs);   // per-profile home screen
    step(2500); CHECK(model.linked); CHECK(model.synced);
    CHECK(file_exists("anytx_sim_fs/settings.bin"));          // the engine created the default settings
    if (xchg) return xchg_run(xchg, homeStore);

    printf("[2] ELRS module found over CRSF, RC frames flowing\n");
    step(3000); CHECK(model.flag(LF_MODULE)); CHECK(sim_elrs_rc_frames() > 100);
    printf("    rc frames: %u, module flag %d, link ok %d\n", sim_elrs_rc_frames(), model.flag(LF_MODULE), model.flag(LF_LINK_OK));

    printf("[3] USB gamepad plugged in, sticks drive the channels end to end\n");
    sim_pad_plug(true); step(400);
    sim_pad_axis(0, 16000); sim_pad_axis(1, -24000); sim_pad_axis(2, 9000); sim_pad_axis(3, -32767);   // default layout: CH3 (throttle) = axis 4, down: the throttle lock opens
    step(600);
    CHECK(model.flag(LF_CONNECTED));
    printf("    CH1 %d%%  CH2 %d%%  CH3 %d%%  CH4 %d%%\n", pct_of(model.fast.ch[0]), pct_of(model.fast.ch[1]), pct_of(model.fast.ch[2]), pct_of(model.fast.ch[3]));
    CHECK(pct_of(model.fast.ch[0]) > 40);                           // axis0 -> CH1 (+)
    CHECK(pct_of(model.fast.ch[1]) > 60);                           // axis1 -> CH2, reversed by default (-100%)
    CHECK(!model.flag(LF_THR_WARN));
    sim_pad_axis(3, -12000); step(300);
    snap("02_home");
    printf("    default page: %d units, overflow %d px\n", home_page_units(*ui::home_layout(), 0, 4), ui::home_dbg_overflow(0));
    CHECK(home_page_units(*ui::home_layout(), 0, 4) == HOME_PAGE_UNITS && ui::home_dbg_overflow(0) <= 0);   // 7 units: fits without scrolling

    printf("[4] channels: all 16 on one screen, mix summaries\n");
    ui::goto_tab(ui::TAB_CHANNELS); step(300); snap("03_channels");
    printf("    CH1 hint: %s\n", lv_label_get_text(ui::dbg_channel_hint(0)));
    CHECK(strstr(lv_label_get_text(ui::dbg_channel_hint(0)), "I1 Ail") != nullptr);
    CHECK(!strncmp(lv_label_get_text(lv_obj_get_child(ui::dbg_channel_row(0), 0)), "CH1 Ail", 7));

    printf("[5] output editor: max 50%% scales the travel (EdgeTX limits), engine applies it\n");
    tap_obj(ui::dbg_channel_row(0)); step(300); snap("04_edit");
    if (full) {
        lv_obj_t* wf = ui::dbg_find_field("Upper limit"); CHECK(wf);
        if (wf) { ui::num_field_keypad(wf); step(200); snap("05_keypad"); }
        { WireOutput o = model.out[0]; o.max = 50; cl->setOutput(0, o); }   // the keypad's OK calls the same
        lv_obj_t* bd = lv_obj_get_child(lv_layer_top(), 0); if (bd) lv_obj_delete(bd);
        step(600);
        int p = pct_of(model.fast.ch[0]); printf("    CH1 after max 50: %d%%\n", p);
        CHECK(p > 15 && p < 35);                                    // 16000/32767 = 49%, scaled to half
        { WireOutput o = model.out[0]; o.max = 100; cl->setOutput(0, o); } step(300);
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
        CHECK(model.elrs[1].value == 5);                                // the module confirmed the new value
    }
    ui::goto_tab(ui::TAB_HOME); step(200);

    printf("[8] timers: add a countdown, it shows and runs on Home\n");
    ui::goto_tab(ui::TAB_MODEL); step(100);
    tap_obj(ui::dbg_timers_button()); step(300);
    lv_obj_t* tb = ui::timers_dbg_row_button(0); CHECK(tb); if (tb) { tap_obj(tb); step(400); }
    snap("12_timer_edit");
    CHECK(model.tm[0].enabled);
    ui::goto_tab(ui::TAB_HOME); step(1500); snap("13_home_timer");

    printf("[9] library: save makes a radio and a model on the SD card; rename the model\n");
    ui::goto_tab(ui::TAB_MODEL); step(100);
    tap_obj(ui::dbg_profiles_button()); step(800);
    CHECK(ui::profiles_dbg_mode() == ui::PROF_MODELS && ui::profiles_dbg_level() == 1);
    cl->requestLib(LIB_RADIOS, 0, 0); step(400);
    printf("    input devices on the card: %d (built-in made at first boot)\n", model.lib_total[LIB_RADIOS]);
    CHECK(model.lib_total[LIB_RADIOS] == 1 && !strncmp(model.lib[LIB_RADIOS][0].name, "BUILT-IN", 8));
    if (full) {
        tap_obj(ui::profiles_dbg_save()); step(1500);
        printf("    saved as radio %04X '%s' / model %04X '%s'\n", model.slow.radio, model.slow.radio_name, model.slow.model, model.slow.prof_name);
        CHECK(model.slow.radio == 2 && model.slow.model == 1);
        CHECK(file_exists("anytx_sim_fs/r/0002/radio.bin") && file_exists("anytx_sim_fs/r/0002/0001.bin"));
        step(800); snap("14_profiles");                                      // the models screen follows the new device
        printf("    models screen: %s\n", lv_label_get_text(ui::profiles_dbg_device_info()));
        CHECK(ui::profiles_dbg_level() == 1 && model.lib_radio == 2 && model.lib_total[LIB_MODELS] == 1 && model.lib[LIB_MODELS][0].active);
        CHECK(!strncmp(lv_label_get_text(ui::profiles_dbg_device_info()), model.slow.radio_name, strlen(model.slow.radio_name)));
        tap_obj(ui::profiles_dbg_model(0)); step(400); CHECK(ui::profiles_dbg_level() == 2);
        tap_obj(ui::profiles_dbg_rename_model()); step(300);
        { lv_obj_t* clr = ui::textkb_dbg_key("CLR"); CHECK(clr); if (clr) tap_obj(clr); }
        kb_type("QUAD X"); snap("15_keyboard"); lv_obj_t* ok = ui::textkb_dbg_key("OK"); CHECK(ok); if (ok) tap_obj(ok); step(1500);
        tap_obj(ui::profiles_dbg_back()); step(800); snap("16_profiles_after");
        printf("    model name now '%s'\n", model.slow.prof_name);
        CHECK(!strcmp(model.slow.prof_name, "QUAD X"));
        tap_obj(ui::profiles_dbg_back()); step(300); CHECK(!ui::profiles_is_open());   // straight back from the list of models
        // the input devices on the System tab: the list, with the active one marked
        ui::goto_tab(ui::TAB_SYSTEM); step(100); tap_obj(ui::dbg_devices_button()); step(800);
        CHECK(ui::profiles_dbg_mode() == ui::PROF_DEVICES && ui::profiles_dbg_level() == 0 && model.lib_total[LIB_RADIOS] == 2 && model.lib[LIB_RADIOS][1].active);
        snap("14b_input_devices");
        tap_obj(ui::profiles_dbg_radio(1)); step(400); CHECK(ui::profiles_dbg_level() == 1);
        snap("14c_input_device");
        tap_obj(ui::profiles_dbg_back()); step(300); tap_obj(ui::profiles_dbg_back()); step(300); CHECK(!ui::profiles_is_open());
        ui::goto_tab(ui::TAB_MODEL); step(100);
    }

    printf("[10] other screens\n");
    ui::goto_tab(ui::TAB_SYSTEM); step(100); tap_obj(ui::dbg_cal_button()); step(400); snap("17_calibration");
    ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_sf_button()); step(400); snap("18_special_functions");
    ui::goto_tab(ui::TAB_SYSTEM); step(100); tap_obj(ui::dbg_sound_button()); step(400); snap("19_sound");
    ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_wizard_button()); step(400); snap("20_wizard");
    ui::goto_tab(ui::TAB_SYSTEM); step(100); tap_obj(ui::dbg_output_button()); step(400); snap("21_output");
    ui::goto_tab(ui::TAB_SYSTEM); step(100); tap_obj(ui::dbg_diag_button()); step(600); snap("22_input_info");
    ui::goto_tab(ui::TAB_SYSTEM); step(100); tap_obj(ui::dbg_wifi_button()); step(400); snap("23_wireless");
    {   // password keyboard: shown as asterisks, can be shown / hidden with the "eye" button
        ui::textkb_open_ex("Password for HomeNet", "", 63, ui::TK_FULL | ui::TK_MASK, [](bool, const char*, void*) {}, nullptr); step(300);
        for (const char* ch : { "s", "e", "c", "r", "e", "t" }) { lv_obj_t* kk = ui::textkb_dbg_key(ch); CHECK(kk != nullptr); if (kk) tap_obj(kk); step(60); }
        CHECK(!strcmp(ui::textkb_dbg_shown(), "******")); snap("23b_password_masked");
        CHECK(ui::textkb_dbg_eye() != nullptr); if (ui::textkb_dbg_eye()) tap_obj(ui::textkb_dbg_eye()); step(200);
        CHECK(!strcmp(ui::textkb_dbg_shown(), "secret")); snap("23c_password_shown");
        if (ui::textkb_dbg_eye()) tap_obj(ui::textkb_dbg_eye()); step(200); CHECK(!strcmp(ui::textkb_dbg_shown(), "******"));
        lv_obj_t* cc = ui::textkb_dbg_key("Cancel"); if (cc) tap_obj(cc); step(300); CHECK(!ui::textkb_is_open());
    }
    ui::goto_tab(ui::TAB_SYSTEM); step(100); tap_obj(ui::dbg_sub_btn(4)); step(400);
    { ui::MemInfo mi; mi.internal = 75 * 1024; mi.internal_min = 47 * 1024; mi.psram = 7550112; mi.psram_min = 7340032; ui::set_memory(mi); step(100);
      printf("    memory: '%s'\n", lv_label_get_text(ui::dbg_memory_hint())); CHECK(!strcmp(lv_label_get_text(ui::dbg_memory_hint()), "Internal 75 KB (lowest 47), PSRAM 7.2 MB (lowest 7.0)")); }
    snap("24_device");
    tap_obj(ui::dbg_reset_button()); step(300); snap("25_dialog");
    { lv_obj_t* c = ui::dbg_dialog_cancel(); if (c) tap_obj(c); step(300); }
    ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_curves_button()); step(400); tap_obj(ui::curve_dbg_row(0)); step(400); snap("26_curve");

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
    static const uint8_t add[] = { HW_VIRT_1U, HW_TRIMS, HW_LINK_BAR, HW_TIMERS, HW_CH9_16, HW_MODEL };
    for (uint8_t t : add) {
        lv_obj_t* aw = ui::homecfg_dbg_btn("addw", 0); CHECK(aw); if (!aw) break;
        tap_obj(aw); step(250); lv_obj_t* it = ui::choice_dbg_item(ui::homecfg_add_index(t)); CHECK(it); if (it) { tap_obj(it); step(250); }
    }
    CHECK(home_page_widgets(*ui::home_layout(), 1) == 6);
    CHECK(ui::home_layout()->wcount[1][0] == 4);                     // new button widget: 4 buttons (Virt 1-4)
    { lv_obj_t* dn = ui::homecfg_dbg_btn("down", 4); CHECK(dn); if (dn) tap_obj(dn); step(250); }   // the channels below the model
    CHECK(ui::home_layout()->w[1][5] == HW_CH9_16);
    snap("30_homecfg_page");
    tap_obj(ui::homecfg_dbg_back()); step(300);                      // back to the main view: the rows of Virt 1-4
    choose("Virt 2 mode", 1); step(200);                              // Virt 2 is latching
    CHECK(ui::home_layout()->virt_toggle == 0x02);
    { lv_obj_t* rb = ui::homecfg_dbg_btn("rename", 0); CHECK(rb); if (rb) { tap_obj(rb); step(300); kb_type("gear"); lv_obj_t* ok = ui::textkb_dbg_key("OK"); CHECK(ok); if (ok) tap_obj(ok); step(300); } }
    printf("    Virt 1 name: '%s'\n", ui::home_layout()->virt_name[0]);
    CHECK(strcmp(ui::home_layout()->virt_name[0], "gear") == 0);
    snap("29_homecfg");

    // CH5 = Virt 1 (in CH5's mix line), the up button of trim T1 = Virt 3 (System › Controls)
    ui::goto_tab(ui::TAB_CHANNELS); step(100); tap_obj(ui::dbg_channel_row(4)); step(300);
    tap_obj(ui::dbg_edit_btn(6)); step(400); CHECK(ui::mixes_is_open() && ui::mixes_dbg_level() == 1);
    CHECK(ui::mixes_dbg_line(0)); if (ui::mixes_dbg_line(0)) tap_obj(ui::mixes_dbg_line(0)); step(400); CHECK(ui::mixes_dbg_level() == 2);
    choose_src("Mix source", LSO_VIRT, 0); step(300);
    snap("31_source_virtual");
    {   int k = mix_to(4); CHECK(k >= 0);
        if (k >= 0) { printf("    CH5 mix: src %d/%d flags %d\n", model.mixl[k].src_type, model.mixl[k].src_idx, model.mixl[k].flags);
                      CHECK(model.mixl[k].src_type == LSO_VIRT && model.mixl[k].src_idx == 0);
                      WireMixLine l = model.mixl[k]; l.flags &= (uint8_t)~MIXL_STICKY; cl->setMixLine((uint8_t)k, l); step(200); } }   // push button (the default was a toggle)
    tap_obj(ui::mixes_dbg_back()); step(300); tap_obj(ui::mixes_dbg_back()); step(300);
    CHECK(!ui::mixes_is_open());                                           // opened from the channel: back to the output editor
    ui::goto_tab(ui::TAB_SYSTEM); step(100); tap_obj(ui::dbg_controls_button()); step(400); CHECK(ui::controls_is_open());
    tap_obj(ui::controls_dbg_trim(0)); step(300);
    { lv_obj_t* it = ui::choice_dbg_item(2); CHECK(it); if (it) tap_obj(it); step(400); }   // "Up: screen / panel button"
    { lv_obj_t* it = ui::choice_dbg_item(2); CHECK(it); if (it) tap_obj(it); step(400); }   // Virt 3
    printf("    T1 buttons: up %02X down %02X\n", model.tbtn.up[0], model.tbtn.dn[0]);
    CHECK(model.tbtn.up[0] == LINK_TRIM_VIRT0 + 2);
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
        int t0 = model.trims.v[0], c0 = pct_of(model.fast.ch[0]); lv_obj_t* v3 = ui::home_dbg_virt(2); CHECK(v3);
        if (v3) { tap_obj(v3); step(300); tap_obj(v3); step(600); }
        printf("    T1 with Virt 3 as trim up: %d -> %d, CH1 %d%% -> %d%%\n", t0, model.trims.v[0], c0, pct_of(model.fast.ch[0]));
        CHECK(model.trims.v[0] == t0 + 2 * model.trims.step && pct_of(model.fast.ch[0]) >= c0 + 1);
        lv_obj_t* v2 = ui::home_dbg_virt(1); CHECK(v2);
        if (v2) { tap_obj(v2); step(300); CHECK(ui::home_virt_mask() == 0x02); step(1500); CHECK(g_link.virtMask() == 0x02);   // stays latched, and the engine sees it too
                  tap_obj(v2); step(400); CHECK(ui::home_virt_mask() == 0); CHECK(g_link.virtMask() == 0); }
    }
    // third page: 4 big buttons (from Virt 1: the same set in large) and 8 small ones below, continuing after the big ones (Virt 5-12)
    ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_home_cfg_button()); step(300);
    { lv_obj_t* ap = ui::homecfg_dbg_btn("addpage", 0); CHECK(ap); if (ap) tap_obj(ap); step(300); }
    for (uint8_t t : { (uint8_t)HW_VIRT_4U, (uint8_t)HW_VIRT_1U, (uint8_t)HW_LINK_BAR }) {
        lv_obj_t* aw = ui::homecfg_dbg_btn("addw", 0); CHECK(aw); if (!aw) break;
        tap_obj(aw); step(250); lv_obj_t* it = ui::choice_dbg_item(ui::homecfg_add_index(t)); CHECK(it); if (it) { tap_obj(it); step(250); }
    }
    {   int f, c; home_virt_range(*ui::home_layout(), 2, 0, &f, &c); printf("    big widget before setup: Virt %d-%d\n", f + 1, f + c); CHECK(f == 4 && c == 4); }   // continued after page 2
    { lv_obj_t* we = ui::homecfg_dbg_btn("wedit", 0); CHECK(we); if (we) tap_obj(we); step(300); }
    choose("First button", 1); step(250);                             // the big ones from Virt 1
    tap_obj(ui::homecfg_dbg_back()); step(300);
    { lv_obj_t* we = ui::homecfg_dbg_btn("wedit", 1); CHECK(we); if (we) tap_obj(we); step(300); }
    choose("Buttons in widget", 3); step(250);                        // 8 small ones
    snap("41_homecfg_wsetup");
    tap_obj(ui::homecfg_dbg_back()); step(300); snap("42_homecfg_page3");
    {   int f, c; home_virt_range(*ui::home_layout(), 2, 0, &f, &c); CHECK(f == 0 && c == 4);
        home_virt_range(*ui::home_layout(), 2, 1, &f, &c); printf("    small widget: Virt %d-%d\n", f + 1, f + c); CHECK(f == 4 && c == 8); }
    CHECK(ui::home_layout()->pages == 3 && ui::home_layout()->w[2][0] == HW_VIRT_4U);
    ui::goto_tab(ui::TAB_HOME); step(300); ui::home_dbg_goto(2); step(400);
    {   lv_obj_t* b1 = ui::home_dbg_virt_big(0); CHECK(b1);
        if (b1) { lv_area_t a; lv_obj_get_coords(b1, &a); printf("    big button: %dx%d\n", (int)(a.x2 - a.x1 + 1), (int)(a.y2 - a.y1 + 1)); CHECK(a.y2 - a.y1 + 1 >= home_units_px(2) * 3 / 4);
                  int before = pct_of(model.fast.ch[4]); int x, y; center(b1, &x, &y); press(x, y); step(400);
                  int during = pct_of(model.fast.ch[4]); snap("37_home_big_virt"); release(); step(400);
                  printf("    CH5 with big Virt 1: %d%% -> %d%% -> %d%%\n", before, during, pct_of(model.fast.ch[4]));
                  CHECK(during > before + 40); CHECK(pct_of(model.fast.ch[4]) == before); }
    }
    {   lv_obj_t* v5 = ui::home_dbg_virt(4); CHECK(v5); CHECK(ui::home_dbg_virt_big(4) == nullptr);   // Virt 5 is the first button of the small widget
        if (v5) { int x, y; center(v5, &x, &y); press(x, y); step(300); printf("    Virt 5 pressed: mask %04X, engine %04X\n", ui::home_virt_mask(), g_link.virtMask());
                  CHECK(ui::home_virt_mask() == 0x0010); CHECK(g_link.virtMask() == 0x0010); release(); step(300); CHECK(g_link.virtMask() == 0); }
        lv_obj_t* v12 = ui::home_dbg_virt(11); CHECK(v12);
        if (v12) { if (ui::home_dbg_overflow(2) > 0) { lv_obj_scroll_to_view_recursive(v12, LV_ANIM_OFF); step(30); } int x, y; center(v12, &x, &y); press(x, y); step(300); CHECK(g_link.virtMask() == 0x0800); release(); step(300); }
        CHECK(ui::home_dbg_virt(12) == nullptr);
    }
    ui::home_dbg_goto(1); step(300);
    // swiping back to the first page
    { press(100, ui::SCR_H / 2); step(30); for (int x = 100; x <= 420; x += 20) { g_touch.x = x; step(16); } release(); step(800); }
    printf("    page after swipe: %d\n", ui::home_dbg_page());
    CHECK(ui::home_dbg_page() == 0);
    snap("36_home_page1_dots");
    printf("    page 1 with page dots: overflow %d px\n", ui::home_dbg_overflow(0)); CHECK(ui::home_dbg_overflow(0) == 0);   // fills it exactly even with the dots

    printf("[15] virtual axes: a 6-position switch and a slider, each its own widget, as channel sources\n");
    ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_home_cfg_button()); step(300);
    { lv_obj_t* ap = ui::homecfg_dbg_btn("addpage", 0); CHECK(ap); if (ap) tap_obj(ap); step(300); }
    for (uint8_t t : { (uint8_t)HW_VAX1, (uint8_t)(HW_VAX1 + 1), (uint8_t)HW_CH5_12 }) {
        lv_obj_t* aw = ui::homecfg_dbg_btn("addw", 0); CHECK(aw); if (!aw) break;
        tap_obj(aw); step(250); lv_obj_t* it = ui::choice_dbg_item(ui::homecfg_add_index(t)); CHECK(it); if (it) { lv_obj_scroll_to_view_recursive(it, LV_ANIM_OFF); step(30); tap_obj(it); step(250); }
    }
    CHECK(ui::home_layout()->pages == 4 && ui::home_layout()->w[3][0] == HW_VAX1 && ui::home_layout()->w[3][1] == HW_VAX1 + 1);
    tap_obj(ui::homecfg_dbg_back()); step(300);                         // only the placed axes in the main view (VAxis 1, 2)
    CHECK(ui::homecfg_dbg_btn("renax", 0) && ui::homecfg_dbg_btn("renax", 1) && !ui::homecfg_dbg_btn("renax", 2));
    choose("VAxis 1 type", 2); step(200);                                 // 6-position switch
    CHECK(ui::home_layout()->vax_kind[0] == VAX_SW6);
    { lv_obj_t* rb = ui::homecfg_dbg_btn("renax", 0); CHECK(rb); if (rb) { tap_obj(rb); step(300); kb_type("mode"); lv_obj_t* ok = ui::textkb_dbg_key("OK"); CHECK(ok); if (ok) tap_obj(ok); step(300); } }
    CHECK(strcmp(ui::home_layout()->vax_name[0], "mode") == 0);
    scroll_list(ui::homecfg_dbg_list(), 700); snap("38_homecfg_axes");
    // CH6 = VAxis 1, CH7 = VAxis 2 (new mix line on the channel)
    for (int ch = 5; ch <= 6; ch++) {
        ui::goto_tab(ui::TAB_CHANNELS); step(100); tap_obj(ui::dbg_channel_row(ch)); step(300);
        tap_obj(ui::dbg_edit_btn(6)); step(400); CHECK(ui::mixes_dbg_add());
        if (ui::mixes_dbg_add()) tap_obj(ui::mixes_dbg_add()); step(400); CHECK(ui::mixes_dbg_level() == 2);
        choose_src("Mix source", LSO_VAXIS, (uint8_t)(ch - 5)); step(300);
        if (ch == 5) snap("39_source_vaxis");
        tap_obj(ui::mixes_dbg_back()); step(200); tap_obj(ui::mixes_dbg_back()); step(200);
    }
    {   int a = mix_to(5), b = mix_to(6); CHECK(a >= 0 && b >= 0);
        if (a >= 0 && b >= 0) { printf("    CH6 mix %d/%d, CH7 mix %d/%d\n", model.mixl[a].src_type, model.mixl[a].src_idx, model.mixl[b].src_type, model.mixl[b].src_idx);
            CHECK(model.mixl[a].src_type == LSO_VAXIS && model.mixl[a].src_idx == 0 && model.mixl[b].src_type == LSO_VAXIS && model.mixl[b].src_idx == 1); } }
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
            CHECK(p > 60); CHECK(ui::home_dbg_page() == 3);              // dragging the slider does not change the page
            CHECK(pct_of(model.fast.ch[6]) == p);                         // stays in place when released (not sprung)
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
      ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_home_cfg_button()); step(300);                 // deleting the page ([16] counts on 4 pages)
      lv_obj_t* e = ui::homecfg_dbg_btn("edit", lp); CHECK(e); if (e) tap_obj(e); step(300);
      lv_obj_t* dp = ui::homecfg_dbg_btn("delpage", 0); CHECK(dp); if (dp) { tap_obj(dp); step(300); lv_obj_t* okb = ui::dbg_dialog_ok(); CHECK(okb); if (okb) tap_obj(okb); step(300); }
      CHECK(ui::home_layout()->pages == lp); ui::homecfg_close(); ui::goto_tab(ui::TAB_HOME); step(300); }

    if (full) {
        printf("[16] home screen per model: own layout per model, default, a copied model inherits, reset, delete\n");
        const char* q = "anytx_sim_fs/home/00020001.bin";                 // QUAD X ([9]: radio 2, model 1)
        step(1500);
        printf("    active %04X/%04X, pages %d\n", model.slow.radio, model.slow.model, ui::home_layout()->pages);
        CHECK(model.slow.radio == 2 && model.slow.model == 1);
        CHECK(ui::home_layout()->pages == 4); CHECK(file_exists(q));          // the edits of [14]-[15] belong to QUAD X
        ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_home_cfg_button()); step(300);
        { lv_obj_t* sd = ui::homecfg_dbg_btn("savedef", 0); CHECK(sd); if (sd) tap_obj(sd); step(300); }   // the 4 pages become the default
        CHECK(file_exists("anytx_sim_fs/home.bin"));
        ui::goto_tab(ui::TAB_MODEL); step(100);
        tap_obj(ui::dbg_profiles_button()); step(800);                          // the models of QUAD X's device
        tap_obj(ui::profiles_dbg_new_model()); step(300);
        { lv_obj_t* it = ui::choice_dbg_item(1); CHECK(it); if (it) tap_obj(it); step(300); }   // a copy of the current one
        { lv_obj_t* clr = ui::textkb_dbg_key("CLR"); if (clr) tap_obj(clr); }
        kb_type("PLANE"); { lv_obj_t* ok = ui::textkb_dbg_key("OK"); CHECK(ok); if (ok) tap_obj(ok); } step(2000);
        uint16_t pp = model.slow.model; char pf[64]; snprintf(pf, sizeof pf, "anytx_sim_fs/home/%04X%04X.bin", model.slow.radio, pp);
        printf("    new model %04X '%s', pages %d, models in the radio %d\n", pp, model.slow.prof_name, ui::home_layout()->pages, model.lib_total[LIB_MODELS]);
        CHECK(pp == 2 && !strcmp(model.slow.prof_name, "PLANE")); CHECK(file_exists(pf)); CHECK(ui::home_layout()->pages == 4);   // got the current one
        CHECK(model.lib_total[LIB_MODELS] == 2);
        ui::profiles_close();
        // PLANE: deleting page 4 (only PLANE's)
        ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_home_cfg_button()); step(300); snap("43_homecfg_model");
        { lv_obj_t* e = ui::homecfg_dbg_btn("edit", 3); CHECK(e); if (e) tap_obj(e); step(300);
          lv_obj_t* dp = ui::homecfg_dbg_btn("delpage", 0); CHECK(dp); if (dp) { tap_obj(dp); step(300); lv_obj_t* okb = ui::dbg_dialog_ok(); CHECK(okb); if (okb) tap_obj(okb); step(300); } }
        CHECK(ui::home_layout()->pages == 3); step(1500);
        lib_cmd(LIB_LOAD_MODEL, 2, 1); step(1500);
        printf("    QUAD X: pages %d\n", ui::home_layout()->pages); CHECK(ui::home_layout()->pages == 4 && model.slow.model == 1);
        lib_cmd(LIB_LOAD_MODEL, 2, pp); step(1500);
        printf("    PLANE: pages %d\n", ui::home_layout()->pages); CHECK(ui::home_layout()->pages == 3);
        // PLANE: back to the default (4 pages), then saved as the default with a new page
        ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_home_cfg_button()); step(300);
        { lv_obj_t* ud = ui::homecfg_dbg_btn("usedef", 0); CHECK(ud); if (ud) { tap_obj(ud); step(300); lv_obj_t* okb = ui::dbg_dialog_ok(); CHECK(okb); if (okb) tap_obj(okb); step(400); } }
        CHECK(!file_exists(pf)); CHECK(ui::home_layout()->pages == 4);
        { lv_obj_t* ap = ui::homecfg_dbg_btn("addpage", 0); CHECK(ap); if (ap) tap_obj(ap); step(300); tap_obj(ui::homecfg_dbg_back()); step(300); }
        CHECK(ui::home_layout()->pages == 5); step(1500); CHECK(file_exists(pf));
        { lv_obj_t* sd = ui::homecfg_dbg_btn("savedef", 0); CHECK(sd); if (sd) tap_obj(sd); step(300); }
        // QUAD X: dropping its own (4 pages) -> the new default (5 pages)
        lib_cmd(LIB_LOAD_MODEL, 2, 1); step(1500); CHECK(ui::home_layout()->pages == 4);
        ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_home_cfg_button()); step(300);
        { lv_obj_t* ud = ui::homecfg_dbg_btn("usedef", 0); CHECK(ud); if (ud) { tap_obj(ud); step(300); lv_obj_t* okb = ui::dbg_dialog_ok(); CHECK(okb); if (okb) tap_obj(okb); step(400); } }
        printf("    QUAD X on the default: pages %d\n", ui::home_layout()->pages); CHECK(ui::home_layout()->pages == 5); CHECK(!file_exists(q));
        ui::home_profile_deleted(2, pp); CHECK(!file_exists(pf));               // the layout of the deleted model goes too
        ui::homecfg_close(); ui::goto_tab(ui::TAB_HOME); step(300);
    }

    if (full) {
        printf("[17] panel I/O: pins as buttons / pots, per-model switch, calibration, channel source, trim\n");
        ui::goto_tab(ui::TAB_SYSTEM); step(100);
        CHECK(ui::dbg_pio_button()); tap_obj(ui::dbg_pio_button()); step(300);
        CHECK(ui::pio_is_open());
        choose(pin_t(3, "function"), 2); step(300);                    // IO49 potentiometer
        if (has_pin(0)) choose(pin_t(0, "function"), 1); step(300);                    // IO28 button (to GND)
        if (has_pin(1)) choose(pin_t(1, "function"), 1); step(300);                    // IO29 button (for a trim)
        CHECK(model.pio[3].func == PF_AXIS); CHECK(!has_pin(0) || (model.pio[0].func == PF_BUTTON && model.pio[1].func == PF_BUTTON));
        CHECK((ui::pio_dbg_live(0) != nullptr) == has_pin(0));       // a non-existent pin is not shown
        sim_pio_set(pgpio(3), 3000); sim_pio_set(pgpio(0), 1); sim_pio_set(pgpio(1), 1); step(300);
        printf("    live IO49: '%s', IO28: '%s'\n", lv_label_get_text(ui::pio_dbg_live(3)), has_pin(0) ? lv_label_get_text(ui::pio_dbg_live(0)) : "-");
        CHECK(model.fast.pio_raw[3] == 3000); CHECK(!has_pin(0) || strstr(lv_label_get_text(ui::pio_dbg_live(0)), "released") != nullptr);
        snap("45_pio_main");
        // calibrating IO49: end points 300 / 3800, centre 2050
        { lv_obj_t* e = ui::pio_dbg_btn("edit", 3); CHECK(e); if (e) tap_obj(e); step(300); }
        lv_obj_t* cb = ui::pio_dbg_btn("calstart", 0); CHECK(cb);
        if (cb) { tap_obj(cb); step(100);
                  for (int v : { 2000, 300, 1200, 3800, 2600 }) { sim_pio_set(pgpio(3), v); step(120); }
                  tap_obj(ui::pio_dbg_btn("calnext", 0)); step(100); sim_pio_set(pgpio(3), 2050); step(200);
                  snap("46_pio_cal"); tap_obj(ui::pio_dbg_btn("calnext", 0)); step(400); }
        printf("    IO49 calibration: %d / %d / %d\n", model.pio[3].min, model.pio[3].center, model.pio[3].max);
        CHECK(model.pio[3].min <= 310 && model.pio[3].min >= 290 && model.pio[3].max >= 3790 && model.pio[3].max <= 3810);
        CHECK(model.pio[3].center >= 2040 && model.pio[3].center <= 2060);
        tap_obj(ui::pio_dbg_back()); step(300); tap_obj(ui::pio_dbg_back()); step(300);
        // CH7 = panel pot IO49 (source of CH7's mix line), CH8 = panel button IO28 (new mix line)
        for (int k = 0; k < MIXL_MAX; k++) if (model.mixl[k].src_type && (model.mixl[k].dest == 6 || model.mixl[k].dest == 7)) cl->setMixLine((uint8_t)k, WireMixLine{});
        step(300);                                                     // after the loads of [16] CH7 / CH8 are empty ([15] was not saved)
        ui::goto_tab(ui::TAB_CHANNELS); step(100); tap_obj(ui::dbg_channel_row(6)); step(300);
        tap_obj(ui::dbg_edit_btn(6)); step(400); if (ui::mixes_dbg_add()) tap_obj(ui::mixes_dbg_add()); step(400);
        choose_src("Mix source", LSO_PAXIS, 3); step(300);
        snap("47_source_panel");
        tap_obj(ui::mixes_dbg_back()); step(200); tap_obj(ui::mixes_dbg_back()); step(200);
        ui::goto_tab(ui::TAB_CHANNELS); step(100); tap_obj(ui::dbg_channel_row(7)); step(300);
        tap_obj(ui::dbg_edit_btn(6)); step(400); if (ui::mixes_dbg_add()) tap_obj(ui::mixes_dbg_add()); step(400);
        if (has_pin(0)) choose_src("Mix source", LSO_PBTN, 0);        // a non-existent pin is not in the list: there we imitate the line of a model saved on a P4
        else { int k = mix_to(7); CHECK(k >= 0); if (k >= 0) { WireMixLine ml = model.mixl[k]; ml.src_type = LSO_PBTN; ml.src_idx = 0; cl->setMixLine((uint8_t)k, ml); } }
        step(300);
        tap_obj(ui::mixes_dbg_back()); step(200); tap_obj(ui::mixes_dbg_back()); step(200);
        { int a = mix_to(6), b = mix_to(7); CHECK(a >= 0 && b >= 0);
          if (a >= 0 && b >= 0) { CHECK(model.mixl[a].src_type == LSO_PAXIS && model.mixl[a].src_idx == 3);
                                  CHECK(model.mixl[b].src_type == LSO_PBTN && model.mixl[b].src_idx == 0 && !(model.mixl[b].flags & MIXL_STICKY)); } }
        sim_pio_set(pgpio(3), 3800); step(300);
        int offv = pct_of(model.fast.ch[6]); printf("    panel off in this radio: CH7 %d%%\n", offv);
        CHECK(!model.prof.panel_io);
        // enabling it in the radio (System tab)
        ui::goto_tab(ui::TAB_SYSTEM); step(100); CHECK(ui::dbg_pio_use()); tap_obj(ui::dbg_pio_use()); step(400);
        CHECK(model.prof.panel_io == 1);
        printf("    panel on: CH7 %d%% (pot at max)\n", pct_of(model.fast.ch[6])); CHECK(pct_of(model.fast.ch[6]) >= 98);
        sim_pio_set(pgpio(3), 2050); step(300); printf("    pot at centre: CH7 %d%%\n", pct_of(model.fast.ch[6])); CHECK(abs(pct_of(model.fast.ch[6])) <= 2);
        sim_pio_set(pgpio(3), 300); step(300); CHECK(pct_of(model.fast.ch[6]) <= -98);
        int b0 = pct_of(model.fast.ch[7]);
        sim_pio_set(pgpio(0), 0); step(200); int b1 = pct_of(model.fast.ch[7]);
        sim_pio_set(pgpio(0), 1); step(3); sim_pio_set(pgpio(0), 0); step(3); sim_pio_set(pgpio(0), 1); step(200); int b2 = pct_of(model.fast.ch[7]);
        printf("    panel button: CH8 %d%% -> %d%% -> %d%% (with bounce)\n", b0, b1, b2);
        CHECK(!has_pin(0) || b1 > b0 + 40); CHECK(b2 == b0);
        // the up button of trim T1: IO29 (item 17 of the list)
        ui::goto_tab(ui::TAB_SYSTEM); step(100); tap_obj(ui::dbg_controls_button()); step(400);
        tap_obj(ui::controls_dbg_trim(0)); step(300);
        { lv_obj_t* it = ui::choice_dbg_item(2); CHECK(it); if (it) tap_obj(it); step(400); }
        { lv_obj_t* it = ui::choice_dbg_item(LINK_MAX_VIRT + 1); CHECK(it); if (it) { lv_obj_scroll_to_view_recursive(it, LV_ANIM_OFF); step(30); tap_obj(it); } step(400); }
        CHECK(model.tbtn.up[0] == LINK_TRIM_PANEL0 + (has_pin(1) ? 1 : 4));       // the second existing pin of the list
        snap("48b_controls");
        int t0 = model.trims.v[0]; sim_pio_set(pgpio(1), 0); step(100); sim_pio_set(pgpio(1), 1); step(400);
        printf("    T1 with panel IO29: %d -> %d\n", t0, model.trims.v[0]); CHECK(!has_pin(1) || model.trims.v[0] == t0 + model.trims.step);
        ui::goto_tab(ui::TAB_CHANNELS); step(300); snap("48_channels_panel");
        // disabled: the pot has no effect
        ui::goto_tab(ui::TAB_SYSTEM); step(100); tap_obj(ui::dbg_pio_use()); step(400);
        CHECK(model.prof.panel_io == 0); printf("    panel off again: CH7 %d%%\n", pct_of(model.fast.ch[6])); CHECK(pct_of(model.fast.ch[6]) == offv);
        ui::goto_tab(ui::TAB_HOME); step(300);
    }

    if (full) {
        printf("[18] web editor protocol through the Wi-Fi tunnel: panel I/O keys\n");
        struct Sink : TunnelSink { std::string got; void onTunnel(const uint8_t* d, uint8_t n) override { got.append((const char*)d, n); } } sink;
        cl->setTunnelSink(&sink);
        auto say = [&](const char* t) { cl->tunnelSend((const uint8_t*)t, strlen(t)); for (int i = 0; i < 200 && sink.got.find("\nOK") == std::string::npos && sink.got.find("ERR") == std::string::npos; i++) step(5); };
        say("HELLO\n"); step(200); sink.got.clear();
        {   // the answer comes in parts: one engine loop writes at most a few lines, and the queued command waits for the end
            struct Burst : TunnelSink { std::string got; void onTunnel(const uint8_t* d, uint8_t n) override { got.append((const char*)d, n); } } b;
            cl->setTunnelSink(&b); const char* two = "GET\nPING\n"; cl->tunnelSend((const uint8_t*)two, strlen(two));
            int most = 0, rounds = 0;
            for (int i = 0; i < 1000 && b.got.find("\nOK\nOK\n") == std::string::npos; i++) { step(1); int n = engine_companion_lines(); if (n) rounds++; if (n > most) most = n; }
            printf("    GET: %u bytes in %d engine rounds, at most %d lines each\n", (unsigned)b.got.size(), rounds, most);
            CHECK(b.got.size() > 3000 && b.got.compare(b.got.size() - 7, 7, "\nOK\nOK\n") == 0); CHECK(rounds > 10 && most >= 1 && most <= 8);
            cl->setTunnelSink(&sink);
        }
        say("GET\n"); step(300);
        char pin3[48]; snprintf(pin3, sizeof pin3, "pin.3=%d,2,0,300,2050,3800,0,1", pgpio(3));
        printf("    GET has pin.3: %s\n", sink.got.find(pin3) != std::string::npos ? "yes" : "no");
        CHECK(sink.got.find(pin3) != std::string::npos); CHECK(sink.got.find("pio=0") != std::string::npos);
        { char want[48]; snprintf(want, sizeof want, "mx.%d=6,6,3,100,0,0,0,", mix_to(6)); printf("    GET has %s: %s\n", want, sink.got.find(want) != std::string::npos ? "yes" : "no");
          CHECK(sink.got.find(want) != std::string::npos); }
        int fm = free_mix();
        sink.got.clear(); say("SET pin.2=34,1,1,100,2048,3995,0,0\n"); CHECK(sink.got.find("OK") != std::string::npos);
        sink.got.clear(); say("SET pin.0=28,2,0,100,2048,3995,0,0\n"); CHECK(sink.got.find("ERR") != std::string::npos);   // no potentiometer on a digital pin
        sink.got.clear(); say("SET pio=1\n"); CHECK(sink.got.find("OK") != std::string::npos);
        { char cmd[96]; snprintf(cmd, sizeof cmd, "SET mx.%d=9,7,2,100,0,0,0,0,0,0,0,0,0,0,0\n", fm); sink.got.clear(); say(cmd); CHECK(sink.got.find("OK") != std::string::npos); }   // CH10 = panel IO34
        sink.got.clear(); say("SET tbtn=82,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255\n"); CHECK(sink.got.find("OK") != std::string::npos);   // T1 up: panel IO34
        sink.got.clear(); say("APPLY\n"); step(1500);
        printf("    after APPLY: pin2 func %d inv %d, panel_io %d, mix %d src %d/%d, T1 up %02X\n", model.pio[2].func, model.pio[2].invert, model.prof.panel_io,
               fm, model.mixl[fm].src_type, model.mixl[fm].src_idx, model.tbtn.up[0]);
        CHECK(model.pio[2].func == PF_BUTTON && model.pio[2].invert == 1); CHECK(model.prof.panel_io == 1);
        CHECK(model.mixl[fm].dest == 9 && model.mixl[fm].src_type == LSO_PBTN && model.mixl[fm].src_idx == 2 && model.tbtn.up[0] == 0x52);
        sim_pio_set(pgpio(2), 1); step(200);                        // button switching to 3V3: high = pressed
        printf("    IO34 (to 3V3) pressed: CH10 %d%%\n", pct_of(model.fast.ch[9])); CHECK(!has_pin(2) || pct_of(model.fast.ch[9]) >= 98);
        sim_pio_set(pgpio(2), 0); step(200); CHECK(pct_of(model.fast.ch[9]) <= -98);    // switch source: -100 / +100 %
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
        // CH11 = ADS A1 (item 9 of the "Panel pot" list)
        ui::goto_tab(ui::TAB_CHANNELS); step(100); tap_obj(ui::dbg_channel_row(10)); step(300);
        tap_obj(ui::dbg_edit_btn(6)); step(400); if (ui::mixes_dbg_add()) tap_obj(ui::mixes_dbg_add()); step(400);
        choose_src("Mix source", LSO_PAXIS, 8); step(300);
        { int k = mix_to(10); CHECK(k >= 0 && model.mixl[k].src_type == LSO_PAXIS && model.mixl[k].src_idx == 8); }
        tap_obj(ui::mixes_dbg_back()); step(200); tap_obj(ui::mixes_dbg_back()); step(200);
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
        // the web editor's keys
        struct Sink : TunnelSink { std::string got; void onTunnel(const uint8_t* d, uint8_t n) override { got.append((const char*)d, n); } } sink;
        cl->setTunnelSink(&sink);
        auto say = [&](const char* t) { cl->tunnelSend((const uint8_t*)t, strlen(t)); for (int i = 0; i < 200 && sink.got.find("\nOK") == std::string::npos && sink.got.find("ERR") == std::string::npos; i++) step(5); };
        say("HELLO\n"); step(200); sink.got.clear(); say("GET\n"); step(300);
        CHECK(sink.got.find("pin.8=1,2,0,500,13100,26000,0,2") != std::string::npos);
        CHECK(sink.got.find("pin.10=3,0,0,200,13200,26200,0,2") != std::string::npos);
        { const std::string old = "SET sf.11=0,0,0,0,1,1,0,0,0,0,330,0,30\n";      // channel trigger: % stays, the raw units of the old web page are converted
          sink.got.clear(); say("SET sf.11=1,3,15,40,1,1,15,0,0,0,330,0,30\n"); say("GET\n"); CHECK(sink.got.find("sf.11=1,3,15,40,") != std::string::npos);
          sink.got.clear(); say("SET sf.11=1,3,15,16384,1,1,15,0,0,0,330,0,30\n"); say("GET\n"); CHECK(sink.got.find("sf.11=1,3,15,50,") != std::string::npos);
          say(old.c_str()); }
        sink.got.clear(); say("SET pin.9=2,1,0,200,13200,26200,0,2\n"); CHECK(sink.got.find("ERR") != std::string::npos);   // no button on the ADS
        sink.got.clear(); say("SET pin.9=2,2,1,1000,15000,30000,5,2\n"); CHECK(sink.got.find("OK") != std::string::npos);
        sink.got.clear(); say("APPLY\n"); step(1500);
        CHECK(model.pio[9].func == PF_AXIS && model.pio[9].invert == 1 && model.pio[9].max == 30000 && model.pio[9].deadband == 5);
        say("LIVE 1\n"); sink.got.clear(); step(400);
        size_t lp = sink.got.find("LP "); CHECK(lp != std::string::npos);
        if (lp != std::string::npos) { std::string l = sink.got.substr(lp, sink.got.find('\n', lp) - lp); printf("    %s\n", l.c_str());
            int commas = 0; for (char ch : l) commas += ch == ','; CHECK(commas == 17); CHECK(l.find(",72,1") != std::string::npos); }
        say("LIVE 0\n"); say("BYE\n"); cl->setTunnelSink(nullptr);
        ui::goto_tab(ui::TAB_HOME); step(300);
    }

    if (full) {
        printf("[19b] RP2040 I/O expander: status, buttons, pot calibration, channel / trim / teach, lost cable -> failsafe\n");
        const WireTrimBtns tb0 = model.tbtn; const WireTrims tr0 = model.trims;
        sim_iox_present(false); step(400);
        ui::goto_tab(ui::TAB_SYSTEM); step(100); tap_obj(ui::dbg_pio_button()); step(300); CHECK(ui::pio_is_open());
        auto state = [&] { return lv_label_get_text(ui::pio_dbg_iox_state()); };
        printf("    no expander: '%s'\n", state()); CHECK(model.fast.iox == 1 && strstr(state(), "Not found"));
        sim_iox_present(true); sim_iox_pot(26, 20000); sim_iox_button(3, true); sim_iox_button(15, true); step(300);
        choose("Exp GP26 function", 1); step(400);
        printf("    connected: '%s', '%s', GP26 '%s'\n", state(), lv_label_get_text(ui::pio_dbg_iox_btns()), lv_label_get_text(ui::pio_dbg_live(11)));
        CHECK(model.fast.iox == 2 && !strcmp(state(), "Connected") && model.fast.pio_raw[11] == 20000 && model.pio[11].func == PF_AXIS);
        CHECK(!strcmp(lv_label_get_text(ui::pio_dbg_iox_btns()), "Pressed: GP3, GP15"));
        lv_obj_scroll_to_view_recursive(ui::pio_dbg_live(11), LV_ANIM_OFF); step(50); snap("51b_pio_expander");
        sim_iox_button(3, false); sim_iox_button(15, false);
        { lv_obj_t* e = ui::pio_dbg_btn("edit", 11); CHECK(e); if (e) tap_obj(e); step(300); }
        if (lv_obj_t* cb = ui::pio_dbg_btn("calstart", 0)) {
            tap_obj(cb); step(100); for (int v : { 15000, 500, 9000, 32000, 20000 }) { sim_iox_pot(26, v); step(120); }
            tap_obj(ui::pio_dbg_btn("calnext", 0)); step(100); sim_iox_pot(26, 16000); step(200); tap_obj(ui::pio_dbg_btn("calnext", 0)); step(400);
        }
        printf("    GP26 calibration: %d / %d / %d\n", model.pio[11].min, model.pio[11].center, model.pio[11].max);
        CHECK(model.pio[11].min == 500 && model.pio[11].center == 16000 && model.pio[11].max == 32000);
        tap_obj(ui::pio_dbg_back()); step(300); tap_obj(ui::pio_dbg_back()); step(300);
        // CH12 = Exp GP26 (from the menu), CH13 = Exp GP15
        ui::goto_tab(ui::TAB_CHANNELS); step(100); tap_obj(ui::dbg_channel_row(11)); step(300);
        tap_obj(ui::dbg_edit_btn(6)); step(400); if (ui::mixes_dbg_add()) tap_obj(ui::mixes_dbg_add()); step(400);
        choose_src("Mix source", LSO_PAXIS, 11); step(300);
        tap_obj(ui::mixes_dbg_back()); step(200); tap_obj(ui::mixes_dbg_back()); step(200);
        int ka = mix_to(11); CHECK(ka >= 0 && model.mixl[ka].src_type == LSO_PAXIS && model.mixl[ka].src_idx == 11);
        int kb = free_mix(); cl->setMixLine((uint8_t)kb, WireMixLine{ 12, LSO_PBTN, 20, 100, 0, { CURVE_DIFF, 0 }, 0, 0, 0, MLTPX_ADD, 0, 0, 0, 0 }); step(300);
        CHECK(model.prof.panel_io == 1);
        sim_iox_pot(26, 32000); step(200); int hi = pct_of(model.fast.ch[11]); sim_iox_pot(26, 500); step(200); int lo = pct_of(model.fast.ch[11]);
        int b0 = pct_of(model.fast.ch[12]); sim_iox_button(15, true); step(100); int b1 = pct_of(model.fast.ch[12]); sim_iox_button(15, false); step(100);
        printf("    CH12 from GP26: %d%% .. %d%%, CH13 from GP15: %d%% -> %d%%\n", lo, hi, b0, b1); CHECK(hi >= 98 && lo <= -98 && b0 <= -98 && b1 >= 98);
        // T2 up = Exp GP2 (the first after the screen buttons and the board's pins)
        ui::goto_tab(ui::TAB_SYSTEM); step(100); tap_obj(ui::dbg_controls_button()); step(400); tap_obj(ui::controls_dbg_trim(1)); step(300);
        { lv_obj_t* it = ui::choice_dbg_item(2); CHECK(it); if (it) tap_obj(it); step(400); }
        { lv_obj_t* it = ui::choice_dbg_item(LINK_MAX_VIRT + ui::pio_src_pos(false, 7)); CHECK(it); if (it) { lv_obj_scroll_to_view_recursive(it, LV_ANIM_OFF); step(30); snap("51c_trim_expander"); tap_obj(it); } step(400); }
        CHECK(model.tbtn.up[1] == LINK_TRIM_PANEL0 + 7);
        int t0 = model.trims.v[1]; sim_iox_button(2, true); step(100); sim_iox_button(2, false); step(400);
        printf("    T2 with GP2: %d -> %d\n", t0, model.trims.v[1]); CHECK(model.trims.v[1] == t0 + model.trims.step);
        // the teaching wizard recognises it
        tap_obj(ui::controls_dbg_teach()); step(300); sim_iox_button(5, true); step(200); sim_iox_button(5, false); step(300);
        CHECK(ui::controls_dbg_step() == 2 && ui::textkb_is_open());
        { lv_obj_t* clr = ui::textkb_dbg_key("CLR"); if (clr) tap_obj(clr); } kb_type("horn"); { lv_obj_t* ok = ui::textkb_dbg_key("OK"); if (ok) tap_obj(ok); } step(400);
        if (ui::dialog_is_open()) { tap_obj(ui::dbg_dialog_cancel()); step(400); }
        int ci = -1; for (int i = 0; i < CTL_MAX; i++) if (model.ctl[i].type == LSO_PBTN && model.ctl[i].idx == 10) ci = i;
        printf("    taught GP5: control %d '%.10s'\n", ci, ci >= 0 ? model.ctl[ci].name : ""); CHECK(ci >= 0 && !strncmp(model.ctl[ci].name, "horn", 4));
        tap_obj(ui::controls_dbg_back()); step(300);
        // unplugged cable: holds for 250 ms, then failsafe (the held channel does not jump to the middle), recovers when plugged back
        const WireOutput o0 = model.out[11]; { WireOutput o = o0; o.fs_mode = 0; cl->setOutput(11, o); }
        sim_iox_pot(26, 32000); step(300); int before = pct_of(model.fast.ch[11]);
        CHECK(!model.flag(LF_FAILSAFE)); sim_iox_present(false); step(150); CHECK(!model.flag(LF_FAILSAFE));
        step(800); int held = pct_of(model.fast.ch[11]); printf("    cable out: failsafe %d, CH12 %d%% (was %d%%)\n", model.flag(LF_FAILSAFE), held, before);
        CHECK(model.flag(LF_FAILSAFE) && held == before && model.fast.iox == 1);
        { WireOutput o = o0; o.fs_mode = 1; o.fs_value = -100; cl->setOutput(11, o); } step(400); CHECK(pct_of(model.fast.ch[11]) <= -98);
        sim_iox_present(true); sim_iox_pot(26, 16000); step(800); CHECK(!model.flag(LF_FAILSAFE) && abs(pct_of(model.fast.ch[11])) <= 2);
        // if the model does not use it, its absence is not an error
        cl->setMixLine((uint8_t)ka, WireMixLine{}); cl->setMixLine((uint8_t)kb, WireMixLine{}); step(300);
        sim_iox_present(false); step(800); CHECK(!model.flag(LF_FAILSAFE)); sim_iox_present(true); step(100);
        // web editor
        struct Sink : TunnelSink { std::string got; void onTunnel(const uint8_t* d, uint8_t n) override { got.append((const char*)d, n); } } sink; cl->setTunnelSink(&sink);
        auto say = [&](const char* t) { cl->tunnelSend((const uint8_t*)t, strlen(t)); step(400); };
        say("HELLO\n"); sink.got.clear(); say("GET\n"); step(300);
        CHECK(sink.got.find("pin.11=26,2,0,500,16000,32000,0,3") != std::string::npos && sink.got.find("pin.14=29,0,0,800,16380,31960,0,3") != std::string::npos);
        sim_iox_button(15, true); step(50); sink.got.clear(); say("LIVE 1\n");
        CHECK(sink.got.find(",1048576,") != std::string::npos);                        // LP: button 20
        say("LIVE 0\n"); say("BYE\n"); cl->setTunnelSink(nullptr); sim_iox_button(15, false);
        // back
        cl->setOutput(11, o0); if (ci >= 0) cl->setControl((uint8_t)ci, WireControl{}); cl->setTrimBtns(tb0); cl->setTrims(tr0);
        { WirePanelPin w = model.pio[11]; w.func = PF_OFF; cl->setPanelPin(11, w); } sim_iox_present(false); step(500);
        ui::goto_tab(ui::TAB_HOME); step(300);
    }

    if (full) {
        printf("[19c] CRSF: exact frame rate from the module (150 / 500 Hz), settings saved in the background\n");
        auto rate = [&](uint32_t us, int want) {
            sim_elrs_sync(us); step(300); uint32_t f0 = sim_elrs_rc_frames(); step(2000); int n = (int)(sim_elrs_rc_frames() - f0);
            printf("    %u us: interval %u us, %d frames in 2 s\n", us, g_crsf.rcIntervalUs(), n);
            CHECK(g_crsf.rcIntervalUs() == us && n <= want + 2 && n >= want * 93 / 100);     // slightly fewer because of the question-answer pauses
        };
        rate(6666, 300); rate(2000, 1000); rate(4000, 500);
        sim_elrs_sync(500); step(50); CHECK(g_crsf.rcIntervalUs() == 4000);                 // absurd value: the previous one stays
        // saving a trim: the engine loop does not write, yet the new value gets into the file
        auto onDisk = [] { static AppConfig c; FILE* f = fopen("anytx_sim_fs/settings.bin", "rb"); if (!f) return -9999; size_t n = fread(&c, 1, sizeof c, f); fclose(f); return n == sizeof c ? (int)c.md.trims.v[1] : -9998; };
        const WireTrims tr0 = model.trims; WireTrims tr = tr0; tr.v[1] = 77; const uint32_t n0 = sim_async_saves;
        cl->setTrims(tr); step(3000);
        printf("    trim 77 on disk: %d, background saves %u\n", onDisk(), sim_async_saves - n0);
        CHECK(onDisk() == 77 && sim_async_saves > n0);
        cl->setTrims(tr0); step(3000); CHECK(onDisk() == tr0.v[1]);

        printf("[19d] slow SD card (60 ms per file operation): RC frames keep going during save, new / load / delete model, library list\n");
        sim_fs_ms = 60; sim_fs_wiggle = true; step(50);
        // 20 ms: after a question to the module (ping, Model ID) 15 ms belong to the answer, no RC frame goes out then even without a file operation
        // live: the frames sent follow the moving sticks; hold (changing radios): the last values are sent
        auto op = [&](const char* what, bool live, auto fn) {
            const uint32_t c0 = sim_fs_calls, l0 = sim_fs_live, t0 = sim_ms; sim_elrs_rc_gap(); fn(); step(1500);
            const uint32_t gap = sim_elrs_rc_gap(), calls = sim_fs_calls - c0, moved = sim_fs_live - l0;
            printf("    %-14s %2u file operations, %4u ms, longest RC gap %u ms, %u changed frames meanwhile\n", what, calls, (unsigned)(sim_ms - t0), gap, moved);
            CHECK(calls > 0 && gap <= 20); if (live) CHECK(moved > calls * 5); else CHECK(moved == 0);
        };
        const uint16_t r0 = model.slow.radio, m0 = model.slow.model;
        op("save", true, [] { cl->commit(true); });
        op("new model", true, [] { lib_cmd(LIB_NEW_MODEL, 0, 0, 1, "SLOW"); });
        const uint16_t m1 = model.slow.model; CHECK(m1 && m1 != m0);
        op("load radio", false, [&] { lib_cmd(LIB_LOAD_RADIO, r0, 0); });
        op("load model", false, [&] { lib_cmd(LIB_LOAD_MODEL, r0, m0); });
        CHECK(model.slow.model == m0 && model.slow.radio == r0);
        op("delete model", true, [&] { lib_cmd(LIB_DEL_MODEL, r0, m1); });
        sim_fs_ms = 0; sim_fs_wiggle = false; for (int a = 0; a < 4; a++) sim_pad_axis(a, 0);
        step(500);
    }

    {
        printf("[20] menu transitions: glitch scan frames, redraw cost, title decode, switch off\n");
        ui::goto_tab(ui::TAB_HOME); step(400);
        // cost: after the first frame of the transition (drawing the new page completely) how much is redrawn per frame,
        // compared with the same time without the effect (the Model tab is static)
        ui::goto_tab(ui::TAB_MODEL); step(400);
        ui::fx_enable(false); ui::goto_tab(ui::TAB_SYSTEM); step(20); g_flushPx = 0; step(190); uint64_t base = g_flushPx;
        ui::fx_enable(true);  ui::goto_tab(ui::TAB_MODEL); step(400);
        uint32_t f0 = ui::fx_dbg_frames();
        ui::goto_tab(ui::TAB_SYSTEM); step(12); CHECK(ui::fx_busy()); g_flushPx = 0;
        snap("60_fx_tab_a"); step(25); snap("60_fx_tab_b");
        step(153); uint64_t fxpx = g_flushPx; step(200); CHECK(!ui::fx_busy());
        uint32_t nf = ui::fx_dbg_frames() - f0;
        double per = (double)(fxpx > base ? fxpx - base : 0) / (nf ? nf : 1) / ((double)SCR_W * SCR_H);
        printf("    tab switch: %u effect frames, extra redraw %.1f%% of the screen per frame (baseline %.1f%% in total)\n", nf, per * 100.0, base / 3840.0);
        CHECK(nf >= 6 && nf <= 16); CHECK(per < 0.25);
        // entering (channel) and back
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
        if (getenv("ANYTX_FX_FRAMES") && full) {            // frames for a demo animation (tools: sim/fx_gif.py)
            int fn = 0;
            auto rec = [&](int ms) { for (int t = 0; t < ms; t += 20) { step(20); char p[64]; snprintf(p, sizeof p, "shots/fxf_%03d.raw", fn++); FILE* f = fopen(p, "wb"); fwrite(g_fb, 2, SCR_W * SCR_H, f); fclose(f); } };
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
        // switched off: no effect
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
        // the first connection is "telemetry connected", not "recovered"
        int iConn = -1, iOk = -1; for (int i = 0; i < (int)sink.hist.size(); i++) { if (sink.hist[i] == ETX_TELEM_CONN && iConn < 0) iConn = i; if (sink.hist[i] == ETX_TELEM_OK && iOk < 0) iOk = i; }
        printf("    first link-up sound: %s (index %d), 'recovered' first at %d\n", file(iConn >= 0 ? sink.hist[iConn] : 0), iConn, iOk);
        CHECK(iConn >= 0 && (iOk < 0 || iOk > iConn)); CHECK(sink.hist.size() && sink.hist[0] == ETX_HELLO);
        // 4 count-down timers (2 s), each run by its own always active "Run timer" SF
        WireTimer wt{ 1, 0, 2, 0 };
        for (int i = 0; i < 4; i++) cl->setTimer(i, wt);
        for (int i = 0; i < 4; i++) { WireSF f{}; f.type = SF_TIMER_RUN; f.trig_type = SRC_NONE; f.fire_active = 0; f.timer_idx = (uint8_t)i; cl->setSF(8 + i, f); }
        step(200); size_t h0 = sink.hist.size(); step(3200);
        std::vector<uint16_t> got(sink.hist.begin() + h0, sink.hist.end());
        printf("    timers elapsed:"); for (uint16_t t : got) printf(" %u(%s)", t, file(t)); printf("\n");
        auto has = [&](uint16_t t) { for (uint16_t x : got) if (x == t) return true; return false; };
        CHECK(has(ETX_TIMER1_OVER) && has(ETX_TIMER2_OVER) && has(ETX_TIMER3_OVER) && has(ETX_WARNING));
        // "Reset timer 2" SF on the panel's IO28 button -> "timer 2 reset"
        { WirePanelPin w = model.pio[0]; w.func = PF_BUTTON; w.invert = 0; cl->setPanelPin(0, w); sim_pio_set(pgpio(0), 1); }
        CHECK(model.prof.panel_io == 1);
        { WireSF f{}; f.type = SF_TIMER_RESET; f.trig_type = SRC_PBTN; f.trig_index = 0; f.fire_active = 1; f.timer_idx = 1; cl->setSF(7, f); }
        step(300); h0 = sink.hist.size(); sim_pio_set(pgpio(0), 0); step(300);
        sim_pio_set(pgpio(0), 1); step(200);
        bool rs = false; for (size_t i = h0; i < sink.hist.size(); i++) rs |= sink.hist[i] == ETX_TIMER2_RESET;
        printf("    reset timer 2: %s\n", rs ? file(ETX_TIMER2_RESET) : "(nothing)"); CHECK(!has_pin(0) || rs);
        // "timer over" replaced with an own sound: that is played for every timer (we do not override it)
        { WireSound ws = model.sound; ws.event_track[SE_TIMER_OVER] = 1217; cl->setSound(ws); }
        for (int i = 0; i < 4; i++) { WireSF f{}; cl->setSF(8 + i, f); }
        { WireSF f{}; cl->setSF(7, f); }
        for (int i = 0; i < 2; i++) cl->setTimer(i, wt);
        for (int i = 0; i < 2; i++) { WireSF f{}; f.type = SF_TIMER_RUN; f.trig_type = SRC_NONE; f.fire_active = 0; f.timer_idx = (uint8_t)i; cl->setSF(8 + i, f); }
        step(200); h0 = sink.hist.size(); step(3200);
        int n1217 = 0; for (size_t i = h0; i < sink.hist.size(); i++) n1217 += sink.hist[i] == 1217;
        printf("    custom timer-over sound (%s) played %d times\n", file(1217), n1217); CHECK(n1217 == 2);
        // minute announcement: a count-down started from 61 s, after 1 s -> "1" + "minute"
        { WireSF f{}; cl->setSF(9, f); WireTimer m{ 1, 0, 61, 1 }; cl->setTimer(0, m); step(300); h0 = sink.hist.size(); step(1400);
          printf("    minute call:"); for (size_t i = h0; i < sink.hist.size(); i++) printf(" %s", file(sink.hist[i])); printf("\n");
          CHECK(sink.hist.size() >= h0 + 2 && sink.hist[h0] == SPOKEN_NUMBER_BASE + 1 && sink.hist[h0 + 1] == ETX_MINUTE);
          CHECK(!strcmp(file(SPOKEN_NUMBER_BASE + 1), "SYSTEM/0001.wav") && !strcmp(file(ETX_MINUTE), "SYSTEM/minute0.wav")); }
        // pictures: event sounds, sound picker with search
        ui::goto_tab(ui::TAB_SYSTEM); step(100); tap_obj(ui::dbg_sound_button()); step(400);
        tap_obj(ui::sound_dbg_events()); step(400); snap("70_sound_events_edgetx");
        { lv_obj_t* f = ui::dbg_find_field("Track: Startup"); CHECK(f); if (f) { tap_obj(f); step(400); snap("71_soundpick_edgetx");
            CHECK(ui::soundpick_is_open()); tap_obj(ui::soundpick_dbg_cancel()); step(300); } }
        tap_obj(ui::sound_dbg_back()); step(300); tap_obj(ui::sound_dbg_back()); step(300);
        // clean-up
        for (int i = 0; i < 2; i++) { WireSF f{}; cl->setSF(8 + i, f); }
        WireTimer off{ 0, 0, 0, 0 }; for (int i = 0; i < 4; i++) cl->setTimer(i, off);
        { WireSound ws = model.sound; ws.event_track[SE_TIMER_OVER] = ETX_TIMER1_OVER; cl->setSound(ws); }
        step(500);
    }

    if (full && !FORM_USB_SHARED) {
        printf("[21b] separate USB ports: no port switch in the menu, a saved PC setting does not take the controller away\n");
        ui::goto_tab(ui::TAB_SYSTEM); step(300);
        CHECK(lv_obj_has_flag(lv_obj_get_parent(ui::dbg_usb_port_hint()), LV_OBJ_FLAG_HIDDEN));
        sim_pad_plug(true); step(600); const int rb = sim_reboots();
        { WireGlobal g = model.global; g.usb_port = 1; cl->setGlobal(g); } cl->commit(true); step(3000); CHECK(sim_reboots() == rb);
        sim_engine_reboot(&g_pipe->eng); step(2500);
        printf("    usb_port %d saved, host %d, connected %d\n", model.global.usb_port, sim_usb_host(), model.flag(LF_CONNECTED));
        CHECK(model.global.usb_port == 1 && sim_usb_host() && model.slow.usb_run == 0 && model.flag(LF_CONNECTED));
        { WireGlobal g = model.global; g.usb_port = 0; cl->setGlobal(g); } step(500); cl->commit(true); step(800);
    }
    if (full) {
        printf("[21a] Input type: every kind from the menu, restart, back to the USB controller\n");
        auto reboot = [&] { sim_engine_reboot(&g_pipe->eng); step(2500); };
        cl->commit(true); step(800); const WireGlobal g0 = model.global; const int radio0 = model.slow.radio, model0 = model.slow.model;
        for (int t : { 1, 2, 3, 4, 0 }) {
            ui::goto_tab(ui::TAB_SYSTEM); step(300); int rb = sim_reboots();
            tap_obj(ui::dbg_devices_button()); step(500); CHECK(ui::profiles_dbg_mode() == ui::PROF_DEVICES && ui::profiles_dbg_level() == 0);
            if (t == 1) {      // cancelled: the old one comes back
                snap("79a_input_type"); choose("Input type", 3); step(300); tap_obj(ui::dbg_dialog_cancel()); step(400);
                CHECK(model.global.mode == 0 && sim_reboots() == rb && has_text(ui::dbg_find_field("Input type"), "USB controller"));
            }
            choose("Input type", t); step(300); CHECK(ui::dialog_is_open()); snap(t == 1 ? "79a_input_type_ask" : "79a_input_type_ask_back");
            tap_obj(ui::dbg_dialog_ok()); step(1500); CHECK(sim_reboots() > rb); reboot();
            printf("    type %d: saved %d, running %d, radio %d (was %d), model %d (was %d), reboots %d\n", t, model.global.mode, model.slow.mode, model.slow.radio, radio0, model.slow.model, model0, sim_reboots() - rb);
            CHECK(model.global.mode == t && model.slow.mode == t && model.slow.radio == radio0 && model.slow.model == model0);
            { WireGlobal a = model.global; a.mode = g0.mode; CHECK(!memcmp(&a, &g0, sizeof a)); }      // nothing else changes
        }
    }
    if (full && FORM_USB_SHARED) {
        printf("[21b] USB port: Input / PC from the menu, restart, BOOT button, safe mode, joystick conflict\n");
        auto hint = [] { return std::string(lv_label_get_text(ui::dbg_usb_port_hint())); };
        auto reboot = [&] { sim_engine_reboot(&g_pipe->eng); step(2500); };
        cl->commit(true); step(800);
        ui::goto_tab(ui::TAB_SYSTEM); step(300);
        CHECK(sim_usb_host() && model.slow.usb_run == 0 && model.global.usb_port == 0);
        sim_pad_plug(true); step(600); CHECK(model.flag(LF_CONNECTED));
        int rb = sim_reboots();
        choose("USB port", 1); step(300); snap("79_usb_port_ask"); tap_obj(ui::dbg_dialog_ok()); step(1500);
        CHECK(model.global.usb_port == 1 && sim_reboots() > rb);
        reboot(); ui::goto_tab(ui::TAB_SYSTEM); step(300); rb = sim_reboots(); step(1000);
        printf("    PC: '%s', host %d\n", hint().c_str(), sim_usb_host());
        CHECK(!sim_usb_host() && model.slow.usb_run == 1 && model.global.usb_port == 1 && !model.flag(LF_CONNECTED));
        CHECK(hint() == "PC: USB controllers are off"); CHECK(sim_reboots() == rb);      // no restart loop
        lv_obj_scroll_to_view_recursive(ui::dbg_usb_port_hint(), LV_ANIM_OFF); step(200); snap("79_usb_port_pc");
        choose("USB port", 0); step(300); tap_obj(ui::dbg_dialog_ok()); step(1500); CHECK(sim_reboots() > rb);
        sim_boot_button(true); reboot(); sim_boot_button(false); rb = sim_reboots(); step(1000);
        printf("    BOOT held: '%s'\n", hint().c_str());
        CHECK(!sim_usb_host() && model.global.usb_port == 0 && hint() == "PC: BOOT was held" && sim_reboots() == rb);
        reboot(); CHECK(sim_usb_host() && model.slow.usb_run == 0 && model.flag(LF_CONNECTED));
        cl->command(CMD_REBOOT_SAFE, 0); step(1500); reboot();
        printf("    safe mode: '%s', host %d\n", hint().c_str(), sim_usb_host());
        CHECK(!sim_usb_host() && hint() == "PC: safe mode"); reboot(); CHECK(sim_usb_host());
        // joystick output: the port belongs to the PC, the Input choice is saved but does not restart
        { WireGlobal g = model.global; g.out_mode = 2; cl->setGlobal(g); } step(1500); reboot(); rb = sim_reboots();
        printf("    joystick: '%s', host %d\n", hint().c_str(), sim_usb_host());
        CHECK(!sim_usb_host() && sim_joy_started() && hint() == "PC: USB joystick");
        choose("USB port", 1); step(1200); CHECK(model.global.usb_port == 1 && sim_reboots() == rb);
        choose("USB port", 0); step(1200); CHECK(model.global.usb_port == 0 && sim_reboots() == rb);
        { WireGlobal g = model.global; g.out_mode = 0; cl->setGlobal(g); } step(1500); reboot();
        CHECK(sim_usb_host() && !sim_joy_started() && model.flag(LF_CONNECTED));
    }

    if (full) {
        printf("[22] USB joystick output: choose it, restart, PC enumerates, channels -> HID report\n");
        ui::goto_tab(ui::TAB_SYSTEM); step(100); tap_obj(ui::dbg_output_button()); step(400);
        cl->commit(true); step(800);                       // the profile (including enabling panel I/O) is saved: still in effect after a restart
        int rb0 = sim_reboots();
        choose("Output type", 2); step(300); tap_obj(ui::dbg_dialog_ok()); step(1500);
        printf("    out_mode %d, reboot requested %d\n", model.global.out_mode, sim_reboots() - rb0);
        CHECK(model.global.out_mode == 2 && sim_reboots() > rb0);
        sim_engine_reboot(&g_pipe->eng); step(2500);
        CHECK(sim_joy_started()); CHECK(!model.flag(LF_MODULE));
        // the throttle would come from the missing USB controller: we cannot know whether it is at rest -> stays held. From a panel pot (CH7) it can be released though.
        CHECK(!model.flag(LF_CONNECTED) && model.prof.panel_io && model.flag(LF_THR_WARN));
        sim_pio_set(pgpio(3), 3800); { WireGlobal g = model.global; g.thr_ch = 6; cl->setGlobal(g); } step(600); CHECK(model.flag(LF_THR_WARN));
        sim_pio_set(pgpio(3), 100); step(600); CHECK(!model.flag(LF_THR_WARN));
        printf("    before plugging in: pill '%s'\n", lv_label_get_text(ui::dbg_status_pill()));
        CHECK(!strcmp(lv_label_get_text(ui::dbg_status_pill()), "NO PC (USB)"));
        sim_joy_plug(true); step(800);
        CHECK(model.flag(LF_MODULE));
        tap_obj(ui::output_dbg_back()); step(300); tap_obj(ui::dbg_output_button()); step(400);
        printf("    plugged in: '%s'\n", lv_label_get_text(ui::output_dbg_status()));
        CHECK(strstr(lv_label_get_text(ui::output_dbg_status()), "PC connected") != nullptr);
        CHECK(ui::output_dbg_visible("Axes") && !ui::output_dbg_visible("Wiring") && !ui::output_dbg_visible("PPM channels"));
        snap("80_output_joystick");
        // CH7 = IO49 potentiometer, CH11 = ADS A1 (from the earlier steps)
        sim_pio_set(pgpio(3), 3800); sim_ads_set(1, 26000); step(400);
        JoyReport want; joyFromChannels(model.fast.ch, want); const JoyReport& got = sim_joy_report();
        printf("    CH7 %d%% -> Slider %d, CH11 %d%% -> buttons %08X\n", pct_of(model.fast.ch[6]), got.axis[6], pct_of(model.fast.ch[10]), got.buttons);
        CHECK(!memcmp(&want, &got, sizeof want)); CHECK(got.axis[6] > 32000); CHECK(got.buttons & (1u << 2));
        sim_ads_set(1, 500); step(400);
        printf("    CH11 low -> buttons %08X\n", sim_joy_report().buttons);
        CHECK((sim_joy_report().buttons & (1u << 10)) && !(sim_joy_report().buttons & (1u << 2)));
        sim_pio_set(pgpio(3), 300); step(400); CHECK(sim_joy_report().axis[6] < -32000);
        CHECK(sim_joy_reports() > 3);
        sim_joy_plug(false); step(800); CHECK(!model.flag(LF_MODULE));
        // back to CRSF
        { WireGlobal g = model.global; g.out_mode = 0; cl->setGlobal(g); } step(1500);
        sim_engine_reboot(&g_pipe->eng); step(2500);
        CHECK(model.global.out_mode == 0);
        printf("    back to CRSF: module %d\n", model.flag(LF_MODULE));
        tap_obj(ui::output_dbg_back()); step(300);
    }

    if (full) {
        printf("[23] output per model: a joystick model restarts, the same output does not, re-plugging keeps the model\n");
        auto active = [&]() { char n[LINK_PROFILE_NAME + 1] = {}; memcpy(n, model.slow.prof_name, LINK_PROFILE_NAME); return std::string(n); };
        printf("    start: '%s' running %s, device default %s\n", active().c_str(), ui::out_name(model.slow.out_mode), ui::out_name(model.global.out_mode));
        CHECK(model.slow.out_mode == 0 && model.global.out_mode == 0);
        uint16_t qm = model.slow.model;
        // 1. output of the active model = USB joystick -> confirmation, restart, then the joystick runs, the default CRSF stays
        int rb = sim_reboots();
        ui::goto_tab(ui::TAB_MODEL); step(300); tap_obj(ui::dbg_sub_btn(9)); step(300);
        choose("Profile output", 3); step(300); CHECK(sim_reboots() == rb); CHECK(ui::dbg_dialog_ok()); if (ui::dbg_dialog_ok()) tap_obj(ui::dbg_dialog_ok()); step(1500);
        CHECK(sim_reboots() > rb);                         // (on the host the "reboot" returns, so it may repeat)
        sim_engine_reboot(&g_pipe->eng); step(2500);
        printf("    after restart: '%s' running %s, default %s, out_sel %d\n", active().c_str(), ui::out_name(model.slow.out_mode), ui::out_name(model.global.out_mode), model.prof.out_sel);
        CHECK(model.slow.out_mode == 2 && model.global.out_mode == 0 && model.prof.out_sel == 3 && model.slow.model == qm && model.slow.radio == 2);
        CHECK(!strcmp(lv_label_get_text(ui::dbg_status_pill()), "NO PC (USB)"));
        { WireGlobal g = model.global; g.thr_ch = 2; cl->setGlobal(g); } step(300);
        // 2. loading a device-default (CRSF) model from the list: restart with CRSF
        ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_profiles_button()); step(800);
        int plane = -1; for (int i = 0; i < model.lib_n[LIB_MODELS]; i++) if (strstr(model.lib[LIB_MODELS][i].name, "PLANE")) plane = i;
        CHECK(plane >= 0);
        if (plane >= 0) {
            tap_obj(ui::profiles_dbg_model(plane)); step(400); snap("81_profile_load_restart");
            rb = sim_reboots(); tap_obj(ui::profiles_dbg_load_model()); step(300); tap_obj(ui::dbg_dialog_ok()); step(1500);
            CHECK(sim_reboots() > rb);
            sim_engine_reboot(&g_pipe->eng); step(2500);
            printf("    loaded '%s': running %s\n", active().c_str(), ui::out_name(model.slow.out_mode));
            CHECK(active().find("PLANE") != std::string::npos && model.slow.out_mode == 0);
        }
        uint16_t pm = model.slow.model;
        // 3. the same output: no restart (PLANE becomes explicitly CRSF, a new "CAR" model from it, there and back)
        rb = sim_reboots();
        ui::profiles_close(); ui::goto_tab(ui::TAB_MODEL); step(300); tap_obj(ui::dbg_sub_btn(9)); step(300);
        choose("Profile output", 1); step(500); CHECK(ui::dbg_dialog_ok() == nullptr);
        CHECK(model.prof.out_sel == 1 && sim_reboots() == rb);
        printf("    Model settings row: %s\n", lv_label_get_text(ui::dbg_model_set_hint()));
        CHECK(!strcmp(lv_label_get_text(ui::dbg_model_set_hint()), "CRSF (ELRS)") || strstr(lv_label_get_text(ui::dbg_model_set_hint()), "CRSF (ELRS),") != nullptr);
        tap_obj(ui::dbg_sub_back()); step(300);
        cl->commit(true); step(800);
        lib_cmd(LIB_NEW_MODEL, 2, 0, 1, "CAR"); step(2000);
        std::string car = active(); uint16_t cm = model.slow.model;
        lib_cmd(LIB_LOAD_MODEL, 2, pm); step(1500);
        printf("    '%s' -> '%s' (both CRSF): restarts %d\n", car.c_str(), active().c_str(), sim_reboots() - rb);
        CHECK(car == "CAR" && active().find("PLANE") != std::string::npos && sim_reboots() == rb);
        lib_cmd(LIB_LOAD_MODEL, 2, cm); step(1500);
        CHECK(active() == car && sim_reboots() == rb);
        // 4. unplugging / plugging in the controller: the radio bound to it is already active, the model stays
        sim_pad_plug(false); step(1500); sim_pad_plug(true); step(2500);
        printf("    after re-plugging the controller: '%s'\n", active().c_str());
        CHECK(active() == car && sim_reboots() == rb);
        // the list shows the output of the models
        cl->requestLib(LIB_MODELS, 2, 0); step(600);
        bool seen = false; for (int i = 0; i < model.lib_n[LIB_MODELS]; i++) if (model.lib[LIB_MODELS][i].id == qm) seen = model.lib[LIB_MODELS][i].out_sel == 3;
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
        char id[16]; snprintf(id, sizeof id, "%04X %04X", model.slow.radio, model.slow.model);
        int pages0 = ui::home_dbg_pages();
        std::string before = hget(id);
        printf("    active %s: %d page(s), own layout: %s\n", id, pages0, before == "none" ? "no (uses the default)" : "yes");
        CHECK(!before.empty());
        // restore: 3-page layout, with big buttons on the second page
        HomeLayout L; L.pages = 3; L.w[1][0] = HW_VIRT_BIG; L.wcount[1][0] = 4; L.w[2][0] = HW_TIMER; snprintf(L.virt_name[0], HOME_VIRT_NAME, "HORN"); home_sanitize(L);
        std::string hx = hexof(&L, sizeof L);
        say(std::string("HBEGIN ") + id + "\n"); CHECK(sink.got.find("OK") != std::string::npos);
        for (size_t i = 0; i < hx.size(); i += 128) { say("HDATA " + hx.substr(i, 128) + "\n"); CHECK(sink.got.find("OK") != std::string::npos); }
        say("HEND\n"); CHECK(sink.got.find("OK") != std::string::npos); step(600);
        printf("    after restore: %d page(s) on the panel, page 2 widget %d\n", ui::home_dbg_pages(), ui::home_dbg_widget_type(1, 0));
        CHECK(ui::home_dbg_pages() == 3 && ui::home_dbg_widget_type(1, 0) == HW_VIRT_4U);
        CHECK(hget(id) == hx);                                                     // the backup gives back the same
        snap("90_home_restored");
        // bad data: rejected, the panel keeps its state
        say(std::string("HBEGIN ") + id + "\n"); say("HDATA A7ZZ\n"); CHECK(sink.got.find("ERR") != std::string::npos);
        say("HEND\n"); CHECK(sink.got.find("ERR") != std::string::npos); step(300); CHECK(ui::home_dbg_pages() == 3);
        // no own layout in the backup: deleted, the profile uses the default
        say(std::string("HDEL ") + id + "\n"); CHECK(sink.got.find("OK") != std::string::npos); step(600);
        CHECK(hget(id) == "none");
        printf("    after HDEL: %d page(s) (default layout)\n", ui::home_dbg_pages());
        CHECK(ui::home_dbg_pages() != 3 || before != "none");
        // restoring the original (if it had its own)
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
        const char* a1 = "AUTH ABCD2345\nHELLO\n"; br.onData(7, (const uint8_t*)a1, strlen(a1), t);   // like the web page: waits for an answer
        pump("AnyTxCompanion");
        const char* a1b = "UGET\n"; br.onData(7, (const uint8_t*)a1b, strlen(a1b), t);
        pump("u.fx=");
        printf("    reply: %s", port.got.c_str());
        CHECK(port.got.find("OK AUTH") != std::string::npos && port.got.find("AnyTxCompanion") != std::string::npos);
        CHECK(port.got.find("u.bright=61\n") != std::string::npos && port.got.find("ERR") == std::string::npos);
        port.got.clear();
        const char* a2 = "USET u.bright=33\r\nPI"; br.onData(7, (const uint8_t*)a2, strlen(a2), t);   // the line may arrive in pieces
        const char* a3 = "NG\n"; br.onData(7, (const uint8_t*)a3, strlen(a3), t);
        pump("OK\nOK"); for (int i = 0; i < 40; i++) { br.poll(t += 5); step(5); }
        printf("    USET + PING: '%s'\n", port.got.c_str());
        CHECK(pp.brightness == 33); CHECK(port.got.find("ERR") == std::string::npos);
        size_t k = 0, oks = 0; while ((k = port.got.find("OK", k)) != std::string::npos) { oks++; k += 2; } CHECK(oks == 2);   // USET from the panel, PING from the engine
        port.got.clear();
        const char* a4 = "USET u.theme=9\nUNKNOWN\n"; br.onData(7, (const uint8_t*)a4, strlen(a4), t); pump("unknown command");
        CHECK(port.got.find("ERR bad key or value") != std::string::npos && port.got.find("ERR unknown command") != std::string::npos);
        // the servo and alarm keys for the web editor: GET / SET, invalid ones rejected
        port.got.clear();
        const char* a5 = "GET\n"; br.onData(7, (const uint8_t*)a5, strlen(a5), t); pump("\nOK\n");
        CHECK(port.got.find("out.0=0,-100,100,0,0,0,0\n") != std::string::npos && port.got.find("ta.3=0,0,0,0\n") != std::string::npos);
        port.got.clear();
        const char* a6 = "SET out.2=0,-80,90,-25,0,0,0\nSET ta.1=1,0,110,5\nSET ta.2=18,0,0,0\nSET out.3=0,50,40,0,0,0,0\nSET ta.0=4,0,150,0\nAPPLY\n";
        for (const char* q = a6; *q; ) { const char* e = strchr(q, '\n'); size_t before = port.got.size(); br.onData(7, (const uint8_t*)q, e - q + 1, t); q = e + 1;
            for (int i = 0; i < 200 && port.got.size() == before; i++) { br.poll(t += 5); step(5); } }
        for (int i = 0; i < 60; i++) { br.poll(t += 5); step(5); }
        printf("    servo/alarm SET: '%s'\n", port.got.c_str());
        size_t errs = 0; k = 0; while ((k = port.got.find("ERR", k)) != std::string::npos) { errs++; k += 3; }
        CHECK(errs == 2);                                                      // text sensor, 150 % (the end point clipped to its range)
        CHECK(model.out[2].min == -80 && model.out[2].max == 90 && model.out[2].subtrim == -25);
        CHECK(model.talarm[1].sensor == TS_VOLT && model.talarm[1].value == 110 && model.talarm[1].track == 5 && model.talarm[2].sensor == 0);
        CHECK(model.out[3].min == 0 && model.out[3].max == 40);
        port.got.clear();
        const char* a7 = "SET out.2=0,-100,100,0,0,0,0\nSET out.3=0,-100,100,0,0,0,0\nSET ta.1=0,0,0,0\nAPPLY\n";
        for (const char* q = a7; *q; ) { const char* e = strchr(q, '\n'); size_t before = port.got.size(); br.onData(7, (const uint8_t*)q, e - q + 1, t); q = e + 1;
            for (int i = 0; i < 200 && port.got.size() == before; i++) { br.poll(t += 5); step(5); } }
        for (int i = 0; i < 60; i++) { br.poll(t += 5); step(5); }
        CHECK(model.out[2].min == -100 && model.out[3].max == 100 && model.talarm[1].sensor == 0);
        // logic switch and mix line for the web editor
        port.got.clear();
        int fx = free_mix();
        char a8[320]; snprintf(a8, sizeof a8, "SET ls.4=2,9,1,0,0,0,2,3,105,0,10,0\nSET mx.%d=7,3,0,50,-10,0,0,8,4,1,0,0,0,0,0\nSET ls.5=1,2,0,0,0,0,0,0,50,0,0,0\nSET mx.%d=20,1,0,50,0,0,0,0,0,0,0,0,0,0,0\nAPPLY\n", fx, fx + 1);
        for (const char* q = a8; *q; ) { const char* e = strchr(q, '\n'); size_t before = port.got.size(); br.onData(7, (const uint8_t*)q, e - q + 1, t); q = e + 1;
            for (int i = 0; i < 200 && port.got.size() == before; i++) { br.poll(t += 5); step(5); } }
        for (int i = 0; i < 60; i++) { br.poll(t += 5); step(5); }
        { size_t e2 = 0, kk = 0; while ((kk = port.got.find("ERR", kk)) != std::string::npos) { e2++; kk += 3; } CHECK(e2 == 2); }   // button instead of analog, channel 20
        CHECK(model.ls[4].func == LS_A_LT_X && model.ls[4].a_type == LSO_TELEM && model.ls[4].x == 105 && model.ls[4].and_type == LSO_BUTTON && model.ls[4].delay == 10);
        CHECK(model.mixl[fx].dest == 7 && model.mixl[fx].src_type == LSO_CHANNEL && model.mixl[fx].offset == -10 && model.mixl[fx].sw_type == LSO_LOGIC && model.mixl[fx].flags == 1);
        port.got.clear();
        { const char* g8 = "GET\n"; br.onData(7, (const uint8_t*)g8, strlen(g8), t); pump("\nOK\n"); }
        { char w[64]; snprintf(w, sizeof w, "mx.%d=7,3,0,50,-10,0,0,8,4,1,0,0,0,0,0\n", fx);
          CHECK(port.got.find("ls.4=2,9,1,0,0,0,2,3,105,0,10,0\n") != std::string::npos && port.got.find(w) != std::string::npos); }
        cl->setLogic(4, WireLogic{}); cl->setMixLine((uint8_t)fx, WireMixLine{}); step(300);
        br.onDisconnect(7); for (int i = 0; i < 20; i++) { br.poll(t += 5); step(5); }
        cl->setTunnelSink(nullptr);
    }

    if (full) {
        printf("[27] Model image widget: a chosen picture from the SD card next to the preset name\n");
        auto put = [](const char* path, const unsigned char* d, size_t n) { FILE* f = fopen(path, "wb"); if (f) { fwrite(d, 1, n, f); fclose(f); } };
        const char* dir = "anytx_sim_fs/images";
        if (system("rm -rf anytx_sim_fs/images/* anytx_sim_fs/images/.[!.]*")) {}
        auto fpath = [&](const char* n) { static char b[256]; snprintf(b, sizeof b, "%s/%s", dir, n); return b; };
        put(fpath("plane.png"), TEST_PNG, sizeof TEST_PNG);
        put(fpath("Car 1.JPG"), TEST_JPG, sizeof TEST_JPG);
        put(fpath("prog.jpg"), TEST_PJPG, sizeof TEST_PJPG);
        put(fpath("junk.png"), (const unsigned char*)"this is not a picture, honestly", 31);
        put(fpath("notes.txt"), (const unsigned char*)"x", 1);
        put(fpath(".hidden.png"), TEST_PNG, sizeof TEST_PNG);
        // the picker's list: only the pictures, in alphabetical order (case-insensitive), without hidden and other files
        static char names[16][ui::MODEL_IMAGE_NAME]; int nn = ui::model_image_list(dir, names, 16);
        printf("    images folder: %d pictures (%s, %s, %s, %s)\n", nn, nn > 0 ? names[0] : "", nn > 1 ? names[1] : "", nn > 2 ? names[2] : "", nn > 3 ? names[3] : "");
        CHECK(nn == 4 && !strcmp(names[0], "Car 1.JPG") && !strcmp(names[1], "junk.png") && !strcmp(names[2], "plane.png") && !strcmp(names[3], "prog.jpg"));
        // the widget to the start of page 1, without a picture
        HomeLayout& L = homeStore.layout();
        for (int i = HOME_MAX_WIDGETS - 1; i > 0; i--) { L.w[0][i] = L.w[0][i - 1]; L.wcount[0][i] = L.wcount[0][i - 1]; L.wstart[0][i] = L.wstart[0][i - 1]; }
        L.w[0][0] = HW_IMAGE; L.wcount[0][0] = 0; L.wstart[0][0] = 0;
        ui::goto_tab(ui::TAB_HOME); ui::home_rebuild(); ui::home_dbg_goto(0); step(400);
        CHECK(ui::home_dbg_widget_type(0, 0) == HW_IMAGE);
        int iw = 0, ih = 0; const char* ie = "";
        CHECK(!ui::home_dbg_image(&iw, &ih, &ie));
        CHECK(ui::home_dbg_image_hint() && strstr(lv_label_get_text(ui::home_dbg_image_hint()), "No picture") != nullptr);
        snap("91_model_image_none");
        // the picture belongs to the model: Model > Models > the model > Picture (the widget shows this)
        int pics = 4;                                                             // pictures in the folder
        auto pick = [&](int item) {
            ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_profiles_button()); step(1000);
            int act = -1; for (int k = 0; k < model.lib_n[LIB_MODELS]; k++) if (model.lib[LIB_MODELS][k].active) act = k;
            CHECK(act >= 0); if (act < 0) { ui::profiles_close(); return; }
            tap_obj(ui::profiles_dbg_model(act)); step(400); CHECK(ui::profiles_dbg_level() == 2 && ui::profiles_dbg_picture());
            CHECK(ui::choice_dbg_count(ui::profiles_dbg_picture()) >= pics + 1);  // "No picture" + the pictures
            choose("Model picture", item); step(600);
            if (item == 3) snap("91_model_picture");
            tap_obj(ui::profiles_dbg_back()); step(300); tap_obj(ui::profiles_dbg_back()); step(300);
            ui::goto_tab(ui::TAB_HOME); ui::home_dbg_goto(0); step(600);
        };
        // there is no picture picker in the widget's editor any more
        ui::goto_tab(ui::TAB_MODEL); step(100); if (ui::dbg_home_cfg_button()) tap_obj(ui::dbg_home_cfg_button()); step(300);
        { lv_obj_t* e = ui::homecfg_dbg_btn("edit", 0); if (e) tap_obj(e); step(300); CHECK(!ui::homecfg_dbg_btn("wedit", 0)); }
        ui::homecfg_close(); ui::goto_tab(ui::TAB_HOME); ui::home_dbg_goto(0); step(300);
        // 1) PNG (transparent background, 300x200 -> fitted into the box)
        pick(3);
        CHECK(!strcmp(model.slow.model_img, "plane.png"));
        bool ok = ui::home_dbg_image(&iw, &ih, &ie);
        printf("    PNG: %s, %dx%d %s\n", ok ? "loaded" : "FAILED", iw, ih, ie);
        CHECK(ok && iw > 0 && ih > 0 && iw <= BXW && ih <= BXH && (iw == BXW || ih == BXH));   // the picture box of the 2-unit widget (P4: 211 x 162)
        CHECK(abs(iw * 200 - ih * 300) <= 300);
        snap("91_model_image_png");
        { lv_obj_t* sub = ui::home_dbg_image_sub(); printf("    image widget: '%s' / '%s'\n", lv_label_get_text(ui::home_dbg_image_sub()) ? lv_label_get_text(sub) : "", model.slow.radio_name);
          CHECK(sub && strstr(lv_label_get_text(sub), model.slow.radio_name) && model.slow.radio_name[0]); }
        // 2) JPEG with a space and an upper-case extension in its name; the PNG is freed
        pick(1);
        ok = ui::home_dbg_image(&iw, &ih, &ie);
        printf("    JPEG: %s, %dx%d %s\n", ok ? "loaded" : "FAILED", iw, ih, ie);
        CHECK(ok && iw <= BXW && ih <= BXH && (iw == BXW || ih == BXH) && abs(iw * 480 - ih * 640) <= 640 && ui::home_dbg_image_loaded() == 1);
        snap("91_model_image_jpg");
        // it is in the model's file too (the list reads from there)
        { char mf[64]; snprintf(mf, sizeof mf, "anytx_sim_fs/r/%04X/%04X.bin", model.slow.radio, model.slow.model); FILE* f = fopen(mf, "rb");
          char buf[4096] = {}; size_t n = f ? fread(buf, 1, sizeof buf, f) : 0; if (f) fclose(f);
          bool found = false; for (size_t q = 0; q + 9 < n; q++) if (!memcmp(buf + q, "Car 1.JPG", 9)) found = true; CHECK(found); }
        // in the Models list the picture in small before the model's name; on the model's page larger next to the Picture field
        ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_profiles_button()); step(1000);
        { int act = -1; for (int i = 0; i < model.lib_n[LIB_MODELS]; i++) if (model.lib[LIB_MODELS][i].active) act = i;
          printf("    models list: active row %d thumbnail %s\n", act, act >= 0 && ui::profiles_dbg_thumb(act) ? "shown" : "missing");
          CHECK(act >= 0 && ui::profiles_dbg_thumb(act) && !strcmp(model.lib[LIB_MODELS][act].image, "Car 1.JPG"));
          for (int i = 0; i < model.lib_n[LIB_MODELS]; i++) if (i != act) CHECK(!ui::profiles_dbg_thumb(i));
          if (act >= 0 && ui::profiles_dbg_thumb(act)) { const lv_image_dsc_t* d = (const lv_image_dsc_t*)lv_image_get_src(ui::profiles_dbg_thumb(act));
                                                         CHECK(d && d->header.w <= 46 && d->header.h <= 46 && (d->header.w == 46 || d->header.h == 46)); }
          snap("91b_models_thumbnail");
          if (act >= 0) { tap_obj(ui::profiles_dbg_model(act)); step(400); CHECK(!strcmp(ui::profiles_dbg_picture_name(), "Car 1.JPG")); snap("91c_model_picture_set"); } }
        ui::profiles_close(); ui::goto_tab(ui::TAB_HOME); ui::home_dbg_goto(0); step(300);
        // 3) a second picture widget: shows the same picture, loaded once
        for (int i = HOME_MAX_WIDGETS - 1; i > 1; i--) { L.w[0][i] = L.w[0][i - 1]; L.wcount[0][i] = L.wcount[0][i - 1]; L.wstart[0][i] = L.wstart[0][i - 1]; }
        L.w[0][1] = HW_IMAGE; L.wcount[0][1] = 0; L.wstart[0][1] = 0;
        home_sanitize(L); ui::home_rebuild(); step(400);
        printf("    two widgets: %d picture loaded\n", ui::home_dbg_image_loaded());
        CHECK(ui::home_dbg_image(&iw, &ih, &ie, 0) && ui::home_dbg_image(&iw, &ih, &ie, 1) && ui::home_dbg_image_loaded() == 1);
        snap("91_model_image_two");
        for (int i = 1; i < HOME_MAX_WIDGETS - 1; i++) { L.w[0][i] = L.w[0][i + 1]; L.wcount[0][i] = L.wcount[0][i + 1]; L.wstart[0][i] = L.wstart[0][i + 1]; }
        L.w[0][HOME_MAX_WIDGETS - 1] = HW_NONE; home_sanitize(L); ui::home_rebuild(); step(300);
        // 4) progressive JPEG: a clear error message, does not crash
        pick(4);
        ok = ui::home_dbg_image(&iw, &ih, &ie);
        printf("    progressive JPEG: %s ('%s')\n", ok ? "loaded" : "refused", ie);
        CHECK(!ok && strstr(ie, "progressive") != nullptr);
        CHECK(strstr(lv_label_get_text(ui::home_dbg_image_hint()), "Image error") != nullptr);
        snap("91_model_image_error");
        // 5) not a picture, only its name ends in .png
        pick(2);
        ok = ui::home_dbg_image(&iw, &ih, &ie); CHECK(!ok && ie[0]);
        // 6) the file is gone (e.g. another card): "not found"; if it comes back, it is loaded by itself
        lib_cmd(LIB_SET_IMAGE, model.slow.radio, model.slow.model, 0, "gone.png"); step(800);
        CHECK(!strcmp(model.slow.model_img, "gone.png"));
        CHECK(!ui::home_dbg_image(&iw, &ih, &ie) && strstr(lv_label_get_text(ui::home_dbg_image_hint()), "not found") != nullptr);
        put(fpath("gone.png"), TEST_PNG, sizeof TEST_PNG); pics++; step(5600);
        CHECK(ui::home_dbg_image(&iw, &ih, &ie));
        // 7) "No picture": no picture loaded
        pick(0);
        CHECK(!ui::home_dbg_image(&iw, &ih, &ie) && ui::home_dbg_image_loaded() == 0 && !model.slow.model_img[0]);
        CHECK(strstr(lv_label_get_text(ui::home_dbg_image_hint()), "No picture") != nullptr);
        // invalid name (path): rejected
        lib_cmd(LIB_SET_IMAGE, model.slow.radio, model.slow.model, 0, "../x.png"); step(600); CHECK(!model.slow.model_img[0]);
        // clean-up: the widget out, the pictures deleted
        for (int i = 0; i < HOME_MAX_WIDGETS - 1; i++) { L.w[0][i] = L.w[0][i + 1]; L.wcount[0][i] = L.wcount[0][i + 1]; L.wstart[0][i] = L.wstart[0][i + 1]; }
        L.w[0][HOME_MAX_WIDGETS - 1] = HW_NONE; home_sanitize(L);
        ui::home_rebuild(); step(300);
        if (system("rm -rf anytx_sim_fs/images/* anytx_sim_fs/images/.[!.]*")) {}
    }


    if (full) {
        printf("[28] setup wizard: car (crawler) and twin-motor boat\n");
        static MixSnap saved; mix_snap(saved);
        auto next_to = [&](const char* name) {
            for (int k = 0; k < 10 && strcmp(ui::wizard_dbg_step_name(), name); k++) { tap_obj(ui::wizard_dbg_next()); step(250); }
            CHECK(!strcmp(ui::wizard_dbg_step_name(), name));
        };
        auto apply = [&]() {
            next_to("Review"); tap_obj(ui::wizard_dbg_next()); step(300);
            lv_obj_t* ok = ui::dbg_dialog_ok(); CHECK(ok); if (ok) tap_obj(ok); step(600);
            CHECK(!ui::wizard_is_open());
        };
        // ── car, crawler: CH1 steering, CH2 throttle (neutral in the middle, sprung) ──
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
        {   int ks = mix_to(0), kt = mix_to(1), ki = expo_of(0); CHECK(ks >= 0 && kt >= 0 && ki >= 0);
            const WireExpo& e = model.expo[ki >= 0 ? ki : 0]; const WireOutput& so = model.out[0]; const WireOutput& to = model.out[1]; const WireCurve& cv = model.curve[0];
            printf("    car: I1 axis%d w%d expo %d | CH1 fs %d/%d | CH2 curve CV%d %d/%d/%d/%d/%d fs %d/%d | thr check CH%d | CH3 src %d\n",
                   e.src_idx, e.weight, e.curve.value, so.fs_mode, so.fs_value, to.curve, cv.y[0], cv.y[1], cv.y[2], cv.y[3], cv.y[4], to.fs_mode, to.fs_value,
                   model.global.thr_ch + 1, mix_to(2) >= 0 ? model.mixl[mix_to(2)].src_type : -1);
            CHECK(ks >= 0 && model.mixl[ks].src_type == LSO_INPUT && model.mixl[ks].src_idx == 0 && e.src_type == LSO_AXIS && e.src_idx == 0 && e.weight == 100 && e.curve.value == 0);
            CHECK(so.fs_mode == 1 && so.fs_value == 0 && !strncmp(so.name, "Steering", 8));
            CHECK(to.curve == 1 && cv.points == 5 && cv.y[0] == -100 && cv.y[2] == 0 && cv.y[4] == 100 && cv.y[3] > 25 && cv.y[3] < 40 && to.fs_mode == 1 && to.fs_value == 0);
            CHECK(model.global.thr_ch == 1 && mix_to(2) >= 0 && model.mixl[mix_to(2)].src_type == LSO_BUTTON && mix_to(3) >= 0 && model.mixl[mix_to(3)].src_type == LSO_BUTTON);
            CHECK(!(model.mixl[mix_to(2)].flags & MIXL_STICKY)); }             // the wizard's default: push button (Toggle off)
        sim_pad_axis(3, 0); step(300);       CHECK(abs(pct_of(model.fast.ch[1])) <= 2);            // in the middle: stopped
        sim_pad_axis(3, 32767); step(300);   CHECK(pct_of(model.fast.ch[1]) >= 97);                // full throttle
        sim_pad_axis(3, -32767); step(300);  CHECK(pct_of(model.fast.ch[1]) <= -97);               // brake / reverse (crawler: 100%)
        // throttle check at start-up: waits for neutral (0%) and holds it there until then (not at the minimum: that would be full brake / reverse)
        sim_pad_plug(false); step(3000); sim_pad_axis(3, 30000); sim_pad_plug(true); step(900);
        printf("    plug-in with throttle up: warn %d, CH2 %d%%\n", model.flag(LF_THR_WARN), pct_of(model.fast.ch[1]));
        CHECK(model.flag(LF_THR_WARN) && abs(pct_of(model.fast.ch[1])) <= 2);
        ui::goto_tab(ui::TAB_HOME); step(300); snap("92_throttle_neutral_warning");
        sim_pad_axis(3, 0); step(500); CHECK(!model.flag(LF_THR_WARN));
        // ── boat, two motors, aircraft-type (forward only) ESC, throttle that stays put ──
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
        {   int ki = expo_of(0); const WireExpo& ru = model.expo[ki >= 0 ? ki : 0]; const WireOutput& ml = model.out[1]; const WireOutput& mr = model.out[2];
            int wl = 0, wr = 0; for (int n = 0; n < 2; n++) { int a = mix_to(1, n), b = mix_to(2, n);
                if (a >= 0 && model.mixl[a].src_idx == 0) wl = model.mixl[a].weight; if (b >= 0 && model.mixl[b].src_idx == 0) wr = model.mixl[b].weight; }
            printf("    boat: I1 rudder expo %d w%d | CH2 CV%d fs %d | steering into the motors %d / %d | thr check CH%d\n",
                   ru.curve.value, ru.weight, ml.curve, ml.fs_value, wl, wr, model.global.thr_ch + 1);
            CHECK(ru.src_idx == 0 && ru.curve.type == CURVE_EXPO && ru.curve.value == 30 && ru.weight == 90);
            CHECK(ml.curve == 1 && mr.curve == 1 && model.curve[0].y[0] == -100 && model.curve[0].y[4] == 100 && ml.fs_value == -100 && mr.fs_value == -100 && model.global.thr_ch == 1);
            CHECK(wl == -wr && wl != 0); }
        ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_inputs_button()); step(400); snap("93b_wizard_boat_inputs");
        ui::inputs_close(); ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_mixes_button()); step(400); snap("93c_wizard_boat_mixes");
        ui::mixes_close(); ui::goto_tab(ui::TAB_HOME); step(100);
        sim_pad_axis(3, -32767); sim_pad_axis(0, 0); step(300);
        CHECK(pct_of(model.fast.ch[1]) <= -97 && pct_of(model.fast.ch[2]) <= -97);                 // lever down: both motors stopped
        sim_pad_axis(3, 0); step(300); int l0 = pct_of(model.fast.ch[1]), r0 = pct_of(model.fast.ch[2]);
        sim_pad_axis(0, 32767); step(300); int l1 = pct_of(model.fast.ch[1]), r1 = pct_of(model.fast.ch[2]);
        printf("    half throttle: L %d%% R %d%%, steering right: L %d%% R %d%%\n", l0, r0, l1, r1);
        CHECK(abs(l0 - r0) <= 2 && l0 > -60 && l0 < 40 && l1 > l0 + 10 && r1 < r0 - 10);          // to the right: the left motor speeds up
        sim_pad_axis(0, 16000); sim_pad_axis(3, -32767); step(300);
        // restoring
        mix_restore(saved); step(800);
    }

    if (full) {
        printf("[29a] Inputs: Learn buttons (new line, source, switch), with the controller and with the expander\n");
        static MixSnap sv; mix_snap(sv);
        for (int i = 0; i < EXPO_MAX; i++) if (model.expo[i].chn == 14) cl->setExpo((uint8_t)i, WireExpo{});
        for (int a = 0; a < 4; a++) sim_pad_axis(a, 0);
        sim_pad_buttons(0); step(400);
        ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_inputs_button()); step(400);
        tap_obj(ui::inputs_dbg_input(14)); step(400); CHECK(ui::inputs_dbg_level() == 1 && !ui::inputs_dbg_line(0));
        snap("94c_input_learn_new");
        auto learn = [&](int what) { lv_obj_t* b = ui::inputs_dbg_learn(what); CHECK(b); if (!b) return; lv_obj_scroll_to_view_recursive(b, LV_ANIM_OFF); step(60); tap_obj(b); step(300); CHECK(ui::learn_active()); };
        // cancelled: nothing is added
        learn(0); snap("94d_input_learn"); tap_obj(ui::dbg_learn_cancel()); step(300); CHECK(!ui::learn_active() && ui::inputs_dbg_level() == 1 && ui::expo_count(model, 14) == 0);
        // new line from a moved stick
        learn(0); sim_pad_axis(2, 30000); step(400); sim_pad_axis(2, 0); step(400);
        int k = ui::inputs_dbg_sel_line(); CHECK(!ui::learn_active() && ui::inputs_dbg_level() == 2 && k >= 0 && ui::expo_count(model, 14) == 1);
        if (k >= 0) {
            auto field_ok = [&] { WireExpo& e = model.expo[k]; char nm[28]; ui::src_name(e.src_type, e.src_idx, nm, sizeof nm); return ui::inputs_dbg_level() == 2 && has_text(lv_screen_active(), nm); };
            printf("    new line: source %d/%d\n", model.expo[k].src_type, model.expo[k].src_idx); CHECK(model.expo[k].src_type == LSO_AXIS && model.expo[k].src_idx == 2 && field_ok());
            snap("94e_input_learned");
            // another axis (the same kind: the field has to follow), then a button as the source
            learn(1); sim_pad_axis(3, -30000); step(400); sim_pad_axis(3, 0); step(400); CHECK(model.expo[k].src_type == LSO_AXIS && model.expo[k].src_idx == 3 && field_ok());
            learn(1); sim_pad_buttons(4); step(300); sim_pad_buttons(0); step(400); CHECK(model.expo[k].src_type == LSO_BUTTON && model.expo[k].src_idx == 2 && field_ok());
            // the switch: moving a stick does not count; one that is already on has to be flipped off and on
            sim_pad_buttons(2); step(200); learn(2); snap("94f_input_learn_switch"); sim_pad_axis(1, 30000); step(300); sim_pad_axis(1, 0); step(200); CHECK(ui::learn_active());
            sim_pad_buttons(0); step(200); CHECK(ui::learn_active()); sim_pad_buttons(2); step(300); sim_pad_buttons(0); step(400);
            printf("    switch: %d/%d\n", model.expo[k].sw_type, model.expo[k].sw_idx); CHECK(!ui::learn_active() && model.expo[k].sw_type == LSO_BUTTON && model.expo[k].sw_idx == 1);
            // a button on the RP2040 expander
            sim_iox_present(true); step(400); learn(2); sim_iox_button(5, true); step(200); sim_iox_button(5, false); step(400);
            printf("    expander switch: %d/%d\n", model.expo[k].sw_type, model.expo[k].sw_idx); CHECK(model.expo[k].sw_type == LSO_PBTN && model.expo[k].sw_idx == 10);
        }
        tap_obj(ui::inputs_dbg_back()); step(300); tap_obj(ui::inputs_dbg_back()); step(300); tap_obj(ui::inputs_dbg_back()); step(300);
        mix_restore(sv); step(800);
    }

    if (full) {
        printf("[29] EdgeTX inputs: rates on a switch (first active line), expo, diff, custom curve, GV weight, Adjust GV\n");
        static MixSnap sv; mix_snap(sv);
        for (int i = 0; i < LINK_MAX_SF; i++) if (model.sf[i].type) cl->setSF((uint8_t)i, WireSF{});
        int k0 = expo_of(0); CHECK(k0 >= 0);
        { WireExpo e = model.expo[k0]; e.src_type = LSO_AXIS; e.src_idx = 0; e.weight = 100; e.offset = 0; e.curve = { CURVE_EXPO, 0 }; e.sw_type = 0; e.trim = 1; cl->setExpo((uint8_t)k0, e); }
        { WireTrims t = model.trims; t.v[0] = 0; cl->setTrims(t); }
        { WireOutput o = output_default(); io_set_name(o.name, IO_NAME, "Ail"); cl->setOutput(0, o); }
        sim_pad_axis(0, 32767); sim_pad_buttons(0); step(400);
        // 1) a new line on I1 on the display: goes after the existing one, its switch is Button 1
        ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_inputs_button()); step(400); CHECK(ui::inputs_is_open()); snap("94_inputs");
        tap_obj(ui::inputs_dbg_input(0)); step(400); CHECK(ui::inputs_dbg_level() == 1 && ui::inputs_dbg_line(0) && !ui::inputs_dbg_line(1));
        tap_obj(ui::inputs_dbg_add()); step(500); CHECK(ui::inputs_dbg_level() == 2);
        int k1 = ui::inputs_dbg_sel_line(); CHECK(k1 > k0 && model.expo[k1].chn == 0);
        choose_src("Input switch", LSO_BUTTON, 0); step(300);
        CHECK(model.expo[k1].sw_type == LSO_BUTTON && model.expo[k1].sw_idx == 0);
        snap("94a_input_line");
        // the line with the switch should come first, with 50% (rate 2)
        { WireExpo a = model.expo[k0], b = model.expo[k1]; b.weight = 50; cl->setExpo((uint8_t)k0, b); cl->setExpo((uint8_t)k1, a); } step(300);
        tap_obj(ui::inputs_dbg_back()); step(400); CHECK(ui::inputs_dbg_level() == 1 && ui::inputs_dbg_line(1));
        snap("94b_input_lines");
        int hi = pct_of(model.fast.ch[0]); uint8_t l_hi = model.fast.iline[0];
        sim_pad_buttons(1); step(300); int lo = pct_of(model.fast.ch[0]); uint8_t l_lo = model.fast.iline[0];
        sim_pad_buttons(0); step(300);
        printf("    I1: no switch %d%% (line %d), Button 1 %d%% (line %d)\n", hi, l_hi, lo, l_lo);
        CHECK(hi >= 98 && lo >= 48 && lo <= 52 && l_hi == k1 && l_lo == k0);
        tap_obj(ui::inputs_dbg_back()); step(300); tap_obj(ui::inputs_dbg_back()); step(300);
        // 2) the curves on the default line (k1): expo 50 at half stick, diff 50 on the positive side, CV2 and mirrored
        auto base = [&](WireCurveRef r, int16_t w = 100) { WireExpo e = model.expo[k1]; e.curve = r; e.weight = w; cl->setExpo((uint8_t)k1, e); step(300); };
        sim_pad_axis(0, 16384); base({ CURVE_EXPO, 50 }); int ex = pct_of(model.fast.ch[0]);
        sim_pad_axis(0, 32767); base({ CURVE_DIFF, 50 }); int dp = pct_of(model.fast.ch[0]);
        sim_pad_axis(0, -32767); step(300); int dn = pct_of(model.fast.ch[0]);
        { WireCurve c = curve_default(); c.points = 3; c.y[0] = -100; c.y[1] = 0; c.y[2] = 60; io_set_name(c.name, CURVE_NAME, "Soft"); cl->setCurve(1, c); }
        sim_pad_axis(0, 32767); base({ CURVE_CUSTOM, 2 }); int cvp = pct_of(model.fast.ch[0]);
        base({ CURVE_CUSTOM, -2 }); int cvm = pct_of(model.fast.ch[0]);
        printf("    expo 50 @50%%: %d%% | diff 50: +%d%% / %d%% | CV2 @100%%: %d%%, !CV2: %d%%\n", ex, dp, dn, cvp, cvm);
        CHECK(ex >= 29 && ex <= 33 && dp >= 48 && dp <= 52 && dn <= -98 && cvp >= 58 && cvp <= 62 && cvm <= -98);
        // the curve editor: CV2's 3 points
        ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_curves_button()); step(400); tap_obj(ui::curve_dbg_row(1)); step(400);
        {   // dragging on the graph moves the point and the page stays; dragging in the strip next to the graph scrolls the page and the curve stays
            auto drag = [&](int x, int y0, int y1) { press(x, y0); step(60); for (int k = 1; k <= 10; k++) { press(x, y0 + (y1 - y0) * k / 10); step(20); } release(); step(500); };
            int x, y; ui::curve_dbg_point(1, &x, &y); const WireCurve w0 = model.curve[1]; const int dy = SCR_H / 6;
            drag(x, y, y - dy); const WireCurve w1 = model.curve[1];
            printf("    curve drag on the graph: y %d -> %d, page scroll %d\n", w0.y[1], w1.y[1], ui::curve_dbg_scroll());
            CHECK(memcmp(&w0, &w1, sizeof w0) != 0 && ui::curve_dbg_scroll() == 0);
            ui::curve_dbg_point(1, &x, &y); drag(SCR_W - 40, SCR_H / 2 + dy / 2, SCR_H / 2 + dy / 2 - dy);
            printf("    drag beside the graph: page scroll %d\n", ui::curve_dbg_scroll());
            CHECK(ui::curve_dbg_scroll() > dy / 3 && !memcmp(&w1, &model.curve[1], sizeof w1));
            cl->setCurve(1, w0); step(200);
        }
        tap_obj(ui::curve_dbg_next()); step(200); CHECK(ui::curve_dbg_selected() > 0);
        snap("95_curve_cv2");
        tap_obj(ui::curve_dbg_back()); step(300); snap("95b_curves"); tap_obj(ui::curve_dbg_back()); step(300);
        // 3) weight from a GV: GV1 = 40 -> 40%; "Adjust GV" on Button 2 sets it to 80
        { WireGVar g = gvar_default(); g.value = 40; io_set_name(g.name, CURVE_NAME, "Rate"); cl->setGVar(0, g); }
        base({ CURVE_EXPO, 0 }, GV_REF + 1); int g40 = pct_of(model.fast.ch[0]);
        { WireSF f{}; f.type = SF_ADJUST_GV; f.trig_type = SRC_BUTTON; f.trig_index = 1; f.fire_active = 1; f.override_ch = 0; f.timer_idx = 0; f.sound_track = 80; cl->setSF(0, f); }
        step(300); sim_pad_buttons(2); step(400); int g80 = pct_of(model.fast.ch[0]); sim_pad_buttons(0); step(300);
        printf("    weight GV1: %d%%, after Adjust GV1 = 80: %d%% (GV1 = %d)\n", g40, g80, model.gv[0].value);
        CHECK(g40 >= 38 && g40 <= 42 && g80 >= 78 && g80 <= 82 && model.gv[0].value == 80);
        { char b[48]; CHECK(!strcmp(ui::sf_function_text(model.sf[0], b, sizeof b), "GV1 = 80")); }
        // stepping: Button 3 gives -30 on every press
        { WireSF f{}; f.type = SF_ADJUST_GV; f.trig_type = SRC_BUTTON; f.trig_index = 2; f.fire_active = 1; f.override_ch = 0; f.timer_idx = 2; f.sound_track = (uint16_t)(int16_t)-30; cl->setSF(1, f); }
        step(300); for (int n = 0; n < 2; n++) { sim_pad_buttons(4); step(200); sim_pad_buttons(0); step(200); }
        printf("    two steps of -30: GV1 = %d, CH1 %d%%\n", model.gv[0].value, pct_of(model.fast.ch[0]));
        CHECK(model.gv[0].value == 20 && pct_of(model.fast.ch[0]) >= 18 && pct_of(model.fast.ch[0]) <= 22);
        ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_gvars_button()); step(400); CHECK(ui::gvars_is_open()); snap("96_gvars");
        tap_obj(ui::gvars_dbg_row(0)); step(400); CHECK(ui::gvars_dbg_in_edit()); snap("96b_gvar_edit");
        tap_obj(ui::gvars_dbg_back()); step(300); tap_obj(ui::gvars_dbg_back()); step(300);
        ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_sf_button()); step(400); tap_obj(ui::sf_dbg_row(1)); step(400); snap("96c_sf_adjust_gv");
        tap_obj(ui::sf_dbg_back()); step(200); tap_obj(ui::sf_dbg_back()); step(200);
        // invalid: GV reference out of range (GV10)
        { WireExpo e = model.expo[k1]; e.weight = GV_REF + 10; cl->setExpo((uint8_t)k1, e); } step(300);
        CHECK(model.expo[k1].weight == GV_REF + 1 || model.err_count > 0);
        // restoring
        sim_pad_buttons(0); sim_pad_axis(0, 16000);
        mix_restore(sv); step(800);
        ui::goto_tab(ui::TAB_HOME); step(200);
    }

    if (full) {
        printf("[30] trim: held virtual button stops at centre, continues after a pause; trim beeps\n");
        ui::goto_tab(ui::TAB_HOME); ui::home_dbg_goto(1); step(400);
        lv_obj_t* v3 = ui::home_dbg_virt(2); CHECK(v3);
        WireTrims savedT = model.trims; WireTrimBtns savedB = model.tbtn;
        { WireTrimBtns b = model.tbtn; b.up[0] = TRIM_BTN_VIRT0 + 2; cl->setTrimBtns(b); }   // Virt 3 = T1 up (as in [14])
        { WireTrims t = model.trims; t.v[0] = -3; t.step = 1; cl->setTrims(t); } step(300);
        sink.beeps.clear();
        int x = 0, y = 0; if (v3) center(v3, &x, &y);
        press(x, y);
        int t_zero = -1, t_left = -1, maxT = -100;
        for (int ms = 0; ms < 2500; ms += 10) {
            step(10); int t = model.trims.v[0]; if (t > maxT) maxT = t;
            if (t == 0 && t_zero < 0) t_zero = ms;
            if (t_zero >= 0 && t > 0 && t_left < 0) t_left = ms;
        }
        release(); step(300);
        printf("    held from -3: reached 0 at %d ms, moved on at %d ms (pause %d ms), ended at %+d\n", t_zero, t_left, t_left - t_zero, model.trims.v[0]);
        CHECK(t_zero >= 0 && t_left > t_zero && t_left - t_zero >= 750 && t_left - t_zero <= 1000);
        CHECK(model.trims.v[0] > 0);
        // the beeps: one per step, the separate signal at the centre, pitch according to the position
        int nTrim = 0, nCenter = 0; bool rising = true; int lastP = -1;
        for (uint16_t b : sink.beeps) {
            uint8_t k = b >> 8, p = b & 0xFF;
            if (k == BEEP_TRIM) { nTrim++; if (lastP >= 0 && p < lastP) rising = false; lastP = p; }
            if (k == BEEP_TRIM_CENTER) nCenter++;
        }
        printf("    beeps: %zu (trim %d, centre %d)\n", sink.beeps.size(), nTrim, nCenter);
        CHECK(nCenter == 1 && nTrim >= 3 && rising);
        // jumping over: with a step of 3 it does not go from -2 to +1 but stops at 0
        { WireTrims t = model.trims; t.v[0] = -2; t.step = 3; cl->setTrims(t); } step(300);
        tap_obj(v3); step(300);
        CHECK(model.trims.v[0] == 0);
        tap_obj(v3); step(300);
        CHECK(model.trims.v[0] == 3);                                       // a new press moves it on immediately
        // the Model › Trims submenu
        ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_sub_btn(11)); step(400); CHECK(ui::dbg_sub_open());
        { lv_obj_t* f = ui::dbg_trim_value(0); CHECK(f && ui::num_field_get(f) == 3); }
        snap("97a_trims");
        tap_obj(ui::dbg_sub_back()); step(300);
        cl->setTrims(savedT); cl->setTrimBtns(savedB); step(400);
        // the sound settings: the Beeps switch hides its rows when off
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
        printf("[31] outputs and mix timing (EdgeTX): limits scale, subtrim, reverse, output curve; mix slow and delay\n");
        static MixSnap sv; mix_snap(sv);
        int km = mix_to(0); CHECK(km >= 0);
        { WireOutput o = output_default(); cl->setOutput(0, o); WireTrims t = model.trims; memset(t.v, 0, sizeof t.v); cl->setTrims(t); }
        sim_pad_axis(0, 32767); step(300); int full_ = pct_of(model.fast.ch[0]);
        { WireOutput o = model.out[0]; o.max = 60; o.min = -40; cl->setOutput(0, o); } step(300);
        int hi = pct_of(model.fast.ch[0]); sim_pad_axis(0, -32767); step(300); int lo = pct_of(model.fast.ch[0]);
        sim_pad_axis(0, 16384); step(300); int half = pct_of(model.fast.ch[0]);
        printf("    limits -40/+60: full %d%% -> %d%%, low %d%%, half stick %d%% (scaled, not clipped)\n", full_, hi, lo, half);
        CHECK(full_ >= 99 && hi >= 59 && hi <= 61 && lo <= -39 && lo >= -41 && half >= 28 && half <= 32);
        { WireOutput o = model.out[0]; o.min = -100; o.max = 100; o.subtrim = 55; cl->setOutput(0, o); }
        sim_pad_axis(0, 0); step(300); int st = pct_of(model.fast.ch[0]);
        printf("    subtrim +5.5%%: centre %d%%\n", st); CHECK(st >= 5 && st <= 6);
        { WireOutput o = model.out[0]; o.subtrim = 0; o.flags = OUT_REVERSE; cl->setOutput(0, o); }
        sim_pad_axis(0, 32767); step(300); int rv = pct_of(model.fast.ch[0]); CHECK(rv <= -99);
        { WireCurve c = curve_default(); c.points = 2; c.y[0] = -50; c.y[1] = 50; cl->setCurve(2, c);
          WireOutput o = model.out[0]; o.flags = 0; o.curve = 3; cl->setOutput(0, o); } step(300);
        int oc = pct_of(model.fast.ch[0]); printf("    reversed %d%%, output curve CV3 (-50..50) %d%%\n", rv, oc); CHECK(oc >= 49 && oc <= 51);
        { WireOutput o = model.out[0]; o.curve = 0; cl->setOutput(0, o); }
        // slow on the mix line: up 1.0 s for the full travel, down immediately
        { WireMixLine l = model.mixl[km]; l.slow_up = 10; l.slow_dn = 0; cl->setMixLine((uint8_t)km, l); }
        sim_pad_axis(0, -32767); step(300);
        sim_pad_axis(0, 32767); step(250); int a250 = pct_of(model.fast.ch[0]); step(250); int a500 = pct_of(model.fast.ch[0]); step(700); int a1200 = pct_of(model.fast.ch[0]);
        sim_pad_axis(0, -32767); step(60); int down = pct_of(model.fast.ch[0]);
        printf("    slow up 1.0 s: %d%% @250 ms, %d%% @500 ms, %d%% @1200 ms; down (instant) %d%%\n", a250, a500, a1200, down);
        CHECK(a250 > -70 && a250 < -30 && a500 > -20 && a500 < 20 && a1200 >= 99 && down <= -99);
        // delay: a MAX line on CH9, on Button 6, switching on with a 0.5 s delay
        { int f = free_mix(); WireMixLine l = mixline(8, LSO_MAX, 0, 100); l.sw_type = LSO_BUTTON; l.sw_idx = 5; l.delay_up = 5; cl->setMixLine((uint8_t)f, l); step(300);
          sim_pad_buttons(0x20); step(300); int d300 = pct_of(model.fast.ch[8]); step(400); int d700 = pct_of(model.fast.ch[8]); sim_pad_buttons(0); step(200);
          printf("    delay 0.5 s: CH9 %d%% @300 ms, %d%% @700 ms\n", d300, d700); CHECK(abs(d300) <= 1 && d700 >= 99);
          cl->setMixLine((uint8_t)f, WireMixLine{}); }
        // the editors on the display
        ui::goto_tab(ui::TAB_CHANNELS); step(100); tap_obj(ui::dbg_channel_row(0)); step(300); snap("98_output");
        { lv_obj_t* f = ui::dbg_find_field("Lower limit"); CHECK(f && ui::num_field_get(f) == -100); }
        tap_obj(ui::dbg_edit_btn(6)); step(400); if (ui::mixes_dbg_line(0)) tap_obj(ui::mixes_dbg_line(0)); step(400);
        { lv_obj_t* f = ui::dbg_find_field("Mix slow up"); CHECK(f && ui::num_field_get(f) == 10); }
        snap("98b_mix_line");
        ui::mixes_close(); ui::goto_tab(ui::TAB_HOME); step(100);
        mix_restore(sv); sim_pad_axis(0, 16000); step(400);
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
        // the telemetry page: only the sensors seen, with live values
        ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_telem_button()); step(500);
        CHECK(ui::telem_is_open() && !strcmp(ui::telem_dbg_value(TS_VOLT), "11.8 V") && !strcmp(ui::telem_dbg_value(TS_FMODE), "ACRO"));
        CHECK(!strcmp(ui::telem_dbg_value(TS_ASPD), ""));                     // no airspeed arrived: not shown
        snap("99_telemetry");
        // alarm: battery below 10.5 V -> alarm beep
        tap_obj(ui::telem_dbg_alarm_row(0)); step(300); CHECK(ui::telem_dbg_in_edit());
        choose("Alarm sensor", 1); step(400);                                // the list: None, Battery, ...
        printf("    alarm 1: sensor %d above %d value %ld track %d\n", model.talarm[0].sensor, model.talarm[0].above, (long)model.talarm[0].value, model.talarm[0].track);
        CHECK(model.talarm[0].sensor == TS_VOLT && model.talarm[0].above == 0 && model.talarm[0].value == 105 && model.talarm[0].track == 0);
        snap("99b_telemetry_alarm");
        tap_obj(ui::telem_dbg_back()); step(300);
        printf("    alarm row: %s\n", ui::telem_dbg_alarm_hint(0));
        CHECK(strstr(ui::telem_dbg_alarm_hint(0), "Battery < 10.5 V") != nullptr);
        sink.beeps.clear(); step(2000);
        auto alerts = [&]() { int n = 0; for (uint16_t x : sink.beeps) if ((x >> 8) == BEEP_ALERT) n++; return n; };
        CHECK(alerts() == 0);                                                // 11.8 V: no alarm
        sim_telem_batt(100); step(800); int a08 = alerts(); step(800); int a16 = alerts(); step(10000); int a116 = alerts(); step(5000); int a166 = alerts();
        printf("    battery 10.0 V: alerts %d @0.8 s, %d @1.6 s, %d @11.6 s, %d @16.6 s\n", a08, a16, a116, a166);
        CHECK(a08 == 0 && a16 == 1 && a116 == 1 && a166 == 2);              // after 1 s, then every 15 s
        sim_telem_batt(118); step(1500); int back = alerts(); step(16000); CHECK(alerts() == back);   // back: silence
        // the home screen widget
        HomeLayout& L = homeStore.layout();
        for (int i = HOME_MAX_WIDGETS - 1; i > 0; i--) { L.w[0][i] = L.w[0][i - 1]; L.wcount[0][i] = L.wcount[0][i - 1]; L.wstart[0][i] = L.wstart[0][i - 1]; }
        L.w[0][0] = HW_TELEM; L.wcount[0][0] = 0; L.wstart[0][0] = TS_VOLT; home_sanitize(L);
        ui::goto_tab(ui::TAB_HOME); ui::home_rebuild(); ui::home_dbg_goto(0); step(600);
        snap("99c_telemetry_widget");
        CHECK(ui::home_dbg_widget_type(0, 0) == HW_TELEM);
        CHECK(!strcmp(ui::home_dbg_telem_text(0, 0, 0), "11.8 V"));
        // 2-3 values in a row: the widget's setup view (✎) in the editor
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
        L.tsens[0][0][0] = TS_GPS; L.tsens[0][0][1] = 0; ui::home_rebuild(); step(600);            // two values, the GPS in two lines
        printf("    two values: '%s' / '%s'\n", ui::home_dbg_telem_text(0, 0, 0), ui::home_dbg_telem_text(0, 0, 1));
        CHECK(!strcmp(ui::home_dbg_telem_text(0, 0, 1), "47.50123,\n19.04020") && !strcmp(ui::home_dbg_telem_text(0, 0, 2), ""));
        snap("99f_telemetry_two");
        // moving carries sensors 2-3 too
        home_widget_swap(L, 0, 0, 1); CHECK(L.w[0][1] == HW_TELEM && L.tsens[0][1][0] == TS_GPS && L.tsens[0][0][0] == 0);
        home_widget_swap(L, 0, 0, 1); L.tsens[0][0][0] = L.tsens[0][0][1] = 0; ui::home_rebuild(); step(300);
        // stale data: the receiver goes silent -> "--"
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
        choose("Logic A source", 7); step(300);                               // Telemetry -> Battery, 10.5 V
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
        choose("Logic function", 7); step(300);                               // a AND b: Button 1, Button 2 by default
        choose("Logic A", 1); step(200);                                      // Button 2
        choose("Logic B source", 3); step(300); choose("Logic B", 0); step(300);   // Logic switch L1
        const WireLogic& l1 = model.ls[1];
        CHECK(l1.func == LS_AND && l1.a_type == LSO_BUTTON && l1.a_idx == 1 && l1.b_type == LSO_LOGIC && l1.b_idx == 0);
        sim_pad_buttons(0x2); step(300); CHECK(model.fast.ls_state & 2);
        sim_pad_buttons(0); step(300); CHECK(!(model.fast.ls_state & 2));
        snap("A2_logic_and");
        tap_obj(ui::logic_dbg_back()); step(300);
        // L3 = timer 0.2 s / 0.3 s, only while L2 holds (AND condition)
        { WireLogic t{}; t.func = LS_TIMER; t.x = 2; t.x2 = 3; t.and_type = LSO_LOGIC; t.and_idx = 1; cl->setLogic(2, t); step(200); }
        sim_pad_buttons(0x2); int on = 0, off = 0; for (int i = 0; i < 100; i++) { step(10); if (model.fast.ls_state & 4) on++; else off++; }
        printf("    L3 timer over 1 s: on %d, off %d samples\n", on, off);
        CHECK(on > 25 && on < 55 && off > 45);
        snap("A3_logic_list");
        // special function on L2: CH5 overridden to +40 %; channel source L1: CH6 high
        { WireSF f{}; f.type = SF_OVERRIDE; f.trig_type = SRC_LOGIC; f.trig_index = 1; f.override_pct = 0; f.fire_active = 1; f.override_ch = 4; f.override_pct = 40; cl->setSF(11, f); }
        static MixSnap sv6; mix_snap(sv6);
        for (int k = 0; k < MIXL_MAX; k++) if (model.mixl[k].src_type && model.mixl[k].dest == 5) cl->setMixLine((uint8_t)k, WireMixLine{});
        int k6 = free_mix(); cl->setMixLine((uint8_t)k6, mixline(5, LSO_LOGIC, 0));            // CH6 = L1 (switch: -100 / +100 %)
        step(400);
        printf("    with L2 on: CH5 %d%%, CH6 %d%%\n", pct_of(model.fast.ch[4]), pct_of(model.fast.ch[5]));
        CHECK(abs(pct_of(model.fast.ch[4]) - 40) <= 1 && pct_of(model.fast.ch[5]) >= 99);
        sim_pad_buttons(0); sim_telem_batt(118); step(500);
        printf("    with L1 and L2 off: CH5 %d%%, CH6 %d%%\n", pct_of(model.fast.ch[4]), pct_of(model.fast.ch[5]));
        CHECK(abs(pct_of(model.fast.ch[4]) - 40) > 5 && pct_of(model.fast.ch[5]) <= -99);
        // the SF editor shows the logic switch
        { char b[64]; CHECK(!strcmp(ui::sf_trigger_text(model.sf[11], b, sizeof b), "L2 on")); }
        tap_obj(ui::logic_dbg_back()); step(300);
        ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_sf_button()); step(300); tap_obj(ui::sf_dbg_row(11)); step(400); snap("A4_sf_logic");
        tap_obj(ui::sf_dbg_back()); step(200); tap_obj(ui::sf_dbg_back()); step(200);
        // clean-up
        cl->setSF(11, WireSF{}); for (int i = 0; i < 3; i++) cl->setLogic((uint8_t)i, WireLogic{});
        mix_restore(sv6);
        sim_telem_enable(false); step(400);
    }

    if (full) {
        printf("[34] telemetry readout, flight log, last GPS position (Find model, QR, widget)\n");
        // Say value: Button 4 -> reading out the battery voltage; repeated every 2 s while pressed
        sim_telem_enable(true); sim_telem_batt(118); step(1500);
        { WireSF f{}; f.type = SF_SAY_VALUE; f.trig_type = SRC_BUTTON; f.trig_index = 3; f.fire_active = 1; f.trig_rising = 1; f.override_ch = TS_VOLT; f.timer_set_s = 0; cl->setSF(10, f); step(200); }
        sink.hist.clear(); sim_pad_buttons(0x8); step(300); sim_pad_buttons(0); step(300);
        printf("    say battery:"); for (uint16_t t : sink.hist) printf(" %u", t); printf("\n");
        CHECK((sink.hist == std::vector<uint16_t>{ 12, 1182, 1115 }));        // "eleven" "point eight" "volts"
        { WireSF f = model.sf[10]; f.timer_set_s = 2; cl->setSF(10, f); step(200); }
        sink.hist.clear(); sim_pad_buttons(0x8); step(4500); sim_pad_buttons(0); step(200);
        printf("    repeat every 2 s for 4.5 s: %zu tracks\n", sink.hist.size());
        CHECK(sink.hist.size() == 9);                                          // 3 x 3 tracks
        { char b[64]; CHECK(!strcmp(ui::sf_function_text(model.sf[10], b, sizeof b), "Say Battery, every 2 s")); }
        // the log and the last position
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
        // the signal is lost: the position stays, its age grows, it goes into the file
        sim_telem_enable(false); step(9000);
        printf("    after signal loss: age %s, logging %d\n", ui::findmodel_dbg_age(), ui::gpslog_logging());
        CHECK(lp.valid && !lp.live && strstr(ui::findmodel_dbg_age(), "s ago") && !ui::gpslog_logging());
        snap("B1_find_model_lost");
        {   FILE* f = fopen("anytx_sim_fs/lastpos.txt", "r"); CHECK(f); char b[128] = ""; if (f) { if (!fgets(b, sizeof b, f)) b[0] = 0; fclose(f); }
            printf("    lastpos.txt: %s", b); CHECK(!strncmp(b, "475012345 190402030 132 11", 26)); }
        {   std::string p = "anytx_sim_fs/logs/" + logName; FILE* f = fopen(p.c_str(), "r"); CHECK(f);
            char hdr[512] = "", row[512] = ""; int rows = 0;
            if (f) { if (!fgets(hdr, sizeof hdr, f)) hdr[0] = 0; char b[512]; while (fgets(b, sizeof b, f)) { if (!rows) strcpy(row, b); rows++; } fclose(f); }
            printf("    %s: %d rows\n      %.120s      %.160s\n", logName.c_str(), rows, hdr, row);
            CHECK(!strncmp(hdr, "time_s,lat,lon,gps_alt_m", 24) && rows >= 5 && strstr(row, ",47.5012345,19.0402030,132,45.2,") && strstr(row, ",11.8,12.3,1234,76,") && strstr(row, ",ACRO,")); }
        tap_obj(ui::findmodel_dbg_back()); step(300);
        // the GPS widget on the home screen
        HomeLayout& L = homeStore.layout();
        for (int i = HOME_MAX_WIDGETS - 1; i > 0; i--) home_widget_swap(L, 0, i, i - 1);
        L.w[0][0] = HW_GPS; L.wcount[0][0] = 0; L.wstart[0][0] = 0; home_sanitize(L);
        ui::goto_tab(ui::TAB_HOME); ui::home_rebuild(); ui::home_dbg_goto(0); step(800);
        CHECK(ui::home_dbg_widget_type(0, 0) == HW_GPS && home_widget_units(L, 0, 0, 4) == 2);
        snap("B2_gps_widget");
        home_widget_remove(L, 0, 0); home_sanitize(L); ui::home_rebuild(); step(300);
        // after a restart it comes back from the file
        ui::gpslog_begin("anytx_sim_fs", nullptr);
        CHECK(ui::gpslog_last().valid && ui::gpslog_last().from_file && ui::gpslog_last().lat == 475012345);
        printf("    last model: '%s'\n", ui::gpslog_last().model); CHECK(!strcmp(ui::gpslog_last().model, "CAR"));
        { char b[40]; CHECK(!strcmp(ui::gps_age_text(ui::gpslog_last(), 0, b, sizeof b), "Before the last restart")); }
        cl->setSF(10, WireSF{}); step(200);
    }

    if (full) {
        printf("[35] mixes: CH8 += CH1 x 50%%, switch, multiply, replace; the editor\n");
        for (int k = 0; k < MIXL_MAX; k++) if (model.mixl[k].src_type && model.mixl[k].dest == 7) cl->setMixLine((uint8_t)k, WireMixLine{});
        sim_pad_axis(0, 16384); step(400);
        int ch1 = pct_of(model.fast.ch[0]), ch8 = pct_of(model.fast.ch[7]);
        ui::goto_tab(ui::TAB_CHANNELS); step(100); tap_obj(ui::dbg_channel_row(7)); step(300);
        tap_obj(ui::dbg_edit_btn(6)); step(400); CHECK(ui::mixes_is_open() && ui::mixes_dbg_level() == 1 && !ui::mixes_dbg_line(0));
        tap_obj(ui::mixes_dbg_add()); step(400); CHECK(ui::mixes_dbg_in_edit());
        choose_src("Mix source", LSO_CHANNEL, 0); step(300);
        int k = ui::mixes_dbg_sel_line(); CHECK(k >= 0);
        const WireMixLine& x = model.mixl[k >= 0 ? k : 0];
        CHECK(x.src_type == LSO_CHANNEL && x.src_idx == 0 && x.dest == 7 && x.weight == 100);
        { WireMixLine l = x; l.weight = 50; cl->setMixLine((uint8_t)k, l); } step(400);
        int after = pct_of(model.fast.ch[7]);
        printf("    CH1 %d%%, CH8 %d%% -> %d%% with CH8 += CH1 x 50%%\n", ch1, ch8, after);
        CHECK(ch8 == 0 && abs(after - ch1 / 2) <= 2);
        snap("C0_mix_edit");
        // live bar in the header, curve preview with a live dot, tapping opens CV2's editor and Back returns here
        CHECK(ui::mixes_dbg_bar_visible() && !ui::mixes_dbg_mini());
        { char want[12]; int p8 = model.chPercent(7); snprintf(want, sizeof want, p8 ? "%+d%%" : "0%%", p8);
          printf("    header bar '%s' (CH8 %d%%)\n", ui::mixes_dbg_bar_text(), p8); CHECK(!strcmp(ui::mixes_dbg_bar_text(), want)); }
        { WireCurve cv = model.curve[1]; cv.points = 3; cv.type = 0; cv.smooth = 0; cv.y[0] = -100; cv.y[1] = 0; cv.y[2] = 40; cl->setCurve(1, cv); }
        { WireMixLine l = model.mixl[k]; l.curve = { CURVE_CUSTOM, 2 }; cl->setMixLine((uint8_t)k, l); } step(400);
        CHECK(ui::mixes_dbg_mini() != nullptr);
        if (ui::mixes_dbg_mini()) {
            const char* mt = ui::curve_mini_text(ui::mixes_dbg_mini()); printf("    curve preview: %s\n", mt);
            char want[48]; int in1 = pct_of(model.fast.ch[0]); snprintf(want, sizeof want, "In %+d%%   >   Out %+d%%", in1, in1 * 40 / 100);
            CHECK(strstr(mt, "In ") && abs(atoi(strstr(mt, "Out ") + 4) - in1 * 40 / 100) <= 1);
            snap("C0b_mix_curve_preview");
            tap_obj(ui::mixes_dbg_mini()); step(400);
            CHECK(ui::curve_is_open() && ui::curve_dbg_index() == 1);
            snap("C0c_curve_from_mix");
            tap_obj(ui::curve_dbg_back()); step(400);
            CHECK(!ui::curve_is_open() && ui::mixes_dbg_level() == 2 && ui::mixes_dbg_sel_line() == k && ui::mixes_dbg_mini());
        }
        { WireMixLine l = model.mixl[k]; l.curve = { CURVE_DIFF, 0 }; cl->setMixLine((uint8_t)k, l); } step(400);
        CHECK(!ui::mixes_dbg_mini());
        // only while Button 5 is pressed
        choose_src("Mix switch", LSO_BUTTON, 4); step(300);
        CHECK(model.mixl[k].sw_type == LSO_BUTTON && model.mixl[k].sw_idx == 4);
        step(300); CHECK(abs(pct_of(model.fast.ch[7])) <= 1);
        sim_pad_buttons(0x10); step(300); CHECK(abs(pct_of(model.fast.ch[7]) - after) <= 2);
        tap_obj(ui::mixes_dbg_back()); step(300); CHECK(ui::mixes_dbg_level() == 1 && ui::mixes_dbg_line(0));
        // line 2: multiply by MAX x 50% (the button is still pressed)
        { WireMixLine l = mixline(7, LSO_MAX, 0, 50); l.mltpx = MLTPX_MUL; int f = free_mix(); cl->setMixLine((uint8_t)f, l); } step(400);
        int mul = pct_of(model.fast.ch[7]); printf("    multiply x50%%: CH8 %d%%\n", mul); CHECK(abs(mul - after / 2) <= 2);
        // line 3: replace with 30 %
        { WireMixLine l = mixline(7, LSO_MAX, 0, 30); l.mltpx = MLTPX_REPL; int f = free_mix(); cl->setMixLine((uint8_t)f, l); } step(400);
        printf("    replace: CH8 %d%%\n", pct_of(model.fast.ch[7])); CHECK(abs(pct_of(model.fast.ch[7]) - 30) <= 1);
        sim_pad_buttons(0); step(300);
        snap("C1_mix_lines");
        // invalid line: rejected
        { int f = free_mix(); WireMixLine l = mixline(20, LSO_AXIS, 0, 50); cl->setMixLine((uint8_t)f, l); step(400); CHECK(model.mixl[f].src_type == LSO_NONE); }
        tap_obj(ui::mixes_dbg_back()); step(300);
        ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_mixes_button()); step(400);
        printf("    CH8 row: %s\n", ui::mixes_dbg_hint(7));
        CHECK(strstr(ui::mixes_dbg_hint(7), "+= CH1") != nullptr && strstr(ui::mixes_dbg_hint(7), "(Button 5)") != nullptr);
        snap("C2_mix_channels");
        ui::mixes_close(); ui::goto_tab(ui::TAB_CHANNELS); step(300);
        printf("    CH8 hint: %s\n", lv_label_get_text(ui::dbg_channel_hint(7)));
        CHECK(strstr(lv_label_get_text(ui::dbg_channel_hint(7)), "+1") || strstr(lv_label_get_text(ui::dbg_channel_hint(7)), "..."));   // shortened in a narrow cell
        for (int q = 0; q < MIXL_MAX; q++) if (model.mixl[q].src_type && model.mixl[q].dest == 7) cl->setMixLine((uint8_t)q, WireMixLine{});
        sim_pad_axis(0, 0); step(400);
        CHECK(abs(pct_of(model.fast.ch[7])) <= 1);
    }

    if (full) {
        printf("[36] radio controls: teach wizard (axis + name + trim buttons), names in the pickers, inputs from controls\n");
        static MixSnap sv; mix_snap(sv);
        ui::goto_tab(ui::TAB_SYSTEM); step(100); tap_obj(ui::dbg_controls_button()); step(400); CHECK(ui::controls_is_open());
        sim_pad_axis(1, 0); sim_pad_buttons(0); step(200);
        tap_obj(ui::controls_dbg_teach()); step(300); CHECK(ui::controls_dbg_step() == 1);
        for (int v = 0; v <= 30000; v += 3000) { sim_pad_axis(1, (int16_t)v); step(40); }
        sim_pad_axis(1, 0); step(300); CHECK(ui::controls_dbg_step() == 2 && ui::textkb_is_open());
        { lv_obj_t* clr = ui::textkb_dbg_key("CLR"); if (clr) tap_obj(clr); }
        kb_type("elev"); { lv_obj_t* ok = ui::textkb_dbg_key("OK"); if (ok) tap_obj(ok); } step(400);
        CHECK(ui::controls_dbg_step() == 3 && ui::dialog_is_open());               // "trim buttons?"
        snap("D0_teach_trim_ask");
        tap_obj(ui::dbg_dialog_ok()); step(400);
        sim_pad_buttons(1u << 6); step(120); sim_pad_buttons(0); step(300);       // up: Button 7
        sim_pad_buttons(1u << 7); step(120); sim_pad_buttons(0); step(300);       // down: Button 8
        CHECK(ui::controls_dbg_step() == 5 && ui::dialog_is_open());               // "another?"
        tap_obj(ui::dbg_dialog_cancel()); step(400);
        int ci = -1; for (int i = 0; i < CTL_MAX; i++) if (model.ctl[i].type == LSO_AXIS && model.ctl[i].idx == 1) ci = i;
        CHECK(ci >= 0);
        if (ci >= 0) {
            const WireControl& c = model.ctl[ci];
            printf("    control %d: '%.10s' axis %d trim T%d (up %d down %d)\n", ci, c.name, c.idx + 1, c.trim, model.tbtn.up[c.trim ? c.trim - 1 : 0], model.tbtn.dn[c.trim ? c.trim - 1 : 0]);
            CHECK(!strncmp(c.name, "elev", 4) && c.trim >= 1 && model.tbtn.up[c.trim - 1] == 6 && model.tbtn.dn[c.trim - 1] == 7);
        }
        snap("D1_controls");
        // the name in the source pickers
        { char b[32]; ui::src_name(LSO_AXIS, 1, b, sizeof b); printf("    axis 2 is now '%s'\n", b); CHECK(!strcmp(b, "elev")); }
        // inputs from the controls
        tap_obj(ui::controls_dbg_make()); step(300); CHECK(ui::dialog_is_open());
        { lv_obj_t* okb = ui::dbg_dialog_ok(); if (okb) { int x, y; center(okb, &x, &y); press(x, y); step(1600); release(); step(1200); } }
        printf("    I1 '%.8s' from axis %d, trim T%d; CH1 mix from I%d\n", model.in_name[0].name, model.expo[0].src_idx + 1, model.expo[0].trim, model.mixl[0].src_idx + 1);
        CHECK(!strncmp(model.in_name[0].name, "elev", 4) && model.expo[0].src_type == LSO_AXIS && model.expo[0].src_idx == 1 && model.mixl[0].src_type == LSO_INPUT && model.mixl[0].dest == 0);
        CHECK(expo_of(1) < 0 && mix_to(1) < 0);
        sim_pad_axis(1, -32767); step(300); CHECK(pct_of(model.fast.ch[0]) <= -99);
        int t0 = model.trims.v[ci >= 0 ? model.ctl[ci].trim - 1 : 0];
        sim_pad_buttons(1u << 6); step(150); sim_pad_buttons(0); step(300);
        CHECK(model.trims.v[ci >= 0 ? model.ctl[ci].trim - 1 : 0] == t0 + model.trims.step);
        tap_obj(ui::controls_dbg_back()); step(300);
        // deleting the control
        { WireControl z{}; cl->setControl((uint8_t)ci, z); WireTrimBtns b = model.tbtn; if (ci >= 0) { b.up[0] = b.dn[0] = 0xFF; } cl->setTrimBtns(b); }
        sim_pad_axis(1, -24000); mix_restore(sv); step(800);
        ui::goto_tab(ui::TAB_HOME); step(200);
    }

    if (full) {
        printf("[37] built-in radio: own controls without USB, its models, delete\n");
        ui::goto_tab(ui::TAB_SYSTEM); step(100); tap_obj(ui::dbg_devices_button()); step(800);
        tap_obj(ui::profiles_dbg_radio(0)); step(800);                        // BUILT-IN
        CHECK(ui::profiles_dbg_mode() == ui::PROF_DEVICES && ui::profiles_dbg_level() == 1);
        snap("E0_builtin_radio");
        tap_obj(ui::profiles_dbg_load_radio()); step(300); tap_obj(ui::dbg_dialog_ok()); step(2000);
        ui::profiles_close();
        ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_profiles_button()); step(800);   // Models now shows the models of BUILT-IN
        CHECK(model.lib_radio == 1 && model.lib_total[LIB_MODELS] == 1 && strstr(lv_label_get_text(ui::profiles_dbg_device_info()), "BUILT-IN"));
        snap("E1_builtin_models");
        printf("    active: radio %d '%s' model %d '%s', panel I/O %d\n", model.slow.radio, model.slow.radio_name, model.slow.model, model.slow.prof_name, model.prof.panel_io);
        CHECK(model.slow.radio == 1 && model.slow.model == 1 && model.prof.panel_io == 1);
        // the built-in model: the panel's pot (IO49) or the virtual axes give the sticks
        { int k = expo_of(0); CHECK(k >= 0 && (model.expo[k].src_type == LSO_PAXIS || model.expo[k].src_type == LSO_VAXIS)); }
        // back to the USB radio: because of the binding this would be loaded on plugging in too
        lib_cmd(LIB_LOAD_RADIO, 2, 0); step(2000);
        CHECK(model.slow.radio == 2);
        // a third radio (manual, copy of the current one), then deleting it with its models
        lib_cmd(LIB_NEW_RADIO, 0, 0, 2, "SPARE"); step(2000);
        CHECK(model.slow.radio == 3 && file_exists("anytx_sim_fs/r/0003/0001.bin"));
        lib_cmd(LIB_DEL_RADIO, 3, 0); step(1200);
        CHECK(!file_exists("anytx_sim_fs/r/0003/radio.bin") && model.slow.radio == 0);
        lib_cmd(LIB_LOAD_RADIO, 2, 0); step(2000); CHECK(model.slow.radio == 2);
        ui::profiles_close(); ui::goto_tab(ui::TAB_HOME); step(300);

        printf("[37b] USB input device added without switching to it: nothing plugged in, any input type; bound on the first plug-in\n");
        auto reboot = [&] { sim_engine_reboot(&g_pipe->eng); step(2500); };
        auto count = [&] { cl->requestLib(LIB_RADIOS, 0, 0); step(600); return (int)model.lib_total[LIB_RADIOS]; };
        auto item = [&](const char* nm) -> const WireLibItem* { for (int i = 0; i < model.lib_n[LIB_RADIOS]; i++) if (!strncmp(model.lib[LIB_RADIOS][i].name, nm, LINK_PROFILE_NAME)) return &model.lib[LIB_RADIOS][i]; return nullptr; };
        lib_cmd(LIB_LOAD_RADIO, 1, 0); step(2000); CHECK(model.slow.radio == 1);
        sim_pad_plug(false); step(800);
        { WireGlobal g = model.global; g.mode = 4; cl->setGlobal(g); } step(1500); reboot(); CHECK(model.global.mode == 4 && model.slow.radio == 1);
        const int n0 = count(); const WireProfileMeta pm0 = model.prof;
        ui::goto_tab(ui::TAB_SYSTEM); step(100); tap_obj(ui::dbg_devices_button()); step(800);
        tap_obj(ui::profiles_dbg_new_radio()); step(400); snap("E2_new_device"); { lv_obj_t* it = ui::choice_dbg_item(1); CHECK(it); if (it) tap_obj(it); } step(400);
        CHECK(ui::textkb_is_open()); { lv_obj_t* clr = ui::textkb_dbg_key("CLR"); if (clr) tap_obj(clr); } kb_type("NEWPAD"); { lv_obj_t* ok = ui::textkb_dbg_key("OK"); CHECK(ok); if (ok) tap_obj(ok); } step(2000);
        CHECK(count() == n0 + 1); const WireLibItem* w = item("NEWPAD"); CHECK(w);
        uint16_t nid = w ? w->id : 0; printf("    added: id %d vid %04X, in use: radio %d model %d\n", nid, w ? w->vid : 0, model.slow.radio, model.slow.model);
        CHECK(w && w->vid == 0xFFF1 && !w->active && model.slow.radio == 1 && !memcmp(&pm0, &model.prof, sizeof pm0)); snap("E3_device_waits");
        ui::profiles_close();
        // binding without a device: radio 2 waits as well
        sim_pad_plug(false); reboot(); lib_cmd(LIB_BIND_RADIO, 2, 0); step(600);          // nothing is plugged in: radio 2 waits too (it is the first)
        count(); { const WireLibItem* a = item("NEWPAD"); CHECK(a && a->vid == 0xFFF1); }
        // USB type, the pad arrives for the first time: the first waiting one gets it and is loaded, the other goes on waiting
        { WireGlobal g = model.global; g.mode = 0; cl->setGlobal(g); } step(1500); reboot(); CHECK(model.global.mode == 0 && model.slow.radio == 1);
        sim_pad_plug(true); step(2500); printf("    plugged in: radio %d\n", model.slow.radio); CHECK(model.slow.radio == 2);
        count(); { const WireLibItem* a = item("NEWPAD"); CHECK(a && a->vid == 0xFFF1); }
        // radio 2 no longer owns it: now the new one gets it, with the default model of a USB controller
        sim_pad_plug(false); step(600); lib_cmd(LIB_LOAD_RADIO, 1, 0); step(1500);
        lib_cmd(LIB_BIND_RADIO, nid, 0); step(600); lib_cmd(LIB_LOAD_RADIO, nid, 0); step(2000); CHECK(model.slow.radio == nid);
        { int k = expo_of(0); CHECK(k >= 0 && model.expo[k].src_type == LSO_AXIS && model.expo[k].src_idx == 0); }
        lib_cmd(LIB_LOAD_RADIO, 2, 0); step(2000); sim_pad_plug(true); step(2000); CHECK(model.slow.radio == 2);
        lib_cmd(LIB_DEL_RADIO, nid, 0); step(1200); CHECK(count() == n0 && model.slow.radio == 2);
        { const int16_t th = 0; for (int a = 0; a < 4; a++) sim_pad_axis(a, -32767); step(600); for (int a = 0; a < 4; a++) sim_pad_axis(a, th); step(600); }     // releases the throttle check
        CHECK(!model.flag(LF_THR_WARN));
        ui::goto_tab(ui::TAB_HOME); step(300);
    }

    if (full) {
        printf("[38] stick widgets: Gimbals with chosen channels / trims / reversed, and Stick + channels\n");
        HomeLayout& L = homeStore.layout();
        ui::goto_tab(ui::TAB_HOME); ui::home_rebuild(); ui::home_dbg_goto(0); step(300);
        int gp = -1, gi = -1; for (int p = 0; p < L.pages && gp < 0; p++) for (int i = 0; i < HOME_MAX_WIDGETS; i++) if (L.w[p][i] == HW_GIMBALS) { gp = p; gi = i; break; }
        CHECK(gp >= 0);
        sim_pad_axis(0, 16384); step(500);                                   // CH1 (aileron) ~ +50 %
        int x, y, ch1 = model.chPercent(0);
        if (gp >= 0) {
            CHECK(ui::home_dbg_stick_dot(gp, gi, 1, &x, &y) && x > 10);           // default: X of the right stick is CH1
            // in the editor: the left stick's X should be CH1
            ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_home_cfg_button()); step(300);
            { lv_obj_t* e = ui::homecfg_dbg_btn("edit", gp); CHECK(e); if (e) tap_obj(e); step(300); }
            { lv_obj_t* we = ui::homecfg_dbg_btn("wedit", gi); CHECK(we); if (we) tap_obj(we); step(300); }
            choose("Left stick X channel", 0); step(200);
            choose("Right stick X trim", 0); step(200);                       // the right X trim: none
            snap("D2_gimbals_setup");
            CHECK(L.wcfg[gp][gi][0] == 1 && L.wcfg[gp][gi][6] == HCFG_TRIM_NONE);
            ui::homecfg_close(); ui::goto_tab(ui::TAB_HOME); ui::home_dbg_goto(gp); step(500);
            CHECK(ui::home_dbg_stick_dot(gp, gi, 0, &x, &y) && x > 10);
            L.wcfg[gp][gi][0] = 1 | HCFG_INV; ui::home_rebuild(); ui::home_dbg_goto(gp); step(400);   // reversed
            CHECK(ui::home_dbg_stick_dot(gp, gi, 0, &x, &y) && x < -10);
            printf("    gimbals: left X = CH1 reversed -> dot x %d (CH1 %d%%)\n", x, ch1);
            memset(L.wcfg[gp][gi], 0, 8); ui::home_rebuild(); step(200);
        }
        // Stick + channels to the start of page 1
        for (int i = HOME_MAX_WIDGETS - 1; i > 0; i--) home_widget_swap(L, 0, i, i - 1);
        L.w[0][0] = HW_STICK; memset(L.wcfg[0][0], 0, 8); L.wcount[0][0] = L.wstart[0][0] = 0;
        home_sanitize(L); ui::home_rebuild(); ui::home_dbg_goto(0); step(500);
        CHECK(ui::home_dbg_stick_dot(0, 0, 0, &x, &y) && x > 10);               // default: X = CH1
        printf("    stick bars: %d %d %d %d (CH5..8 %d %d %d %d) caps '%s'\n", ui::home_dbg_stick_bar(0, 0, 0), ui::home_dbg_stick_bar(0, 0, 1), ui::home_dbg_stick_bar(0, 0, 2), ui::home_dbg_stick_bar(0, 0, 3),
               model.chPercent(4), model.chPercent(5), model.chPercent(6), model.chPercent(7), ui::home_dbg_stick_cap(0, 0, 0));
        for (int k = 0; k < 4; k++) CHECK(ui::home_dbg_stick_bar(0, 0, k) == model.chPercent((uint8_t)(4 + k)));
        CHECK(!strncmp(ui::home_dbg_stick_cap(0, 0, 0), "CH5", 3));
        L.wcfg[0][0][4] = 1; L.wcfg[0][0][0] = 2 | HCFG_INV; ui::home_rebuild(); ui::home_dbg_goto(0); step(400);   // bar 1: CH1; X: CH2 reversed
        CHECK(ui::home_dbg_stick_bar(0, 0, 0) == model.chPercent(0) && !strncmp(ui::home_dbg_stick_cap(0, 0, 0), "CH1", 3));
        { int x2, y2; CHECK(ui::home_dbg_stick_dot(0, 0, 0, &x2, &y2)); int c2 = model.chPercent(1); CHECK(c2 == 0 ? abs(x2) <= 1 : (x2 < 0) == (c2 > 0)); }
        snap("D3_stick_widget");
        ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_home_cfg_button()); step(300);
        { lv_obj_t* e = ui::homecfg_dbg_btn("edit", 0); if (e) tap_obj(e); step(300); lv_obj_t* we = ui::homecfg_dbg_btn("wedit", 0); CHECK(we); if (we) tap_obj(we); step(300); }
        choose("Bar 4 channel", 15); step(200); CHECK((L.wcfg[0][0][7] & 0x7F) == 16);
        snap("D4_stick_setup");
        ui::homecfg_close();
        // The old S3 home screen: 5 units, sticks, timer, link, CH5-8
        home_widget_remove(L, 0, 0); for (int i = HOME_MAX_WIDGETS - 1; i > 0; i--) home_widget_swap(L, 0, i, i - 1);
        L.w[0][0] = HW_CLASSIC; memset(L.wcfg[0][0], 0, 8); L.wcount[0][0] = L.wstart[0][0] = 0; home_sanitize(L);
        const WireTimer t0 = model.tm[0]; { WireTimer t = t0; t.enabled = 1; t.kind = 0; t.start_s = 300; cl->setTimer(0, t); }
        ui::goto_tab(ui::TAB_HOME); ui::home_rebuild(); ui::home_dbg_goto(0); step(600);
        CHECK(home_widget_units(L, 0, 0, 4) == 5 && ui::home_dbg_widget_type(0, 0) == HW_CLASSIC);
        CHECK(ui::home_dbg_stick_dot(0, 0, 1, &x, &y) && x > 10 && ui::home_dbg_stick_dot(0, 0, 0, &x, &y));       // right stick X = CH1
        for (int k = 0; k < 4; k++) CHECK(ui::home_dbg_stick_bar(0, 0, k) == model.chPercent((uint8_t)(4 + k)));
        snap("D5_classic_widget");
        { WireTimer t = t0; t.enabled = 1; t.kind = 1; cl->setTimer(0, t); } step(400); snap("D6_classic_countup"); cl->setTimer(0, t0); step(200);
        home_widget_remove(L, 0, 0); home_sanitize(L); ui::goto_tab(ui::TAB_HOME); ui::home_rebuild(); step(300);
        // button widgets of a fixed height (2 and 3 units), added from the list on a page of their own: 5 units together
        {   const HomeLayout keep = L; L = HomeLayout{}; L.pages = 1; memset(L.w[0], 0, sizeof L.w[0]); L.virt_toggle = 0x22; snprintf(L.virt_name[0], HOME_VIRT_NAME, "GEAR"); snprintf(L.virt_name[4], HOME_VIRT_NAME, "LIGHTS"); home_sanitize(L); ui::home_rebuild();
            ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_home_cfg_button()); step(300);
            { lv_obj_t* e = ui::homecfg_dbg_btn("edit", 0); CHECK(e); if (e) tap_obj(e); step(300); }
            for (uint8_t t : { (uint8_t)HW_VIRT_2U, (uint8_t)HW_VIRT_3U }) {
                lv_obj_t* aw = ui::homecfg_dbg_btn("addw", 0); CHECK(aw); if (!aw) break;
                tap_obj(aw); step(250); lv_obj_t* it = ui::choice_dbg_item(ui::homecfg_add_index(t)); CHECK(it); if (!it) break;
                lv_obj_scroll_to_view_recursive(it, LV_ANIM_OFF); step(100); if (t == HW_VIRT_2U) snap("D7_add_virt_list"); tap_obj(it); step(250);
            }
            CHECK(L.w[0][0] == HW_VIRT_2U && L.w[0][1] == HW_VIRT_3U && home_page_units(L, 0, 4) == 5);
            snap("D8_homecfg_virt_units");
            { lv_obj_t* we = ui::homecfg_dbg_btn("wedit", 1); CHECK(we); if (we) tap_obj(we); step(300); snap("D9_virt_units_setup"); tap_obj(ui::homecfg_dbg_back()); step(300); }
            ui::homecfg_close(); ui::goto_tab(ui::TAB_HOME); ui::home_dbg_goto(0); step(400);
            lv_area_t a[8]; for (int k = 0; k < 8; k++) { lv_obj_t* b = ui::home_dbg_virt(k); CHECK(b); if (b) lv_obj_get_coords(b, &a[k]); }
            for (int g = 0; g < 8; g += 4) CHECK(a[g].y1 == a[g + 1].y1 && a[g + 2].y1 > a[g].y2 && a[g].x1 == a[g + 2].x1 && a[g + 1].x1 > a[g].x2 && a[g + 3].x1 == a[g + 1].x1);   // 2 columns, 2 rows
            printf("    4 + 4 buttons: %dx%d and %dx%d, overflow %d\n", (int)lv_area_get_width(&a[0]), (int)lv_area_get_height(&a[0]), (int)lv_area_get_width(&a[4]), (int)lv_area_get_height(&a[4]), ui::home_dbg_overflow(0));
            CHECK(lv_area_get_height(&a[4]) > lv_area_get_height(&a[0]) && ui::home_dbg_overflow(0) <= 0);
            { int x1, y1; center(ui::home_dbg_virt(4), &x1, &y1); press(x1, y1); step(300); CHECK(g_link.virtMask() == 0x0010); snap("DA_home_virt_2x2"); release(); step(300); CHECK(g_link.virtMask() == 0); }
            tap_obj(ui::home_dbg_virt(1)); step(300); CHECK(g_link.virtMask() == 0x0002); tap_obj(ui::home_dbg_virt(1)); step(300); CHECK(g_link.virtMask() == 0);
            // the number of buttons can be set: 6 = 3 x 2, 8 = 4 x 2, 2 = one row; the height stays
            auto shape = [&](int w, int n, int* cols, int* rows) {
                *cols = *rows = 0; int f, c, ly = -1, y0 = -1; home_virt_range(L, 0, w, &f, &c); CHECK(c == n);
                for (int k = 0; k < c; k++) { lv_obj_t* b = ui::home_dbg_virt(f + k); CHECK(b); if (!b) return; lv_area_t r; lv_obj_get_coords(b, &r); if (r.y1 != ly) { ++*rows; ly = r.y1; } if (y0 < 0) y0 = r.y1; if (r.y1 == y0) ++*cols; } };
            const int h2 = lv_obj_get_height(ui::home_dbg_widget(0, 0)), h3 = lv_obj_get_height(ui::home_dbg_widget(0, 1));
            for (int pass = 0; pass < 2; pass++) {
                ui::goto_tab(ui::TAB_MODEL); step(100); tap_obj(ui::dbg_home_cfg_button()); step(300); tap_obj(ui::homecfg_dbg_btn("edit", 0)); step(300);
                for (int w = 0; w < 2; w++) { tap_obj(ui::homecfg_dbg_btn("wedit", w)); step(300); choose("Buttons in widget", pass ? (w ? 0 : 3) : (w ? 3 : 2)); step(250); tap_obj(ui::homecfg_dbg_back()); step(300); }
                if (pass == 0) snap("DB_homecfg_virt_count");
                ui::homecfg_close(); ui::goto_tab(ui::TAB_HOME); ui::home_dbg_goto(0); step(400);
                int c0, r0, c1, r1; shape(0, pass ? 8 : 6, &c0, &r0); shape(1, pass ? 2 : 8, &c1, &r1);
                printf("    button grids: %dx%d and %dx%d\n", c0, r0, c1, r1);
                CHECK(pass ? (c0 == 4 && r0 == 2 && c1 == 2 && r1 == 1) : (c0 == 3 && r0 == 2 && c1 == 4 && r1 == 2));
                CHECK(lv_obj_get_height(ui::home_dbg_widget(0, 0)) == h2 && lv_obj_get_height(ui::home_dbg_widget(0, 1)) == h3 && h2 == home_units_px(2) && h3 == home_units_px(3));
                snap(pass ? "DD_home_virt_4x2_2" : "DC_home_virt_3x2_4x2");
            }
            // 1 unit: one row; 4 units: two rows; the height does not depend on the number of buttons
            for (int pass = 0; pass < 3; pass++) {
                static const uint8_t C1[3] = { 8, 6, 4 }, C4[3] = { 8, 6, 2 };
                L.w[0][0] = HW_VIRT_1U; L.w[0][1] = HW_VIRT_4U; L.wcount[0][0] = C1[pass]; L.wcount[0][1] = C4[pass]; ui::home_rebuild(); ui::home_dbg_goto(0); step(400);
                int c0, r0, c1, r1; shape(0, C1[pass], &c0, &r0); shape(1, C4[pass], &c1, &r1); printf("    1 u: %dx%d, 4 u: %dx%d\n", c0, r0, c1, r1);
                CHECK(c0 == C1[pass] && r0 == 1 && (pass == 2 ? c1 == 2 && r1 == 1 : c1 == C4[pass] / 2 && r1 == 2));
                CHECK(lv_obj_get_height(ui::home_dbg_widget(0, 0)) == home_units_px(1) && lv_obj_get_height(ui::home_dbg_widget(0, 1)) == home_units_px(4));
                snap(pass == 0 ? "DE_home_virt_1u8_4u8" : pass == 1 ? "DF_home_virt_1u6_4u6" : "DG_home_virt_1u4_4u2");
            }
            L = keep; ui::home_rebuild(); step(300);
        }
        sim_pad_axis(0, 0); step(300);
    }

    printf("\n%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
