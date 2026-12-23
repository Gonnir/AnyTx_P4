#include "ui.h"
#include "theme.h"
#include "fx.h"
#include "widgets.h"
#include "curve.h"
#include "srcpick.h"
#include "inputs.h"
#include "gvars.h"
#include "controls.h"
#include "textkb.h"
#include "cal.h"
#include "wizard.h"
#include "timers.h"
#include "sf.h"
#include "sound.h"
#include "telem.h"
#include "logic.h"
#include "findmodel.h"
#include "mixes.h"
#include "gpslog.h"
#include "profiles.h"
#include "elrs.h"
#include "output.h"
#include "wireless.h"
#include "diag.h"
#include "learn.h"
#include "nav.h"
#include "home.h"
#include "pio.h"
#include "../app/battery.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <initializer_list>

namespace ui {

// ═══════════════════════════════════════════════════════════════════════════════
//  Layout (480×800, portrait – Guition JC4880P443):
//    status bar 56 | contents 668 | tab bar 76 (Home · Channels · Model · System)
//  On the tall display no paging is needed: Home shows the sticks, the timer,
//  the complete link statistics and channels CH5-12 on a single screen; Channels shows all 16 channels.
//  The old single long Settings list was split into two tabs: Model (settings belonging to the
//  model/profile) and System (radio link, input, safety, sound, display, device).
// ═══════════════════════════════════════════════════════════════════════════════
constexpr int SW = SCR_W, SH = SCR_H;

static const char* const MODE_OPTS[]  = { "USB controller", "SBUS input", "PPM input", "ELRS repeater", "Pot/Btn UART" };
static const char* const PORT_OPTS[]  = { "Port 1", "Port 2" };
static const char* const RAW_OPTS[]   = { "Auto", "Always raw" };
static const char* const LOSS_OPTS[]  = { "Hold channels", "Cut TX" };
static const char* const FS_OPTS[]    = { "Hold last", "Fixed value" };

struct Chans { lv_obj_t *page; lv_obj_t *row[16], *bar[16], *val[16], *name[16], *hint[16]; };
struct Edit  {
    lv_obj_t *page, *title, *bar, *val, *back, *list;
    lv_obj_t *mixHint, *mixBtn, *name, *rev, *min, *max, *sub, *curve, *fsMode, *fsVal, *fsValRow, *capBtn, *clrBtn;
    int ch = 0;
};
struct Sub { lv_obj_t *page = nullptr, *list = nullptr, *title = nullptr, *back = nullptr, *ret = nullptr; };   // submenu: its own page with a back button
struct Sett {
    lv_obj_t *themeSel, *fx, *wifiRow, *wifiBtn, *wifiHint, *dispOpen, *dispHint, *batOpen, *batHint, *batNow, *batCells, *batWarn, *batCrit, *batCal, *bright, *dimMin, *dimLvl, *dimLvlRow, *logOpen, *logHint, *logMode, *logLs, *logLsRow, *logPer, *logNow, *findBtn, *findHint;
    lv_obj_t *modelOpen, *modelSetHint, *sndHint, *inBtn, *cvBtn, *gvBtn, *ctlBtn, *trimRow, *trimHint, *trimStep, *trimVal[TRIM_MAX], *trimLbl[TRIM_MAX], *trimSnd;
    lv_obj_t *safetyRow, *usbRow, *usbPort, *usbPortHint, *safetyHint, *safetyOpen, *usbOpen, *deviceOpen, *thrChRow, *inactMinRow, *volRow, *storeHint, *memHint = nullptr, *modelHint, *devHint;
    lv_obj_t *page, *pageModel, *pageSys, *homeBtn, *pioBtn, *pioUse, *profOut, *mode, *outBtn, *modelId, *padPort, *rawHid, *diagBtn, *stall, *restartBtn, *safeBtn, *resetBtn, *loss, *grace, *thr, *thrCh, *inact, *inactMin, *calBtn, *wizBtn, *capBtn, *tmBtn, *sfBtn, *lsBtn, *mxBtn, *telBtn, *sndBtn, *profBtn, *devBtn, *elrsBtn;
};
struct Shell {
    Model* m = nullptr; LinkClient* link = nullptr;
    lv_obj_t *scr, *content, *tabbar, *tabBtn[TAB_COUNT], *tabInd[TAB_COUNT], *tabIcon[TAB_COUNT], *tabTxt[TAB_COUNT];
    lv_obj_t *pill, *pillDot, *pillTxt, *prof, *lqBars[4], *lqTxt, *saveBtn, *overlay, *ovTxt, *ovSub, *ovSpin, *batLbl = nullptr;
    bool batHave = false; uint32_t batMv = 0; uint8_t batLevel = 0, batShownLevel = 255; uint32_t batToastMs = 0; int batShownPct = -1; bool lqHidden = false;
    int tab = TAB_HOME; bool inEdit = false, inCal = false, inTimers = false, inSf = false, inSound = false, inTelem = false, inLogic = false, inMixes = false, inInputs = false, inCurves = false, inGvars = false, inControls = false, inFind = false, inProfiles = false, inElrs = false, inOutput = false, inDiag = false, inWireless = false, inWizard = false, inHomeCfg = false, inPio = false; uint32_t seenRev = 0xFFFFFFFF;
    int pillState = -1; bool saveShown = false;
    Chans chans; Edit edit; Sett sett;
    Sub subModel, subTrims, subSafety, subUsb, subDevice, subDisplay, subBattery, subLog; Sub* subOpen = nullptr;
    PanelPrefs* prefs = nullptr; void (*prefsChanged)() = nullptr;
    WifiCtl* wifi = nullptr; uint32_t wifiHintMs = 0; void (*restartFn)() = nullptr;
    char storage[64] = "";
} g;

// ─── helpers ──────────────────────────────────────────────────────────────────
static void fmt_pct(char* b, size_t n, int v) { snprintf(b, n, "%+d", v); }
static bool is_settings_tab(int t) { return t == TAB_MODEL || t == TAB_SYSTEM; }

// ═══ HOME ════════════════════════════════════════════════════════════════════
// The pages and widgets: ui/home.cpp; the editor is under Model > Home screen (saved per profile).
// The pages are built when first opened: this makes the start fast, and only what is used takes memory.
enum Page { PG_EDIT, PG_SETT, PG_CURVE, PG_INPUTS, PG_GVARS, PG_CONTROLS, PG_CAL, PG_WIZARD, PG_TIMERS, PG_SF, PG_SOUND, PG_TELEM, PG_LOGIC, PG_FINDMODEL, PG_MIXES, PG_PROFILES, PG_ELRS, PG_OUTPUT, PG_WIRELESS, PG_DIAG, PG_PIO, PG_HOMECFG, PG_COUNT };
static void need(Page p);
static void open_homecfg();

// ═══ CHANNELS (the outputs) ══════════════════════════════════════════════════
static void row_click(lv_event_t* e) { open_channel((int)(intptr_t)lv_event_get_user_data(e)); }

// all 16 channels on one screen: FORM_CH_COLS columns, the rows fill the height
static constexpr int CH_COLS = FORM_CH_COLS, CH_ROWS = 16 / CH_COLS, CH_W = (SW - 16 - (CH_COLS - 1) * 8) / CH_COLS;
static constexpr int CH_ROW_PITCH = (CONTENT_H - SY(6) - 3) / CH_ROWS, CH_ROW_H = CH_ROW_PITCH - SY(8);
static void build_channels(lv_obj_t* parent) {
    Chans& c = g.chans;
    c.page = make_plain(parent, 0, 0, SW, CONTENT_H);
    for (int i = 0; i < 16; i++) {
        int col_ = i / CH_ROWS, r = i % CH_ROWS; const int VW = CH_COLS > 2 ? 32 : 70, PADX = CH_COLS > 2 ? 7 : 12;
        lv_obj_t* row = make_card(c.page, 8 + col_ * (CH_W + 8), SY(6) + r * CH_ROW_PITCH, CH_W, CH_ROW_H, SY(14)); c.row[i] = row;
        make_pressable(row, SEL);
        char n[8]; snprintf(n, sizeof n, "CH%d", i + 1);
        c.name[i] = make_label(row, n, CH_COLS > 2 ? F14 : F16, MUTED); lv_obj_align(c.name[i], LV_ALIGN_TOP_LEFT, PADX, SY(6));
        if (CH_COLS > 2) { lv_label_set_long_mode(c.name[i], LV_LABEL_LONG_DOT); lv_obj_set_size(c.name[i], CH_W - 2 * PADX - VW, LH(18)); }
        c.val[i] = make_label(row, "+0", CH_COLS > 2 ? F14 : F20, TEXT); lv_obj_set_width(c.val[i], VW); lv_obj_set_style_text_align(c.val[i], LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_align(c.val[i], LV_ALIGN_TOP_RIGHT, -PADX, CH_COLS > 2 ? SY(6) : SY(5));
        c.hint[i] = make_label(row, "", F12, DIM); lv_obj_set_pos(c.hint[i], PADX, SY(30)); lv_obj_set_width(c.hint[i], CH_W - 2 * PADX - (CH_COLS > 2 ? 0 : 4)); lv_label_set_long_mode(c.hint[i], LV_LABEL_LONG_DOT);
        c.bar[i] = make_bar(row, CH_W - 2 * PADX, SY(10), true, BAR2, BAR, -100, 100); lv_obj_align(c.bar[i], LV_ALIGN_BOTTOM_MID, 0, -SY(8));
        lv_obj_remove_flag(c.bar[i], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(row, row_click, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    }
}
// Summary of the channel: the sources of its mix lines ("I1 Ail + T5"), and if not default, the settings of the output
static void channel_summary(int i, char* t, size_t n) {
    const Model& m = *g.m; int k = 0, cnt = 0; t[0] = 0;
    for (const auto& l : m.mixl) if (l.src_type != LSO_NONE && l.dest == i) {
        char s[24]; src_name(l.src_type, l.src_idx, s, sizeof s);
        if (cnt < 2) k += snprintf(t + k, n - k, "%s%s", cnt ? " + " : "", s);
        cnt++; if (k >= (int)n - 1) break;
    }
    if (cnt > 2 && k < (int)n - 1) k += snprintf(t + k, n - k, " +%d", cnt - 2);
    if (!cnt) snprintf(t, n, "No mix");
    const WireOutput& o = m.out[i];
    if ((o.flags & OUT_REVERSE) && (size_t)k < n - 6) k += snprintf(t + k, n - k, "  REV");
}
static void refresh_channels() {
    char t[64], nm[16];
    for (int i = 0; i < 16; i++) {
        channel_summary(i, t, sizeof t); set_text_if_changed(g.chans.hint[i], t);
        char lb[24]; io_name(g.m->out[i].name, IO_NAME, nm, sizeof nm);
        snprintf(lb, sizeof lb, nm[0] ? "CH%d %s" : "CH%d", i + 1, nm); set_text_if_changed(g.chans.name[i], lb);
    }
}
static void update_channels() {
    const Model& m = *g.m; char b[12];
    for (int i = 0; i < 16; i++) {
        int p = m.chPercent(i); bool ov = m.have_slow && (m.slow.override_mask >> i) & 1;
        lv_bar_set_value(g.chans.bar[i], p, LV_ANIM_OFF);
        fmt_pct(b, sizeof b, p); set_text_if_changed(g.chans.val[i], b);
        lv_obj_set_style_text_color(g.chans.val[i], col(ov ? VIO : TEXT), 0);
        lv_obj_set_style_text_color(g.chans.name[i], col(ov ? VIO : MUTED), 0);
    }
}

// ═══ OUTPUT EDIT (EdgeTX Outputs) ════════════════════════════════════════════
template <typename F> static void out_set(F f) { WireOutput o = g.m->out[g.edit.ch]; f(o); if (output_valid(o)) g.link->setOutput((uint8_t)g.edit.ch, o); }
static void open_mixes_for(int ch);
// Captures the current output as the failsafe value: fs_value = % of the output, mode = Fixed value.
static void capture_failsafe(int from, int to) {
    for (int i = from; i < to; i++) {
        int pct = ((int)g.m->fast.ch[i] - 172) * 200 / (1811 - 172) - 100; if (pct < -100) pct = -100; if (pct > 100) pct = 100;
        WireOutput o = g.m->out[i]; o.fs_value = (int8_t)pct; o.fs_mode = 1; g.link->setOutput((uint8_t)i, o);
    }
}
static void back_click(lv_event_t*) { g.inEdit = false; lv_obj_add_flag(g.edit.page, LV_OBJ_FLAG_HIDDEN); lv_obj_remove_flag(g.chans.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.chans.page, FX_BACK); }
static void vis(lv_obj_t* o, bool show) { if (show) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }

static void refresh_edit() {
    Edit& e = g.edit; const WireOutput& o = g.m->out[e.ch];
    char t[96], nm[16];
    io_name(o.name, IO_NAME, nm, sizeof nm);
    snprintf(t, sizeof t, nm[0] ? "CH%d  %s" : "Channel %d", e.ch + 1, nm); set_title(e.title, t);
    lv_label_set_text(lv_obj_get_child(e.name, 0), nm[0] ? nm : "(none)");
    channel_summary(e.ch, t, sizeof t); set_text_if_changed(e.mixHint, t);
    switch_set(e.rev, (o.flags & OUT_REVERSE) != 0);
    if (!num_field_busy(e.min)) num_field_set(e.min, o.min);
    if (!num_field_busy(e.max)) num_field_set(e.max, o.max);
    if (!num_field_busy(e.sub)) num_field_set(e.sub, o.subtrim);
    if (!choice_field_busy(e.curve)) choice_field_set(e.curve, o.curve > 0 ? o.curve : o.curve < 0 ? CURVE_MAX - o.curve : 0);
    if (!choice_field_busy(e.fsMode)) choice_field_set(e.fsMode, o.fs_mode > 1 ? 0 : o.fs_mode);
    if (!num_field_busy(e.fsVal)) num_field_set(e.fsVal, o.fs_value);
    vis(e.fsValRow, o.fs_mode == 1);
}
static void refresh_edit_fwd() { refresh_edit(); }

static void build_edit(lv_obj_t* parent) {
    Edit& e = g.edit;
    e.page = make_plain(parent, 0, 0, SW, CONTENT_H); lv_obj_add_flag(e.page, LV_OBJ_FLAG_HIDDEN);
    e.back = back_button(e.page);
    lv_obj_add_event_cb(e.back, back_click, LV_EVENT_CLICKED, nullptr);
    e.title = make_title(e.page, "Channel 1", F20, TEXT); lv_obj_set_pos(e.title, 128, SY(12));
    e.bar = make_bar(e.page, 130, SY(10), true, BAR2, BAR, -100, 100); lv_obj_set_pos(e.bar, 276, SY(19));
    e.val = make_label(e.page, "+0", F16, TEXT); lv_obj_set_width(e.val, 52); lv_obj_set_style_text_align(e.val, LV_TEXT_ALIGN_RIGHT, 0); lv_obj_set_pos(e.val, 414, SY(14));
    e.list = make_list(e.page, HEAD_H, CONTENT_H - HEAD_H);
    static const NumSpec sMin = { -100, 0, 1, 0, "%", "Lower limit" }, sMax = { 0, 100, 1, 0, "%", "Upper limit" },
                         sSub = { -1000, 1000, 1, 1, "%", "Subtrim" }, sFV = { -100, 100, 1, 0, "%", "Failsafe value" };
    lv_obj_t* r = row_card(e.list, "Mixes", "", &e.mixHint);
    lv_obj_set_width(e.mixHint, 290); lv_label_set_long_mode(e.mixHint, LV_LABEL_LONG_DOT);
    e.mixBtn = pill_button(r, "Edit  " LV_SYMBOL_RIGHT, 112, ACC); row_right(e.mixBtn); make_pressable(r, SEL);
    lv_obj_add_event_cb(e.mixBtn, [](lv_event_t*) { open_mixes_for(g.edit.ch); }, LV_EVENT_CLICKED, nullptr);
    lv_obj_add_event_cb(r, [](lv_event_t*) { open_mixes_for(g.edit.ch); }, LV_EVENT_CLICKED, nullptr);
    r = row_card(e.list, "Name", "Shown on the channel list");
    e.name = pill_button(r, "", 160); row_right(e.name);
    lv_obj_add_event_cb(e.name, [](lv_event_t*) {
        char cur[IO_NAME + 1]; io_name(g.m->out[g.edit.ch].name, IO_NAME, cur, sizeof cur);
        textkb_open_ex("Channel name", cur, IO_NAME, TK_FULL, [](bool ok, const char* t, void*) {
            if (ok) out_set([&](WireOutput& o) { io_set_name(o.name, IO_NAME, t); }); }, nullptr);
    }, LV_EVENT_CLICKED, nullptr);
    r = row_card(e.list, "Reverse", "Servo direction");
    e.rev = switch_create(r, false, [](bool on, void*) { out_set([&](WireOutput& o) { if (on) o.flags |= OUT_REVERSE; else o.flags &= (uint8_t)~OUT_REVERSE; }); }, nullptr);
    lv_obj_align(e.rev, LV_ALIGN_RIGHT_MID, -14, 0);
    r = row_card(e.list, "Min", "Travel at -100%");
    e.min = num_field_create(r, sMin, -100, [](int32_t v, void*) { out_set([&](WireOutput& o) { o.min = (int8_t)v; }); }, nullptr); row_right(e.min);
    r = row_card(e.list, "Max", "Travel at +100%");
    e.max = num_field_create(r, sMax, 100, [](int32_t v, void*) { out_set([&](WireOutput& o) { o.max = (int8_t)v; }); }, nullptr); row_right(e.max);
    r = row_card(e.list, "Subtrim", "Centre shift");
    e.sub = num_field_create(r, sSub, 0, [](int32_t v, void*) { out_set([&](WireOutput& o) { o.subtrim = (int16_t)v; }); }, nullptr); row_right(e.sub);
    { int n; const char* const* opts = curve_opts(true, true, &n);
      r = row_card(e.list, "Curve", "Output curve (CV)");
      e.curve = choice_field_create(r, "Output curve", opts, n, 0, [](int i, void*) {
          out_set([&](WireOutput& o) { o.curve = (int8_t)(i == 0 ? 0 : i <= CURVE_MAX ? i : -(i - CURVE_MAX)); }); }, nullptr);
      row_right(e.curve); }
    r = row_card(e.list, "Failsafe", "Behaviour on link loss");
    e.fsMode = choice_field_create(r, "Failsafe mode", FS_OPTS, 2, 0, [](int i, void*) { out_set([&](WireOutput& o) { o.fs_mode = (uint8_t)i; }); }, nullptr); row_right(e.fsMode);
    r = row_card(e.list, "Failsafe value", "Output while the link is lost"); e.fsValRow = r; lv_obj_set_style_bg_color(r, col(SUBROW), 0);
    e.fsVal = num_field_create(r, sFV, 0, [](int32_t v, void*) { out_set([&](WireOutput& o) { o.fs_value = (int8_t)v; }); }, nullptr); row_right(e.fsVal);
    r = row_card(e.list, "Capture failsafe", "Use the current output as the value");
    e.capBtn = pill_button(r, LV_SYMBOL_DOWNLOAD "  Capture", 132, ACC); row_right(e.capBtn);
    lv_obj_add_event_cb(e.capBtn, [](lv_event_t*) { capture_failsafe(g.edit.ch, g.edit.ch + 1); toast(LV_SYMBOL_OK "  Failsafe value captured", OK); }, LV_EVENT_CLICKED, nullptr);
    r = row_card(e.list, "Reset output", "Full travel, no subtrim, normal");
    e.clrBtn = pill_button(r, LV_SYMBOL_REFRESH "  Reset", 132, WARN); row_right(e.clrBtn);
    lv_obj_add_event_cb(e.clrBtn, [](lv_event_t*) {
        out_set([&](WireOutput& o) { WireOutput d = output_default(); memcpy(d.name, o.name, IO_NAME); o = d; });
        toast(LV_SYMBOL_OK "  Output reset", OK);
    }, LV_EVENT_CLICKED, nullptr);
    lv_obj_t* nl = make_label(e.list, "Applied last, as in EdgeTX: the output curve, then the subtrim, then min / max scale the "
                                      "travel, then the direction. What drives the channel is set in its mixes.", F14, MUTED);
    lv_obj_set_width(nl, 452); lv_label_set_long_mode(nl, LV_LABEL_LONG_WRAP); lv_obj_set_style_pad_left(nl, 6, 0);
}

static void update_edit() {
    Edit& e = g.edit; const Model& m = *g.m; int p = m.chPercent(e.ch); char b[12];
    lv_bar_set_value(e.bar, p, LV_ANIM_OFF); fmt_pct(b, sizeof b, p); set_text_if_changed(e.val, b);
}

// ═══ SUBMENUS ═════════════════════════════════════════════════════════════════
static void refresh_settings();
static void sub_close_all() { if (g.subOpen) { lv_obj_add_flag(g.subOpen->page, LV_OBJ_FLAG_HIDDEN); g.subOpen = nullptr; } }
static void sub_back_click(lv_event_t* e) {
    Sub* sb = (Sub*)lv_event_get_user_data(e);
    lv_obj_add_flag(sb->page, LV_OBJ_FLAG_HIDDEN); g.subOpen = nullptr;
    refresh_settings();
    lv_obj_remove_flag(sb->ret, LV_OBJ_FLAG_HIDDEN); fx_reveal(sb->ret, FX_BACK);
}
static void sub_open(Sub& sb) {
    lv_obj_add_flag(sb.ret, LV_OBJ_FLAG_HIDDEN); lv_obj_remove_flag(sb.page, LV_OBJ_FLAG_HIDDEN); g.subOpen = &sb;
    lv_obj_scroll_to_y(sb.list, 0, LV_ANIM_OFF); fx_reveal(sb.page, FX_FWD);
}
static void sub_open_click(lv_event_t* e) { sub_open(*(Sub*)lv_event_get_user_data(e)); }
static void build_sub(Sub& sb, lv_obj_t* parent, const char* title, lv_obj_t* ret) {
    sb.ret = ret; sb.page = make_plain(parent, 0, 0, SW, CONTENT_H); lv_obj_add_flag(sb.page, LV_OBJ_FLAG_HIDDEN);
    sb.back = back_button(sb.page); lv_obj_add_event_cb(sb.back, sub_back_click, LV_EVENT_CLICKED, &sb);
    sb.title = make_title(sb.page, title, F20, TEXT); lv_obj_set_pos(sb.title, 128, SY(12));
    sb.list = make_list(sb.page, HEAD_H, CONTENT_H - HEAD_H);
}
// Row leading to a submenu: title, live summary, arrow
static lv_obj_t* sub_row(lv_obj_t* list, const char* title, const char* hint, Sub& target, lv_obj_t** hintOut, lv_obj_t** openBtn) {
    lv_obj_t* r = row_card(list, title, hint, hintOut); lv_obj_set_style_bg_color(r, col(SUBROW), 0);
    lv_obj_t* b = pill_button(r, "Open  " LV_SYMBOL_RIGHT, 112, ACC); row_right(b); make_pressable(r, SEL);
    lv_obj_add_event_cb(r, sub_open_click, LV_EVENT_CLICKED, &target); lv_obj_add_event_cb(b, sub_open_click, LV_EVENT_CLICKED, &target);
    if (openBtn) *openBtn = b;
    return r;
}

// ═══ SETTINGS ════════════════════════════════════════════════════════════════
template <typename F> static void mut_global(F f) { WireGlobal v = g.m->global; f(v); g.link->setGlobal(v); }
template <typename F> static void mut_sound(F f)  { WireSound v = g.m->sound;  f(v); g.link->setSound(v); }

static void refresh_settings();
static void open_cal();
static void cal_back(); static void open_wizard();
static void open_timers();
static void timers_back();
// Output of the profile: if it means another output than the running one, restarts after a confirmation (the engine saves and restarts).
static int g_pendingProfOut = 0;
static void profile_out_done(bool ok, void*) {
    if (!ok) { choice_field_set(g.sett.profOut, g.m->prof.out_sel <= 4 ? g.m->prof.out_sel : 0); return; }
    WireProfileMeta pm = g.m->prof; pm.out_sel = (uint8_t)g_pendingProfOut; g.link->setProfileMeta(pm);
    toast(LV_SYMBOL_REFRESH "  Restarting AnyTx", WARN);
}
static void profile_out_pick(int i) {
    if (i == g.m->prof.out_sel) return;
    int eff = profile_effective_out((uint8_t)i, g.m->global.out_mode);
    if (eff == g.m->slow.out_mode) { WireProfileMeta pm = g.m->prof; pm.out_sel = (uint8_t)i; g.link->setProfileMeta(pm); return; }
    g_pendingProfOut = i;
    static char msg[120]; snprintf(msg, sizeof msg, "This profile will use %s. AnyTx saves and restarts to switch the output.", out_name(eff));
    dialog_confirm("Change output?", msg, "Save and restart", WARN, false, profile_out_done, nullptr);
}
static void open_profiles();
static void open_devices();
static void open_elrs();
static void open_output();
static void open_wireless();
static void open_diag();
static void open_sound();
static void open_telem();
static void open_logic();
static void open_mixes();
static void open_inputs();
static void open_curves();
static void open_gvars();
static void open_controls();
static void open_find();
static void open_sf();
static void sf_back();
static void open_pio();
static int g_pendingMode = 0;
static void mode_confirmed(bool ok, void*) {
    if (ok) mut_global([&](WireGlobal& v) { v.mode = (uint8_t)g_pendingMode; });
    else refresh_settings();                                     // the picker returns to the actual value
}
static void mode_changed(int i, void*) {
    if (i == g.m->global.mode) return;
    g_pendingMode = i;
    dialog_confirm("Switch input device?", "Channels are reset and AnyTx restarts to re-plumb the receiver.", "Switch", WARN, false, mode_confirmed, nullptr);
}
// ── USB port: controller (Input) or PC. The engine saves the change and restarts. ──
static const char* const USB_PORT_OPTS[] = { "Input", "PC" };
static int g_pendingUsb = 0;
static void usb_port_confirmed(bool ok, void*) {
    if (!ok) { refresh_settings(); return; }
    mut_global([&](WireGlobal& v) { v.usb_port = (uint8_t)g_pendingUsb; });
    toast(LV_SYMBOL_REFRESH "  Restarting AnyTx", WARN);
}
static void usb_port_changed(int i, void*) {
    if (i == g.m->global.usb_port) return;
    if (g.m->slow.out_mode == 2) {                               // the port belongs to the joystick now: the two do not work at the same time
        toast(i ? "Saved" : "Saved - the USB joystick output keeps the port", i ? OK : WARN);
        mut_global([&](WireGlobal& v) { v.usb_port = (uint8_t)i; });
        return;
    }
    g_pendingUsb = i;
    dialog_confirm(i ? "Give the USB port to the PC?" : "Use the USB port for controllers?",
                   i ? "AnyTx restarts. USB controllers can't be used as input until you switch back."
                     : "AnyTx restarts and reads gamepads and radios on the " FORM_USB_PORT ".", "Save and restart", WARN, false, usb_port_confirmed, nullptr);
}
static void refresh_usb_port() {
    Sett& s = g.sett; const Model& m = *g.m; const char* t; bool warn = false;
    if (!choice_field_busy(s.usbPort)) choice_field_set(s.usbPort, m.global.usb_port ? 1 : 0);
    if (m.slow.usb_run == 0)            t = "Gamepad, radio, CRSF";
    else if (m.flag(LF_SAFE_MODE))      { t = "PC: safe mode"; warn = true; }
    else if (m.slow.out_mode == 2)      { t = "PC: USB joystick"; warn = m.global.mode == 0; }
    else if (m.global.usb_port == 0)    { t = "PC: BOOT was held"; warn = true; }
    else if (m.global.mode == 0)        { t = "PC: USB controllers are off"; warn = true; }
    else                                t = "Connected to a PC";
    set_text_if_changed(s.usbPortHint, t);
    lv_obj_set_style_text_color(s.usbPortHint, col(warn ? WARN : MUTED), 0);
}
static void capture_all_done(bool ok, void*) {
    if (!ok) return; capture_failsafe(0, LINK_NUM_CHANNELS); toast(LV_SYMBOL_OK "  Failsafe captured on all channels", OK);
}

static void build_settings(lv_obj_t* parent) {
    Sett& s = g.sett;
    // two tabs, two separate pages: Model and System
    s.pageModel = make_plain(parent, 0, 0, SW, CONTENT_H); lv_obj_add_flag(s.pageModel, LV_OBJ_FLAG_HIDDEN);
    s.pageSys   = make_plain(parent, 0, 0, SW, CONTENT_H); lv_obj_add_flag(s.pageSys, LV_OBJ_FLAG_HIDDEN);
    s.page = s.pageModel;
    build_sub(g.subModel, parent, "Model settings", s.pageModel);
    build_sub(g.subTrims, parent, "Trims", s.pageModel);
    build_sub(g.subSafety, parent, "Safety", s.pageSys);
    build_sub(g.subUsb, parent, "USB controller options", s.pageSys);
    build_sub(g.subDevice, parent, "Device", s.pageSys);
    build_sub(g.subDisplay, parent, "Display", s.pageSys);
    build_sub(g.subBattery, parent, "Battery", s.pageSys);
    build_sub(g.subLog, parent, "Flight log", s.pageSys);
    lv_obj_t* listM = make_list(s.pageModel, 0, CONTENT_H);
    lv_obj_t* listS = make_list(s.pageSys, 0, CONTENT_H);
    lv_obj_t* list = listM;
    auto add = [&](const char* title, const char* hint) { return row_card(list, title, hint); };
    auto right = [](lv_obj_t* f) { row_right(f); };
    lv_obj_t* r;
    auto sec = [&](const char* t) { lv_obj_t* l = make_title(list, t, F14, ACC); lv_obj_set_style_pad_top(l, SY(10), 0); lv_obj_set_style_pad_left(l, 6, 0); };
    auto open_row = [&](const char* title, const char* hint, lv_obj_t** btn, void (*fn)(), const char* label = "Open  " LV_SYMBOL_RIGHT) {
        lv_obj_t* rr = add(title, hint); *btn = pill_button(rr, label, 112, ACC); right(*btn);
        lv_obj_add_event_cb(*btn, [](lv_event_t* e) { ((void (*)())lv_event_get_user_data(e))(); }, LV_EVENT_CLICKED, (void*)fn);
        make_pressable(rr, SEL); lv_obj_add_event_cb(rr, [](lv_event_t* e) { ((void (*)())lv_event_get_user_data(e))(); }, LV_EVENT_CLICKED, (void*)fn);
        return rr;
    };
    static const NumSpec sGrace = { 0, 5000, 100, 0, "ms", "Link loss grace" };
    static const NumSpec sThrCh = { 1, 16, 1, 0, "", "Throttle channel" };
    static const NumSpec sMid   = { 0, 255, 1, 0, "", "Model ID" };
    static const NumSpec sInact = { 1, 60, 1, 0, "min", "Inactivity time" };

    // ════ MODEL tab: everything that is saved with the model / profile ════
    sec("Active model");
    r = open_row("Models", "Save, load and manage this input device's models", &s.profBtn, open_profiles);
    s.modelHint = lv_obj_get_child(r, 1);                                         // subtitle of the row: the active radio / model
    lv_obj_set_width(s.modelHint, 290); lv_label_set_long_mode(s.modelHint, LV_LABEL_LONG_DOT);
    open_row("Setup wizard", "Plane, car or boat in a few steps", &s.wizBtn, open_wizard, "Start  " LV_SYMBOL_RIGHT);
    sub_row(list, "Model settings", "", g.subModel, &s.modelSetHint, &s.modelOpen);       // output, Model ID
    lv_obj_set_width(s.modelSetHint, 290); lv_label_set_long_mode(s.modelSetHint, LV_LABEL_LONG_DOT);
    sec("Mixing");
    open_row("Inputs", "Sticks with rates, expo, curves, trims", &s.inBtn, open_inputs);
    open_row("Mixes", "What drives each channel", &s.mxBtn, open_mixes);
    open_row("Curves", "Custom curves CV1-CV16", &s.cvBtn, open_curves);
    open_row("Global variables", "GV1-GV9", &s.gvBtn, open_gvars);
    s.trimRow = sub_row(list, "Trims", "", g.subTrims, &s.trimHint, nullptr);
    lv_obj_set_width(s.trimHint, 290); lv_label_set_long_mode(s.trimHint, LV_LABEL_LONG_DOT);
    sec("Switches and functions");
    open_row("Logic switches", "Conditions to use as switches", &s.lsBtn, open_logic);
    open_row("Special functions", "Switch-driven actions", &s.sfBtn, open_sf);
    open_row("Timers", "Countdown / count-up", &s.tmBtn, open_timers);
    sec("Telemetry and screen");
    open_row("Telemetry", "Sensors and alarms", &s.telBtn, open_telem);
    r = open_row("Find model", "", &s.findBtn, open_find);                       // the last GPS position with a QR code
    s.findHint = lv_obj_get_child(r, 1); lv_obj_set_width(s.findHint, 290); lv_label_set_long_mode(s.findHint, LV_LABEL_LONG_DOT);
    open_row("Home screen", "Pages, widgets, virtual controls", &s.homeBtn, open_homecfg);       // saved per profile

    // ── Model settings submenu (saved with the profile) ──
    list = g.subModel.list;
    r = add("Output", "For this profile; another output restarts");
    {   static const char* const PO[] = { "Device default", "CRSF (ELRS)", "PPM trainer", "USB joystick" };
        s.profOut = choice_field_create(r, "Profile output", PO, 4, 0, [](int i, void*) { profile_out_pick(i); }, nullptr); right(s.profOut); }
    r = add("Model ID", "ELRS model match, 0 = off");
    s.modelId = num_field_create(r, sMid, 0, [](int32_t x, void*) { WireProfileMeta pm = g.m->prof; pm.model_id = (uint8_t)x; g.link->setProfileMeta(pm); }, nullptr); right(s.modelId);

    // ── Trims submenu: the model's trims T1..T8 (their buttons belong to the radio: System › Controls) ──
    list = g.subTrims.list;
    {   static const NumSpec sTS = { 1, 25, 1, 0, "%", "Trim step" };
        static const NumSpec sTV = { -100, 100, 1, 0, "%", "Trim value" };
        r = add("Trim step", "Size of one button press");
        s.trimStep = num_field_create(r, sTS, 1, [](int32_t x, void*) { WireTrims t = g.m->trims; t.step = (uint8_t)x; g.link->setTrims(t); }, nullptr); right(s.trimStep);
        for (int t = 0; t < TRIM_MAX; t++) {
            char tt[6]; snprintf(tt, sizeof tt, "T%d", t + 1);
            r = row_card(list, tt, "", &s.trimLbl[t]);
            s.trimVal[t] = num_field_create(r, sTV, 0, [](int32_t x, void* u) { WireTrims w = g.m->trims; w.v[(intptr_t)u] = (int8_t)x; g.link->setTrims(w); }, (void*)(intptr_t)t);
            right(s.trimVal[t]);
        }
        r = add("Trim sounds", "Beep at the ends and the centre");
        s.trimSnd = switch_create(r, true, [](bool on, void*) { WireProfileMeta pm = g.m->prof; pm.trim_sound_off = on ? 0 : 0xFFFF; g.link->setProfileMeta(pm); }, nullptr);
        lv_obj_align(s.trimSnd, LV_ALIGN_RIGHT_MID, -14, 0);
        r = add("Centre all trims", "Set T1-T8 back to 0");
        lv_obj_t* b = pill_button(r, LV_SYMBOL_REFRESH "  Centre", 132, ACC); right(b);
        lv_obj_add_event_cb(b, [](lv_event_t*) { WireTrims t = g.m->trims; memset(t.v, 0, sizeof t.v); g.link->setTrims(t); toast(LV_SYMBOL_OK "  Trims centred", OK); }, LV_EVENT_CLICKED, nullptr);
    }

    // ════ SYSTEM tab ════
    list = listS;
    sec("Radio link");
    open_row("ELRS Setup", "Rate, power, bind", &s.elrsBtn, open_elrs);
    open_row("Output setup", "Signal, wiring, PPM", &s.outBtn, open_output);
    if (g.wifi) {
        s.wifiRow = row_card(list, "Wireless", "", &s.wifiHint);                  // Wi-Fi for the AnyTxCompanion web application
        s.wifiBtn = pill_button(s.wifiRow, "Open  " LV_SYMBOL_RIGHT, 112, ACC); right(s.wifiBtn);
        lv_obj_add_event_cb(s.wifiBtn, [](lv_event_t*) { open_wireless(); }, LV_EVENT_CLICKED, nullptr);
    }
    sec("Input device");
    r = open_row("Input devices", "Choose, add, bind or delete", &s.devBtn, open_devices);
    s.devHint = lv_obj_get_child(r, 1); lv_obj_set_width(s.devHint, 290); lv_label_set_long_mode(s.devHint, LV_LABEL_LONG_DOT);
    open_row("Controls", "Teach sticks, pots, buttons and trims", &s.ctlBtn, open_controls);
    open_row("Calibration", "Range, centre, deadband", &s.calBtn, open_cal);
    r = add("Panel buttons and pots", "Use Panel I/O with this input device");       // the radio's (System > Panel I/O)
    s.pioUse = switch_create(r, false, [](bool on, void*) { WireProfileMeta pm = g.m->prof; pm.panel_io = on ? 1 : 0; g.link->setProfileMeta(pm); }, nullptr);
    lv_obj_align(s.pioUse, LV_ALIGN_RIGHT_MID, -14, 0);
    open_row("Panel I/O", "Wired buttons, pots, RP2040 expander", &s.pioBtn, open_pio);
    r = add("Input type", "USB, SBUS, PPM, CRSF or UART");
    s.mode = choice_field_create(r, "Input type", MODE_OPTS, 5, 0, mode_changed, nullptr); right(s.mode);
    r = row_card(list, "USB port", "", &s.usbPortHint); lv_obj_set_width(s.usbPortHint, 208); lv_label_set_long_mode(s.usbPortHint, LV_LABEL_LONG_DOT);
    s.usbPort = choice_field_create(r, "USB port", USB_PORT_OPTS, 2, 0, usb_port_changed, nullptr); right(s.usbPort);
    if (!FORM_USB_SHARED) lv_obj_add_flag(r, LV_OBJ_FLAG_HIDDEN);
    s.usbRow = sub_row(list, "USB options", "Pad port, raw HID, stall recovery", g.subUsb, nullptr, &s.usbOpen);          // only with a USB controller
    sec("Sound and alerts");
    r = open_row("Sound setup", "", &s.sndBtn, open_sound);                     // the sound belongs to the device (not per profile)
    s.sndHint = lv_obj_get_child(r, 1); lv_obj_set_width(s.sndHint, 290); lv_label_set_long_mode(s.sndHint, LV_LABEL_LONG_DOT);
    s.safetyRow = sub_row(list, "Safety", "", g.subSafety, &s.safetyHint, &s.safetyOpen);
    sec("Display and power");
    sub_row(list, "Display", "", g.subDisplay, &s.dispHint, &s.dispOpen);
    sub_row(list, "Battery", "", g.subBattery, &s.batHint, &s.batOpen);
    sec("System");
    sub_row(list, "Flight log", "", g.subLog, &s.logHint, &s.logOpen);             // CSV to the SD card (global)
    lv_obj_set_width(s.logHint, 290); lv_label_set_long_mode(s.logHint, LV_LABEL_LONG_DOT);
    open_row("Input info", "USB, raw, axes, link", &s.diagBtn, open_diag);
    sub_row(list, "Device", "Storage, restart, safe mode, factory reset", g.subDevice, nullptr, &s.deviceOpen);

    // ── USB options submenu ──
    lv_obj_t* ul = g.subUsb.list;
    r = row_card(ul, "Pad port", "USB port of the pad");
    s.padPort = choice_field_create(r, "Pad port", PORT_OPTS, 2, 0, [](int i, void*) { mut_global([&](WireGlobal& v) { v.hid_port = (uint8_t)i; }); }, nullptr); right(s.padPort);
    r = row_card(ul, "Raw HID", "Bypass the descriptor parser");
    s.rawHid = choice_field_create(r, "Raw HID", RAW_OPTS, 2, 0, [](int i, void*) { mut_global([&](WireGlobal& v) { v.force_raw_hid = (uint8_t)i; }); }, nullptr); right(s.rawHid);
    r = row_card(ul, "Stall recovery", "Restart stuck HID");
    s.stall = switch_create(r, false, [](bool on, void*) { mut_global([&](WireGlobal& v) { v.stall_recovery = on; }); }, nullptr); lv_obj_align(s.stall, LV_ALIGN_RIGHT_MID, -14, 0);

    // ── Safety submenu ──
    lv_obj_t* sl = g.subSafety.list;
    r = row_card(sl, "On link loss", "Action if input disappears");
    s.loss = choice_field_create(r, "On link loss", LOSS_OPTS, 2, 0, [](int i, void*) { mut_global([&](WireGlobal& v) { v.loss_action = (uint8_t)i; }); }, nullptr); right(s.loss);
    r = row_card(sl, "Loss grace", "Delay before it triggers");
    s.grace = num_field_create(r, sGrace, 1000, [](int32_t x, void*) { mut_global([&](WireGlobal& v) { v.loss_grace_ms = (uint16_t)x; }); }, nullptr); right(s.grace);
    r = row_card(sl, "Throttle check", "Warn if throttle is high");
    s.thr = switch_create(r, false, [](bool on, void*) { mut_global([&](WireGlobal& v) { v.thr_check = on; }); }, nullptr); lv_obj_align(s.thr, LV_ALIGN_RIGHT_MID, -14, 0);
    r = row_card(sl, "Throttle channel", nullptr); s.thrChRow = r;
    s.thrCh = num_field_create(r, sThrCh, 3, [](int32_t x, void*) { mut_global([&](WireGlobal& v) { v.thr_ch = (uint8_t)(x - 1); }); }, nullptr); right(s.thrCh);
    r = row_card(sl, "Inactivity alert", "Beep when sticks idle");
    s.inact = switch_create(r, false, [](bool on, void*) { mut_global([&](WireGlobal& v) { v.inact_enabled = on; }); }, nullptr); lv_obj_align(s.inact, LV_ALIGN_RIGHT_MID, -14, 0);
    r = row_card(sl, "Inactivity time", nullptr); s.inactMinRow = r;
    s.inactMin = num_field_create(r, sInact, 5, [](int32_t x, void*) { mut_global([&](WireGlobal& v) { v.inact_minutes = (uint8_t)x; }); }, nullptr); right(s.inactMin);
    r = row_card(sl, "Capture failsafe", "Store outputs as failsafe");
    s.capBtn = pill_button(r, LV_SYMBOL_DOWNLOAD "  Capture", 132, ACC); right(s.capBtn);
    lv_obj_add_event_cb(s.capBtn, [](lv_event_t*) {
        dialog_confirm("Capture failsafe?", "Every channel's current output becomes its failsafe value and the mode is set to Fixed value.", "Hold to capture", ACC, true, capture_all_done, nullptr);
    }, LV_EVENT_CLICKED, nullptr);

    // ── Display submenu ──
    static const NumSpec sBr  = { 5, 100, 5, 0, "%", "Brightness" };
    static const NumSpec sDm  = { 0, 60, 1, 0, "min", "Power save after" };
    static const NumSpec sDl  = { 1, 100, 1, 0, "%", "Power save brightness" };
    lv_obj_t* yl = g.subDisplay.list;
    r = row_card(yl, "Theme", "Applied after a restart");
    {   static const char* names[8]; int n = theme_count(); for (int i = 0; i < n && i < 8; i++) names[i] = theme_name(i);
        s.themeSel = choice_field_create(r, "Theme", names, n < 8 ? n : 8, g.prefs ? g.prefs->theme : 1, [](int i, void*) {
            if (!g.prefs || i == g.prefs->theme) return;
            g.prefs->theme = (uint8_t)i; prefs_sanitize(*g.prefs); if (g.prefsChanged) g.prefsChanged();
            dialog_confirm("Restart to apply?", "The panel restarts now to load the new theme. Your settings are kept.", "Restart", ACC, false,
                [](bool ok, void*) { if (ok && g.restartFn) g.restartFn(); }, nullptr);
        }, nullptr); right(s.themeSel); }
    r = row_card(yl, "Menu animations", "Glitch scan between screens");
    s.fx = switch_create(r, !g.prefs || g.prefs->menu_fx, [](bool on, void*) {
        if (!g.prefs) return; g.prefs->menu_fx = on ? 1 : 0; fx_enable(on); if (g.prefsChanged) g.prefsChanged();
    }, nullptr); lv_obj_align(s.fx, LV_ALIGN_RIGHT_MID, -14, 0);
    r = row_card(yl, "Brightness", "Backlight while in use");
    s.bright = num_field_create(r, sBr, 80, [](int32_t x, void*) { if (!g.prefs) return; g.prefs->brightness = (uint8_t)x; prefs_sanitize(*g.prefs); if (g.prefsChanged) g.prefsChanged(); refresh_settings(); }, nullptr); right(s.bright);
    r = row_card(yl, "Power save after", "Minutes without touch, 0 = never");
    s.dimMin = num_field_create(r, sDm, 2, [](int32_t x, void*) { if (!g.prefs) return; g.prefs->dim_minutes = (uint8_t)x; prefs_sanitize(*g.prefs); if (g.prefsChanged) g.prefsChanged(); refresh_settings(); }, nullptr); right(s.dimMin);
    r = row_card(yl, "Power save brightness", "Dimmed backlight, touch wakes it"); s.dimLvlRow = r;
    s.dimLvl = num_field_create(r, sDl, 15, [](int32_t x, void*) { if (!g.prefs) return; g.prefs->dim_brightness = (uint8_t)x; prefs_sanitize(*g.prefs); if (g.prefsChanged) g.prefsChanged(); refresh_settings(); }, nullptr); right(s.dimLvl);

    // ── Battery submenu ──
    {   static const NumSpec sBc = { 1, 4, 1, 0, nullptr, "Battery cells" };
        static const NumSpec sBw = { 300, 390, 5, 2, "V", "Warning level per cell" };
        static const NumSpec sBk = { 280, 370, 5, 2, "V", "Critical level per cell" };
        static const NumSpec sBa = { 900, 1100, 1, 1, "%", "Voltage calibration" };
        lv_obj_t* bl = g.subBattery.list;
        r = row_card(bl, "Pack voltage", "", &s.batNow);
        r = row_card(bl, "Cells in series", "2 = 2S Li-ion (8.4 V full)");
        s.batCells = num_field_create(r, sBc, 2, [](int32_t x, void*) { if (!g.prefs) return; g.prefs->bat_cells = (uint8_t)x; prefs_sanitize(*g.prefs); if (g.prefsChanged) g.prefsChanged(); refresh_settings(); }, nullptr); right(s.batCells);
        r = row_card(bl, "Low battery warning", "Per cell, amber alert");
        s.batWarn = num_field_create(r, sBw, 350, [](int32_t x, void*) { if (!g.prefs) return; g.prefs->bat_warn_mv = (uint16_t)(x * 10); prefs_sanitize(*g.prefs); if (g.prefsChanged) g.prefsChanged(); refresh_settings(); }, nullptr); right(s.batWarn);
        r = row_card(bl, "Critical level", "Per cell, red alert");
        s.batCrit = num_field_create(r, sBk, 330, [](int32_t x, void*) { if (!g.prefs) return; g.prefs->bat_crit_mv = (uint16_t)(x * 10); prefs_sanitize(*g.prefs); if (g.prefsChanged) g.prefsChanged(); refresh_settings(); }, nullptr); right(s.batCrit);
        r = row_card(bl, "Calibration", "Adjust until it matches a multimeter");
        s.batCal = num_field_create(r, sBa, 1000, [](int32_t x, void*) { if (!g.prefs) return; g.prefs->bat_cal = (uint16_t)x; prefs_sanitize(*g.prefs); if (g.prefsChanged) g.prefsChanged(); refresh_settings(); }, nullptr); right(s.batCal);
    }

    // ── Flight log submenu ──
    {   static const char* const LM[] = { "Off", "While telemetry", "While a logic switch" };
        static const char* const LP[] = { "0.2 s", "0.5 s", "1 s", "2 s", "5 s" };
        static const uint8_t LPV[] = { 2, 5, 10, 20, 50 };
        lv_obj_t* ll = g.subLog.list;
        r = row_card(ll, "Recording", "", &s.logNow); lv_obj_set_width(s.logNow, 440); lv_label_set_long_mode(s.logNow, LV_LABEL_LONG_DOT);
        r = row_card(ll, "Record", "When to write the log");
        s.logMode = choice_field_create(r, "Log mode", LM, 3, 1, [](int i, void*) { if (!g.prefs) return; g.prefs->log_mode = (uint8_t)i; prefs_sanitize(*g.prefs); if (g.prefsChanged) g.prefsChanged(); refresh_settings(); }, nullptr); right(s.logMode);
        r = row_card(ll, "Logic switch", "Logs while it is on"); s.logLsRow = r;
        s.logLs = choice_field_create(r, "Log logic switch", logic_ls_opts(), LS_MAX, 0, [](int i, void*) { if (!g.prefs) return; g.prefs->log_ls = (uint8_t)i; if (g.prefsChanged) g.prefsChanged(); refresh_settings(); }, nullptr); right(s.logLs);
        r = row_card(ll, "Interval", "One row every");
        s.logPer = choice_field_create(r, "Log interval", LP, 5, 2, [](int i, void*) { if (!g.prefs) return; g.prefs->log_period = LPV[i < 5 ? i : 2]; prefs_sanitize(*g.prefs); if (g.prefsChanged) g.prefsChanged(); refresh_settings(); }, nullptr); right(s.logPer);
        lv_obj_t* n = make_label(ll, "Logs go to the SD card as CSV files (anytx/logs/<model>-001.csv): GPS, battery, altitude, attitude, "
                                     "link quality, flight mode and all 16 channels. Open them in a spreadsheet or a log viewer.", F14, MUTED);
        lv_obj_set_width(n, 452); lv_label_set_long_mode(n, LV_LABEL_LONG_WRAP); lv_obj_set_style_pad_left(n, 6, 0);
    }

    // ── Device submenu ──
    
    lv_obj_t* dl = g.subDevice.list;
    r = row_card(dl, "Storage", "", &s.storeHint);                    // where the settings and the models are (SD or internal flash)
    lv_obj_set_width(s.storeHint, 440);
    r = row_card(dl, "Free memory", "", &s.memHint);                  // the smallest value shows how much reserve was left under load
    lv_obj_set_width(s.memHint, 440);
    r = row_card(dl, "Restart AnyTx", "Saves settings, then reboots");
    s.restartBtn = pill_button(r, LV_SYMBOL_REFRESH "  Restart", 132, WARN); right(s.restartBtn);
    lv_obj_add_event_cb(s.restartBtn, [](lv_event_t*) {
        dialog_confirm("Restart AnyTx?", "Settings are saved first. The link reconnects by itself.", "Restart", WARN, false, [](bool ok, void*) { if (ok) g.link->command(CMD_REBOOT, 0); }, nullptr);
    }, LV_EVENT_CLICKED, nullptr);
    r = row_card(dl, "Safe mode", "No USB host");
    s.safeBtn = pill_button(r, LV_SYMBOL_WARNING "  Safe", 132, WARN); right(s.safeBtn);
    lv_obj_add_event_cb(s.safeBtn, [](lv_event_t*) {
        dialog_confirm("Restart in safe mode?", "AnyTx starts without the USB host so settings stay reachable if a controller blocks it.", "Restart", WARN, false, [](bool ok, void*) { if (ok) g.link->command(CMD_REBOOT_SAFE, 0); }, nullptr);
    }, LV_EVENT_CLICKED, nullptr);
    r = row_card(dl, "Factory reset", "Erase settings, profiles");
    s.resetBtn = pill_button(r, LV_SYMBOL_TRASH "  Reset", 132, BAD); right(s.resetBtn);
    lv_obj_add_event_cb(s.resetBtn, [](lv_event_t*) {
        dialog_confirm("Factory reset?", "Every setting and saved profile is erased and AnyTx restarts. This can't be undone.", "Hold to erase", BAD, true, [](bool ok, void*) { if (ok) g.link->command(CMD_FACTORY_RESET, 0xA5); }, nullptr);
    }, LV_EVENT_CLICKED, nullptr);
}
static void refresh_settings() {
    Sett& s = g.sett; const WireGlobal& gl = g.m->global; const WireSound& so = g.m->sound;
    if (!choice_field_busy(s.mode)) choice_field_set(s.mode, gl.mode < 5 ? gl.mode : 0);
    vis(s.usbRow, gl.mode == 0);                                                    // pad port / raw HID / stall only with a USB controller
    if (!num_field_busy(s.modelId)) num_field_set(s.modelId, g.m->prof.model_id);
    switch_set(s.pioUse, g.m->prof.panel_io != 0);
    if (!choice_field_busy(s.profOut)) choice_field_set(s.profOut, g.m->prof.out_sel <= 4 ? g.m->prof.out_sel : 0);
    refresh_usb_port();
    if (!choice_field_busy(s.padPort)) choice_field_set(s.padPort, gl.hid_port ? 1 : 0);
    if (!choice_field_busy(s.rawHid)) choice_field_set(s.rawHid, gl.force_raw_hid ? 1 : 0);
    switch_set(s.stall, gl.stall_recovery);
    if (!choice_field_busy(s.loss)) choice_field_set(s.loss, gl.loss_action < 2 ? gl.loss_action : 0);
    if (!num_field_busy(s.grace))   num_field_set(s.grace, gl.loss_grace_ms);
    switch_set(s.thr, gl.thr_check); if (!num_field_busy(s.thrCh)) num_field_set(s.thrCh, gl.thr_ch + 1);
    vis(s.thrChRow, gl.thr_check);                                                  // throttle channel only with the check switched on
    {   char t[80];                                                                 // summaries on the rows leading to submenus
        int k = so.enabled ? snprintf(t, sizeof t, "Voice on, volume %d", so.volume) : snprintf(t, sizeof t, "Voice off");
        if (g.prefs) snprintf(t + k, sizeof t - k, "  -  beeps %s", g.prefs->beep_on ? "on" : "off");
        set_text_if_changed(s.sndHint, t);
        static const char* const PO[] = { "Device default output", "CRSF (ELRS)", "PPM trainer", "USB joystick" };
        k = snprintf(t, sizeof t, "%s", PO[g.m->prof.out_sel <= 3 ? g.m->prof.out_sel : 0]);
        if (g.m->prof.model_id) k += snprintf(t + k, sizeof t - k, ", ID %u", g.m->prof.model_id);
        set_text_if_changed(s.modelSetHint, t);
        const WireTrims& tr = g.m->trims; k = snprintf(t, sizeof t, "Step %d%%", tr.step);
        for (int i = 0; i < TRIM_MAX && k < (int)sizeof t - 8; i++) if (tr.v[i]) k += snprintf(t + k, sizeof t - k, ", T%d %+d", i + 1, tr.v[i]);
        set_text_if_changed(s.trimHint, t);
        if (!num_field_busy(s.trimStep)) num_field_set(s.trimStep, tr.step);
        for (int i = 0; i < TRIM_MAX; i++) {
            if (!num_field_busy(s.trimVal[i])) num_field_set(s.trimVal[i], tr.v[i]);
            char owner[CTL_NAME + 1] = "", u[24], d[24], h[64];
            for (const auto& c : g.m->ctl) if (c.type && c.trim == i + 1) io_name(c.name, CTL_NAME, owner, sizeof owner);
            trim_btn_label(g.m->tbtn.up[i], u, sizeof u); trim_btn_label(g.m->tbtn.dn[i], d, sizeof d);
            if (g.m->tbtn.up[i] == 0xFF && g.m->tbtn.dn[i] == 0xFF) snprintf(h, sizeof h, "%s%sno buttons", owner, owner[0] ? ": " : "");
            else snprintf(h, sizeof h, "%s%s%s / %s", owner, owner[0] ? ": " : "", u, d);
            set_text_if_changed(s.trimLbl[i], h);
        }
        switch_set(s.trimSnd, g.m->prof.trim_sound_off == 0); }
    switch_set(s.inact, gl.inact_enabled); if (!num_field_busy(s.inactMin)) num_field_set(s.inactMin, gl.inact_minutes);
    vis(s.inactMinRow, gl.inact_enabled);                                           // time only with the alarm switched on
    if (g.prefs) {
        const PanelPrefs& pp = *g.prefs; char d[64];
        if (!num_field_busy(s.bright)) num_field_set(s.bright, pp.brightness);
        if (!choice_field_busy(s.themeSel)) choice_field_set(s.themeSel, pp.theme);
        switch_set(s.fx, pp.menu_fx != 0);
        if (!num_field_busy(s.dimMin)) num_field_set(s.dimMin, pp.dim_minutes);
        if (!num_field_busy(s.dimLvl)) num_field_set(s.dimLvl, pp.dim_brightness);
        {   static const char* const LMS[] = { "Off", "While telemetry", "While L" };
            static const uint8_t LPV[] = { 2, 5, 10, 20, 50 }; int lp = 2; for (int k = 0; k < 5; k++) if (LPV[k] == pp.log_period) lp = k;
            if (!choice_field_busy(s.logMode)) choice_field_set(s.logMode, pp.log_mode);
            logic_ls_opts(); if (!choice_field_busy(s.logLs)) choice_field_set(s.logLs, pp.log_ls);
            if (!choice_field_busy(s.logPer)) choice_field_set(s.logPer, lp);
            vis(s.logLsRow, pp.log_mode == 2);
            char lt[48]; if (pp.log_mode == 2) snprintf(lt, sizeof lt, "While L%u, every %u.%u s", pp.log_ls + 1, pp.log_period / 10, pp.log_period % 10);
            else if (pp.log_mode == 1) snprintf(lt, sizeof lt, "%s, every %u.%u s", LMS[1], pp.log_period / 10, pp.log_period % 10); else snprintf(lt, sizeof lt, "Off");
            set_text_if_changed(s.logHint, lt); }
        vis(s.dimLvlRow, pp.dim_minutes > 0);                                        // dim level only with power saving switched on
        if (pp.dim_minutes) snprintf(d, sizeof d, "Brightness %d%%  -  dims to %d%% after %d min", pp.brightness, pp.dim_brightness < pp.brightness ? pp.dim_brightness : pp.brightness, pp.dim_minutes);
        else snprintf(d, sizeof d, "Brightness %d%%  -  power save off", pp.brightness);
        set_text_if_changed(s.dispHint, d);
    }
    if (g.prefs) {
        const PanelPrefs& pp = *g.prefs; char d[96];
        if (!num_field_busy(s.batCells)) num_field_set(s.batCells, pp.bat_cells);
        if (!num_field_busy(s.batWarn))  num_field_set(s.batWarn, pp.bat_warn_mv / 10);
        if (!num_field_busy(s.batCrit))  num_field_set(s.batCrit, pp.bat_crit_mv / 10);
        if (!num_field_busy(s.batCal))   num_field_set(s.batCal, pp.bat_cal);
        BatCfg bc; bc.cells = pp.bat_cells;
        if (g.batHave) {
            int pct = bat_percent(g.batMv / (bc.cells ? bc.cells : 1));
            snprintf(d, sizeof d, "%lu.%02lu V  -  about %d%%%s", (unsigned long)(g.batMv / 1000), (unsigned long)(g.batMv % 1000) / 10, pct, g.batLevel == BAT_CRIT ? "  -  CRITICAL" : g.batLevel == BAT_LOW ? "  -  LOW" : "");
        } else snprintf(d, sizeof d, "Not wired (set PIN_VBAT_ADC)");
        set_text_if_changed(s.batNow, d); set_text_if_changed(s.batHint, d);
    }
    char t[96]; int n = snprintf(t, sizeof t, "%s on loss", gl.loss_action ? "Cut TX" : "Hold");
    if (gl.thr_check) n += snprintf(t + n, sizeof t - n, "  -  throttle CH%d", gl.thr_ch + 1);
    if (gl.inact_enabled) snprintf(t + n, sizeof t - n, "  -  idle %d min", gl.inact_minutes);
    set_text_if_changed(s.safetyHint, t);
    set_text_if_changed(s.storeHint, g.storage[0] ? g.storage : "Restart, safe mode, factory reset");
    if (s.modelHint) {
        const Model& m = *g.m;
        if (m.have_slow && m.slow.radio) snprintf(t, sizeof t, "%s  (of %s)", m.slow.model ? m.slow.prof_name : "Model not saved", m.slow.radio_name);
        else snprintf(t, sizeof t, "Not saved yet");
        set_text_if_changed(s.modelHint, t);
        if (s.devHint) {
            if (m.have_slow && m.slow.radio) snprintf(t, sizeof t, "In use: %s", m.slow.radio_name); else snprintf(t, sizeof t, "None loaded  -  choose or add one");
            set_text_if_changed(s.devHint, t);
        }
    }
}

static void cal_back() { g.inCal = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void timers_back() { g.inTimers = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void open_timers() { g.inTimers = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); need(PG_TIMERS); timers_open(); }
static void sf_back() { g.inSf = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void open_sf() { g.inSf = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); need(PG_SF); sf_open(); }
static void sound_back() { g.inSound = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void open_sound() { g.inSound = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); need(PG_SOUND); sound_open(); }
static void telem_back() { g.inTelem = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void open_telem() { g.inTelem = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); need(PG_TELEM); telem_open(); }
static void logic_back() { g.inLogic = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void open_logic() { g.inLogic = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); need(PG_LOGIC); logic_open(); }
static bool g_mixFromEdit = false, g_curveFromMix = false;
static void mixes_back() {
    g.inMixes = false;
    if (g_mixFromEdit) { g_mixFromEdit = false; refresh_edit(); lv_obj_remove_flag(g.edit.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.edit.page, FX_BACK); return; }
    refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK);
}
static void open_mixes() { g.inMixes = true; g_mixFromEdit = false; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); need(PG_MIXES); mixes_open(); }
static void open_mixes_for(int ch) { g.inMixes = true; g_mixFromEdit = true; lv_obj_add_flag(g.edit.page, LV_OBJ_FLAG_HIDDEN); need(PG_MIXES); mixes_open(ch); }
static void inputs_back() { g.inInputs = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void open_inputs() { g.inInputs = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); need(PG_INPUTS); inputs_open(); }
static void curves_back() {
    if (g_curveFromMix) { g_curveFromMix = false; g.inCurves = false; g.inMixes = true; mixes_resume(); return; }   // back to the mix line
    g.inCurves = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void open_curves() { g_curveFromMix = false; g.inCurves = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); need(PG_CURVE); curve_open(); }
static void open_curve_from_mix(int idx) { g.inMixes = false; g.inCurves = true; g_curveFromMix = true; mixes_suspend(); need(PG_CURVE); curve_open(idx, true); }
static void gvars_back() { g.inGvars = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void open_gvars() { g.inGvars = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); need(PG_GVARS); gvars_open(); }
static void controls_back() { g.inControls = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void open_controls() { g.inControls = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); need(PG_CONTROLS); controls_open(); }
static void find_back() { g.inFind = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void open_find() { if (g.tab != TAB_MODEL) goto_tab(TAB_MODEL); g.inFind = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); need(PG_FINDMODEL); findmodel_open(); }
static void profiles_back() { g.inProfiles = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void open_profiles() { g.inProfiles = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); need(PG_PROFILES); profiles_open(PROF_MODELS); }
static void open_devices() { g.inProfiles = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); need(PG_PROFILES); profiles_open(PROF_DEVICES); }
static void elrs_back() { g.inElrs = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void open_elrs() { g.inElrs = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); need(PG_ELRS); elrs_open(); }
static void output_back() { g.inOutput = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void open_output() { g.inOutput = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); need(PG_OUTPUT); output_open(); }
static void wireless_back() { g.inWireless = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void open_wireless() { g.inWireless = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); need(PG_WIRELESS); wireless_open(); }
static void diag_back() { g.inDiag = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void open_diag() { g.inDiag = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); need(PG_DIAG); diag_open(); }
static void wizard_back() { g.inWizard = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void open_wizard() { g.inWizard = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); need(PG_WIZARD); wizard_open(); }
static void homecfg_back() { g.inHomeCfg = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void open_homecfg() {
    if (g.tab != TAB_MODEL) goto_tab(TAB_MODEL);
    g.inHomeCfg = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); need(PG_HOMECFG); homecfg_open();
}
static void pio_back() { g.inPio = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void open_pio() { g.inPio = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); need(PG_PIO); pio_open(); }
static void open_cal() { g.inCal = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); need(PG_CAL); cal_open(); }

// ═══ STATUS BAR, TAB BAR, FRAME ═══════════════════════════════════════════════
static void save_click(lv_event_t*) { g.link->commit(false); }

static void pulse_exec(void* o, int32_t v) { lv_obj_set_style_opa((lv_obj_t*)o, (lv_opa_t)v, 0); }
static void pulse(lv_obj_t* o, bool on) {
    lv_anim_delete(o, pulse_exec); lv_obj_set_style_opa(o, LV_OPA_COVER, 0);
    if (!on) return;
    lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, o); lv_anim_set_exec_cb(&a, pulse_exec);
    lv_anim_set_values(&a, 255, 70); lv_anim_set_duration(&a, 650); lv_anim_set_playback_duration(&a, 650);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE); lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out); lv_anim_start(&a);
}

constexpr bool ONE = FORM_ONE_LINE_BARS;
constexpr int PROF_X = ONE ? 90 : 14, PROF_W = 120;
static void build_statusbar(lv_obj_t* scr) {
    lv_obj_t* bar = make_plain(scr, 0, 0, SW, BAR_H);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(bar, col(g_flat ? BG0 : BG1), 0);
    lv_obj_set_style_border_width(bar, 1, 0); lv_obj_set_style_border_side(bar, LV_BORDER_SIDE_BOTTOM, 0); lv_obj_set_style_border_color(bar, col(LINE), 0);
    // Two-row (P4: logo, the model's name below it) or one-row (S3: the name next to the logo) layout
    lv_obj_t* a = make_label(bar, "ANY", F24, LOGO); lv_obj_set_pos(a, ONE ? 10 : 14, ONE ? 2 : 4);
    lv_obj_t* t = make_label(bar, "TX", F24, TEXT); lv_obj_align_to(t, a, LV_ALIGN_OUT_RIGHT_MID, 2, 0);
    // name of the active profile; a tap opens the profiles
    g.prof = make_label(bar, "", F12, MUTED); lv_obj_set_size(g.prof, PROF_W, LV_SIZE_CONTENT); lv_label_set_long_mode(g.prof, LV_LABEL_LONG_DOT); lv_obj_set_pos(g.prof, PROF_X, ONE ? 7 : 34);
    lv_obj_add_flag(g.prof, LV_OBJ_FLAG_CLICKABLE); lv_obj_set_ext_click_area(g.prof, 10);
    lv_obj_add_event_cb(g.prof, [](lv_event_t*) { goto_tab(TAB_MODEL); open_profiles(); }, LV_EVENT_CLICKED, nullptr);

    const int PH = ONE ? 20 : 30;
    g.pill = make_plain(bar, 0, (BAR_H - PH) / 2, 150, PH); lv_obj_set_style_radius(g.pill, R(PH / 2), 0);
    lv_obj_set_style_bg_opa(g.pill, theme_light() ? LV_OPA_10 : LV_OPA_20, 0); lv_obj_set_style_border_width(g.pill, 1, 0);
    g.pillDot = make_plain(g.pill, 12, 10, 9, 9); lv_obj_set_style_radius(g.pillDot, R(LV_RADIUS_CIRCLE), 0); lv_obj_set_style_bg_opa(g.pillDot, LV_OPA_COVER, 0);
    g.pillTxt = make_label(g.pill, "", F14, TEXT); lv_obj_set_pos(g.pillTxt, 28, 5);
    if (ONE) { lv_obj_set_pos(g.pillDot, 10, 5); lv_obj_set_size(g.pillDot, 8, 8); lv_obj_set_pos(g.pillTxt, 24, 1); }

    for (int i = 0; i < 4; i++) {
        const int bh = ONE ? 5 + i * 4 : 7 + i * 5;
        g.lqBars[i] = make_plain(bar, (ONE ? 410 : 404) + i * 8, (ONE ? 22 : 38) - bh, 6, bh);
        lv_obj_set_style_radius(g.lqBars[i], R(2), 0); lv_obj_set_style_bg_opa(g.lqBars[i], LV_OPA_COVER, 0); lv_obj_set_style_bg_color(g.lqBars[i], col(DIM), 0);
    }
    const int TY = ONE ? 5 : 17;
    g.lqTxt = make_label(bar, "", F16, MUTED); lv_obj_set_pos(g.lqTxt, ONE ? 446 : 440, TY);

    g.batLbl = make_label(bar, "", F16, TEXT); lv_obj_set_width(g.batLbl, 90); lv_obj_set_style_text_align(g.batLbl, LV_TEXT_ALIGN_RIGHT, 0); lv_obj_set_pos(g.batLbl, 380, TY); lv_obj_add_flag(g.batLbl, LV_OBJ_FLAG_HIDDEN);
    const int VH = ONE ? 22 : 34;
    g.saveBtn = make_card(bar, 318, (BAR_H - VH) / 2, 74, VH, VH / 2); make_pressable(g.saveBtn, KOK); if (ONE) lv_obj_set_ext_click_area(g.saveBtn, 8);
    lv_obj_set_style_bg_color(g.saveBtn, col(0x13A57A), 0); lv_obj_set_style_bg_grad_color(g.saveBtn, col(0x0B7A5C), 0);
    lv_obj_set_style_border_color(g.saveBtn, col(OK), 0); lv_obj_set_style_border_opa(g.saveBtn, LV_OPA_COVER, 0);
    lv_obj_t* sl = make_label(g.saveBtn, LV_SYMBOL_SAVE " Save", F14, TEXT); lv_obj_center(sl);
    lv_obj_add_event_cb(g.saveBtn, save_click, LV_EVENT_CLICKED, nullptr); lv_obj_add_flag(g.saveBtn, LV_OBJ_FLAG_HIDDEN);
}

// The status pill is in the middle but never covers the logo / profile name, and if the Save button is visible, it goes before it.
static void place_pill() {
    int w = lv_obj_get_width(g.pill), right = g.saveShown ? 312 : 396;
    int x = (SW - w) / 2; if (x + w > right) x = right - w; if (x < 138) x = 138;
    if (ONE) lv_obj_set_width(g.prof, x - PROF_X - 8 < PROF_W ? x - PROF_X - 8 : PROF_W);   // one row: the name reaches up to the pill
    lv_obj_set_x(g.pill, x);
}
enum PillState { P_NOLINK, P_PROTO, P_LOADING, P_FAILSAFE, P_TXCUT, P_THR, P_NOMOD, P_BATLOW, P_BATCRIT, P_OK, P_COUNT };
static void update_statusbar() {
    const Model& m = *g.m; int st; const char* txt; uint32_t c;
    if (m.proto_mismatch)        { st = P_PROTO;    txt = "PROTOCOL MISMATCH"; c = BAD; }
    else if (!m.linked)          { st = P_NOLINK;   txt = "ENGINE STARTING";  c = BAD; }
    else if (!m.synced)          { st = P_LOADING;  txt = "LOADING CONFIG";    c = WARN; }
    else if (m.flag(LF_FAILSAFE)){ st = P_FAILSAFE; txt = "FAILSAFE";          c = BAD; }
    else if (m.flag(LF_TX_CUT))  { st = P_TXCUT;    txt = "TX CUT";            c = BAD; }
    else if (m.flag(LF_THR_WARN)){ st = P_THR;      txt = "THROTTLE HIGH";     c = WARN; }
    else if (!m.flag(LF_MODULE)) { st = P_NOMOD;    txt = m.slow.out_mode == 2 ? "NO PC (USB)" : m.slow.out_mode == 1 ? "PPM OUT" : "NO ELRS MODULE";
                                   c = m.slow.out_mode == 1 ? OK : WARN; }
    else if (g.batHave && g.batLevel == BAT_CRIT) { st = P_BATCRIT; txt = "BATTERY CRITICAL"; c = BAD; }
    else if (g.batHave && g.batLevel == BAT_LOW)  { st = P_BATLOW;  txt = "LOW BATTERY";      c = WARN; }
    else                         { st = P_OK;       txt = "READY";             c = OK; }
    if (st != g.pillState || strcmp(lv_label_get_text(g.pillTxt), txt)) {   // the text may change in the same state too
        g.pillState = st;
        set_text_if_changed(g.pillTxt, txt);
        lv_obj_set_style_text_color(g.pillTxt, col(c), 0);
        lv_obj_set_style_bg_color(g.pill, col(c), 0); lv_obj_set_style_border_color(g.pill, col(c), 0); lv_obj_set_style_border_opa(g.pill, theme_light() ? LV_OPA_COVER : LV_OPA_40, 0);
        lv_obj_set_style_bg_color(g.pillDot, col(c), 0);
        lv_obj_set_style_shadow_width(g.pillDot, 10, 0); lv_obj_set_style_shadow_color(g.pillDot, col(c), 0); lv_obj_set_style_shadow_opa(g.pillDot, LV_OPA_60, 0);
        lv_obj_update_layout(g.pillTxt);
        int w = lv_obj_get_x(g.pillTxt) + lv_obj_get_width(g.pillTxt) + (ONE ? 12 : 16); lv_obj_set_width(g.pill, w);
        place_pill();
        pulse(g.pillDot, st != P_OK);
    }
    // With battery measurement the battery takes the place of LQ (bars + number); the link quality stays on the Home/Diagnostics screen
    if (g.batHave != g.lqHidden) {
        g.lqHidden = g.batHave;
        for (int i = 0; i < 4; i++) { if (g.lqHidden) lv_obj_add_flag(g.lqBars[i], LV_OBJ_FLAG_HIDDEN); else lv_obj_remove_flag(g.lqBars[i], LV_OBJ_FLAG_HIDDEN); }
        if (g.lqHidden) lv_obj_add_flag(g.lqTxt, LV_OBJ_FLAG_HIDDEN); else lv_obj_remove_flag(g.lqTxt, LV_OBJ_FLAG_HIDDEN);
    }
    // profile name, LQ
    char b[24];
    set_text_if_changed(g.prof, m.have_slow && m.slow.model && m.slow.prof_name[0] ? m.slow.prof_name : "not saved");
    int lq = m.have_slow && m.flag(LF_LINK_OK) ? m.slow.link.lq : 0;
    int n = lq >= 90 ? 4 : lq >= 70 ? 3 : lq >= 40 ? 2 : lq > 0 ? 1 : 0;
    uint32_t lc = lq >= 80 ? OK : (lq >= 50 ? WARN : (lq > 0 ? BAD : DIM));
    for (int i = 0; i < 4; i++) lv_obj_set_style_bg_color(g.lqBars[i], col(i < n ? lc : LINE), 0);
    if (lq) snprintf(b, sizeof b, "%d", lq); else snprintf(b, sizeof b, "--");
    set_text_if_changed(g.lqTxt, b); lv_obj_set_style_text_color(g.lqTxt, col(lq ? TEXT : DIM), 0);
    if (g.batLbl) {
        if (!g.batHave) { if (g.batShownPct != -2) { g.batShownPct = -2; lv_obj_add_flag(g.batLbl, LV_OBJ_FLAG_HIDDEN); } }
        else {
            BatCfg bc; if (g.prefs) bc.cells = g.prefs->bat_cells;
            int pct = bat_percent(g.batMv / (bc.cells ? bc.cells : 1));
            char bb[32]; snprintf(bb, sizeof bb, "%s %lu.%02luV", pct >= 85 ? LV_SYMBOL_BATTERY_FULL : pct >= 60 ? LV_SYMBOL_BATTERY_3 : pct >= 35 ? LV_SYMBOL_BATTERY_2 : pct >= 12 ? LV_SYMBOL_BATTERY_1 : LV_SYMBOL_BATTERY_EMPTY, (unsigned long)(g.batMv / 1000), (unsigned long)(g.batMv % 1000) / 10);
            set_text_if_changed(g.batLbl, bb); lv_obj_remove_flag(g.batLbl, LV_OBJ_FLAG_HIDDEN);
            if (g.batLevel != g.batShownLevel) {
                lv_obj_set_style_text_color(g.batLbl, col(g.batLevel == BAT_CRIT ? BAD : g.batLevel == BAT_LOW ? WARN : TEXT), 0);
                pulse(g.batLbl, g.batLevel == BAT_CRIT);
                if (g.batShownLevel != 255 && g.batLevel > g.batShownLevel) { toast(g.batLevel == BAT_CRIT ? "Battery critical - land / stop now" : "Low battery", g.batLevel == BAT_CRIT ? BAD : WARN); g.batToastMs = lv_tick_get(); sound_play_battery(g.batLevel); }
                g.batShownLevel = g.batLevel; g.batShownPct = -1;
            } else if (g.batLevel == BAT_CRIT && lv_tick_get() - g.batToastMs > 30000) { toast("Battery critical - land / stop now", BAD); g.batToastMs = lv_tick_get(); sound_play_battery(BAT_CRIT); }   // again every 30 s when critical
        }
    }
    bool dirty = m.flag(LF_DIRTY);
    if (dirty != g.saveShown) { g.saveShown = dirty; if (dirty) lv_obj_remove_flag(g.saveBtn, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(g.saveBtn, LV_OBJ_FLAG_HIDDEN); place_pill(); }
}

static void show_page(lv_obj_t* page, FxKind k) { lv_obj_remove_flag(page, LV_OBJ_FLAG_HIDDEN); fx_reveal(page, k); }
void goto_tab(int tab) {
    if (tab < 0 || tab >= TAB_COUNT) return;
    const int prevTab = g.tab;
    const bool deep = g.inEdit || g.inInputs || g.inCurves || g.inGvars || g.inControls || g.subOpen || g.inCal || g.inTimers || g.inSf || g.inSound || g.inTelem || g.inLogic || g.inMixes || g.inFind || g.inProfiles || g.inElrs || g.inOutput ||
                      g.inDiag || g.inWireless || g.inWizard || g.inHomeCfg || g.inPio;   // from a submenu to its own tab: "back" direction
    g_curveFromMix = false; g.tab = tab; g.inEdit = false; g.inInputs = false; g.inCurves = false; g.inGvars = false; g.inControls = false; g.inCal = false; g.inTimers = false; g.inSf = false; g.inSound = false; g.inTelem = false; g.inLogic = false; g.inMixes = false; g.inFind = false; g.inProfiles = false; g.inElrs = false; g.inOutput = false; g.inDiag = false; g.inWireless = false; g.inWizard = false; g.inHomeCfg = false; g.inPio = false; sub_close_all(); homecfg_close(); pio_close(); wizard_close(); wireless_close(); curve_close(); inputs_close(); gvars_close(); controls_close(); cal_close(); timers_close(); sf_close(); sound_close(); telem_close(); logic_close(); mixes_close(); findmodel_close(); profiles_close(); elrs_close(); output_close(); diag_close();
    lv_obj_add_flag(home_root(), LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(g.chans.page, LV_OBJ_FLAG_HIDDEN);
    if (is_settings_tab(tab)) need(PG_SETT);
    for (lv_obj_t* o : { g.edit.page, g.sett.pageModel, g.sett.pageSys }) if (o) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    if (tab == TAB_MODEL) g.sett.page = g.sett.pageModel; else if (tab == TAB_SYSTEM) g.sett.page = g.sett.pageSys;   // the sub-screens return here
    show_page(tab == TAB_HOME ? home_root() : tab == TAB_CHANNELS ? g.chans.page : g.sett.page, (tab == prevTab && deep) ? FX_BACK : FX_TAB);
    for (int i = 0; i < TAB_COUNT; i++) {
        bool a = i == tab;
        if (a && i != prevTab) fx_flicker(g.tabIcon[i], ACC); else lv_obj_set_style_text_color(g.tabIcon[i], col(a ? ACC : DIM), 0);
        lv_obj_set_style_text_color(g.tabTxt[i], col(a ? TEXT : DIM), 0);
        lv_obj_set_style_bg_opa(g.tabInd[i], a ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_set_style_bg_opa(g.tabBtn[i], (a && !g_flat) ? LV_OPA_10 : LV_OPA_TRANSP, 0);
        if (g_flat) lv_obj_invalidate(g.tabIcon[i]);
    }
    if (prevTab != tab && prevTab >= 0 && prevTab < TAB_COUNT)                   // the indicator slides over from the place of the old tab
        fx_slide_indicator(g.tabInd[tab], (int)lv_obj_get_x(g.tabBtn[prevTab]) - (int)lv_obj_get_x(g.tabBtn[tab]));
    if (tab == TAB_CHANNELS) refresh_channels();
    if (is_settings_tab(tab)) refresh_settings();
}
void open_channel(int ch) {
    need(PG_EDIT);
    g.edit.ch = ch; g.inEdit = true; g.tab = TAB_CHANNELS;
    lv_obj_add_flag(g.chans.page, LV_OBJ_FLAG_HIDDEN); refresh_edit(); show_page(g.edit.page, FX_FWD);
    lv_obj_scroll_to_y(g.edit.list, 0, LV_ANIM_OFF);
}
static void tab_click(lv_event_t* e) { goto_tab((int)(intptr_t)lv_event_get_user_data(e)); }

// Line tab icons (no font needed for them): the colour comes from the text_color style.
static void tab_icon_draw(lv_event_t* e) {
    lv_layer_t* layer = lv_event_get_layer(e); lv_obj_t* o = lv_event_get_target_obj(e);
    int kind = (int)(intptr_t)lv_event_get_user_data(e);
    lv_area_t a; lv_obj_get_coords(o, &a); int x0 = a.x1, y0 = a.y1; const int S = lv_area_get_width(&a);   // the drawing was made on a grid of 28
    lv_color_t c = lv_obj_get_style_text_color(o, LV_PART_MAIN);
    auto line = [&](int x1, int y1, int x2, int y2) {
        lv_draw_line_dsc_t d; lv_draw_line_dsc_init(&d); d.color = c; d.width = 2; d.round_start = 1; d.round_end = 1;
        d.p1.x = x0 + x1 * S / 28; d.p1.y = y0 + y1 * S / 28; d.p2.x = x0 + x2 * S / 28; d.p2.y = y0 + y2 * S / 28; lv_draw_line(layer, &d);
    };
    auto arc = [&](int cx, int cy, int r, int s0, int e0) {
        lv_draw_arc_dsc_t d; lv_draw_arc_dsc_init(&d); d.color = c; d.width = 2; d.center.x = x0 + cx * S / 28; d.center.y = y0 + cy * S / 28; d.radius = r * S / 28;
        d.start_angle = s0; d.end_angle = e0; d.rounded = 1; lv_draw_arc(layer, &d);
    };
    if (kind == TAB_HOME) { line(3, 13, 14, 4); line(14, 4, 25, 13); line(6, 12, 6, 24); line(6, 24, 22, 24); line(22, 24, 22, 12); }
    else if (kind == TAB_CHANNELS) { line(5, 24, 5, 14); line(11, 24, 11, 6); line(17, 24, 17, 10); line(23, 24, 23, 17); }   // columns
    else if (kind == TAB_MODEL) { line(4, 8, 24, 8); line(4, 20, 24, 20); arc(10, 8, 3, 0, 359); arc(18, 20, 3, 0, 359); }     // sliders
    else { arc(14, 14, 4, 0, 359); for (int i = 0; i < 6; i++) arc(14, 14, 10, i * 60 + 6, i * 60 + 46); }                   // gear
}
static void build_tabbar(lv_obj_t* scr) {
    g.tabbar = make_plain(scr, 0, SH - TAB_H, SW, TAB_H);
    lv_obj_set_style_bg_opa(g.tabbar, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(g.tabbar, col(g_flat ? CARD : 0x0A101A), 0);
    lv_obj_set_style_border_width(g.tabbar, 1, 0); lv_obj_set_style_border_side(g.tabbar, LV_BORDER_SIDE_TOP, 0); lv_obj_set_style_border_color(g.tabbar, col(LINE), 0);
    static const char* icons[] = { LV_SYMBOL_HOME, LV_SYMBOL_LIST, LV_SYMBOL_EDIT, LV_SYMBOL_SETTINGS };
    static const char* names[] = { "Home", "Channels", "Model", "System" };
    int w = SW / TAB_COUNT;
    for (int i = 0; i < TAB_COUNT; i++) {
        lv_obj_t* t = make_plain(g.tabbar, i * w, 0, w, TAB_H); g.tabBtn[i] = t;
        lv_obj_add_flag(t, LV_OBJ_FLAG_OVERFLOW_VISIBLE);   // the indicator reaches over to the neighbouring tab while sliding
        lv_obj_set_style_bg_color(t, col(ACC), 0); lv_obj_set_style_bg_grad_color(t, col(ACC), 0);
        if (g_flat) { lv_obj_set_style_bg_opa(t, LV_OPA_TRANSP, 0); }
        lv_obj_add_flag(t, LV_OBJ_FLAG_CLICKABLE);
        g.tabInd[i] = g_flat ? make_plain(t, 0, 0, w, SY(4)) : make_plain(t, w / 2 - 26, 0, 52, SY(4));
        lv_obj_set_style_radius(g.tabInd[i], R(2), 0);
        lv_obj_set_style_bg_color(g.tabInd[i], col(ACC), 0); lv_obj_set_style_bg_grad_color(g.tabInd[i], col(g_solidBtn ? ACC : ACC2), 0); lv_obj_set_style_bg_grad_dir(g.tabInd[i], g_flat ? LV_GRAD_DIR_NONE : LV_GRAD_DIR_HOR, 0);
        if (!g_flat) { lv_obj_set_style_shadow_width(g.tabInd[i], 12, 0); lv_obj_set_style_shadow_color(g.tabInd[i], col(ACC), 0); lv_obj_set_style_shadow_opa(g.tabInd[i], LV_OPA_60, 0); }
        if (g_flat) {
            g.tabIcon[i] = make_plain(t, w / 2 - SY(28) / 2, SY(12), SY(28), SY(28)); lv_obj_remove_flag(g.tabIcon[i], LV_OBJ_FLAG_CLICKABLE);
            lv_obj_set_style_text_color(g.tabIcon[i], col(DIM), 0); lv_obj_add_event_cb(g.tabIcon[i], tab_icon_draw, LV_EVENT_DRAW_POST, (void*)(intptr_t)i);
        } else { g.tabIcon[i] = make_label(t, icons[i], F24, DIM); lv_obj_align(g.tabIcon[i], LV_ALIGN_TOP_MID, 0, SY(12)); }
        g.tabTxt[i]  = make_title(t, names[i], F14, DIM); lv_obj_align(g.tabTxt[i], LV_ALIGN_BOTTOM_MID, 0, -SY(9));
        if (ONE) { lv_obj_align(g.tabTxt[i], LV_ALIGN_CENTER, 13, 1); lv_obj_align_to(g.tabIcon[i], g.tabTxt[i], LV_ALIGN_OUT_LEFT_MID, -6, 0); }   // low bar: icon and name side by side
        lv_obj_add_event_cb(t, tab_click, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    }
}

static void build_overlay(lv_obj_t* parent) {
    g.overlay = make_plain(parent, 0, 0, SW, CONTENT_H);
    lv_obj_set_style_bg_opa(g.overlay, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(g.overlay, col(BG0), 0);
    lv_obj_add_flag(g.overlay, LV_OBJ_FLAG_CLICKABLE);               // blocks touch while there is no data
    g.ovSpin = lv_arc_create(g.overlay);
    lv_obj_set_size(g.ovSpin, SY(64), SY(64)); lv_obj_align(g.ovSpin, LV_ALIGN_CENTER, 0, -SY(60));
    lv_obj_remove_style(g.ovSpin, nullptr, LV_PART_KNOB); lv_obj_remove_flag(g.ovSpin, LV_OBJ_FLAG_CLICKABLE);
    lv_arc_set_bg_angles(g.ovSpin, 0, 360); lv_arc_set_angles(g.ovSpin, 0, 100);
    lv_obj_set_style_arc_width(g.ovSpin, 7, LV_PART_MAIN); lv_obj_set_style_arc_width(g.ovSpin, 7, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(g.ovSpin, col(CARD2), LV_PART_MAIN); lv_obj_set_style_arc_color(g.ovSpin, col(ACC), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(g.ovSpin, true, LV_PART_INDICATOR);
    g.ovTxt = make_label(g.overlay, "", F24, TEXT); lv_obj_align(g.ovTxt, LV_ALIGN_CENTER, 0, SY(10));
    g.ovSub = make_label(g.overlay, "", F16, MUTED); lv_obj_set_width(g.ovSub, 400); lv_obj_set_style_text_align(g.ovSub, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(g.ovSub, LV_ALIGN_CENTER, 0, SY(56));
}
static bool g_thrDismiss = false;
static lv_obj_t *g_thr, *g_thrBar, *g_thrTxt, *g_thrBtn, *g_thrHint;
static void build_thr_warn(lv_obj_t* parent) {
    g_thr = make_plain(parent, 0, 0, SW, CONTENT_H);
    lv_obj_set_style_bg_opa(g_thr, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(g_thr, col(BG0), 0);
    lv_obj_add_flag(g_thr, LV_OBJ_FLAG_CLICKABLE); lv_obj_add_flag(g_thr, LV_OBJ_FLAG_HIDDEN);
    lv_obj_t* c = make_card(g_thr, 24, ONE ? (CONTENT_H - SY(300)) / 2 : 150, SW - 48, SY(300), SY(22));
    lv_obj_set_style_border_color(c, col(WARN), 0); lv_obj_set_style_border_opa(c, LV_OPA_COVER, 0);
    lv_obj_t* t = make_label(c, LV_SYMBOL_WARNING "  THROTTLE HIGH", F28, WARN); lv_obj_align(t, LV_ALIGN_TOP_MID, 0, SY(22));
    g_thrTxt = make_label(c, "", F20, TEXT); lv_obj_set_width(g_thrTxt, 390); lv_obj_set_style_text_align(g_thrTxt, LV_TEXT_ALIGN_CENTER, 0); lv_obj_align(g_thrTxt, LV_ALIGN_TOP_MID, 0, SY(74));
    g_thrBar = make_bar(c, 370, SY(22), false, WARN, ACC, 0, 100); lv_obj_align(g_thrBar, LV_ALIGN_TOP_MID, 0, SY(128));
    g_thrHint = make_label(c, "Output starts when it is lowered.", F16, MUTED); lv_obj_align(g_thrHint, LV_ALIGN_TOP_MID, 0, SY(164));
    lv_obj_t* b = pill_button(c, "Go to menu", 190, ACC, SY(52)); lv_obj_align(b, LV_ALIGN_BOTTOM_MID, 0, -SY(20)); g_thrBtn = b;
    lv_obj_add_event_cb(b, [](lv_event_t*) { g_thrDismiss = true; lv_obj_add_flag(g_thr, LV_OBJ_FLAG_HIDDEN); }, LV_EVENT_CLICKED, nullptr);
}
static void update_thr_warn() {
    const Model& m = *g.m;
    bool want = m.linked && m.synced && m.flag(LF_THR_WARN) && !g_thrDismiss && g.tab == TAB_HOME;
    if (!m.flag(LF_THR_WARN)) g_thrDismiss = false;
    bool shown = !lv_obj_has_flag(g_thr, LV_OBJ_FLAG_HIDDEN);
    if (want && !shown) lv_obj_remove_flag(g_thr, LV_OBJ_FLAG_HIDDEN);
    else if (!want && shown) lv_obj_add_flag(g_thr, LV_OBJ_FLAG_HIDDEN);
    if (!want) return;
    int ch = m.global.thr_ch < LINK_NUM_CHANNELS ? m.global.thr_ch : 2;
    // rest position: the channel's failsafe value (car / boat: neutral), otherwise the minimum (the engine decides the same way)
    const WireOutput& tc = m.out[ch]; bool neutral = tc.fs_mode == 1 && tc.fs_value > -90;
    char b[64];
    if (neutral && tc.fs_value >= -2 && tc.fs_value <= 2) snprintf(b, sizeof b, "Move CH%d to neutral (centre) to enable output.", ch + 1);
    else if (neutral) snprintf(b, sizeof b, "Move CH%d to its rest position (%+d%%) to enable output.", ch + 1, tc.fs_value);
    else snprintf(b, sizeof b, "Move CH%d to minimum to enable output.", ch + 1);
    set_text_if_changed(g_thrTxt, b);
    set_text_if_changed(g_thrHint, neutral ? "Output starts when it is back at neutral." : "Output starts when it is lowered.");
    int p = (m.fast.ch[ch] - 172) * 100 / 1639; if (p < 0) p = 0; if (p > 100) p = 100;
    lv_bar_set_value(g_thrBar, p, LV_ANIM_OFF);
}
static void update_overlay() {
    const Model& m = *g.m; bool show = !m.linked || !m.synced; static int last = -1;
    int st = !show ? 0 : (m.proto_mismatch ? 3 : (!m.linked ? 1 : 2));
    if (st == last) return; last = st;
    if (!show) { lv_obj_add_flag(g.overlay, LV_OBJ_FLAG_HIDDEN); return; }
    lv_obj_remove_flag(g.overlay, LV_OBJ_FLAG_HIDDEN);
    if (st == 3)      { set_text_if_changed(g.ovTxt, "Firmware mismatch"); set_text_if_changed(g.ovSub, "The engine and the user interface come from different builds. Flash one complete firmware."); }
    else if (st == 1) { set_text_if_changed(g.ovTxt, "Starting AnyTx"); set_text_if_changed(g.ovSub, "The control engine is starting. If this screen stays, restart the device."); }
    else              { set_text_if_changed(g.ovTxt, "Loading configuration"); set_text_if_changed(g.ovSub, "Reading channels, timers and settings..."); }
    lv_obj_set_style_text_color(g.ovTxt, col(st == 3 ? BAD : TEXT), 0);
}

void set_storage_info(const char* text) { snprintf(g.storage, sizeof g.storage, "%s", text ? text : ""); }
void set_memory(const MemInfo& m) {
    if (!g.sett.memHint) return;                         // the System page has not been built yet
    char b[96]; auto mb = [](uint32_t v) { return (unsigned)((v + 52429) / 104858); };                // tenths of a MB
    snprintf(b, sizeof b, "Internal %u KB (lowest %u), PSRAM %u.%u MB (lowest %u.%u)", (unsigned)(m.internal / 1024), (unsigned)(m.internal_min / 1024),
             mb(m.psram) / 10, mb(m.psram) % 10, mb(m.psram_min) / 10, mb(m.psram_min) % 10);
    set_text_if_changed(g.sett.memHint, b);
    lv_obj_set_style_text_color(g.sett.memHint, col(m.internal_min < 48 * 1024 ? WARN : MUTED), 0);   // 48 KB: the memory gate
}
lv_obj_t* dbg_memory_hint() { return g.sett.memHint; }
void set_battery(bool present, uint32_t pack_mv, uint8_t level) {
    if (present != g.batHave) g.batShownPct = -1;
    g.batHave = present; g.batMv = pack_mv; g.batLevel = level;
    if (present) { static uint32_t last = 0; if (lv_tick_get() - last > 1000) { last = lv_tick_get(); if (is_settings_tab(g.tab)) refresh_settings(); } }
}
void set_prefs(PanelPrefs* p, void (*changed)()) { g.prefs = p; g.prefsChanged = changed; sound_set_prefs(p, changed); fx_enable(p ? p->menu_fx != 0 : true); }
void set_wifi(WifiCtl* w) { g.wifi = w; }
void set_restart(void (*fn)()) { g.restartFn = fn; }
static void (*g_initStep)(const char*) = nullptr;
void set_init_step(void (*fn)(const char*)) { g_initStep = fn; }
static void (*g_pageBuilt)(int, uint32_t) = nullptr;
void set_page_built(void (*fn)(int, uint32_t)) { g_pageBuilt = fn; }
static void init_step(const char* what) { if (g_initStep) g_initStep(what); }
static bool g_built[PG_COUNT];
static void need(Page p) {
    if (g_built[p]) return;
    g_built[p] = true;
    const uint32_t t0 = lv_tick_get(), n0 = lv_obj_get_child_count(g.content);
    lv_obj_enable_style_refresh(false);
    switch (p) {
        case PG_EDIT: build_edit(g.content); break;
        case PG_SETT: build_settings(g.content); break;
        case PG_CURVE: curve_build(g.content, g.m, g.link, curves_back); break;
        case PG_INPUTS: inputs_build(g.content, g.m, g.link, inputs_back); break;
        case PG_GVARS: gvars_build(g.content, g.m, g.link, gvars_back); break;
        case PG_CONTROLS: controls_build(g.content, g.m, g.link, controls_back); break;
        case PG_CAL: cal_build(g.content, g.m, g.link, cal_back); break;
        case PG_WIZARD: wizard_build(g.content, g.m, g.link, wizard_back); break;
        case PG_TIMERS: timers_build(g.content, g.m, g.link, timers_back); break;
        case PG_SF: sf_build(g.content, g.m, g.link, sf_back); break;
        case PG_SOUND: sound_build(g.content, g.m, g.link, sound_back); break;
        case PG_TELEM: telem_build(g.content, g.m, g.link, telem_back); break;
        case PG_LOGIC: logic_build(g.content, g.m, g.link, logic_back); break;
        case PG_FINDMODEL: findmodel_build(g.content, g.m, find_back); break;
        case PG_MIXES: mixes_build(g.content, g.m, g.link, mixes_back); break;
        case PG_PROFILES: profiles_build(g.content, g.m, g.link, profiles_back); break;
        case PG_ELRS: elrs_build(g.content, g.m, g.link, elrs_back); break;
        case PG_OUTPUT: output_build(g.content, g.m, g.link, output_back); break;
        case PG_WIRELESS: wireless_build(g.content, g.wifi, wireless_back); break;
        case PG_DIAG: diag_build(g.content, g.m, g.link, diag_back); break;
        case PG_PIO: pio_build(g.content, g.m, g.link, pio_back); break;
        case PG_HOMECFG: homecfg_build(g.content, homecfg_back); break;
        default: break;
    }
    lv_obj_enable_style_refresh(true);
    // the styles of the new pages are refreshed at once, and they go below the throttle warning and the start-up cover
    const uint32_t n1 = lv_obj_get_child_count(g.content); const int32_t under = lv_obj_get_index(g_thr);
    for (uint32_t i = n0; i < n1; i++) lv_obj_refresh_style(lv_obj_get_child(g.content, (int32_t)i), LV_PART_ANY, LV_STYLE_PROP_ANY);
    for (uint32_t i = n0; i < n1; i++) lv_obj_move_to_index(lv_obj_get_child(g.content, (int32_t)i), under + (int32_t)(i - n0));
    lv_obj_update_layout(g.content);                 // the labels should get a width before their text is set (otherwise they become "...")
    if (g_pageBuilt) g_pageBuilt((int)p, lv_tick_elaps(t0));
}
// ── boot screen ──
// All menu pages are built at start-up behind a separate screen: after that every menu opens immediately. Meanwhile the engine is already running on the other core.
static lv_obj_t *g_boot = nullptr, *g_bootBar = nullptr, *g_bootTxt = nullptr;
static const int BOOT_W = 280;
static void boot_show(const char* what, int permille) {
    if (!g_boot) return;
    set_text_if_changed(g_bootTxt, what);
    if (permille >= 0) lv_obj_set_width(g_bootBar, 1 + (BOOT_W - 1) * permille / 1000);
    lv_refr_now(nullptr);
}
void boot_begin() {
    if (g_boot) return;
    fx_hold(true);
    g.scr = lv_screen_active();                          // the UI is built here while the boot screen is visible
    g_boot = lv_obj_create(nullptr); lv_obj_remove_style_all(g_boot);
    lv_obj_set_style_bg_opa(g_boot, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(g_boot, col(BG0), 0);
    lv_obj_remove_flag(g_boot, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t* logo = make_plain(g_boot, 0, 0, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_t* a = make_label(logo, "ANY", F48, LOGO); lv_obj_set_pos(a, 0, 0);
    lv_obj_t* t = make_label(logo, "TX", F48, TEXT); lv_obj_align_to(t, a, LV_ALIGN_OUT_RIGHT_MID, 4, 0);
    lv_obj_align(logo, LV_ALIGN_CENTER, 0, -SY(56));
    lv_obj_t* track = make_plain(g_boot, 0, 0, BOOT_W, 6);
    lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(track, col(LINE), 0); lv_obj_align(track, LV_ALIGN_CENTER, 0, SY(16));
    g_bootBar = make_plain(track, 0, 0, 1, 6); lv_obj_set_style_bg_opa(g_bootBar, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(g_bootBar, col(LOGO), 0);
    g_bootTxt = make_label(g_boot, "Starting", F14, MUTED); lv_obj_align(g_bootTxt, LV_ALIGN_CENTER, 0, SY(52));
    lv_screen_load(g_boot);
    boot_show("Starting", 0);
}
void boot_build() {
    for (int p = 0; p < PG_COUNT; p++) {
        if (p == PG_WIRELESS && !g.wifi) continue;
        boot_show("Building menus", 100 + 800 * p / PG_COUNT);
        need((Page)p); init_step("page");
    }
    boot_show("Loading settings", 900);
}
void boot_end() {
    if (!g_boot) return;
    boot_show("Ready", 1000);
    lv_screen_load(g.scr);
    lv_obj_delete(g_boot); g_boot = g_bootBar = g_bootTxt = nullptr;
    fx_hold(false);
}
bool boot_active() { return g_boot != nullptr; }
void init(Model* m, LinkClient* link) {
    g.m = m; g.link = link;
    if (!g_boot) g.scr = lv_screen_active();
    lv_obj_remove_style_all(g.scr);
    lv_obj_set_style_bg_opa(g.scr, LV_OPA_COVER, 0);
    if (g_flat) { lv_obj_set_style_bg_color(g.scr, col(BG0), 0); lv_obj_set_style_bg_grad_dir(g.scr, LV_GRAD_DIR_NONE, 0); }
    else { lv_obj_set_style_bg_color(g.scr, col(BG1), 0); lv_obj_set_style_bg_grad_color(g.scr, col(BG0), 0); lv_obj_set_style_bg_grad_dir(g.scr, LV_GRAD_DIR_VER, 0); }
    lv_obj_remove_flag(g.scr, LV_OBJ_FLAG_SCROLLABLE);
    g.content = make_plain(g.scr, 0, BAR_H, SW, CONTENT_H);
    // Only the home screen and the channel list are built now; the other pages only get the pointers of the model and the link here (their common
    // helper functions, e.g. the names of the curves, would not work without them), their elements are made in boot_build() (or when first opened at the latest): need().
    lv_obj_enable_style_refresh(false);                              // one by one it would be several thousand needless refreshes
    home_build(g.content, m, link, open_homecfg); home_set_find_cb(open_find); init_step("home");
    build_channels(g.content); init_step("channels");
    srcpick_init(m);
    curve_build(nullptr, m, link, curves_back);
    inputs_build(nullptr, m, link, inputs_back);
    gvars_build(nullptr, m, link, gvars_back);
    controls_build(nullptr, m, link, controls_back);
    cal_build(nullptr, m, link, cal_back);
    wizard_build(nullptr, m, link, wizard_back);
    timers_build(nullptr, m, link, timers_back);
    sf_build(nullptr, m, link, sf_back);
    sound_build(nullptr, m, link, sound_back);
    telem_build(nullptr, m, link, telem_back);
    logic_build(nullptr, m, link, logic_back);
    findmodel_build(nullptr, m, find_back);
    mixes_build(nullptr, m, link, mixes_back);
    profiles_build(nullptr, m, link, profiles_back);
    elrs_build(nullptr, m, link, elrs_back);
    output_build(nullptr, m, link, output_back);
    if (g.wifi) wireless_build(nullptr, g.wifi, wireless_back);
    diag_build(nullptr, m, link, diag_back);
    pio_build(nullptr, m, link, pio_back);
    homecfg_build(nullptr, homecfg_back);
    mixes_set_curve_opener(open_curve_from_mix);
    learn_init(m);
    build_thr_warn(g.content); build_overlay(g.content);
    lv_obj_enable_style_refresh(true); lv_obj_refresh_style(g.scr, LV_PART_ANY, LV_STYLE_PROP_ANY); init_step("styles");
    lv_obj_update_layout(g.scr); init_step("layout");
    build_statusbar(g.scr); init_step("statusbar");
    build_tabbar(g.scr); init_step("tabbar");
    nav_init([]() { return g.overlay && !lv_obj_has_flag(g.overlay, LV_OBJ_FLAG_HIDDEN); }, []() { if (g.tab != TAB_HOME) goto_tab(TAB_HOME); });
    goto_tab(TAB_HOME);
}

void update() {
    if (g.ovSpin && !lv_obj_has_flag(g.overlay, LV_OBJ_FLAG_HIDDEN)) lv_arc_set_rotation(g.ovSpin, (int)((lv_tick_get() % 1000) * 360 / 1000));   // 1 turn/s, by the clock
    update_statusbar(); update_overlay(); update_thr_warn();
    nav_update();
    if (g.m->rev != g.seenRev) {                                   // the configuration changed: refreshing the fields
        g.seenRev = g.m->rev;
        if (g.inMixes) mixes_refresh(); else if (g_curveFromMix && g.inCurves) curve_refresh(); else if (g.inEdit) refresh_edit();
        else if (g.inInputs) inputs_refresh(); else if (g.inCurves) curve_refresh(); else if (g.inGvars) gvars_refresh(); else if (g.inControls) controls_refresh();
        else if (g.inCal) cal_refresh(); else if (g.inTimers) timers_refresh(); else if (g.inSf) sf_refresh(); else if (g.inSound) sound_refresh(); else if (g.inTelem) telem_refresh(); else if (g.inLogic) logic_refresh(); else if (g.inProfiles) profiles_refresh(); else if (g.inElrs) elrs_refresh(); else if (g.inOutput) output_refresh(); else if (g.inWireless) wireless_refresh(); else if (g.inDiag) diag_refresh();
        else if (g.inPio) { pio_refresh(); refresh_settings(); }
        else if (is_settings_tab(g.tab)) refresh_settings(); else if (g.tab == TAB_CHANNELS) refresh_channels();
    }
    { static uint32_t outT = 0;                                   // Output: the state of the connection (SLOW) does not step rev
      if (g.inOutput && lv_tick_elaps(outT) > 250) { outT = lv_tick_get(); output_refresh(); }
      else if (g.tab == TAB_SYSTEM && g_built[PG_SETT] && lv_tick_elaps(outT) > 250) { outT = lv_tick_get(); refresh_usb_port(); } }
    learn_update();
    home_tick(); homecfg_update(); pio_update();
    if (g.inWireless) wireless_update();
    else if (g.wifi && g.tab == TAB_SYSTEM && !g.subOpen && lv_tick_get() - g.wifiHintMs > 600) {          // the summary of the System row follows the state
        g.wifiHintMs = lv_tick_get(); char b[48]; wireless_summary(b, sizeof b); if (g.sett.wifiHint) set_text_if_changed(g.sett.wifiHint, b);
    }
    if (g.inElrs) elrs_update();
    if (g.inTelem) telem_update();
    if (g.inLogic) logic_update();
    if (g.inFind) findmodel_update();
    gpslog_tick(*g.m, lv_tick_get());
    {   static uint32_t fh = 0; uint32_t now = lv_tick_get();             // the Find model row and the state of the Flight log at 1 Hz
        if (g.tab == TAB_MODEL && now - fh >= 1000) { fh = now; char t[64]; const LastPos& p = gpslog_last(); char a[32]; gps_age_text(p, now, a, sizeof a);
            if (p.valid) { char la[24], lo[24]; snprintf(t, sizeof t, "%s  -  %s, %s", a, gps_coord_text(p.lat, true, la, sizeof la), gps_coord_text(p.lon, false, lo, sizeof lo)); }
            else snprintf(t, sizeof t, "No GPS position yet");
            set_text_if_changed(g.sett.findHint, t); lv_obj_set_style_text_color(g.sett.findHint, col(p.live ? OK : MUTED), 0); }
        if (g.tab == TAB_SYSTEM && now - fh >= 1000) { fh = now; char t[80];
            if (gpslog_logging()) snprintf(t, sizeof t, "Writing logs/%s, %lu rows", gpslog_file(), (unsigned long)gpslog_lines()); else snprintf(t, sizeof t, "Not recording now");
            set_text_if_changed(g.sett.logNow, t); } }
    if (g.inMixes) mixes_update();
    if (g.inProfiles) profiles_update();
    if (g.inInputs) inputs_update();
    else if (g.inEdit && !g.inMixes) update_edit();
    else if (g.inCal) cal_update();
    else if (g.inWizard) wizard_update();
    else if (g.tab == TAB_HOME) home_update();
    else if (g.tab == TAB_CHANNELS) update_channels();
}

void onEvent(uint8_t ev, uint16_t arg) {
    if (ev == EV_PROFILE) { profiles_library_changed(); return; }
    if (ev != EV_TOAST) return;
    switch (arg) {
        case TOAST_SAVED:           toast(LV_SYMBOL_OK "  Settings saved", OK); break;
        case TOAST_PROFILE_SAVED:   toast(LV_SYMBOL_OK "  Saved to the SD card", OK); break;
        case TOAST_PROFILE_LOADED:  toast(LV_SYMBOL_OK "  Loaded", ACC); break;
        case TOAST_PROFILE_DELETED: toast("Deleted", WARN); break;
        case TOAST_NO_PROFILE:      toast(LV_SYMBOL_WARNING "  Nothing to save to", WARN); break;
        case TOAST_FLASH_ERROR:     toast(LV_SYMBOL_WARNING "  Storage write failed", BAD); break;
    }
}

lv_obj_t* dbg_sub_btn(int id) { switch (id) { case 9: return g.sett.modelOpen; case 10: return g.sett.logOpen; case 11: return g.sett.trimRow; case 2: return g.sett.safetyOpen; case 3: return g.sett.usbOpen; case 5: return g.sett.dispOpen; case 6: return g.sett.batOpen; default: return g.sett.deviceOpen; } }
lv_obj_t* dbg_sub_back() { return g.subOpen ? g.subOpen->back : nullptr; }
lv_obj_t* dbg_switch(int id) { switch (id) { case 0: return g.sett.thr; case 1: return g.sett.inact; default: return sound_dbg_voice(); } }
bool dbg_sub_open() { return g.subOpen != nullptr; }
bool dbg_visible(lv_obj_t* o) { return o && !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN) && !lv_obj_has_flag(lv_obj_get_parent(o), LV_OBJ_FLAG_HIDDEN); }
lv_obj_t* dbg_row_of(lv_obj_t* f) { return f ? lv_obj_get_parent(f) : nullptr; }
bool dbg_thr_warn_visible() { return g_thr && !lv_obj_has_flag(g_thr, LV_OBJ_FLAG_HIDDEN); }
lv_obj_t* dbg_thr_card() { return g_thrBtn; }
lv_obj_t* dbg_tab(int i) { return g.tabBtn[i]; }
lv_obj_t* dbg_channel_row(int i) { return g.chans.row[i]; }
lv_obj_t* dbg_back_button() { return g.edit.back; }
lv_obj_t* dbg_save_button() { return g.saveBtn; }
lv_obj_t* dbg_edit_list() { return g.edit.list; }
lv_obj_t* dbg_model_set_hint() { return g.sett.modelSetHint; }
lv_obj_t* dbg_settings_list(int tab) { return lv_obj_get_child(tab == TAB_SYSTEM ? g.sett.pageSys : g.sett.pageModel, 0); }
int dbg_tab_of(lv_obj_t* o) {                                 // which tab's page a settings element is on
    for (lv_obj_t* p = o; p; p = lv_obj_get_parent(p)) { if (p == g.sett.pageModel) return TAB_MODEL; if (p == g.sett.pageSys) return TAB_SYSTEM; if (p == g.chans.page) return TAB_CHANNELS; }
    return TAB_HOME;
}
lv_obj_t* dbg_edit_btn(int id) {
    switch (id) { case 4: return g.edit.capBtn; case 5: return g.edit.clrBtn; case 6: return g.edit.mixBtn; case 7: return g.edit.name; default: return g.edit.rev; }
}
lv_obj_t* dbg_inputs_button() { return g.sett.inBtn; }
lv_obj_t* dbg_curves_button() { return g.sett.cvBtn; }
lv_obj_t* dbg_gvars_button() { return g.sett.gvBtn; }
lv_obj_t* dbg_controls_button() { return g.sett.ctlBtn; }
lv_obj_t* dbg_trim_value(int t) { return g.sett.trimVal[t]; }
lv_obj_t* dbg_home_arrow(int) { return home_dbg_timer_btn(); }
int dbg_home_timer() { return home_dbg_timer(); }
bool dbg_home_arc_visible() { return home_dbg_arc_visible(); }
bool dbg_home_big_visible() { return home_dbg_big_visible(); }
lv_obj_t* dbg_home_cfg_button() { return g.sett.homeBtn; }
lv_obj_t* dbg_pio_button() { return g.sett.pioBtn; }
lv_obj_t* dbg_pio_use() { return g.sett.pioUse; }
lv_obj_t* dbg_cal_button() { return g.sett.calBtn; }
lv_obj_t* dbg_wizard_button() { return g.sett.wizBtn; }
lv_obj_t* dbg_timers_button() { return g.sett.tmBtn; }
lv_obj_t* dbg_sf_button() { return g.sett.sfBtn; }
lv_obj_t* dbg_sound_button() { return g.sett.sndBtn; }
lv_obj_t* dbg_telem_button() { return g.sett.telBtn; }
lv_obj_t* dbg_logic_button() { return g.sett.lsBtn; }
lv_obj_t* dbg_find_button() { return g.sett.findBtn; }
lv_obj_t* dbg_mixes_button() { return g.sett.mxBtn; }
lv_obj_t* dbg_profiles_button() { return g.sett.profBtn; }
lv_obj_t* dbg_devices_button() { return g.sett.devBtn; }
lv_obj_t* dbg_profile_label() { return g.prof; }
lv_obj_t* dbg_elrs_button() { return g.sett.elrsBtn; }
lv_obj_t* dbg_output_button() { return g.sett.outBtn; }
lv_obj_t* dbg_status_pill() { return g.pillTxt; }
lv_obj_t* dbg_wifi_button() { return g.sett.wifiBtn; }
lv_obj_t* dbg_wifi_hint() { return g.sett.wifiHint; }
lv_obj_t* dbg_diag_button() { return g.sett.diagBtn; }
lv_obj_t* dbg_restart_button() { return g.sett.restartBtn; }
lv_obj_t* dbg_usb_port_hint() { return g.sett.usbPortHint; }
lv_obj_t* dbg_safe_button() { return g.sett.safeBtn; }
lv_obj_t* dbg_reset_button() { return g.sett.resetBtn; }
lv_obj_t* dbg_capture_all_button() { return g.sett.capBtn; }
lv_obj_t* dbg_channel_hint(int i) { return g.chans.hint[i]; }
lv_obj_t* dbg_home_stat(int i) { return home_dbg_stat(i); }
int dbg_current_tab() { return g.tab; }

} // namespace ui
