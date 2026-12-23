#include "../app/psram.h"
#include "home.h"
#include "gpslog.h"
#include "findmodel.h"
#include "model_image.h"
#include "fx.h"
#include "theme.h"
#include "widgets.h"
#include "textkb.h"
#include <stdio.h>
#include <string.h>

namespace ui {

// ═══════════════════════════════════════════════════════════════════════════════
//  The pages of the Home tab can be swiped horizontally (tileview), each is a vertical column of widgets.
//  With several pages dots at the bottom show where we are. A long press on the page background opens the editor.
//  home_tick() hands the state of the virtual buttons to LinkClient at 30 Hz; the engine uses the
//  sources (Virt 1-16) in the channels, the trim buttons and the Special Functions.
// ═══════════════════════════════════════════════════════════════════════════════
constexpr int SW = SCR_W, WW = SCR_W - 16;          // widget width (8 px margin)
constexpr int DOTS_H = HOME_DOTS_PX;
// Low unit (S3: 45 px, 86 on the P4): the drawing of the widgets depends on this, not on the board. hy(tall, low) picks one of the two.
constexpr bool LOW = HOME_UNIT_PX < 64;
constexpr int hy(int tall, int low) { return LOW ? low : tall; }
static const lv_font_t* hf(const lv_font_t* tall, const lv_font_t* low) { return LOW ? low : tall; }

static const char* const MODE_NAMES[] = { "USB controller", "SBUS input", "PPM input", "ELRS repeater", "Pot/Btn UART" };

struct WInst {
    uint8_t type = HW_NONE; lv_obj_t* root = nullptr;
    // sticks
    lv_obj_t *dotL = nullptr, *dotR = nullptr, *trim[4] = {}, *stick[4] = {}, *scap[4] = {}; int last[4] = { 999, 999, 999, 999 };
    int wp = 0, wi = 0;                                  // the widget's slot (its settings: HomeLayout::wcfg)
    // trims / channels
    int n = 0, first = 0; uint8_t chs[8] = {}; uint16_t sig = 0;
    lv_obj_t *bar[16] = {}, *val[16] = {};
    // timer(s)
    lv_obj_t *tmBar = nullptr, *arc = nullptr, *timeLbl = nullptr, *timeBig = nullptr, *tmName = nullptr, *tmBtn = nullptr, *tmKind = nullptr, *tmState = nullptr, *tmOthers = nullptr;
    lv_obj_t *tile[LINK_MAX_TIMERS] = {}, *tName[LINK_MAX_TIMERS] = {}, *tTime[LINK_MAX_TIMERS] = {}, *empty = nullptr;
    // link
    lv_obj_t *lv[9] = {};
    // virtual buttons
    lv_obj_t *vb[8] = {}, *vl[8] = {}; int vcount = 0, vfirst = 0;     // the widget shows buttons Virt vfirst+1 .. vfirst+vcount
    // model
    lv_obj_t *mName = nullptr, *mSub = nullptr;
    // model picture
    lv_obj_t *imgCard = nullptr, *imgObj = nullptr, *imgHint = nullptr, *imgName = nullptr, *imgSub = nullptr; char imgFile[HOME_IMG_NAME] = "";
    // telemetry
    uint8_t ts[3] = {}; int tn = 0; lv_obj_t *tlName[3] = {}, *tlVal[3] = {};
    lv_obj_t *gpQr = nullptr, *gpLat = nullptr, *gpLon = nullptr, *gpAge = nullptr, *gpInfo = nullptr; uint32_t gpAt = 0;
    // virtual axis
    int vx = -1; lv_obj_t *vxSlider = nullptr, *vxVal = nullptr, *vxBtn[6] = {}, *vxLbl[6] = {};
};

struct HomeCtx {
    Model* m = nullptr; LinkClient* link = nullptr; void (*openEditor)() = nullptr; void (*openFind)() = nullptr;
    HomeLayout own; HomeLayout* L = &own; HomeStore* store = nullptr;
    lv_obj_t *root = nullptr, *tv = nullptr, *dots = nullptr, *dot[HOME_MAX_PAGES] = {};
    lv_obj_t *tile[HOME_MAX_PAGES] = {}, *col[HOME_MAX_PAGES] = {};
    WInst w[HOME_MAX_PAGES][HOME_MAX_WIDGETS];
    int pages = 0, cur = 0, selTimer = 0;
    uint16_t vMoment = 0, vLatch = 0, vUsed = 0; int32_t vShown = -1;
    int16_t vaxShown[HOME_VAX_MAX] = { 999, 999, 999, 999, 999, 999, 999, 999 };
    bool dirty = true;
};
HomeCtx& h = *psram_new<HomeCtx>();              // ~31 KB

static void vis(lv_obj_t* o, bool show) { if (!o) return; if (show) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }
static void fmt_pct(char* b, size_t n, int v) { snprintf(b, n, "%+d", v); }
static void fmt_clock(char* b, size_t n, int v) { int av = v < 0 ? -v : v; snprintf(b, n, "%s%02d:%02d", v < 0 ? "-" : "", av / 60, av % 60); }
static lv_obj_t* cap(lv_obj_t* p, const char* t, int x, int y) { lv_obj_t* l = make_title(p, t, F12, MUTED); lv_obj_set_pos(l, x, y); return l; }
// Root of the widget: standard height (units, home_layout.h). content > 0: the contents are this high and are centred
// vertically (inner margin at the top and bottom), so the old layout with absolute positions can be used unchanged.
static lv_obj_t* wroot(lv_obj_t* col, int units, bool card, int content = 0) {
    int hgt = home_units_px(units);
    lv_obj_t* r = card ? make_card(col, 0, 0, WW, hgt, 20) : make_plain(col, 0, 0, WW, hgt);
    lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE); lv_obj_add_flag(r, LV_OBJ_FLAG_EVENT_BUBBLE);
    if (content > 0 && content < hgt) { int t = (hgt - content) / 2; lv_obj_set_style_pad_top(r, t, 0); lv_obj_set_style_pad_bottom(r, hgt - content - t, 0); }
    return r;
}

// ─── Sticks ────────────────────────────────────────────────────────────────────
constexpr int TRIM_T = hy(10, 7), TRIM_G = hy(10, 5);                                   // thickness of the trim bar and its distance from the stick's box
constexpr int PAD = home_units_px(2) - TRIM_T - TRIM_G - hy(8, 2), PAD_DOT = hy(26, 18), PAD_TRAVEL = PAD / 2 - PAD_DOT / 2 - hy(8, 4);
constexpr int PAD_RING = hy(80, 44), STICKS_H = PAD + TRIM_G + TRIM_T;
static lv_obj_t* make_pad(lv_obj_t* p, int x, int y, lv_obj_t** dotOut, const int PAD = ui::PAD, const int PAD_DOT = ui::PAD_DOT, const int PAD_RING = ui::PAD_RING) {
    lv_obj_t* pad = make_card(p, x, y, PAD, PAD, hy(30, 18));
    lv_obj_add_flag(pad, LV_OBJ_FLAG_EVENT_BUBBLE);
    if (STICK_EDGE) { lv_obj_set_style_border_color(pad, col(STICK_EDGE), 0); lv_obj_set_style_border_opa(pad, LV_OPA_COVER, 0); }
    lv_obj_t* hl = make_plain(pad, 12, PAD / 2 - 1, PAD - 24, 1); lv_obj_set_style_bg_opa(hl, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(hl, col(LINE), 0);
    lv_obj_t* vl = make_plain(pad, PAD / 2 - 1, 12, 1, PAD - 24); lv_obj_set_style_bg_opa(vl, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(vl, col(LINE), 0);
    lv_obj_t* ring = make_plain(pad, PAD / 2 - PAD_RING / 2, PAD / 2 - PAD_RING / 2, PAD_RING, PAD_RING);
    lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0); lv_obj_set_style_border_width(ring, 1, 0); lv_obj_set_style_border_color(ring, col(LINE), 0);
    lv_obj_t* dot = make_plain(pad, PAD / 2 - PAD_DOT / 2 - 1, PAD / 2 - PAD_DOT / 2 - 1, PAD_DOT, PAD_DOT);
    lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0); lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(dot, col(ACC), 0); lv_obj_set_style_bg_grad_color(dot, col(g_solidBtn ? ACC : ACC2), 0); lv_obj_set_style_bg_grad_dir(dot, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_shadow_width(dot, 18, 0); lv_obj_set_style_shadow_color(dot, col(ACC), 0); lv_obj_set_style_shadow_opa(dot, LV_OPA_50, 0);
    lv_obj_set_style_border_width(dot, 2, 0); lv_obj_set_style_border_color(dot, col(theme_light() ? 0xFFFFFF : TEXT), 0); lv_obj_set_style_border_opa(dot, theme_light() ? LV_OPA_COVER : LV_OPA_60, 0);
    *dotOut = dot; return pad;
}
// Settings of the stick widgets (home_layout.h, home_cfg_*): which channel is which axis, whether reversed, which trim
static int cfg_ch(const WInst& w, int k, bool* inv) { return home_cfg_ch(*h.L, w.wp, w.wi, k, inv); }
static int cfg_trim(const WInst& w, int k) { return home_cfg_trim(*h.L, w.wp, w.wi, k); }
static int axis_val(const Model& m, const WInst& w, int k) { bool inv; int c = cfg_ch(w, k, &inv); int v = m.chPercent((uint8_t)c); return inv ? -v : v; }
static const char* ch_short(const Model& m, int c, char* b, int n) {          // name of the output, otherwise "CH1"
    char nm[16]; m.outputName((uint8_t)c, nm, sizeof nm);
    const char* sp = strchr(nm, ' '); snprintf(b, n, "%s", sp && sp[1] ? sp + 1 : nm); return b;
}
static void trim_bar(lv_obj_t* bar, const Model& m, int t) {
    vis(bar, t >= 0);
    if (t >= 0) lv_bar_set_value(bar, m.trims.v[t], LV_ANIM_OFF);
}
// Two sticks (Mode 2 by default): the channels and trims of left X / Y, right X / Y are the widget's settings; the values of the 4 channels in the middle
static void build_gimbals(WInst& w, lv_obj_t* c, int p, int i) {
    w.wp = p; w.wi = i;
    w.root = wroot(c, 2, false, STICKS_H);
    const int LX = hy(36, 24), RX = WW - LX - PAD;
    make_pad(w.root, LX, 0, &w.dotL);
    w.trim[0] = make_bar(w.root, TRIM_T, PAD, true, BAR2, BAR, -100, 100); lv_obj_set_pos(w.trim[0], LX - TRIM_T - 12, 0);         // trim of left Y
    w.trim[1] = make_bar(w.root, PAD, TRIM_T, true, BAR2, BAR, -100, 100); lv_obj_set_pos(w.trim[1], LX, PAD + TRIM_G);       // left X
    make_pad(w.root, RX, 0, &w.dotR);
    w.trim[2] = make_bar(w.root, TRIM_T, PAD, true, BAR2, BAR, -100, 100); lv_obj_set_pos(w.trim[2], RX + PAD + 12, 0);   // right Y
    w.trim[3] = make_bar(w.root, PAD, TRIM_T, true, BAR2, BAR, -100, 100); lv_obj_set_pos(w.trim[3], RX, PAD + TRIM_G);       // right X
    const int CX = LX + PAD + TRIM_T, CWD = RX - TRIM_T - CX, NW = hy(50, 62);           // the space between the two sticks
    for (int k = 0; k < 4; k++) {
        int y = hy(10 + k * 36, 3 + k * 23);
        w.scap[k] = cap(w.root, "", CX, y + hy(3, 1)); lv_obj_set_width(w.scap[k], NW); lv_label_set_long_mode(w.scap[k], LV_LABEL_LONG_CLIP);
        w.stick[k] = make_label(w.root, "+0", F16, TEXT); lv_obj_set_width(w.stick[k], 44); lv_obj_set_style_text_align(w.stick[k], LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_set_pos(w.stick[k], RX - 10 - 44, y);
        if (CWD >= 180) { w.bar[k] = make_bar(w.root, CWD - NW - 44 - 12, 8, true, BAR2, BAR, -100, 100); lv_obj_set_pos(w.bar[k], CX + NW + 4, y + 5); }   // there is room: a bar too
    }
}
static void update_gimbals(WInst& w, const Model& m) {
    int v[4] = { axis_val(m, w, 0), axis_val(m, w, 1), axis_val(m, w, 2), axis_val(m, w, 3) };   // left X, left Y, right X, right Y
    const int c0 = PAD / 2 - PAD_DOT / 2 - 1;
    if (v[0] != w.last[0] || v[1] != w.last[1]) { w.last[0] = v[0]; w.last[1] = v[1]; lv_obj_set_pos(w.dotL, c0 + v[0] * PAD_TRAVEL / 100, c0 - v[1] * PAD_TRAVEL / 100); }
    if (v[2] != w.last[2] || v[3] != w.last[3]) { w.last[2] = v[2]; w.last[3] = v[3]; lv_obj_set_pos(w.dotR, c0 + v[2] * PAD_TRAVEL / 100, c0 - v[3] * PAD_TRAVEL / 100); }
    static const int ORD[4] = { 2, 3, 1, 0 };            // the rows: right X, right Y, left Y, left X (by default AIL, ELE, THR, RUD)
    char b[16];
    for (int k = 0; k < 4; k++) {
        int ch = cfg_ch(w, ORD[k], nullptr);
        set_text_if_changed(w.scap[k], ch_short(m, ch, b, sizeof b));
        int v1 = m.chPercent((uint8_t)ch); fmt_pct(b, sizeof b, v1); set_text_if_changed(w.stick[k], b);
        if (w.bar[k]) lv_bar_set_value(w.bar[k], v1, LV_ANIM_OFF);
    }
    trim_bar(w.trim[0], m, cfg_trim(w, 5)); trim_bar(w.trim[1], m, cfg_trim(w, 4));
    trim_bar(w.trim[2], m, cfg_trim(w, 7)); trim_bar(w.trim[3], m, cfg_trim(w, 6));
}
// One stick with its two trims, next to it the bars of 4 chosen channels (with name and value)
static void build_stick(WInst& w, lv_obj_t* c, int p, int i) {
    w.wp = p; w.wi = i;
    w.root = wroot(c, 2, false, STICKS_H);
    const int LX = hy(36, 24);
    make_pad(w.root, LX, 0, &w.dotL);
    w.trim[0] = make_bar(w.root, TRIM_T, PAD, true, BAR2, BAR, -100, 100); lv_obj_set_pos(w.trim[0], LX - TRIM_T - 12, 0);         // trim of Y
    w.trim[1] = make_bar(w.root, PAD, TRIM_T, true, BAR2, BAR, -100, 100); lv_obj_set_pos(w.trim[1], LX, PAD + TRIM_G);       // trim of X
    const int BX = LX + PAD + hy(22, 26), BW = WW - BX;
    for (int k = 0; k < 4; k++) {
        int y = hy(4 + k * 40, k * 23);
        w.scap[k] = cap(w.root, "", BX, y); lv_obj_set_width(w.scap[k], BW - 60); lv_label_set_long_mode(w.scap[k], LV_LABEL_LONG_DOT);
        w.val[k] = make_label(w.root, "+0", F14, TEXT); lv_obj_set_width(w.val[k], 56); lv_obj_set_style_text_align(w.val[k], LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_set_pos(w.val[k], WW - 56 - 4, y - hy(2, 0));
        w.bar[k] = make_bar(w.root, BW - 8, hy(12, 5), true, BAR2, BAR, -100, 100); lv_obj_set_pos(w.bar[k], BX, y + hy(18, 15));
    }
}
static void update_stick(WInst& w, const Model& m) {
    int x = axis_val(m, w, 0), y = axis_val(m, w, 1);
    const int c0 = PAD / 2 - PAD_DOT / 2 - 1;
    if (x != w.last[0] || y != w.last[1]) { w.last[0] = x; w.last[1] = y; lv_obj_set_pos(w.dotL, c0 + x * PAD_TRAVEL / 100, c0 - y * PAD_TRAVEL / 100); }
    trim_bar(w.trim[0], m, cfg_trim(w, 3)); trim_bar(w.trim[1], m, cfg_trim(w, 2));
    char b[16];
    for (int k = 0; k < 4; k++) {
        bool inv; int ch = cfg_ch(w, 4 + k, &inv), v = m.chPercent((uint8_t)ch); if (inv) v = -v;
        char nm[16]; snprintf(b, sizeof b, "CH%d", ch + 1); ch_short(m, ch, nm, sizeof nm);
        if (strcmp(nm, b)) { char t[24]; snprintf(t, sizeof t, "%s  %s", b, nm); set_text_if_changed(w.scap[k], t); } else set_text_if_changed(w.scap[k], b);
        lv_bar_set_value(w.bar[k], v, LV_ANIM_OFF);
        fmt_pct(b, sizeof b, v); set_text_if_changed(w.val[k], b);
    }
}

// ─── Trims only ─────────────────────────────────────────────────────────────
// T1-T4 always, plus every trim that has a button in the radio (at most 8).
static uint16_t trim_set(const Model& m, uint8_t* chs, int* n) {
    uint16_t s = 0; int k = 0;
    for (int i = 0; i < TRIM_MAX && k < 8; i++)
        if (i < 4 || m.tbtn.up[i] != LINK_TRIM_BTN_NONE || m.tbtn.dn[i] != LINK_TRIM_BTN_NONE) { if (chs) chs[k] = (uint8_t)i; k++; s |= (uint16_t)(1u << i); }
    if (n) *n = k;
    return s;
}
static int trim_count() { int n = 0; if (h.m) trim_set(*h.m, nullptr, &n); else n = 4; return n; }   // rows of the "Trims only" widget (for counting units)
static void build_trims(WInst& w, lv_obj_t* c, const Model& m) {
    w.sig = trim_set(m, w.chs, &w.n);
    int rows = (w.n + 1) / 2; bool small = w.n <= 4;                  // at most 4 trims: 1 unit, with denser rows
    int top = LOW ? (small ? 4 : (home_units_px(2) - rows * 21) / 2) : small ? 28 : 30, rh = LOW ? 21 : small ? 28 : 34;   // low unit: without a title
    w.root = small ? wroot(c, 1, true) : wroot(c, 2, true, LOW ? 0 : 30 + rows * 34);
    if (!LOW) cap(w.root, "TRIMS", 14, small ? 6 : 8);
    static const char* const AETR[4] = { "AIL", "ELE", "THR", "RUD" };
    for (int k = 0; k < w.n; k++) {
        int x = 12 + (k % 2) * 226, y = top + (k / 2) * rh; char b[8];
        char own[CTL_NAME + 1] = ""; for (const auto& ct : m.ctl) if (ct.type && ct.trim == w.chs[k] + 1) io_name(ct.name, CTL_NAME, own, sizeof own);
        if (own[0]) snprintf(b, sizeof b, "%.6s", own); else if (w.chs[k] < 4) snprintf(b, sizeof b, "%s", AETR[w.chs[k]]); else snprintf(b, sizeof b, "T%d", w.chs[k] + 1);
        lv_obj_t* l = make_label(w.root, b, F14, MUTED); lv_obj_set_pos(l, x, y);
        w.bar[k] = make_bar(w.root, 110, hy(12, 8), true, BAR2, BAR, -100, 100); lv_obj_set_pos(w.bar[k], x + 50, y + 4);
        w.val[k] = make_label(w.root, "+0", F16, TEXT); lv_obj_set_width(w.val[k], 50); lv_obj_set_style_text_align(w.val[k], LV_TEXT_ALIGN_RIGHT, 0); lv_obj_set_pos(w.val[k], x + 162, y - hy(1, 2));
    }
}
static void update_trims(WInst& w, const Model& m) {
    if (trim_set(m, nullptr, nullptr) != w.sig) { h.dirty = true; return; }      // a new trim button was assigned to a channel: rebuild
    char b[12];
    for (int k = 0; k < w.n; k++) { int t = m.trims.v[w.chs[k]]; lv_bar_set_value(w.bar[k], t, LV_ANIM_OFF); fmt_pct(b, sizeof b, t); set_text_if_changed(w.val[k], b); }
}

// ─── Timer ─────────────────────────────────────────────────────────────────
static int tmMap[LINK_MAX_TIMERS]; static char tmTxt[LINK_MAX_TIMERS][12]; static const char* tmOpt[LINK_MAX_TIMERS];
static void timer_menu(lv_event_t*) {
    const Model& m = *h.m; int n = 0, cur = 0;
    for (int i = 0; i < LINK_MAX_TIMERS; i++) if (m.tm[i].enabled) {
        if (i == h.selTimer) cur = n;
        tmMap[n] = i; snprintf(tmTxt[n], sizeof tmTxt[n], "Timer %d", i + 1); tmOpt[n] = tmTxt[n]; n++;
    }
    if (n < 2) return;
    choice_sheet_open("Show timer", tmOpt, n, cur, [](int idx, void*) { h.selTimer = tmMap[idx]; }, nullptr);
}
static void build_timer(WInst& w, lv_obj_t* c) {
    lv_obj_t* tc = w.root = wroot(c, 2, true, hy(168, 0));
    const int AD = hy(148, 86), AX = hy(10, 28), TX = hy(190, 146), RX = hy(200, 150);      // diameter of the arc, places of the texts on the right
    w.arc = lv_arc_create(tc);
    lv_obj_set_size(w.arc, AD, AD); lv_obj_set_pos(w.arc, AX, hy(8, 5));
    lv_arc_set_rotation(w.arc, 135); lv_arc_set_bg_angles(w.arc, 0, 270); lv_arc_set_range(w.arc, 0, 1000); lv_arc_set_value(w.arc, 0);
    lv_obj_remove_style(w.arc, nullptr, LV_PART_KNOB); lv_obj_remove_flag(w.arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(w.arc, hy(13, 8), LV_PART_MAIN); lv_obj_set_style_arc_width(w.arc, hy(13, 8), LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(w.arc, col(CARD2), LV_PART_MAIN); lv_obj_set_style_arc_color(w.arc, col(ACC), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(w.arc, true, LV_PART_MAIN); lv_obj_set_style_arc_rounded(w.arc, true, LV_PART_INDICATOR);
    w.timeLbl = make_label(tc, "--:--", hf(F32, F20), TEXT);
    lv_obj_set_width(w.timeLbl, AD); lv_obj_set_style_text_align(w.timeLbl, LV_TEXT_ALIGN_CENTER, 0); lv_obj_set_pos(w.timeLbl, AX, hy(62, 36));
    w.timeBig = make_label(tc, "--:--", F48, TEXT);
    lv_obj_set_width(w.timeBig, TX); lv_obj_set_style_text_align(w.timeBig, LV_TEXT_ALIGN_CENTER, 0); lv_obj_set_pos(w.timeBig, 0, hy(52, 28));
    vis(w.timeBig, false);
    w.tmBtn = make_card(tc, TX - 4 + hy(10, 0), hy(14, 7), hy(244, WW - TX - 10), hy(44, 30), hy(22, 15)); make_pressable(w.tmBtn, ACC2);
    w.tmName = make_label(w.tmBtn, "NO TIMER", F16, TEXT); lv_obj_center(w.tmName);
    lv_obj_add_event_cb(w.tmBtn, timer_menu, LV_EVENT_CLICKED, nullptr);
    w.tmKind  = make_title(tc, "", F14, MUTED); lv_obj_set_pos(w.tmKind, RX, hy(72, 42));
    w.tmState = make_title(tc, "", F16, DIM);   lv_obj_set_pos(w.tmState, hy(200, WW - 120), hy(98, 41));
    w.tmOthers = make_label(tc, "", F14, DIM);  lv_obj_set_pos(w.tmOthers, RX, hy(130, 65)); lv_obj_set_width(w.tmOthers, hy(244, WW - RX - 12)); lv_label_set_long_mode(w.tmOthers, LV_LABEL_LONG_DOT);
}
static void update_timer(WInst& w, const Model& m) {
    char buf[48];
    int nTm = 0, firstTm = -1; for (int i = 0; i < LINK_MAX_TIMERS; i++) if (m.tm[i].enabled) { nTm++; if (firstTm < 0) firstTm = i; }
    if (h.selTimer < 0 || h.selTimer >= LINK_MAX_TIMERS || !m.tm[h.selTimer].enabled) h.selTimer = firstTm < 0 ? 0 : firstTm;
    int ti = firstTm < 0 ? -1 : h.selTimer; bool arrows = nTm >= 2;
    if (arrows) lv_obj_add_flag(w.tmBtn, LV_OBJ_FLAG_CLICKABLE); else lv_obj_remove_flag(w.tmBtn, LV_OBJ_FLAG_CLICKABLE);
    if (ti < 0 || !m.have_slow) {
        vis(w.arc, true); vis(w.timeLbl, true); vis(w.timeBig, false);
        set_text_if_changed(w.timeLbl, "--:--"); set_text_if_changed(w.tmName, ti < 0 ? "NO TIMER" : "TIMER");
        set_text_if_changed(w.tmKind, ti < 0 ? "ADD ONE IN MODEL > TIMERS" : ""); set_text_if_changed(w.tmState, ""); set_text_if_changed(w.tmOthers, "");
        lv_arc_set_value(w.arc, 0);
        return;
    }
    int v = m.slow.timers[ti].value_s; bool up = m.tm[ti].kind == 1, run = m.slow.timers[ti].running; int av = v < 0 ? -v : v;
    snprintf(buf, sizeof buf, arrows ? "TIMER %d   " LV_SYMBOL_DOWN : "TIMER %d", ti + 1); set_text_if_changed(w.tmName, buf);
    if (up) set_text_if_changed(w.tmKind, LV_SYMBOL_UP "  COUNT UP");
    else { char s[16]; fmt_clock(s, sizeof s, m.tm[ti].start_s); snprintf(buf, sizeof buf, "COUNTDOWN FROM %s", s); set_text_if_changed(w.tmKind, buf); }
    set_text_if_changed(w.tmState, run ? LV_SYMBOL_PLAY "  RUNNING" : LV_SYMBOL_PAUSE "  PAUSED"); lv_obj_set_style_text_color(w.tmState, col(run ? OK : MUTED), 0);
    int k = 0; buf[0] = 0;
    for (int i = 0; i < LINK_MAX_TIMERS && k < (int)sizeof buf - 16; i++) if (i != ti && m.tm[i].enabled) {
        char s[12]; fmt_clock(s, sizeof s, m.slow.timers[i].value_s); k += snprintf(buf + k, sizeof buf - k, "%sT%d %s", k ? "   " : "", i + 1, s);
    }
    set_text_if_changed(w.tmOthers, buf);
    fmt_clock(buf, sizeof buf, v);
    if (up) { vis(w.arc, false); vis(w.timeLbl, false); vis(w.timeBig, true); set_text_if_changed(w.timeBig, buf); }
    else {
        vis(w.arc, true); vis(w.timeLbl, true); vis(w.timeBig, false);
        set_text_if_changed(w.timeLbl, buf);
        int frac = m.tm[ti].start_s ? av * 1000 / m.tm[ti].start_s : 0;
        if (frac > 1000) frac = 1000; lv_arc_set_value(w.arc, v < 0 ? 1000 : frac);
        uint32_t c2 = (v < 0 || v <= 10) ? BAD : (v <= 60 ? WARN : ACC);
        lv_obj_set_style_arc_color(w.arc, col(c2), LV_PART_INDICATOR);
        lv_obj_set_style_text_color(w.timeLbl, col(v < 0 ? BAD : TEXT), 0);
    }
}

// ─── Timer: compact (one thin row) and big (digits readable from a distance) ─────────
// The selected timer is shared by the three timer widgets; tapping its name selects another one.
static int sel_timer(const Model& m, bool* several) {
    int n = 0, first = -1; for (int i = 0; i < LINK_MAX_TIMERS; i++) if (m.tm[i].enabled) { n++; if (first < 0) first = i; }
    if (h.selTimer < 0 || h.selTimer >= LINK_MAX_TIMERS || !m.tm[h.selTimer].enabled) h.selTimer = first < 0 ? 0 : first;
    if (several) *several = n >= 2;
    return first < 0 ? -1 : h.selTimer;
}
static lv_obj_t* make_tbar(lv_obj_t* p, int x, int y, int wd, int ht) {
    lv_obj_t* b = make_bar(p, wd, ht, false, ACC, ACC, 0, 1000); lv_obj_set_pos(b, x, y);
    lv_obj_set_style_radius(b, R(ht / 2), 0); lv_obj_set_style_radius(b, R(ht / 2), LV_PART_INDICATOR); return b;
}
static void build_timer_slim(WInst& w, lv_obj_t* c) {
    w.root = wroot(c, 1, true, hy(56, 0));
    w.tmBtn = make_plain(w.root, 0, 0, 200, hy(52, 40)); lv_obj_add_flag(w.tmBtn, LV_OBJ_FLAG_CLICKABLE);
    w.tmName = make_label(w.tmBtn, "NO TIMER", F16, TEXT); lv_obj_align(w.tmName, LV_ALIGN_LEFT_MID, 16, 0);
    lv_obj_add_event_cb(w.tmBtn, timer_menu, LV_EVENT_CLICKED, nullptr);
    w.tmState = make_label(w.root, "", F14, MUTED); lv_obj_align(w.tmState, LV_ALIGN_LEFT_MID, 196, 0);
    w.timeBig = make_label(w.root, "--:--", F32, TEXT); lv_obj_set_width(w.timeBig, 150); lv_obj_set_style_text_align(w.timeBig, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_align(w.timeBig, LV_ALIGN_RIGHT_MID, -16, -2);
    w.tmBar = make_tbar(w.root, 16, hy(48, 37), WW - 32, 4);
}
constexpr int HUGE_Y = hy(40, 17);
static void build_timer_huge(WInst& w, lv_obj_t* c) {
    w.root = wroot(c, 2, true);
    w.tmBtn = make_plain(w.root, 0, 0, hy(260, 130), hy(44, 34)); lv_obj_add_flag(w.tmBtn, LV_OBJ_FLAG_CLICKABLE);
    w.tmName = make_label(w.tmBtn, "NO TIMER", F20, TEXT); lv_obj_align(w.tmName, LV_ALIGN_LEFT_MID, 18, 2);
    lv_obj_add_event_cb(w.tmBtn, timer_menu, LV_EVENT_CLICKED, nullptr);
    w.tmState = make_label(w.root, "", F16, MUTED); lv_obj_align(w.tmState, LV_ALIGN_TOP_RIGHT, -18, hy(14, 9));
    w.timeBig = make_label(w.root, "--:--", FDIG, TEXT); lv_obj_set_width(w.timeBig, WW); lv_obj_set_style_text_align(w.timeBig, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(w.timeBig, 0, HUGE_Y);
    w.tmBar = make_tbar(w.root, 18, hy(158, 81), WW - 36, hy(10, 6));
}
// refreshing both variants (the big one shows digits instead of "--:--" too)
static void update_timer_alt(WInst& w, const Model& m, bool huge) {
    bool several; int ti = sel_timer(m, &several); char b[24];
    if (several) lv_obj_add_flag(w.tmBtn, LV_OBJ_FLAG_CLICKABLE); else lv_obj_remove_flag(w.tmBtn, LV_OBJ_FLAG_CLICKABLE);
    if (ti < 0 || !m.have_slow) {
        set_text_if_changed(w.tmName, ti < 0 ? "NO TIMER" : "TIMER"); set_text_if_changed(w.tmState, ti < 0 ? "Model > Timers" : "");
        set_text_if_changed(w.timeBig, "--:--"); lv_obj_set_style_text_color(w.timeBig, col(DIM), 0);
        if (huge) { lv_obj_set_style_text_font(w.timeBig, F48, 0); lv_obj_set_y(w.timeBig, hy(70, 28)); }     // no data: a smaller sign (the dash is too loud in the big digit font)
        lv_bar_set_value(w.tmBar, 0, LV_ANIM_OFF); return;
    }
    int v = m.slow.timers[ti].value_s; bool up = m.tm[ti].kind == 1, run = m.slow.timers[ti].running; int av = v < 0 ? -v : v;
    snprintf(b, sizeof b, several ? "TIMER %d  " LV_SYMBOL_DOWN : "TIMER %d", ti + 1); set_text_if_changed(w.tmName, b);
    set_text_if_changed(w.tmState, run ? LV_SYMBOL_PLAY "  RUNNING" : LV_SYMBOL_PAUSE "  PAUSED"); lv_obj_set_style_text_color(w.tmState, col(run ? OK : MUTED), 0);
    if (huge && lv_obj_get_style_text_font(w.timeBig, 0) != FDIG) { lv_obj_set_style_text_font(w.timeBig, FDIG, 0); lv_obj_set_y(w.timeBig, HUGE_Y); }
    fmt_clock(b, sizeof b, v); set_text_if_changed(w.timeBig, b);
    uint32_t c2 = up ? ACC : ((v < 0 || v <= 10) ? BAD : (v <= 60 ? WARN : ACC));
    lv_obj_set_style_text_color(w.timeBig, col(v < 0 ? BAD : (up || v > 60 ? TEXT : c2)), 0);
    int frac = up ? 0 : (m.tm[ti].start_s ? av * 1000 / m.tm[ti].start_s : 0); if (frac > 1000 || v < 0) frac = 1000;
    vis(w.tmBar, !up); lv_bar_set_value(w.tmBar, frac, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(w.tmBar, col(c2), LV_PART_INDICATOR); lv_obj_set_style_bg_grad_color(w.tmBar, col(c2), LV_PART_INDICATOR);
}

// ─── The old S3 home screen in one widget (5 units) ─────────────────────
// Two sticks with their trims, the timer ring in the middle; LQ / RSSI / SNR; CH5-8. On the tall unit (P4) the chips and the bars take whole rows.
constexpr int CL_PAD = hy(154, 128), CL_DOT = hy(26, 22), CL_T = hy(9, 7), CL_G = 7, CL_H = home_units_px(HOME_CLASSIC_UNITS);
constexpr int CL_C0 = CL_PAD / 2 - CL_DOT / 2 - 1, CL_TRAVEL = CL_PAD / 2 - CL_DOT / 2 - hy(8, 7);
constexpr int CL_MX = CL_T + CL_G + CL_PAD + 1, CL_MW = WW - 2 * CL_MX, CL_ARC = CL_MW < hy(124, 116) ? CL_MW : hy(124, 116);     // the space between the two sticks
static void build_classic(WInst& w, lv_obj_t* c, int p, int i) {
    w.wp = p; w.wi = i;
    w.root = wroot(c, HOME_CLASSIC_UNITS, false); lv_obj_t* r = w.root;
    const int LX = CL_T + CL_G, RX = WW - LX - CL_PAD, TY = CL_PAD + CL_G;
    auto bar = [&](int wd, int ht, int x, int y) { lv_obj_t* b = make_bar(r, wd, ht, true, BAR2, BAR, -100, 100); lv_obj_set_pos(b, x, y); return b; };
    make_pad(r, LX, 0, &w.dotL, CL_PAD, CL_DOT, CL_PAD * 2 / 5); make_pad(r, RX, 0, &w.dotR, CL_PAD, CL_DOT, CL_PAD * 2 / 5);
    w.trim[0] = bar(CL_T, CL_PAD, 0, 0);          w.trim[1] = bar(CL_PAD, CL_T, LX, TY);      // left Y, left X
    w.trim[2] = bar(CL_T, CL_PAD, WW - CL_T, 0);  w.trim[3] = bar(CL_PAD, CL_T, RX, TY);      // right Y, right X
    const int AX = (WW - CL_ARC) / 2;
    w.arc = lv_arc_create(r);
    lv_obj_set_size(w.arc, CL_ARC, CL_ARC); lv_obj_set_pos(w.arc, AX, 0);
    lv_arc_set_rotation(w.arc, 135); lv_arc_set_bg_angles(w.arc, 0, 270); lv_arc_set_range(w.arc, 0, 1000); lv_arc_set_value(w.arc, 0);
    lv_obj_remove_style(w.arc, nullptr, LV_PART_KNOB); lv_obj_remove_flag(w.arc, LV_OBJ_FLAG_CLICKABLE);
    for (int part : { (int)LV_PART_MAIN, (int)LV_PART_INDICATOR }) { lv_obj_set_style_arc_width(w.arc, 10, part); lv_obj_set_style_arc_rounded(w.arc, true, part); }
    lv_obj_set_style_arc_color(w.arc, col(CARD2), LV_PART_MAIN); lv_obj_set_style_arc_color(w.arc, col(ACC), LV_PART_INDICATOR);
    auto num = [&](const lv_font_t* f, int cy) { lv_obj_t* l = make_label(r, "--:--", f, TEXT); lv_obj_set_width(l, CL_MW); lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
                                                 lv_obj_set_pos(l, CL_MX, cy - lv_font_get_line_height(f) / 2); return l; };
    w.timeLbl = num(hf(F24, F28), CL_ARC / 2); w.timeBig = num(hf(F32, F48), CL_ARC / 2); vis(w.timeBig, false);
    w.tmBtn = make_card(r, (WW - 104) / 2, CL_ARC - hy(4, 12), 104, hy(40, 32), hy(20, 16)); make_pressable(w.tmBtn, ACC2);
    w.tmName = make_label(w.tmBtn, "NO TIMER", F14, TEXT); lv_obj_center(w.tmName);
    lv_obj_add_event_cb(w.tmBtn, timer_menu, LV_EVENT_CLICKED, nullptr);
    static const char* const LC[3] = { "LQ", "RSSI", "SNR" };
    const int GX = hy(8, 5), CX0 = hy(0, CL_MX), CW = (WW - 2 * CX0 - 2 * GX) / 3, CY = hy(186, 142), CH = hy(76, 44);
    for (int k = 0; k < 3; k++) {
        lv_obj_t* k1 = make_card(r, CX0 + k * (CW + GX), CY, CW, CH, hy(18, 12)); lv_obj_add_flag(k1, LV_OBJ_FLAG_EVENT_BUBBLE);
        lv_obj_align(make_title(k1, LC[k], F12, MUTED), LV_ALIGN_TOP_MID, 0, hy(9, 4));
        w.lv[k] = make_label(k1, "--", hf(F24, F16), TEXT); lv_obj_align(w.lv[k], LV_ALIGN_BOTTOM_MID, 0, -hy(8, 4));
    }
    for (int k = 0; k < 4; k++) {                                                             // S3: four side by side; P4: two in each of two rows
        const int cols = hy(2, 4), gx = hy(20, 12), bw = (WW - (cols - 1) * gx) / cols, x = (k % cols) * (bw + gx), y = hy(290, 199) + (k / cols) * hy(86, 0);
        w.scap[k] = make_label(r, "", F14, MUTED); lv_obj_set_pos(w.scap[k], x, y); lv_obj_set_width(w.scap[k], bw - 46); lv_label_set_long_mode(w.scap[k], LV_LABEL_LONG_CLIP);
        w.val[k] = make_label(r, "+0", F14, TEXT); lv_obj_set_width(w.val[k], 44); lv_obj_set_style_text_align(w.val[k], LV_TEXT_ALIGN_RIGHT, 0); lv_obj_set_pos(w.val[k], x + bw - 44, y);
        w.bar[k] = bar(bw, hy(16, 10), x, y + hy(28, 21));
    }
}
static void update_classic(WInst& w, const Model& m) {
    const int v[4] = { axis_val(m, w, 0), axis_val(m, w, 1), axis_val(m, w, 2), axis_val(m, w, 3) };
    if (v[0] != w.last[0] || v[1] != w.last[1]) { w.last[0] = v[0]; w.last[1] = v[1]; lv_obj_set_pos(w.dotL, CL_C0 + v[0] * CL_TRAVEL / 100, CL_C0 - v[1] * CL_TRAVEL / 100); }
    if (v[2] != w.last[2] || v[3] != w.last[3]) { w.last[2] = v[2]; w.last[3] = v[3]; lv_obj_set_pos(w.dotR, CL_C0 + v[2] * CL_TRAVEL / 100, CL_C0 - v[3] * CL_TRAVEL / 100); }
    trim_bar(w.trim[0], m, cfg_trim(w, 5)); trim_bar(w.trim[1], m, cfg_trim(w, 4)); trim_bar(w.trim[2], m, cfg_trim(w, 7)); trim_bar(w.trim[3], m, cfg_trim(w, 6));
    bool several; const int ti = sel_timer(m, &several); char b[24];
    if (several) lv_obj_add_flag(w.tmBtn, LV_OBJ_FLAG_CLICKABLE); else lv_obj_remove_flag(w.tmBtn, LV_OBJ_FLAG_CLICKABLE);
    const bool on = ti >= 0 && m.have_slow, up = on && m.tm[ti].kind == 1;
    vis(w.arc, !up); vis(w.timeLbl, !up); vis(w.timeBig, up);
    if (!on) { set_text_if_changed(w.timeLbl, "--:--"); set_text_if_changed(w.tmName, ti < 0 ? "NO TIMER" : "TIMER"); lv_arc_set_value(w.arc, 0); lv_obj_set_style_text_color(w.timeLbl, col(TEXT), 0); }
    else {
        const int s = m.slow.timers[ti].value_s, as = s < 0 ? -s : s;
        snprintf(b, sizeof b, several ? "TIMER %d  " LV_SYMBOL_DOWN : "TIMER %d", ti + 1); set_text_if_changed(w.tmName, b);
        fmt_clock(b, sizeof b, s); set_text_if_changed(up ? w.timeBig : w.timeLbl, b);
        if (!up) {
            int frac = m.tm[ti].start_s ? as * 1000 / m.tm[ti].start_s : 0; if (frac > 1000 || s < 0) frac = 1000; lv_arc_set_value(w.arc, frac);
            lv_obj_set_style_arc_color(w.arc, col(s <= 10 ? BAD : s <= 60 ? WARN : ACC), LV_PART_INDICATOR); lv_obj_set_style_text_color(w.timeLbl, col(s < 0 ? BAD : TEXT), 0);
        }
    }
    const bool ok = m.have_slow && m.flag(LF_LINK_OK); const WireLink& l = m.slow.link;
    if (ok) {
        snprintf(b, sizeof b, "%d%%", l.lq); set_text_if_changed(w.lv[0], b);
        snprintf(b, sizeof b, "%d", l.rssi1); set_text_if_changed(w.lv[1], b);
        snprintf(b, sizeof b, "%d", l.snr); set_text_if_changed(w.lv[2], b);
    } else for (int k = 0; k < 3; k++) set_text_if_changed(w.lv[k], "--");
    for (int k = 0; k < 3; k++) lv_obj_set_style_text_color(w.lv[k], col(!ok ? DIM : k ? TEXT : l.lq >= 80 ? OK : l.lq >= 50 ? WARN : BAD), 0);
    for (int k = 0; k < 4; k++) {
        char nm[16]; const int pc = m.chPercent((uint8_t)(4 + k)); set_text_if_changed(w.scap[k], ch_short(m, 4 + k, nm, sizeof nm));
        lv_bar_set_value(w.bar[k], pc, LV_ANIM_OFF); fmt_pct(b, sizeof b, pc); set_text_if_changed(w.val[k], b);
    }
}

// ─── All timers ──────────────────────────────────────────────────────────
static void build_timers(WInst& w, lv_obj_t* c) {
    w.root = wroot(c, 1, true, hy(84, 0));
    const int TW = (WW - 16 - 3 * 8) / LINK_MAX_TIMERS;
    for (int i = 0; i < LINK_MAX_TIMERS; i++) {
        w.tile[i] = make_plain(w.root, 8 + i * (TW + 8), hy(8, 3), TW, hy(68, 37));
        lv_obj_set_style_radius(w.tile[i], 14, 0); lv_obj_set_style_bg_opa(w.tile[i], LV_OPA_COVER, 0); lv_obj_set_style_bg_color(w.tile[i], col(CARD2), 0);
        char b[8]; snprintf(b, sizeof b, "TIMER %d", i + 1);
        w.tName[i] = make_title(w.tile[i], b, F12, MUTED); lv_obj_set_pos(w.tName[i], 10, hy(6, 1));
        w.tTime[i] = make_label(w.tile[i], "--:--", hf(F24, F20), TEXT); lv_obj_set_pos(w.tTime[i], 10, hy(28, 16));
    }
    w.empty = make_label(w.root, "No timers - add one in Model > Timers", F14, DIM); lv_obj_center(w.empty);
}
static void update_timers(WInst& w, const Model& m) {
    int n = 0; char b[16];
    for (int i = 0; i < LINK_MAX_TIMERS; i++) {
        bool en = m.tm[i].enabled; vis(w.tile[i], en); if (!en) continue; n++;
        if (!m.have_slow) { set_text_if_changed(w.tTime[i], "--:--"); continue; }
        int v = m.slow.timers[i].value_s; fmt_clock(b, sizeof b, v); set_text_if_changed(w.tTime[i], b);
        bool run = m.slow.timers[i].running;
        lv_obj_set_style_text_color(w.tTime[i], col(v < 0 ? BAD : (run ? TEXT : MUTED)), 0);
        lv_obj_set_style_text_color(w.tName[i], col(run ? OK : MUTED), 0);
    }
    vis(w.empty, n == 0);
}

// ─── Link ────────────────────────────────────────────────────────────────────
static void build_link(WInst& w, lv_obj_t* c) {
    w.root = wroot(c, 2, false);
    static const char* const lcap[9] = { "LQ", "RSSI 1", "RSSI 2", "SNR", "ANTENNA", "TX POWER", LOW ? "DL LQ" : "DOWNLINK LQ", "DL RSSI", "DL SNR" };
    for (int i = 0; i < 9; i++) {
        lv_obj_t* tile = make_card(w.root, (i % 3) * 157, (i / 3) * hy(61, 32), 150, hy(56, 30), hy(16, 10)); lv_obj_add_flag(tile, LV_OBJ_FLAG_EVENT_BUBBLE);
        cap(tile, lcap[i], hy(12, 10), hy(5, 7));
        w.lv[i] = make_label(tile, "--", F20, TEXT); lv_obj_set_pos(w.lv[i], 12, 25);
        if (LOW) { lv_obj_set_style_text_font(w.lv[i], i < 6 ? F16 : F14, 0); lv_obj_align(w.lv[i], LV_ALIGN_RIGHT_MID, -8, 0); }      // in one row: name on the left, value on the right
    }
}
static void link_text(const WireLink& l, int i, char* b, size_t n) {
    switch (i) {
        case 0: snprintf(b, n, "%d%%", l.lq); break;
        case 1: snprintf(b, n, "%d dBm", l.rssi1); break;
        case 2: snprintf(b, n, "%d dBm", l.rssi2); break;
        case 3: snprintf(b, n, "%d dB", l.snr); break;
        case 4: snprintf(b, n, "%d", l.antenna + 1); break;
        case 5: snprintf(b, n, "idx %d", l.tx_pwr_idx); break;
        case 6: snprintf(b, n, "%d%%", l.dl_lq); break;
        case 7: snprintf(b, n, "%d dBm", l.dl_rssi); break;
        default: snprintf(b, n, "%d dB", l.dl_snr); break;
    }
}
static void update_link_vals(lv_obj_t* const* lbl, const int* idx, int n, const Model& m) {
    bool ok = m.have_slow && m.flag(LF_LINK_OK); const WireLink& l = m.slow.link; char b[24];
    for (int k = 0; k < n; k++) {
        if (!ok) { set_text_if_changed(lbl[k], "--"); lv_obj_set_style_text_color(lbl[k], col(DIM), 0); continue; }
        link_text(l, idx[k], b, sizeof b); set_text_if_changed(lbl[k], b);
        uint32_t c = TEXT; if (idx[k] == 0) c = l.lq >= 80 ? OK : (l.lq >= 50 ? WARN : BAD);
        lv_obj_set_style_text_color(lbl[k], col(c), 0);
    }
}
static const int LINK_ALL[9] = { 0, 1, 2, 3, 4, 5, 6, 7, 8 };
static const int LINK_BAR[4] = { 0, 1, 3, 5 };
static void build_linkbar(WInst& w, lv_obj_t* c) {
    w.root = wroot(c, 1, true, hy(64, 0));
    static const char* const lcap[4] = { "LQ", "RSSI", "SNR", "TX POWER" };
    for (int i = 0; i < 4; i++) {
        int x = 14 + i * 116;
        cap(w.root, lcap[i], x, hy(8, 5));
        w.lv[i] = make_label(w.root, "--", F20, TEXT); lv_obj_set_pos(w.lv[i], x, hy(28, 20));
    }
}

// ─── Channels ───────────────────────────────────────────────────────────────
static void build_chans(WInst& w, lv_obj_t* c, int first, int n) {
    // 4 columns; in each cell the name and the value at the top, the bar below. 8 channels: 1 unit, 16: 2 units.
    w.first = first; w.n = n; int rows = (n + 3) / 4, units = rows <= 2 ? 1 : 2;
    const int CG = 18, CW = (WW - 24 - 3 * CG) / 4, RH = LOW ? (units == 1 ? 21 : 23) : units == 1 ? 38 : 42, CELL = hy(32, 20);
    w.root = wroot(c, units, true, RH * (rows - 1) + CELL);
    for (int i = 0; i < n; i++) {
        int x = 12 + (i % 4) * (CW + CG), y = (i / 4) * RH; char b[8]; snprintf(b, sizeof b, "CH%d", first + i + 1);
        lv_obj_t* l = make_label(w.root, b, F14, MUTED); lv_obj_set_pos(l, x, y);
        w.val[i] = make_label(w.root, "0", F14, TEXT); lv_obj_set_width(w.val[i], 50); lv_obj_set_style_text_align(w.val[i], LV_TEXT_ALIGN_RIGHT, 0); lv_obj_set_pos(w.val[i], x + CW - 50, y);
        w.bar[i] = make_bar(w.root, CW, hy(10, 5), true, BAR2, BAR, -100, 100); lv_obj_set_pos(w.bar[i], x, y + hy(22, 14));
    }
}
static void update_chans(WInst& w, const Model& m) {
    char b[12];
    for (int i = 0; i < w.n; i++) {
        int ch = w.first + i, p = m.chPercent((uint8_t)ch); bool ov = m.have_slow && (m.slow.override_mask >> ch) & 1;
        lv_bar_set_value(w.bar[i], p, LV_ANIM_OFF); fmt_pct(b, sizeof b, p); set_text_if_changed(w.val[i], b);
        lv_obj_set_style_text_color(w.val[i], col(ov ? VIO : TEXT), 0);
    }
}

// ─── Virtual buttons ────────────────────────────────────────────────────────
static void virt_ev(lv_event_t* e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e); uint16_t bit = (uint16_t)(1u << i);
    lv_event_code_t code = lv_event_get_code(e);
    bool latch = h.L->virt_toggle & bit;
    if (latch) { if (code == LV_EVENT_CLICKED) h.vLatch ^= bit; }
    else if (code == LV_EVENT_PRESSED) h.vMoment |= bit;
    else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) h.vMoment &= (uint16_t)~bit;
    h.vShown = -1;                                 // the appearance should be refreshed
}
static void build_virt(WInst& w, lv_obj_t* c, int page, int idx) {
    const uint8_t type = h.L->w[page][idx]; const bool big = type == HW_VIRT_BIG, tall = home_is_virt_tall(type);
    int first = 0, n = 0; home_virt_range(*h.L, page, idx, &first, &n);
    if (n > 8) n = 8;
    w.vcount = n; w.vfirst = first;
    if (n == 0) {
        w.root = wroot(c, 1, true);
        lv_obj_t* l = make_label(w.root, "No virtual buttons left (16 max)\nModel > Home screen > Page > widget", F14, DIM);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0); lv_obj_center(l);
        return;
    }
    // normal: 2 / 4 / 3+3 / 4+4 columns; big: 2 columns, double height. (An odd count cut off at the end of the 16 fits too.)
    // the rows fit the grid: a normal button is 1 unit high, a big one 2 units; fixed height: the one or two rows share 2 or 3 units
    int cols, rows; if (tall) home_virt_tall_grid(n, &cols, &rows); else home_virt_grid(big, n, &cols, &rows);
    int units = home_widget_units(*h.L, page, idx, 0), gap = HOME_GAP_PX;
    int bh = (home_units_px(units) - gap * (rows - 1)) / rows, bw = (WW - gap * (cols - 1)) / cols;
    const lv_font_t* font = big ? F32 : tall && cols <= 2 ? (type == HW_VIRT_3U ? F28 : F20) : tall && cols == 3 ? F20 : cols >= 4 && !tall ? F14 : F16;
    w.root = wroot(c, units, false);
    for (int i = 0; i < n; i++) {
        lv_obj_t* b = make_card(w.root, (i % cols) * (bw + gap), (i / cols) * (bh + gap), bw, bh, big ? 26 : 18);
        lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE); lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
        lv_obj_set_style_border_width(b, big ? 3 : 2, 0);
        int g = first + i;                               // global number of the button (0-based)
        char t[HOME_VIRT_NAME + 8]; home_virt_label(h.L, g, t, sizeof t);
        w.vl[i] = make_label(b, t, font, TEXT); lv_obj_set_width(w.vl[i], bw - 12);
        lv_obj_set_style_text_align(w.vl[i], LV_TEXT_ALIGN_CENTER, 0); lv_label_set_long_mode(w.vl[i], LV_LABEL_LONG_DOT); if (LOW) lv_obj_set_height(w.vl[i], lv_font_get_line_height(lv_obj_get_style_text_font(w.vl[i], 0))); lv_obj_center(w.vl[i]);
        if (h.L->virt_toggle & (1u << g)) { lv_obj_t* k = make_label(b, "LATCH", big ? F16 : F12, DIM); lv_obj_align(k, LV_ALIGN_BOTTOM_MID, 0, big ? -10 : -hy(4, 2)); if (LOW) lv_obj_align(w.vl[i], LV_ALIGN_CENTER, 0, big ? 0 : -7); }
        lv_obj_add_event_cb(b, virt_ev, LV_EVENT_PRESSED, (void*)(intptr_t)g);
        lv_obj_add_event_cb(b, virt_ev, LV_EVENT_RELEASED, (void*)(intptr_t)g);
        lv_obj_add_event_cb(b, virt_ev, LV_EVENT_PRESS_LOST, (void*)(intptr_t)g);
        lv_obj_add_event_cb(b, virt_ev, LV_EVENT_CLICKED, (void*)(intptr_t)g);
        w.vb[i] = b;
    }
}
static void style_virt(WInst& w, uint16_t mask) {
    for (int i = 0; i < w.vcount; i++) {
        bool on = mask & (1u << (w.vfirst + i));
        lv_obj_set_style_bg_color(w.vb[i], col(on ? ACC : CARD2), 0); lv_obj_set_style_bg_grad_color(w.vb[i], col(on ? (g_solidBtn ? ACC : ACC2) : CARD), 0);
        lv_obj_set_style_border_color(w.vb[i], col(on ? ACC : LINE), 0); lv_obj_set_style_border_opa(w.vb[i], LV_OPA_COVER, 0);
        lv_obj_set_style_shadow_width(w.vb[i], on ? 16 : 0, 0); lv_obj_set_style_shadow_color(w.vb[i], col(ACC), 0); lv_obj_set_style_shadow_opa(w.vb[i], LV_OPA_40, 0);
        lv_obj_set_style_text_color(w.vl[i], col(on ? BTX : TEXT), 0);
    }
}

// ─── Virtual axis: slider (staying / sprung) or 6-position switch ───────────────
static void vax_set(int i, int v) {
    if (i < 0 || i >= HOME_VAX_MAX) return;
    if (v < -100) v = -100; if (v > 100) v = 100;
    if (h.L->vax_value[i] == v) return;
    h.L->vax_value[i] = (int8_t)v;
    if (h.store && h.L->vax_kind[i] != VAX_SPRING) h.store->changed(false, lv_tick_get());   // the position is kept after a restart too (a sprung one always starts in the middle)
}
static void vax_slider_ev(lv_event_t* e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e); lv_obj_t* s = (lv_obj_t*)lv_event_get_target(e);
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_VALUE_CHANGED) vax_set(i, lv_slider_get_value(s));
    else if ((code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) && h.L->vax_kind[i] == VAX_SPRING) { lv_slider_set_value(s, 0, LV_ANIM_ON); vax_set(i, 0); }
}
static void vax_sw_ev(lv_event_t* e) {
    int code = (int)(intptr_t)lv_event_get_user_data(e);                 // axis * 8 + position
    vax_set(code / 8, vax_sw6_value(code % 8));
}
static void vax_label_txt(int i, char* b, size_t n) {
    if (h.L->vax_name[i][0]) snprintf(b, n, "%s", h.L->vax_name[i]); else snprintf(b, n, "VAxis %d", i + 1);
}
static void build_vax(WInst& w, lv_obj_t* c, int i) {
    w.vx = i; char t[24]; vax_label_txt(i, t, sizeof t);
    bool sw = h.L->vax_kind[i] == VAX_SW6;
    w.root = wroot(c, 1, true);
    lv_obj_t* nm = make_label(w.root, t, F16, TEXT); lv_obj_set_pos(nm, 16, hy(8, 5));
    lv_obj_t* kd = make_label(w.root, sw ? "6-POS" : (h.L->vax_kind[i] == VAX_SPRING ? "SPRING" : "SLIDER"), F12, DIM); lv_obj_set_pos(kd, 16 + lv_text_get_width(t, strlen(t), F16, 0) + 10, 12); if (LOW) lv_obj_set_pos(kd, 16, 24);           // low: below the name; the control to the middle of the row
    w.vxVal = make_label(w.root, "+0", F20, ACC); lv_obj_set_width(w.vxVal, 120); lv_obj_set_style_text_align(w.vxVal, LV_TEXT_ALIGN_RIGHT, 0); lv_obj_align(w.vxVal, LV_ALIGN_TOP_RIGHT, -16, 4); if (LOW) lv_obj_align(w.vxVal, LV_ALIGN_RIGHT_MID, -14, 0);
    const int SX = hy(32, 140), SW_ = LOW ? WW - 140 - 84 : WW - 64;
    if (!sw) {
        lv_obj_t* s = w.vxSlider = lv_slider_create(w.root);
        lv_obj_set_size(s, SW_, hy(16, 12)); lv_obj_set_pos(s, SX, hy(54, 16));
        lv_slider_set_mode(s, LV_SLIDER_MODE_SYMMETRICAL); lv_slider_set_range(s, -100, 100); lv_slider_set_value(s, h.L->vax_value[i], LV_ANIM_OFF);
        lv_obj_set_style_bg_color(s, col(CARD2), LV_PART_MAIN); lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_MAIN); lv_obj_set_style_radius(s, R(8), LV_PART_MAIN);
        lv_obj_set_style_bg_color(s, col(ACC), LV_PART_INDICATOR); lv_obj_set_style_bg_grad_color(s, col(g_solidBtn ? ACC : ACC2), LV_PART_INDICATOR); lv_obj_set_style_bg_grad_dir(s, g_flat ? LV_GRAD_DIR_NONE : LV_GRAD_DIR_VER, LV_PART_INDICATOR);   // the horizontal gradient does not render
        lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_INDICATOR); lv_obj_set_style_radius(s, R(8), LV_PART_INDICATOR);   // the bar has no rounding in the square theme, the knob stays round
        lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_KNOB); lv_obj_set_style_radius(s, LV_RADIUS_CIRCLE, LV_PART_KNOB);
        lv_obj_set_style_bg_color(s, col(theme_light() ? 0xFFFFFF : TEXT), LV_PART_KNOB); lv_obj_set_style_pad_all(s, hy(14, 10), LV_PART_KNOB);
        lv_obj_set_style_border_width(s, 3, LV_PART_KNOB); lv_obj_set_style_border_color(s, col(ACC), LV_PART_KNOB);
        lv_obj_set_style_shadow_width(s, 14, LV_PART_KNOB); lv_obj_set_style_shadow_color(s, col(ACC), LV_PART_KNOB); lv_obj_set_style_shadow_opa(s, LV_OPA_40, LV_PART_KNOB);
        lv_obj_set_ext_click_area(s, 22);
        lv_obj_remove_flag(s, LV_OBJ_FLAG_SCROLL_CHAIN_HOR); lv_obj_remove_flag(s, LV_OBJ_FLAG_SCROLL_CHAIN_VER);   // should not change page / scroll while dragging
        lv_obj_t* mid = make_plain(w.root, SX + SW_ / 2 - 1, hy(44, 7), 2, hy(36, 30)); lv_obj_set_style_bg_opa(mid, LV_OPA_40, 0); lv_obj_set_style_bg_color(mid, col(MUTED), 0);
        lv_obj_move_to_index(mid, 0);
        lv_obj_add_event_cb(s, vax_slider_ev, LV_EVENT_VALUE_CHANGED, (void*)(intptr_t)i);
        lv_obj_add_event_cb(s, vax_slider_ev, LV_EVENT_RELEASED, (void*)(intptr_t)i);
        lv_obj_add_event_cb(s, vax_slider_ev, LV_EVENT_PRESS_LOST, (void*)(intptr_t)i);
    } else {
        const int gap = 6, bw = ((LOW ? SW_ + 20 : WW - 24) - 5 * gap) / 6, X0 = hy(12, SX - 20);
        for (int k = 0; k < 6; k++) {
            lv_obj_t* b = make_card(w.root, X0 + k * (bw + gap), hy(36, 4), bw, hy(44, 35), hy(14, 10));
            lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE); lv_obj_set_style_border_width(b, 2, 0);
            char n[4]; snprintf(n, sizeof n, "%d", k + 1);
            w.vxLbl[k] = make_label(b, n, F24, TEXT); lv_obj_center(w.vxLbl[k]);
            lv_obj_add_event_cb(b, vax_sw_ev, LV_EVENT_PRESSED, (void*)(intptr_t)(i * 8 + k));   // changes on touch already, like a switch
            w.vxBtn[k] = b;
        }
    }
}
static void show_vax(WInst& w, int v) {
    char b[12]; snprintf(b, sizeof b, "%+d%%", v); set_text_if_changed(w.vxVal, b);
    if (w.vxSlider) { if (!lv_obj_has_state(w.vxSlider, LV_STATE_PRESSED)) lv_slider_set_value(w.vxSlider, v, LV_ANIM_OFF); return; }
    int pos = vax_sw6_pos(v);
    for (int k = 0; k < 6; k++) {
        bool on = k == pos; lv_obj_t* o = w.vxBtn[k];
        lv_obj_set_style_bg_color(o, col(on ? ACC : CARD2), 0); lv_obj_set_style_bg_grad_color(o, col(on ? (g_solidBtn ? ACC : ACC2) : CARD), 0);
        lv_obj_set_style_border_color(o, col(on ? ACC : LINE), 0); lv_obj_set_style_border_opa(o, LV_OPA_COVER, 0);
        lv_obj_set_style_text_color(w.vxLbl[k], col(on ? BTX : TEXT), 0);
    }
}

// ─── Model ──────────────────────────────────────────────────────────────────
static void build_model(WInst& w, lv_obj_t* c) {
    w.root = wroot(c, 1, true, hy(64, 0));
    cap(w.root, "MODEL", 14, hy(8, 4));
    w.mName = make_label(w.root, "", F20, TEXT); lv_obj_set_pos(w.mName, 14, hy(28, 20)); lv_obj_set_width(w.mName, 220); lv_label_set_long_mode(w.mName, LV_LABEL_LONG_DOT);
    w.mSub = make_label(w.root, "", F14, MUTED); lv_obj_set_width(w.mSub, 210); lv_obj_set_style_text_align(w.mSub, LV_TEXT_ALIGN_RIGHT, 0); lv_obj_align(w.mSub, LV_ALIGN_RIGHT_MID, -14, 0);
    lv_label_set_long_mode(w.mSub, LV_LABEL_LONG_DOT); if (LOW) lv_obj_set_height(w.mSub, 2 * lv_font_get_line_height(F14) + 2);
}
static void update_model(WInst& w, const Model& m) {
    set_text_if_changed(w.mName, m.have_slow && m.slow.prof_name[0] ? m.slow.prof_name : "No profile");
    char b[64]; snprintf(b, sizeof b, "%s\nModel ID %d", MODE_NAMES[m.global.mode < 5 ? m.global.mode : 0], m.prof.model_id);
    set_text_if_changed(w.mSub, b);
}

// ─── Model picture ───────────────────────────────────────────────────────────────
// The picture on a card the size of a big virtual button (left), the name of the preset next to it (right). Which picture it is has to be
// chosen in the editor (the widget's ✎ button: the files of the SD images folder), independently of the preset's name.
// The decompressed, scaled-down pictures are in a common cache by file name (each picture only once): if a
// picture is no longer shown by any widget, or has to be reloaded, first EVERY picture widget is switched over, and only then is the
// old buffer freed, so no page can draw from freed memory.
constexpr int IMG_H = home_units_px(2), IMG_GAP = 10, IMG_W = (WW - IMG_GAP) / 2, IMG_PAD = hy(8, 5);
static char g_img_dir[160] = "";
struct ImgEnt { char name[HOME_IMG_NAME] = ""; char err[48] = ""; lv_draw_buf_t* buf = nullptr; uint32_t tried = 0; bool missing = false, stale = true; };
static ImgEnt g_imgs[HOME_IMG_MAX];

static ImgEnt* img_find(const char* n) {
    if (!n || !n[0]) return nullptr;
    for (auto& e : g_imgs) if (e.name[0] && !strcmp(e.name, n)) return &e;
    return nullptr;
}
static void img_invalidate(const char* n) {           // nullptr: all (e.g. new folder / card)
    for (auto& e : g_imgs) if (e.name[0] && (!n || !strcmp(e.name, n))) { e.stale = true; e.tried = 0; }
}
static const char* model_img() { return (h.m && h.m->have_slow) ? h.m->slow.model_img : ""; }
static void image_apply(WInst& w) {
    if (!w.imgObj) return;
    ImgEnt* e = img_find(w.imgFile);
    lv_draw_buf_t* b = e ? e->buf : nullptr;
    if (lv_image_get_src(w.imgObj) != b) lv_image_set_src(w.imgObj, b);     // nullptr: empty
    if (b) { lv_obj_remove_flag(w.imgObj, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(w.imgHint, LV_OBJ_FLAG_HIDDEN); lv_obj_center(w.imgObj); return; }
    lv_obj_add_flag(w.imgObj, LV_OBJ_FLAG_HIDDEN); lv_obj_remove_flag(w.imgHint, LV_OBJ_FLAG_HIDDEN);
    char t[160];
    if (!w.imgFile[0])        snprintf(t, sizeof t, "No picture for\nthis model\nModel > Models >\nthe model > Picture");
    else if (!e || e->missing) snprintf(t, sizeof t, "Image not found\nSD: images/%s", w.imgFile);
    else                      snprintf(t, sizeof t, "Image error\n%s\n%s", w.imgFile, e->err);
    set_text_if_changed(w.imgHint, t);
}
static void apply_all_images() {
    for (int p = 0; p < h.pages; p++) for (int i = 0; i < HOME_MAX_WIDGETS; i++) if (h.w[p][i].type == HW_IMAGE) image_apply(h.w[p][i]);
}
// Loading the pictures of the placed widgets: new / to be reloaded pictures, for a missing picture a new attempt every 5 s (e.g. a file
// copied later or a card inserted); freeing the pictures no longer shown by any widget.
static void refresh_images() {
    const char* want[HOME_MAX_PAGES * HOME_MAX_WIDGETS]; int nw = 0;
    for (int p = 0; p < h.pages; p++) for (int i = 0; i < HOME_MAX_WIDGETS; i++) {
        const WInst& w = h.w[p][i];
        if (w.type != HW_IMAGE || !w.imgFile[0]) continue;
        bool dup = false; for (int k = 0; k < nw; k++) if (!strcmp(want[k], w.imgFile)) dup = true;
        if (!dup) want[nw++] = w.imgFile;
    }
    bool chg = false;
    lv_draw_buf_t* drop[HOME_IMG_MAX * 2]; int nd = 0;
    for (auto& e : g_imgs) {                                     // no longer needed
        if (!e.name[0]) continue;
        bool need = false; for (int k = 0; k < nw; k++) if (!strcmp(want[k], e.name)) need = true;
        if (need) continue;
        if (e.buf) drop[nd++] = e.buf;
        e = ImgEnt{}; chg = true;
    }
    uint32_t now = lv_tick_get();
    for (int k = 0; k < nw; k++) {
        ImgEnt* e = img_find(want[k]);
        if (!e) {
            for (auto& f : g_imgs) if (!f.name[0]) { e = &f; break; }
            if (!e) continue;                                    // cannot happen: at most 8 different pictures
            *e = ImgEnt{}; snprintf(e->name, sizeof e->name, "%s", want[k]);
        }
        bool retry = !e->buf && now - e->tried >= 5000;
        if (!e->stale && !retry) continue;
        e->tried = now; e->stale = false;
        char path[220]; snprintf(path, sizeof path, "%s/%s", g_img_dir, e->name);
        FILE* f = g_img_dir[0] ? fopen(path, "rb") : nullptr;
        bool exists = f != nullptr; if (f) fclose(f);
        char err[48] = ""; lv_draw_buf_t* nb = exists ? model_image_load(path, IMG_W - 2 * IMG_PAD, IMG_H - 2 * IMG_PAD, err, sizeof err) : nullptr;
        if (!nb && !e->buf && e->missing == !exists && !strcmp(err, e->err)) continue;   // still no picture: nothing to replace
        if (e->buf) drop[nd++] = e->buf;
        e->buf = nb; e->missing = !exists; snprintf(e->err, sizeof e->err, "%s", err);
        chg = true;
    }
    if (!chg) return;
    apply_all_images();
    for (int k = 0; k < nd; k++) { lv_image_cache_drop(drop[k]); lv_draw_buf_destroy(drop[k]); }
}
static void build_image(WInst& w, lv_obj_t* c, int p, int i) {
    (void)p; (void)i; snprintf(w.imgFile, sizeof w.imgFile, "%s", model_img());       // the model's own picture (Model › Models)
    w.root = wroot(c, 2, false);
    w.imgCard = make_card(w.root, 0, 0, IMG_W, IMG_H, hy(26, 16));
    lv_obj_remove_flag(w.imgCard, LV_OBJ_FLAG_SCROLLABLE); lv_obj_add_flag(w.imgCard, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_set_style_pad_all(w.imgCard, 0, 0);
    w.imgObj = lv_image_create(w.imgCard); lv_obj_add_flag(w.imgObj, LV_OBJ_FLAG_EVENT_BUBBLE);
    w.imgHint = make_label(w.imgCard, "", F14, DIM); lv_obj_set_width(w.imgHint, IMG_W - 20);
    lv_obj_set_style_text_align(w.imgHint, LV_TEXT_ALIGN_CENTER, 0); lv_label_set_long_mode(w.imgHint, LV_LABEL_LONG_WRAP); lv_obj_center(w.imgHint);
    lv_obj_t* nc = make_card(w.root, IMG_W + IMG_GAP, 0, WW - IMG_W - IMG_GAP, IMG_H, hy(26, 16));
    lv_obj_remove_flag(nc, LV_OBJ_FLAG_SCROLLABLE); lv_obj_add_flag(nc, LV_OBJ_FLAG_EVENT_BUBBLE);
    cap(nc, "MODEL", 14, hy(10, 6));
    w.imgName = make_label(nc, "", hf(F32, F20), TEXT); lv_obj_set_width(w.imgName, WW - IMG_W - IMG_GAP - 28);
    lv_label_set_long_mode(w.imgName, LV_LABEL_LONG_WRAP); lv_obj_set_style_max_height(w.imgName, IMG_H - hy(86, 56), 0);
    lv_obj_set_pos(w.imgName, 14, hy(30, 21));
    w.imgSub = make_label(nc, "", F14, MUTED); lv_obj_set_width(w.imgSub, WW - IMG_W - IMG_GAP - 28);       // the input: the device and its kind
    lv_label_set_long_mode(w.imgSub, LV_LABEL_LONG_WRAP); lv_obj_align(w.imgSub, LV_ALIGN_BOTTOM_LEFT, 14, -hy(10, 6));
    image_apply(w);
}
// ─── Telemetry ──────────────────────────────────────────────────────────────
// One sensor: its name on the left, its value in large digits on the right; a dim "--" without fresh data.
static void build_telem(WInst& w, lv_obj_t* c, int p, int i) {
    w.tn = home_telem_sensors(*h.L, p, i, w.ts);
    w.root = wroot(c, 1, true); lv_obj_t* card = w.root;
    if (w.tn <= 1) {                                       // one sensor: name on the left, large value on the right
        uint8_t s0 = w.tn ? w.ts[0] : 0;
        w.tlName[0] = make_title(card, s0 ? TELEM_SENSORS[s0].name : "Telemetry", F16, MUTED); lv_obj_align(w.tlName[0], LV_ALIGN_LEFT_MID, 16, 0);
        w.tlVal[0] = make_label(card, s0 ? "--" : "Choose a sensor", s0 ? (s0 == TS_GPS ? F20 : F32) : F16, s0 ? TEXT : DIM);
        lv_obj_align(w.tlVal[0], LV_ALIGN_RIGHT_MID, -16, 0);
        return;
    }
    // 2-3 sensors in a row: per column the name at the top, the value below, centred, with a thin separator
    const int CWD = (WW - 16) / w.tn;
    for (int k = 0; k < w.tn; k++) {
        int x = 8 + k * CWD; uint8_t sn = w.ts[k];
        w.tlName[k] = make_title(card, TELEM_SENSORS[sn].name, F12, MUTED); lv_obj_set_width(w.tlName[k], CWD - 8);
        lv_obj_set_style_text_align(w.tlName[k], LV_TEXT_ALIGN_CENTER, 0); lv_label_set_long_mode(w.tlName[k], LV_LABEL_LONG_DOT); lv_obj_set_pos(w.tlName[k], x + 4, hy(12, 3)); if (LOW) lv_obj_set_height(w.tlName[k], 16);
        const lv_font_t* f = sn == TS_GPS ? F14 : (w.tn == 2 ? hf(F32, F24) : F24);
        w.tlVal[k] = make_label(card, "--", f, TEXT); lv_obj_set_width(w.tlVal[k], CWD - 8);
        lv_obj_set_style_text_align(w.tlVal[k], LV_TEXT_ALIGN_CENTER, 0); lv_label_set_long_mode(w.tlVal[k], sn == TS_GPS ? LV_LABEL_LONG_WRAP : LV_LABEL_LONG_DOT);
        lv_obj_set_pos(w.tlVal[k], x + 4, LOW ? (sn == TS_GPS ? 15 : 18) : sn == TS_GPS ? 34 : (w.tn == 2 ? 32 : 38));
        if (k) { lv_obj_t* ln = make_plain(card, x, hy(14, 8), 1, hy(58, 29)); lv_obj_set_style_bg_opa(ln, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(ln, col(LINE), 0); }
    }
}
// The model's last GPS position: the coordinates and the age on the left, a QR code with the map link on the right. Tap: Find model page.
static void build_gps(WInst& w, lv_obj_t* c) {
    w.root = wroot(c, 2, true); lv_obj_t* card = w.root;
    const int QS = home_units_px(2) - hy(16, 8);
    cap(card, "MODEL POSITION", 16, hy(12, 5));
    w.gpLat = make_label(card, "--", F24, TEXT); lv_obj_set_pos(w.gpLat, 16, hy(40, 21));
    w.gpLon = make_label(card, "", F24, TEXT); lv_obj_set_pos(w.gpLon, 16, hy(72, 40));
    w.gpAge = make_label(card, "", F16, MUTED); lv_obj_set_pos(w.gpAge, hy(16, 200), hy(112, 24));
    w.gpInfo = make_label(card, "", F14, DIM); lv_obj_set_width(w.gpInfo, WW - QS - 40); lv_label_set_long_mode(w.gpInfo, LV_LABEL_LONG_DOT); lv_obj_set_pos(w.gpInfo, 16, hy(140, 69));
    w.gpQr = gps_qr_create(card, QS); lv_obj_align(w.gpQr, LV_ALIGN_RIGHT_MID, -hy(8, 4), 0);
    lv_obj_add_flag(card, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(card, [](lv_event_t*) { if (h.openFind) h.openFind(); }, LV_EVENT_CLICKED, nullptr);
    w.gpAt = 0;
}
static void update_gps(WInst& w) {
    uint32_t now = lv_tick_get(); if (w.gpAt && now - w.gpAt < 500) return; w.gpAt = now ? now : 1;
    const LastPos& p = gpslog_last(); char b[48];
    if (p.valid) { set_text_if_changed(w.gpLat, gps_coord_text(p.lat, true, b, sizeof b)); set_text_if_changed(w.gpLon, gps_coord_text(p.lon, false, b, sizeof b));
                   snprintf(b, sizeof b, "%u sats, %d m", p.sats, p.galt_m); set_text_if_changed(w.gpInfo, b); }
    else { set_text_if_changed(w.gpLat, "No position"); set_text_if_changed(w.gpLon, ""); set_text_if_changed(w.gpInfo, "Needs GPS telemetry"); }
    gps_age_text(p, now, b, sizeof b); set_text_if_changed(w.gpAge, b);
    lv_obj_set_style_text_color(w.gpAge, col(p.live ? OK : (p.valid ? WARN : MUTED)), 0);
    gps_qr_set(w.gpQr, p.lat, p.lon, p.valid);
}
static void update_telem(WInst& w, const Model& m) {
    for (int k = 0; k < w.tn; k++) {
        uint8_t sn = w.ts[k]; char b[40];
        if (m.have_telem) telem_format(m.telem, sn, b, sizeof b); else snprintf(b, sizeof b, "--");
        if (sn == TS_GPS && w.tn > 1) for (char* q = b; *q; q++) if (*q == ',' && q[1] == ' ') { q[1] = '\n'; break; }   // in two rows in a narrow column
        set_text_if_changed(w.tlVal[k], b);
        int32_t v; bool fresh = m.have_telem && (sn == TS_FMODE ? (m.telem.fresh & TG_FMODE) != 0 : sn == TS_GPS ? (m.telem.fresh & TG_GPS) != 0 : telem_get(m.telem, sn, &v));
        lv_obj_set_style_text_color(w.tlVal[k], col(fresh ? TEXT : DIM), 0);
    }
}

static void update_image(WInst& w, const Model& m) {
    set_text_if_changed(w.imgName, m.have_slow && m.slow.prof_name[0] ? m.slow.prof_name : "Not saved");
    char b[64]; const char* mode = MODE_NAMES[m.global.mode < 5 ? m.global.mode : 0];
    if (m.have_slow && m.slow.radio_name[0]) snprintf(b, sizeof b, "%s\n%s", m.slow.radio_name, mode); else snprintf(b, sizeof b, "%s", mode);
    set_text_if_changed(w.imgSub, b);
}

// ═══ Pages ═════════════════════════════════════════════════════════════════
static void page_changed(lv_event_t*) {
    lv_obj_t* t = lv_tileview_get_tile_active(h.tv);
    for (int p = 0; p < h.pages; p++) if (h.tile[p] == t) h.cur = p;
    for (int p = 0; p < h.pages; p++) {
        lv_obj_set_style_bg_color(h.dot[p], col(p == h.cur ? ACC : LINE), 0);
        lv_obj_set_width(h.dot[p], p == h.cur ? 20 : 8);
    }
}
static void long_press(lv_event_t*) {
    // A long press on the page background or on a non-button part of a widget: opens the editor.
    // (The buttons - virtual buttons, timer selector - do not bubble the event.)
    if (h.openEditor) h.openEditor();
}

static void do_rebuild() {
    h.dirty = false;
    int keep = h.cur;
    if (h.tv) lv_obj_delete(h.tv);
    if (h.dots) lv_obj_delete(h.dots);
    for (int p = 0; p < HOME_MAX_PAGES; p++) for (int i = 0; i < HOME_MAX_WIDGETS; i++) h.w[p][i] = WInst{};
    memset(h.tile, 0, sizeof h.tile); memset(h.col, 0, sizeof h.col); memset(h.dot, 0, sizeof h.dot);
    home_sanitize(*h.L);
    h.pages = h.L->pages; bool multi = h.pages > 1;
    // releasing momentary buttons no longer visible
    h.vUsed = home_virt_used(*h.L);
    h.vMoment = 0; h.vLatch &= h.vUsed; h.vLatch &= h.L->virt_toggle; h.vShown = -1;
    for (int i = 0; i < HOME_VAX_MAX; i++) h.vaxShown[i] = 999;

    h.tv = lv_tileview_create(h.root);
    lv_obj_remove_style_all(h.tv); lv_obj_set_pos(h.tv, 0, 0); lv_obj_set_size(h.tv, SW, CONTENT_H - (multi ? DOTS_H : 0));
    lv_obj_set_scrollbar_mode(h.tv, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_event_cb(h.tv, page_changed, LV_EVENT_VALUE_CHANGED, nullptr);
    for (int p = 0; p < h.pages; p++) {
        uint8_t dir = (p > 0 ? LV_DIR_LEFT : 0) | (p < h.pages - 1 ? LV_DIR_RIGHT : 0);
        h.tile[p] = lv_tileview_add_tile(h.tv, (uint8_t)p, 0, (lv_dir_t)dir);
        lv_obj_set_scrollbar_mode(h.tile[p], LV_SCROLLBAR_MODE_OFF);
        lv_obj_t* c = h.col[p] = lv_obj_create(h.tile[p]); lv_obj_remove_style_all(c);
        lv_obj_set_size(c, SW, lv_pct(100)); lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_hor(c, 8, 0); lv_obj_set_style_pad_top(c, HOME_PAD_TOP_PX, 0); lv_obj_set_style_pad_bottom(c, HOME_PAD_BOT_PX, 0); lv_obj_set_style_pad_row(c, HOME_GAP_PX, 0);   // HOME_PAGE_UNITS units fill it exactly
        scroll_style(c); lv_obj_set_scroll_dir(c, LV_DIR_VER);
        lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(c, long_press, LV_EVENT_LONG_PRESSED, nullptr);
        int nw = home_page_widgets(*h.L, p);
        for (int i = 0; i < nw; i++) {
            WInst& w = h.w[p][i]; w.type = h.L->w[p][i];
            switch (w.type) {
                case HW_GIMBALS:  build_gimbals(w, c, p, i); break;
                case HW_STICK:    build_stick(w, c, p, i); break;
                case HW_CLASSIC:  build_classic(w, c, p, i); break;
                case HW_TRIMS:    build_trims(w, c, *h.m); break;
                case HW_TIMER:    build_timer(w, c); break;
                case HW_TIMERS:   build_timers(w, c); break;
                case HW_TIMER_SLIM: build_timer_slim(w, c); break;
                case HW_TIMER_HUGE: build_timer_huge(w, c); break;
                case HW_LINK:     build_link(w, c); break;
                case HW_LINK_BAR: build_linkbar(w, c); break;
                case HW_CH1_8:    build_chans(w, c, 0, 8); break;
                case HW_CH5_12:   build_chans(w, c, 4, 8); break;
                case HW_CH9_16:   build_chans(w, c, 8, 8); break;
                case HW_CH_ALL:   build_chans(w, c, 0, 16); break;
                case HW_VIRT:     build_virt(w, c, p, i); break;
                case HW_VIRT_BIG: case HW_VIRT_2U: case HW_VIRT_3U: build_virt(w, c, p, i); break;
                case HW_MODEL:    build_model(w, c); break;
                case HW_IMAGE:    build_image(w, c, p, i); break;
                case HW_TELEM:    build_telem(w, c, p, i); break;
                case HW_GPS:      build_gps(w, c); break;
                case HW_VAX1: case HW_VAX1 + 1: case HW_VAX1 + 2: case HW_VAX1 + 3:
                case HW_VAX1 + 4: case HW_VAX1 + 5: case HW_VAX1 + 6: case HW_VAX8: build_vax(w, c, w.type - HW_VAX1); break;
                default: w.type = HW_NONE; break;
            }
        }
        if (nw == 0) {
            lv_obj_t* l = make_label(c, "Empty page\n\nHold here or open Model > Home screen\nto add widgets", F16, DIM);
            lv_obj_set_width(l, WW); lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0); lv_obj_set_style_pad_top(l, hy(200, 80), 0);
        }
    }
    if (multi) {
        h.dots = make_plain(h.root, 0, CONTENT_H - DOTS_H, SW, DOTS_H);
        lv_obj_set_flex_flow(h.dots, LV_FLEX_FLOW_ROW); lv_obj_set_flex_align(h.dots, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(h.dots, 8, 0);
        for (int p = 0; p < h.pages; p++) {
            h.dot[p] = make_plain(h.dots, 0, 0, 8, hy(8, 6)); lv_obj_set_style_radius(h.dot[p], 4, 0); lv_obj_set_style_bg_opa(h.dot[p], LV_OPA_COVER, 0);
            lv_obj_set_style_bg_color(h.dot[p], col(LINE), 0);
            lv_obj_add_flag(h.dot[p], LV_OBJ_FLAG_CLICKABLE); lv_obj_set_ext_click_area(h.dot[p], 8);
            lv_obj_add_event_cb(h.dot[p], [](lv_event_t* e) { home_dbg_goto((int)(intptr_t)lv_event_get_user_data(e)); }, LV_EVENT_CLICKED, (void*)(intptr_t)p);
        }
    } else h.dots = nullptr;
    h.cur = keep < h.pages ? keep : h.pages - 1;
    lv_tileview_set_tile_by_index(h.tv, (uint32_t)h.cur, 0, LV_ANIM_OFF);
    if (multi) page_changed(nullptr);
}

// ═══ Public ═══════════════════════════════════════════════════════════════
void home_set_store(HomeStore* s) { h.store = s; h.L = s ? &s->layout() : &h.own; home_sanitize(*h.L); h.dirty = true; }
static void layout_replaced();
void home_profile_deleted(uint16_t vid, uint16_t pid) { if (h.store) h.store->forget(vid, pid); layout_replaced(); }
void home_profile_saved_new() { if (h.store) h.store->inheritNext(lv_tick_get()); }
const HomeLayout* home_layout() { return h.L; }
const char* virt_label(int i, char* b, size_t n) {
    if (i >= 0 && i < HOME_VIRT_MAX && h.L->virt_name[i][0]) snprintf(b, n, "Virt %d (%s)", i + 1, h.L->virt_name[i]);
    else snprintf(b, n, "Virt %d", i + 1);
    return b;
}
const char* const* home_virt_opts() {
    static char txt[HOME_VIRT_MAX][HOME_VIRT_NAME + 12]; static const char* opts[HOME_VIRT_MAX];
    for (int i = 0; i < HOME_VIRT_MAX; i++) { virt_label(i, txt[i], sizeof txt[i]); opts[i] = txt[i]; }
    return opts;
}
void home_set_find_cb(void (*cb)()) { h.openFind = cb; }
void home_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*openEditor)()) {
    h.m = m; h.link = link; h.openEditor = openEditor;
    h.root = make_plain(parent, 0, 0, SW, CONTENT_H);
    do_rebuild();
}
lv_obj_t* home_root() { return h.root; }
void home_rebuild() { h.dirty = true; }
uint16_t home_virt_mask() { return (uint16_t)((h.vMoment | h.vLatch) & h.vUsed); }

void home_tick() {
    // the own layout of the loaded profile (model); saved 1 s after the last change
    if (h.store && h.m && h.m->have_slow) {
        if (h.store->select(h.m->slow.model ? h.m->slow.radio : 0, h.m->slow.model, lv_tick_get())) layout_replaced();
        if (h.store->reloadIfChanged()) layout_replaced();                 // the web editor restored the file
        h.store->poll(lv_tick_get());
    }
    if (h.dirty && h.root) do_rebuild();
    uint16_t mask = home_virt_mask();
    if (h.link) h.link->setVirtual(mask);
    if ((int32_t)mask != h.vShown) {
        h.vShown = mask;
        for (int p = 0; p < h.pages; p++) for (int i = 0; i < HOME_MAX_WIDGETS; i++) if (home_is_virt(h.w[p][i].type)) style_virt(h.w[p][i], mask);
    }
    // virtual axes: to the engine and to every instance of them (the same axis can be on several pages)
    for (int a = 0; a < HOME_VAX_MAX; a++) {
        int v = h.L->vax_value[a];
        if (h.link) h.link->setVirtualAxis((uint8_t)a, (int8_t)v);
        if (v == h.vaxShown[a]) continue;
        h.vaxShown[a] = (int16_t)v;
        for (int p = 0; p < h.pages; p++) for (int i = 0; i < HOME_MAX_WIDGETS; i++) if (h.w[p][i].vx == a && h.w[p][i].root) show_vax(h.w[p][i], v);
    }
}
int8_t home_vax_value(int i) { return (i >= 0 && i < HOME_VAX_MAX) ? h.L->vax_value[i] : 0; }
const char* vax_label(int i, char* b, size_t n) {
    if (i >= 0 && i < HOME_VAX_MAX && h.L->vax_name[i][0]) snprintf(b, n, "VAxis %d (%s)", i + 1, h.L->vax_name[i]);
    else snprintf(b, n, "VAxis %d", i + 1);
    return b;
}
const char* const* home_vax_opts() {
    static char txt[HOME_VAX_MAX][HOME_VIRT_NAME + 14]; static const char* opts[HOME_VAX_MAX];
    for (int i = 0; i < HOME_VAX_MAX; i++) { vax_label(i, txt[i], sizeof txt[i]); opts[i] = txt[i]; }
    return opts;
}
lv_obj_t* home_dbg_vax(int axis, int k) {
    for (int i = 0; i < HOME_MAX_WIDGETS; i++) { WInst& w = h.w[h.cur][i]; if (w.vx == axis && w.root) return k < 0 ? w.vxSlider : w.vxBtn[k]; }
    return nullptr;
}

void home_update() {
    if (h.dirty) return;
    const Model& m = *h.m;
    {   const char* want = model_img(); bool chg = false;                // another model / another picture: every picture widget follows
        for (int p = 0; p < h.pages; p++) for (int i = 0; i < HOME_MAX_WIDGETS; i++) {
            WInst& w = h.w[p][i]; if (w.type != HW_IMAGE || !strcmp(w.imgFile, want)) continue;
            snprintf(w.imgFile, sizeof w.imgFile, "%s", want); chg = true; }
        if (chg) { if (want[0]) img_invalidate(want); refresh_images(); apply_all_images(); } }
    refresh_images();                                     // the model picture is replaced on every page at once
    // only the visible page (and its neighbours while swiping) is refreshed
    for (int p = 0; p < h.pages; p++) {
        if (p < h.cur - 1 || p > h.cur + 1) continue;
        for (int i = 0; i < HOME_MAX_WIDGETS; i++) {
            WInst& w = h.w[p][i];
            switch (w.type) {
                case HW_GIMBALS:  update_gimbals(w, m); break;
                case HW_STICK:    update_stick(w, m); break;
                case HW_CLASSIC:  update_classic(w, m); break;
                case HW_TRIMS:    update_trims(w, m); break;
                case HW_TIMER:    update_timer(w, m); break;
                case HW_TIMERS:   update_timers(w, m); break;
                case HW_TIMER_SLIM: update_timer_alt(w, m, false); break;
                case HW_TIMER_HUGE: update_timer_alt(w, m, true); break;
                case HW_LINK:     update_link_vals(w.lv, LINK_ALL, 9, m); break;
                case HW_LINK_BAR: update_link_vals(w.lv, LINK_BAR, 4, m); break;
                case HW_CH1_8: case HW_CH5_12: case HW_CH9_16: case HW_CH_ALL: update_chans(w, m); break;
                case HW_MODEL:    update_model(w, m); break;
                case HW_IMAGE:    update_image(w, m); break;
                case HW_TELEM:    update_telem(w, m); break;
                case HW_GPS:      update_gps(w); break;
                default: break;
            }
            if (h.dirty) return;
        }
    }
}

// ─── test ────────────────────────────────────────────────────────────────────
int home_dbg_pages() { return h.pages; }
int home_dbg_page() { return h.cur; }
const char* home_dbg_telem_text(int p, int i, int k) { if (p < 0 || p >= h.pages || i < 0 || i >= HOME_MAX_WIDGETS || k < 0 || k > 2) return ""; const WInst& w = h.w[p][i]; return w.type == HW_TELEM && w.tlVal[k] ? lv_label_get_text(w.tlVal[k]) : ""; }
int home_dbg_overflow(int p) { if (p < 0 || p >= h.pages || !h.col[p]) return -1; lv_obj_update_layout(h.col[p]); return lv_obj_get_scroll_bottom(h.col[p]) + lv_obj_get_scroll_top(h.col[p]); }
void home_dbg_goto(int p) {
    if (p < 0 || p >= h.pages) return;
    lv_tileview_set_tile_by_index(h.tv, (uint32_t)p, 0, LV_ANIM_OFF); h.cur = p;
    if (h.dots) page_changed(nullptr);
}
lv_obj_t* home_dbg_virt(int i) {
    // i: global number of the button (Virt i+1) on the current page
    for (int k = 0; k < HOME_MAX_WIDGETS; k++) { WInst& w = h.w[h.cur][k]; if (home_is_virt(w.type) && i >= w.vfirst && i < w.vfirst + w.vcount) return w.vb[i - w.vfirst]; }
    return nullptr;
}
lv_obj_t* home_dbg_virt_big(int i) {
    for (int k = 0; k < HOME_MAX_WIDGETS; k++) { WInst& w = h.w[h.cur][k]; if (w.type == HW_VIRT_BIG && i >= w.vfirst && i < w.vfirst + w.vcount) return w.vb[i - w.vfirst]; }
    return nullptr;
}
lv_obj_t* home_dbg_widget(int p, int i) { return (p < HOME_MAX_PAGES && i < HOME_MAX_WIDGETS) ? h.w[p][i].root : nullptr; }
const char* home_image_dir() { return g_img_dir; }
void home_set_image_dir(const char* dir) { snprintf(g_img_dir, sizeof g_img_dir, "%s", dir ? dir : ""); img_invalidate(nullptr); }
void home_reload_images() { img_invalidate(nullptr); }
// Picture of the n-th (from 0) placed picture widget: its size, or the reason of the error.
bool home_dbg_image(int* w, int* hh, const char** err, int nth) {
    const WInst* wi = nullptr;
    for (int p = 0; p < h.pages && !wi; p++) for (int i = 0; i < HOME_MAX_WIDGETS; i++) if (h.w[p][i].type == HW_IMAGE && nth-- == 0) { wi = &h.w[p][i]; break; }
    const ImgEnt* e = wi ? img_find(wi->imgFile) : nullptr;
    if (w) *w = e && e->buf ? (int)e->buf->header.w : 0;
    if (hh) *hh = e && e->buf ? (int)e->buf->header.h : 0;
    if (err) *err = e ? e->err : "";
    return e && e->buf;
}
int home_dbg_image_loaded() { int n = 0; for (auto& e : g_imgs) if (e.buf) n++; return n; }
bool home_dbg_stick_dot(int p, int i, int which, int* x, int* y) {
    if (p < 0 || p >= h.pages || i < 0 || i >= HOME_MAX_WIDGETS || !home_has_cfg(h.w[p][i].type)) return false;
    lv_obj_t* d = which ? h.w[p][i].dotR : h.w[p][i].dotL; if (!d) return false;
    const int c0 = h.w[p][i].type == HW_CLASSIC ? CL_C0 : PAD / 2 - PAD_DOT / 2 - 1; *x = lv_obj_get_x(d) - c0; *y = c0 - lv_obj_get_y(d); return true;
}
int home_dbg_stick_bar(int p, int i, int k) {
    if (p < 0 || p >= h.pages || i < 0 || i >= HOME_MAX_WIDGETS || (h.w[p][i].type != HW_STICK && h.w[p][i].type != HW_CLASSIC) || k < 0 || k > 3 || !h.w[p][i].bar[k]) return -999;
    return lv_bar_get_value(h.w[p][i].bar[k]);
}
const char* home_dbg_stick_cap(int p, int i, int k) {
    if (p < 0 || p >= h.pages || i < 0 || i >= HOME_MAX_WIDGETS || !home_has_cfg(h.w[p][i].type) || k < 0 || k > 3 || !h.w[p][i].scap[k]) return "";
    return lv_label_get_text(h.w[p][i].scap[k]);
}
lv_obj_t* home_dbg_image_sub() {
    for (int p = 0; p < h.pages; p++) for (int i = 0; i < HOME_MAX_WIDGETS; i++) if (h.w[p][i].type == HW_IMAGE) return h.w[p][i].imgSub;
    return nullptr;
}
lv_obj_t* home_dbg_image_hint() {
    for (int p = 0; p < h.pages; p++) for (int i = 0; i < HOME_MAX_WIDGETS; i++) if (h.w[p][i].type == HW_IMAGE) return h.w[p][i].imgHint;
    return nullptr;
}
int home_dbg_widget_type(int p, int i) { return (p < HOME_MAX_PAGES && i < HOME_MAX_WIDGETS) ? h.w[p][i].type : -1; }
static WInst* first_of(uint8_t t) {
    for (int p = 0; p < h.pages; p++) for (int i = 0; i < HOME_MAX_WIDGETS; i++) if (h.w[p][i].type == t) return &h.w[p][i];
    return nullptr;
}
lv_obj_t* home_dbg_stat(int i) {
    if (WInst* w = first_of(HW_LINK)) return w->lv[i];
    WInst* b = first_of(HW_LINK_BAR); if (b) for (int k = 0; k < 4; k++) if (LINK_BAR[k] == i) return b->lv[k];      // on the default page of the low display there is only the link row
    return nullptr;
}
lv_obj_t* home_dbg_timer_btn() { WInst* w = first_of(HW_TIMER); return w ? w->tmBtn : nullptr; }
int home_dbg_timer() { return h.selTimer; }
bool home_dbg_arc_visible() { WInst* w = first_of(HW_TIMER); return w && !lv_obj_has_flag(w->arc, LV_OBJ_FLAG_HIDDEN); }
bool home_dbg_big_visible() { WInst* w = first_of(HW_TIMER); return w && !lv_obj_has_flag(w->timeBig, LV_OBJ_FLAG_HIDDEN); }

// ═══════════════════════════════════════════════════════════════════════════════
//  Editor: Model > Home screen
//    main view: pages (edit, new page) and the virtual buttons (assignment, name, mode)
//    page view: order of the widgets (up / down / delete), new widget, deleting the page
// ═══════════════════════════════════════════════════════════════════════════════
namespace {
struct Cfg {
    lv_obj_t *page = nullptr, *title = nullptr, *back = nullptr, *list = nullptr;
    void (*onBack)() = nullptr;
    bool open = false, dirty = false; int editPage = -1, editW = -1;   // -1: main view; editW >= 0: settings of a button widget
    lv_obj_t *bWEdit[HOME_MAX_WIDGETS] = {};
    lv_obj_t *bEdit[HOME_MAX_PAGES] = {}, *bAddPage = nullptr, *bAddW = nullptr, *bUp[HOME_MAX_WIDGETS] = {}, *bDn[HOME_MAX_WIDGETS] = {}, *bDel[HOME_MAX_WIDGETS] = {}, *bDelPage = nullptr, *bRen[HOME_VIRT_MAX] = {}, *bRenAx[HOME_VAX_MAX] = {}, *bSaveDef = nullptr, *bUseDef = nullptr;
} cf;

void changed() { home_sanitize(*h.L); if (h.store) h.store->changed(true, lv_tick_get()); h.dirty = true; cf.dirty = true; }

const char* const COUNT_OPTS[] = { "2 buttons", "4 buttons", "6 buttons", "8 buttons" };
const char* const START_OPTS[HOME_VIRT_MAX + 1] = { "Continue", "Virt 1", "Virt 2", "Virt 3", "Virt 4", "Virt 5", "Virt 6", "Virt 7", "Virt 8",
                                                    "Virt 9", "Virt 10", "Virt 11", "Virt 12", "Virt 13", "Virt 14", "Virt 15", "Virt 16" };
const char* const VMODE_OPTS[]  = { "Momentary", "Latching" };
const char* const VAX_KIND_OPTS[VAX_KIND_COUNT] = { "Slider", "Spring slider", "6-pos switch" };
const char* const VAX_TITLES[HOME_VAX_MAX] = { "VAxis 1 type", "VAxis 2 type", "VAxis 3 type", "VAxis 4 type", "VAxis 5 type", "VAxis 6 type", "VAxis 7 type", "VAxis 8 type" };
const char* const VMODE_TITLES[HOME_VIRT_MAX] = { "Virt 1 mode", "Virt 2 mode", "Virt 3 mode", "Virt 4 mode", "Virt 5 mode", "Virt 6 mode", "Virt 7 mode", "Virt 8 mode",
                                                  "Virt 9 mode", "Virt 10 mode", "Virt 11 mode", "Virt 12 mode", "Virt 13 mode", "Virt 14 mode", "Virt 15 mode", "Virt 16 mode" };
const char* wOpts[HW_COUNT - 1];
// Order of the "Add widget" list (the timers, the channels and the virtual controls together)
const uint8_t ADD_ORDER[HW_COUNT - 1] = { HW_GIMBALS, HW_STICK, HW_CLASSIC, HW_TRIMS, HW_TIMER, HW_TIMER_SLIM, HW_TIMER_HUGE, HW_TIMERS, HW_LINK, HW_LINK_BAR,
                                          HW_CH1_8, HW_CH5_12, HW_CH9_16, HW_CH_ALL, HW_MODEL, HW_IMAGE, HW_TELEM, HW_GPS, HW_VIRT, HW_VIRT_BIG, HW_VIRT_2U, HW_VIRT_3U,
                                          HW_VAX1, HW_VAX1 + 1, HW_VAX1 + 2, HW_VAX1 + 3, HW_VAX1 + 4, HW_VAX1 + 5, HW_VAX1 + 6, HW_VAX8 };

lv_obj_t* sec(const char* t) { lv_obj_t* l = make_title(cf.list, t, F14, ACC); lv_obj_set_style_pad_top(l, SY(10), 0); lv_obj_set_style_pad_left(l, 6, 0); return l; }
lv_obj_t* icon_btn(lv_obj_t* r, const char* sym, int dx, uint32_t acc, lv_event_cb_t cb, int arg) {
    lv_obj_t* b = pill_button(r, sym, 52, acc); lv_obj_align(b, LV_ALIGN_RIGHT_MID, dx, 0);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, (void*)(intptr_t)arg); return b;
}

void rename_done(bool ok, const char* text, void* user) {
    if (!ok) return; int i = (int)(intptr_t)user;
    snprintf(h.L->virt_name[i], HOME_VIRT_NAME, "%s", text ? text : ""); changed();
}

void build_main() {
    lv_obj_t* r; char t[96];
    if (h.store) {
        sec("This model");
        bool prof = h.store->isProfile(), own = h.store->hasOwn();
        const char* nm = (h.m && h.m->have_slow && h.m->slow.prof_name[0]) ? h.m->slow.prof_name : "Profile";
        if (prof) snprintf(t, sizeof t, own ? "%s  -  own layout" : "%s  -  default layout", nm);
        else snprintf(t, sizeof t, "No profile loaded  -  default layout");
        lv_obj_t* hint; r = row_card(cf.list, "Layout of", t, &hint); lv_obj_set_width(hint, 300); lv_label_set_long_mode(hint, LV_LABEL_LONG_DOT);
        if (prof) {
            r = row_card(cf.list, "Save as default", "Models without their own layout use it");
            cf.bSaveDef = pill_button(r, LV_SYMBOL_DOWNLOAD "  Save", 112, ACC); row_right(cf.bSaveDef);
            lv_obj_add_event_cb(cf.bSaveDef, [](lv_event_t*) { h.store->saveAsDefault(); toast(LV_SYMBOL_OK "  Saved as the default layout", OK); cf.dirty = true; }, LV_EVENT_CLICKED, nullptr);
            if (own) {
                r = row_card(cf.list, "Use default layout", "Drops this model's own layout");
                cf.bUseDef = pill_button(r, LV_SYMBOL_REFRESH "  Reset", 112, WARN); row_right(cf.bUseDef);
                lv_obj_add_event_cb(cf.bUseDef, [](lv_event_t*) {
                    dialog_confirm("Use the default layout?", "This model's own pages, widgets and virtual control settings are removed.", "Reset", WARN, false,
                                   [](bool ok, void*) { if (ok && h.store->useDefault()) layout_replaced(); }, nullptr);
                }, LV_EVENT_CLICKED, nullptr);
            }
        }
        lv_obj_t* l = make_label(cf.list, prof ? "Changes here are saved with the loaded model (profile)." : "Load a profile to give it its own layout.", F14, DIM);
        lv_obj_set_width(l, WW - 12); lv_obj_set_style_pad_left(l, 6, 0);
    }
    sec("Pages");
    for (int p = 0; p < h.L->pages; p++) {
        int n = home_page_widgets(*h.L, p), k = 0; t[0] = 0;
        for (int i = 0; i < n && k < (int)sizeof t - 24; i++) k += snprintf(t + k, sizeof t - k, "%s%s", i ? ", " : "", home_widget_name(h.L->w[p][i]));
        if (!n) snprintf(t, sizeof t, "Empty");
        else { char tt[sizeof t]; snprintf(tt, sizeof tt, "%d/%d: %s", home_page_units(*h.L, p, trim_count()), HOME_PAGE_UNITS, t); snprintf(t, sizeof t, "%s", tt); }
        char ti[16]; snprintf(ti, sizeof ti, "Page %d", p + 1);
        lv_obj_t* hint; r = row_card(cf.list, ti, t, &hint); lv_obj_set_width(hint, 300); lv_label_set_long_mode(hint, LV_LABEL_LONG_DOT);
        cf.bEdit[p] = pill_button(r, "Edit  " LV_SYMBOL_RIGHT, 112, ACC); row_right(cf.bEdit[p]);
        auto go = [](lv_event_t* e) { cf.editPage = (int)(intptr_t)lv_event_get_user_data(e); cf.dirty = true; };
        lv_obj_add_event_cb(cf.bEdit[p], go, LV_EVENT_CLICKED, (void*)(intptr_t)p);
        make_pressable(r, SEL); lv_obj_add_event_cb(r, go, LV_EVENT_CLICKED, (void*)(intptr_t)p);
    }
    if (h.L->pages < HOME_MAX_PAGES) {
        r = row_card(cf.list, "Add page", "Swipe left / right between pages");
        cf.bAddPage = pill_button(r, LV_SYMBOL_PLUS "  Add", 112, ACC); row_right(cf.bAddPage);
        lv_obj_add_event_cb(cf.bAddPage, [](lv_event_t*) {
            int p = h.L->pages; if (p >= HOME_MAX_PAGES) return;
            memset(h.L->w[p], 0, HOME_MAX_WIDGETS); memset(h.L->wcount[p], 0, HOME_MAX_WIDGETS); memset(h.L->wstart[p], 0, HOME_MAX_WIDGETS); memset(h.L->tsens[p], 0, sizeof h.L->tsens[p]); memset(h.L->wcfg[p], 0, sizeof h.L->wcfg[p]); h.L->pages++; changed();
            h.cur = p; cf.editPage = p;                               // editing the new page right away
        }, LV_EVENT_CLICKED, nullptr);
    }

    sec("Virtual buttons");
    uint16_t used = home_virt_used(*h.L);
    if (!used) { lv_obj_t* l = make_label(cf.list, "Add a \"Virtual buttons\" or \"Big virtual buttons\" widget to a page (Edit > Add widget).\n"
                                                    "Each widget has 2-8 buttons; the numbering continues from widget to widget (Virt 1-16).", F14, DIM);
                 lv_obj_set_width(l, WW - 12); lv_obj_set_style_pad_left(l, 6, 0); }
    for (int i = 0; i < HOME_VIRT_MAX; i++) {
        if (!(used & (1u << i))) continue;
        char ti[24], nm[HOME_VIRT_NAME + 8]; snprintf(ti, sizeof ti, "Virt %d", i + 1);
        snprintf(t, sizeof t, "%s", h.L->virt_name[i][0] ? h.L->virt_name[i] : "No name");
        r = row_card(cf.list, ti, t); (void)nm;
        lv_obj_t* mf = choice_field_create(r, VMODE_TITLES[i], VMODE_OPTS, 2, (h.L->virt_toggle >> i) & 1, [](int k, void* u) {
            int idx = (int)(intptr_t)u; if (k) h.L->virt_toggle |= (uint16_t)(1u << idx); else h.L->virt_toggle &= (uint16_t)~(1u << idx); changed();
        }, (void*)(intptr_t)i);
        lv_obj_set_width(mf, 170); row_right(mf);
        // the rename button next to the mode
        lv_obj_t* lbl = lv_obj_get_child(mf, 0); if (lbl) lv_obj_set_width(lbl, 170 - 4 - 56);
        cf.bRen[i] = icon_btn(r, LV_SYMBOL_EDIT, -10 - 170 - 8, 0, [](lv_event_t* e) {
            int idx = (int)(intptr_t)lv_event_get_user_data(e); char ti2[24]; snprintf(ti2, sizeof ti2, "Name of Virt %d", idx + 1);
            textkb_open_ex(ti2, h.L->virt_name[idx], HOME_VIRT_NAME - 1, TK_FULL, rename_done, (void*)(intptr_t)idx);
        }, i);
    }
    sec("Virtual axes");
    uint8_t placed = 0;                                       // only the placed axes (their widget is on one of the pages)
    for (int p = 0; p < h.L->pages; p++) for (int k = 0; k < HOME_MAX_WIDGETS; k++) { uint8_t ty = h.L->w[p][k]; if (ty >= HW_VAX1 && ty <= HW_VAX8) placed |= (uint8_t)(1u << (ty - HW_VAX1)); }
    if (!placed) { lv_obj_t* l = make_label(cf.list, "Add a \"Virtual axis N\" widget to a page (Edit > Add widget) to set it up here.", F14, DIM);
                   lv_obj_set_width(l, WW - 12); lv_obj_set_style_pad_left(l, 6, 0); }
    for (int i = 0; i < HOME_VAX_MAX; i++) {
        if (!(placed & (1u << i))) continue;
        char ti[24]; snprintf(ti, sizeof ti, "VAxis %d", i + 1);
        snprintf(t, sizeof t, "%s", h.L->vax_name[i][0] ? h.L->vax_name[i] : "No name");
        r = row_card(cf.list, ti, t);
        lv_obj_t* kf = choice_field_create(r, VAX_TITLES[i], VAX_KIND_OPTS, VAX_KIND_COUNT, h.L->vax_kind[i], [](int k, void* u) {
            int idx = (int)(intptr_t)u; if (h.L->vax_kind[idx] == k) return;
            h.L->vax_kind[idx] = (uint8_t)k; h.L->vax_value[idx] = k == VAX_SW6 ? (int8_t)vax_sw6_value(vax_sw6_pos(h.L->vax_value[idx])) : (k == VAX_SPRING ? 0 : h.L->vax_value[idx]);
            changed();
        }, (void*)(intptr_t)i);
        lv_obj_set_width(kf, 170); row_right(kf);
        lv_obj_t* lbl = lv_obj_get_child(kf, 0); if (lbl) lv_obj_set_width(lbl, 170 - 4 - 56);
        cf.bRenAx[i] = icon_btn(r, LV_SYMBOL_EDIT, -10 - 170 - 8, 0, [](lv_event_t* e) {
            int idx = (int)(intptr_t)lv_event_get_user_data(e); char ti2[24]; snprintf(ti2, sizeof ti2, "Name of VAxis %d", idx + 1);
            textkb_open_ex(ti2, h.L->vax_name[idx], HOME_VIRT_NAME - 1, TK_FULL, [](bool ok, const char* text, void* user) {
                if (!ok) return; snprintf(h.L->vax_name[(int)(intptr_t)user], HOME_VIRT_NAME, "%s", text ? text : ""); changed();
            }, (void*)(intptr_t)idx);
        }, i);
    }
    if (placed) {   lv_obj_t* l = make_label(cf.list, "Each virtual axis is its own widget (\"Virtual axis N\"). Use it in a channel as Input type = Virtual axis. "
                                          "Slider keeps its position, spring slider returns to the centre, the 6-position switch sets -100, -60, -20, +20, +60 or +100%.", F14, DIM);
        lv_obj_set_width(l, WW - 12); lv_obj_set_style_pad_left(l, 6, 0); }
    if (used) {
        lv_obj_t* l = make_label(cf.list, "Momentary buttons are on while touched; "
                                          "latching ones toggle on each tap. They are released if the screen stops talking to the engine.", F14, DIM);
        lv_obj_set_width(l, WW - 12); lv_obj_set_style_pad_left(l, 6, 0);
    }
}

// Sensor picker for the telemetry widget: every sensor (even those not seen yet - the widget fills later).
const char* g_tsOpts[TS_COUNT];                            // "None" + the sensors
void w_move(int i, int d) {
    int p = cf.editPage, n = home_page_widgets(*h.L, p), j = i + d;
    if (j < 0 || j >= n) return;
    home_widget_swap(*h.L, p, i, j); changed();
}
void build_page() {
    int p = cf.editPage, n = home_page_widgets(*h.L, p); lv_obj_t* r;
    {   int u = home_page_units(*h.L, p, trim_count()); char st[64];
        snprintf(st, sizeof st, "Widgets  -  %d / %d units%s", u, HOME_PAGE_UNITS, u > HOME_PAGE_UNITS ? ", scrolls" : "");
        sec(st); }
    for (int i = 0; i < n; i++) {
        char hint[40]; int wu = home_widget_units(*h.L, p, i, trim_count()); snprintf(hint, sizeof hint, "%d unit%s", wu, wu == 1 ? "" : "s");
        bool isV = home_is_virt(h.L->w[p][i]), isImg = h.L->w[p][i] == HW_IMAGE, isTel = h.L->w[p][i] == HW_TELEM, isStk = home_has_cfg(h.L->w[p][i]);
        if (isV) { int f, c; home_virt_range(*h.L, p, i, &f, &c); if (c > 0) snprintf(hint, sizeof hint, "Virt %d-%d", f + 1, f + c); else snprintf(hint, sizeof hint, "No buttons left"); }
        if (isImg) { const char* nm = model_img(); snprintf(hint, sizeof hint, "%s", nm[0] ? nm : "Model > Models > Picture"); }
        if (isTel) { uint8_t ts[3]; int tn = home_telem_sensors(*h.L, p, i, ts), k = 0; hint[0] = 0;
                     for (int q = 0; q < tn; q++) k += snprintf(hint + k, sizeof hint - k, "%s%s", q ? ", " : "", TELEM_SENSORS[ts[q]].name);
                     if (!tn) snprintf(hint, sizeof hint, "No sensor chosen"); }
        if (isStk) { char a[4][8]; for (int k = 0; k < 4; k++) { int kk = home_two_sticks(h.L->w[p][i]) ? k : (k < 2 ? k : k + 2); bool inv; int ch = home_cfg_ch(*h.L, p, i, kk, &inv);
                       snprintf(a[k], sizeof a[k], "%s%d", inv ? "-" : "", ch + 1); }
                     snprintf(hint, sizeof hint, "CH %s/%s %s/%s", a[0], a[1], a[2], a[3]); }
        if (isV || isImg || isTel || isStk) { char hh[sizeof hint]; snprintf(hh, sizeof hh, "%d u  -  %s", wu, hint); snprintf(hint, sizeof hint, "%s", hh); }   // the size is shown for these too
        char wt[40]; lv_obj_t* hl; r = row_card(cf.list, home_widget_title(*h.L, p, i, wt, sizeof wt), hint, &hl);
        if (isImg) { lv_obj_set_width(hl, 210); lv_label_set_long_mode(hl, LV_LABEL_LONG_DOT); }
        if (isV) {
            cf.bWEdit[i] = icon_btn(r, LV_SYMBOL_EDIT, -10 - 180, ACC, [](lv_event_t* e) { cf.editW = (int)(intptr_t)lv_event_get_user_data(e); cf.dirty = true; }, i);
        } else if (isTel || isStk) {
            cf.bWEdit[i] = icon_btn(r, LV_SYMBOL_EDIT, -10 - 180, ACC, [](lv_event_t* e) { cf.editW = (int)(intptr_t)lv_event_get_user_data(e); cf.dirty = true; }, i);
        }
        cf.bDel[i] = icon_btn(r, LV_SYMBOL_CLOSE, -10, BAD, [](lv_event_t* e) {
            int idx = (int)(intptr_t)lv_event_get_user_data(e), pp = cf.editPage;
            home_widget_remove(*h.L, pp, idx); changed();
        }, i);
        cf.bDn[i] = icon_btn(r, LV_SYMBOL_DOWN, -10 - 60, 0, [](lv_event_t* e) { w_move((int)(intptr_t)lv_event_get_user_data(e), +1); }, i);
        cf.bUp[i] = icon_btn(r, LV_SYMBOL_UP, -10 - 120, 0, [](lv_event_t* e) { w_move((int)(intptr_t)lv_event_get_user_data(e), -1); }, i);
        if (i == 0) lv_obj_add_state(cf.bUp[i], LV_STATE_DISABLED);
        if (i == n - 1) lv_obj_add_state(cf.bDn[i], LV_STATE_DISABLED);
    }
    if (n == 0) { lv_obj_t* l = make_label(cf.list, "This page is empty.", F14, DIM); lv_obj_set_style_pad_left(l, 6, 0); }
    if (n < HOME_MAX_WIDGETS) {
        r = row_card(cf.list, "Add widget", "Added at the bottom of the page");
        cf.bAddW = pill_button(r, LV_SYMBOL_PLUS "  Add", 112, ACC); row_right(cf.bAddW);
        lv_obj_add_event_cb(cf.bAddW, [](lv_event_t*) {
            for (int i = 0; i < HW_COUNT - 1; i++) wOpts[i] = home_widget_name(ADD_ORDER[i]);
            choice_sheet_open("Add widget", wOpts, HW_COUNT - 1, 0, [](int i, void*) {
                int pp = cf.editPage, nn = home_page_widgets(*h.L, pp); if (pp < 0 || nn >= HOME_MAX_WIDGETS) return;
                h.L->w[pp][nn] = ADD_ORDER[i]; h.L->wcount[pp][nn] = HOME_DEF_VIRT_COUNT; h.L->wstart[pp][nn] = 0;
                h.L->tsens[pp][nn][0] = h.L->tsens[pp][nn][1] = 0; memset(h.L->wcfg[pp][nn], 0, 8); changed();
            }, nullptr);
        }, LV_EVENT_CLICKED, nullptr);
    }
    if (h.L->pages > 1) {
        r = row_card(cf.list, "Delete page", "Its widgets are removed");
        cf.bDelPage = pill_button(r, LV_SYMBOL_TRASH "  Delete", 132, BAD); row_right(cf.bDelPage);
        lv_obj_add_event_cb(cf.bDelPage, [](lv_event_t*) {
            dialog_confirm("Delete this page?", "The page and its widgets are removed from the home screen.", "Delete", BAD, false, [](bool ok, void*) {
                if (!ok) return; int pp = cf.editPage; if (pp < 0 || h.L->pages <= 1) return;
                for (int k = pp; k < HOME_MAX_PAGES - 1; k++) { memcpy(h.L->w[k], h.L->w[k + 1], HOME_MAX_WIDGETS); memcpy(h.L->wcount[k], h.L->wcount[k + 1], HOME_MAX_WIDGETS); memcpy(h.L->wstart[k], h.L->wstart[k + 1], HOME_MAX_WIDGETS); memcpy(h.L->tsens[k], h.L->tsens[k + 1], sizeof h.L->tsens[k]); memcpy(h.L->wcfg[k], h.L->wcfg[k + 1], sizeof h.L->wcfg[k]); }
                memset(h.L->w[HOME_MAX_PAGES - 1], 0, HOME_MAX_WIDGETS); memset(h.L->wcount[HOME_MAX_PAGES - 1], 0, HOME_MAX_WIDGETS); memset(h.L->wstart[HOME_MAX_PAGES - 1], 0, HOME_MAX_WIDGETS); memset(h.L->tsens[HOME_MAX_PAGES - 1], 0, sizeof h.L->tsens[0]); memset(h.L->wcfg[HOME_MAX_PAGES - 1], 0, sizeof h.L->wcfg[0]);
                h.L->pages--; if (h.cur >= h.L->pages) h.cur = h.L->pages - 1;
                cf.editPage = -1; changed();
            }, nullptr);
        }, LV_EVENT_CLICKED, nullptr);
    }
}

// Settings of a button widget: how many buttons, and where the numbering starts.
void build_wsetup() {
    int p = cf.editPage, i = cf.editW; lv_obj_t* r; char wt[40];
    sec(home_widget_title(*h.L, p, i, wt, sizeof wt));
    r = row_card(cf.list, "Buttons", "In this widget");
    lv_obj_t* f = choice_field_create(r, "Buttons in widget", COUNT_OPTS, 4, h.L->wcount[p][i] / 2 - 1, [](int k, void*) {
        h.L->wcount[cf.editPage][cf.editW] = (uint8_t)((k + 1) * 2); changed(); }, nullptr); row_right(f);
    r = row_card(cf.list, "First button", "Continue = after the previous widget");
    f = choice_field_create(r, "First button", START_OPTS, HOME_VIRT_MAX + 1, h.L->wstart[p][i], [](int k, void*) {
        h.L->wstart[cf.editPage][cf.editW] = (uint8_t)k; changed(); }, nullptr); row_right(f);
    int fi, c; home_virt_range(*h.L, p, i, &fi, &c); char t[96];
    if (c > 0) snprintf(t, sizeof t, "This widget shows Virt %d-%d.%s", fi + 1, fi + c, c < h.L->wcount[p][i] ? "\nThere are 16 virtual buttons; the rest did not fit." : "");
    else snprintf(t, sizeof t, "All 16 virtual buttons are used by the widgets before this one.");
    lv_obj_t* l = make_label(cf.list, t, F16, TEXT); lv_obj_set_width(l, WW - 12); lv_obj_set_style_pad_left(l, 6, 0);
    l = make_label(cf.list, "Widgets are numbered in page order, top to bottom: e.g. 4 big buttons (Virt 1-4) followed by 8 small ones "
                            "(Virt 5-12). Choose a fixed first button to show the same set again elsewhere.", F14, DIM);
    lv_obj_set_width(l, WW - 12); lv_obj_set_style_pad_left(l, 6, 0);
}

// Settings of the telemetry widget: 1-3 sensors in a row.
uint8_t* tsens_slot(int k) { int p = cf.editPage, i = cf.editW; return k == 0 ? &h.L->wstart[p][i] : &h.L->tsens[p][i][k - 1]; }
void build_tsetup() {
    sec("Telemetry  -  1 to 3 values in one row");
    for (int s = 0; s < TS_COUNT; s++) g_tsOpts[s] = s ? TELEM_SENSORS[s].name : "None";
    static const char* const TT[3] = { "Telemetry sensor 1", "Telemetry sensor 2", "Telemetry sensor 3" };
    static const char* const TN[3] = { "First value", "Second value", "Third value" };
    for (int k = 0; k < 3; k++) {
        lv_obj_t* r = row_card(cf.list, TN[k], k ? "None = fewer values" : "Shown big when it is the only one");
        uint8_t cur = *tsens_slot(k);
        lv_obj_t* f = choice_field_create(r, TT[k], g_tsOpts, TS_COUNT, cur < TS_COUNT ? cur : 0, [](int s, void* u) {
            *tsens_slot((int)(intptr_t)u) = (uint8_t)s; changed(); }, (void*)(intptr_t)k); row_right(f);
    }
    lv_obj_t* l = make_label(cf.list, "One value: the name on the left, the value large on the right. Two or three: side by side, "
                                      "each with its name above. A value without fresh data shows \"--\".", F14, DIM);
    lv_obj_set_width(l, WW - 12); lv_obj_set_style_pad_left(l, 6, 0);
}

// Settings of the stick widgets: per axis the channel (can be reversed) and the trim; the channels of the 4 bars of "Stick + channels"
const char* g_chOpts[16]; char g_chN[16][20]; const char* const TRIM_OPTS[10] = { "None", "T1", "T2", "T3", "T4", "T5", "T6", "T7", "T8" };
uint8_t& cfg_slot(int k) { return h.L->wcfg[cf.editPage][cf.editW][k]; }
void cfg_rows(const char* label, const char* hint, const char* chTitle, const char* invTitle, const char* trTitle, int kc, int kt) {
    int p = cf.editPage, i = cf.editW; bool inv; int ch = home_cfg_ch(*h.L, p, i, kc, &inv);
    lv_obj_t* r = row_card(cf.list, label, hint);
    lv_obj_t* f = choice_field_create(r, chTitle, g_chOpts, 16, ch, [](int c, void* u) {
        int k = (int)(intptr_t)u; cfg_slot(k) = (uint8_t)((cfg_slot(k) & HCFG_INV) | (c + 1)); changed(); }, (void*)(intptr_t)kc); row_right(f);
    if (invTitle) {
        r = row_card(cf.list, "  Reversed on screen", "The dot moves the other way"); lv_obj_set_style_bg_color(r, col(SUBROW), 0);
        lv_obj_t* sw = switch_create(r, inv, [](bool on, void* u) {
            int k = (int)(intptr_t)u; bool iv; int c = home_cfg_ch(*h.L, cf.editPage, cf.editW, k, &iv);
            cfg_slot(k) = (uint8_t)((c + 1) | (on ? HCFG_INV : 0)); changed(); }, (void*)(intptr_t)kc);
        lv_obj_align(sw, LV_ALIGN_RIGHT_MID, -14, 0); (void)invTitle;
    }
    if (kt >= 0) {
        int t = home_cfg_trim(*h.L, p, i, kt);
        r = row_card(cf.list, "  Its trim", "Shown as a bar beside the pad"); lv_obj_set_style_bg_color(r, col(SUBROW), 0);
        f = choice_field_create(r, trTitle, TRIM_OPTS, 9, t < 0 ? 0 : t + 1, [](int k, void* u) {
            cfg_slot((int)(intptr_t)u) = (uint8_t)(k == 0 ? HCFG_TRIM_NONE : k); changed(); }, (void*)(intptr_t)kt); row_right(f);
    }
}
void build_ssetup() {
    for (int c = 0; c < 16; c++) { char nm[16], cn[8]; h.m->outputName((uint8_t)c, nm, sizeof nm); snprintf(cn, sizeof cn, "CH%d", c + 1);
        if (strcmp(nm, cn)) snprintf(g_chN[c], sizeof g_chN[0], "%s %s", cn, nm); else snprintf(g_chN[c], sizeof g_chN[0], "%s", cn); g_chOpts[c] = g_chN[c]; }
    if (home_two_sticks(h.L->w[cf.editPage][cf.editW])) {
        sec("What each stick shows");
        cfg_rows("Left stick, sideways", "Default CH4 (rudder)", "Left stick X channel", "x", "Left stick X trim", 0, 4);
        cfg_rows("Left stick, up / down", "Default CH3 (throttle)", "Left stick Y channel", "x", "Left stick Y trim", 1, 5);
        cfg_rows("Right stick, sideways", "Default CH1 (aileron)", "Right stick X channel", "x", "Right stick X trim", 2, 6);
        cfg_rows("Right stick, up / down", "Default CH2 (elevator)", "Right stick Y channel", "x", "Right stick Y trim", 3, 7);
    } else {
        sec("Stick + channels");
        cfg_rows("Stick, sideways", "Default CH1", "Stick X channel", "x", "Stick X trim", 0, 2);
        cfg_rows("Stick, up / down", "Default CH2", "Stick Y channel", "x", "Stick Y trim", 1, 3);
        static const char* const BT[4] = { "Bar 1 channel", "Bar 2 channel", "Bar 3 channel", "Bar 4 channel" };
        static const char* const BL[4] = { "Bar 1", "Bar 2", "Bar 3", "Bar 4" };
        sec("Bars beside the stick");
        for (int k = 0; k < 4; k++) cfg_rows(BL[k], "A channel with its value", BT[k], nullptr, nullptr, 4 + k, -1);
    }
    lv_obj_t* l = make_label(cf.list, "The widget shows the channel outputs (after mixing). Reversed only changes the picture, not the channel.", F14, DIM);
    lv_obj_set_width(l, WW - 12); lv_obj_set_style_pad_left(l, 6, 0);
}

void rebuild_list() {
    cf.dirty = false;
    memset(cf.bEdit, 0, sizeof cf.bEdit); memset(cf.bUp, 0, sizeof cf.bUp); memset(cf.bDn, 0, sizeof cf.bDn); memset(cf.bDel, 0, sizeof cf.bDel); memset(cf.bRen, 0, sizeof cf.bRen); memset(cf.bRenAx, 0, sizeof cf.bRenAx);
    cf.bAddPage = cf.bAddW = cf.bDelPage = cf.bSaveDef = cf.bUseDef = nullptr; memset(cf.bWEdit, 0, sizeof cf.bWEdit);
    int y = lv_obj_get_scroll_y(cf.list);
    lv_obj_clean(cf.list);
    if (cf.editPage >= h.L->pages) cf.editPage = -1;
    if (cf.editPage < 0 || cf.editW >= HOME_MAX_WIDGETS || (cf.editW >= 0 && !home_is_virt(h.L->w[cf.editPage][cf.editW]) && h.L->w[cf.editPage][cf.editW] != HW_TELEM && !home_has_cfg(h.L->w[cf.editPage][cf.editW]))) cf.editW = -1;
    char t[32];
    if (cf.editPage < 0) { set_title(cf.title, "Home screen"); build_main(); }
    else if (cf.editW >= 0 && home_has_cfg(h.L->w[cf.editPage][cf.editW])) { snprintf(t, sizeof t, "Page %d  -  Sticks", cf.editPage + 1); set_title(cf.title, t); build_ssetup(); }
    else if (cf.editW >= 0 && h.L->w[cf.editPage][cf.editW] == HW_TELEM) { snprintf(t, sizeof t, "Page %d  -  Telemetry", cf.editPage + 1); set_title(cf.title, t); build_tsetup(); }
    else if (cf.editW >= 0) { snprintf(t, sizeof t, "Page %d  -  Buttons", cf.editPage + 1); set_title(cf.title, t); build_wsetup(); }
    else { snprintf(t, sizeof t, "Home  -  Page %d", cf.editPage + 1); set_title(cf.title, t); build_page(); }
    lv_obj_update_layout(cf.list); lv_obj_scroll_to_y(cf.list, y, LV_ANIM_OFF);
}
} // namespace

// Another layout took its place (profile change, restoring the default, deleting a profile).
static void layout_replaced() { home_sanitize(*h.L); h.cur = 0; h.dirty = true; cf.editPage = -1; cf.editW = -1; cf.dirty = true; }

void homecfg_build(lv_obj_t* parent, void (*onBack)()) {
    cf.onBack = onBack;
    if (!parent) return;                            // only the references: the page is built when first opened (ui.cpp, need())
    cf.page = make_plain(parent, 0, 0, SW, CONTENT_H); vis(cf.page, false);
    cf.back = back_button(cf.page);
    lv_obj_add_event_cb(cf.back, [](lv_event_t*) {
        if (cf.editW >= 0) { cf.editW = -1; cf.dirty = true; return; }
        if (cf.editPage >= 0) { cf.editPage = -1; cf.dirty = true; lv_obj_scroll_to_y(cf.list, 0, LV_ANIM_OFF); return; }
        homecfg_close(); if (cf.onBack) cf.onBack();
    }, LV_EVENT_CLICKED, nullptr);
    cf.title = make_title(cf.page, "Home screen", F20, TEXT); lv_obj_set_pos(cf.title, 128, SY(12));
    cf.list = make_list(cf.page, HEAD_H, CONTENT_H - HEAD_H);
}
void homecfg_open() { cf.open = true; cf.editPage = -1; cf.editW = -1; rebuild_list(); lv_obj_scroll_to_y(cf.list, 0, LV_ANIM_OFF); vis(cf.page, true); fx_reveal(cf.page, FX_FWD); }
void homecfg_close() { cf.open = false; if (cf.page) vis(cf.page, false); }
bool homecfg_is_open() { return cf.open; }
void homecfg_update() {
    if (cf.open && cf.dirty) {
        int prev = cf.editPage; static int last = -2;
        rebuild_list();
        if (prev != last) lv_obj_scroll_to_y(cf.list, 0, LV_ANIM_OFF);
        last = cf.editPage;
    }
}
lv_obj_t* homecfg_dbg_list() { return cf.list; }
lv_obj_t* homecfg_dbg_back() { return cf.back; }
int homecfg_add_index(uint8_t type) { for (int i = 0; i < HW_COUNT - 1; i++) if (ADD_ORDER[i] == type) return i; return -1; }
lv_obj_t* homecfg_dbg_btn(const char* what, int i) {
    if (!strcmp(what, "edit"))    return i < HOME_MAX_PAGES ? cf.bEdit[i] : nullptr;
    if (!strcmp(what, "addpage")) return cf.bAddPage;
    if (!strcmp(what, "addw"))    return cf.bAddW;
    if (!strcmp(what, "up"))      return cf.bUp[i];
    if (!strcmp(what, "down"))    return cf.bDn[i];
    if (!strcmp(what, "del"))     return cf.bDel[i];
    if (!strcmp(what, "delpage")) return cf.bDelPage;
    if (!strcmp(what, "rename"))  return cf.bRen[i];
    if (!strcmp(what, "renax"))   return cf.bRenAx[i];
    if (!strcmp(what, "savedef")) return cf.bSaveDef;
    if (!strcmp(what, "usedef"))  return cf.bUseDef;
    if (!strcmp(what, "wedit"))   return i < HOME_MAX_WIDGETS ? cf.bWEdit[i] : nullptr;
    return nullptr;
}

} // namespace ui
