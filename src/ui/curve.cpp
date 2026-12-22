#include "curve.h"
#include "fx.h"
#include "theme.h"
#include "widgets.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <initializer_list>

namespace ui {
namespace {

constexpr int PW = 420, PH = 380, M = 14;   // álló kijelzőn nagy, ujjal jól húzható grafikon   // M: belső margó, hogy a végpontok is kiférjenek
constexpr int IW = PW - 2 * M, IH = PH - 2 * M;            // a rajzterület mérete
constexpr int NPTS = 5;

struct Ctx {
    Model* m = nullptr; LinkClient* link = nullptr; void (*onBack)() = nullptr;
    lv_obj_t *page = nullptr, *title = nullptr, *sw = nullptr, *card = nullptr, *plot = nullptr, *hit = nullptr;
    lv_obj_t *line = nullptr, *glow = nullptr, *pt[NPTS] = {}, *chip[NPTS] = {}, *chipLbl[NPTS] = {};
    lv_obj_t *field = nullptr, *reset = nullptr, *back = nullptr, *marker = nullptr, *markerGlow = nullptr, *tag = nullptr;
    lv_point_precise_t curvePts[NPTS], diag[2], gv[3][2], gh[3][2];
    int  ch = 0, sel = 2, rate = 0;          // rate 1: a dual rate második görbéje (dr_curve / dr_curve_on)
    bool open = false, dragging = false, moved = false;
    int  startY = 0, startVal = 0;
} c;

inline int px(int v) { return M + ((v + 100) * IW + 100) / 200; }
inline int py(int v) { return M + ((100 - v) * IH + 100) / 200; }
inline int clampv(int v) { return v < -100 ? -100 : (v > 100 ? 100 : v); }

// a szerkesztett görbe: a csatorna saját görbéje vagy (rate 2) a dual rate görbéje
const int8_t* pts(const WireChannel& w) { return c.rate ? w.dr_curve : w.curve; }
int8_t*       pts(WireChannel& w)       { return c.rate ? w.dr_curve : w.curve; }
bool          is_on(const WireChannel& w) { return (c.rate ? w.dr_curve_on : w.curve_on) != 0; }

// a firmware-vel azonos, szakaszonként lineáris interpoláció
int curveAt(const WireChannel& w, int x) {
    if (!is_on(w)) return x;
    const int8_t* cv = pts(w);
    int seg = (x + 100) / 50; if (seg < 0) seg = 0; if (seg > NPTS - 2) seg = NPTS - 2;
    int x0 = -100 + seg * 50, y0 = cv[seg], y1 = cv[seg + 1];
    return y0 + (y1 - y0) * (x - x0) / 50;
}

lv_obj_t* dot(lv_obj_t* parent, int size) {
    lv_obj_t* o = make_plain(parent, 0, 0, size, size);
    lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    return o;
}
lv_obj_t* line_obj(lv_obj_t* parent, lv_point_precise_t* pts, int n, int w, uint32_t color, lv_opa_t opa) {
    lv_obj_t* l = lv_line_create(parent);
    lv_line_set_points(l, pts, n);
    lv_obj_set_pos(l, 0, 0);
    lv_obj_set_style_line_width(l, w, 0); lv_obj_set_style_line_color(l, col(color), 0); lv_obj_set_style_line_opa(l, opa, 0);
    lv_obj_set_style_line_rounded(l, true, 0);
    lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE);
    return l;
}

void layout() {
    const WireChannel& w = c.m->ch[c.ch];
    bool on = is_on(w); const int8_t* cv = pts(w);
    for (int i = 0; i < NPTS; i++) { c.curvePts[i].x = px(-100 + 50 * i); c.curvePts[i].y = py(cv[i]); }
    lv_line_set_points(c.line, c.curvePts, NPTS); lv_line_set_points(c.glow, c.curvePts, NPTS);
    uint32_t lc = on ? ACC : MUTED;
    lv_obj_set_style_line_color(c.line, col(lc), 0);  lv_obj_set_style_line_opa(c.line, on ? LV_OPA_COVER : LV_OPA_60, 0);
    lv_obj_set_style_line_color(c.glow, col(lc), 0);  lv_obj_set_style_line_opa(c.glow, on ? LV_OPA_30 : LV_OPA_10, 0);

    for (int i = 0; i < NPTS; i++) {
        bool s = i == c.sel; int sz = s ? 22 : 14;
        lv_obj_set_size(c.pt[i], sz, sz); lv_obj_set_pos(c.pt[i], px(-100 + 50 * i) - sz / 2, py(cv[i]) - sz / 2);
        lv_obj_set_style_bg_opa(c.pt[i], LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(c.pt[i], col(s ? ACC : PTBG), 0);
        lv_obj_set_style_border_width(c.pt[i], s ? 3 : 3, 0);
        lv_obj_set_style_border_color(c.pt[i], col(s ? 0xCFF7FF : (on ? ACC : MUTED)), 0);
        lv_obj_set_style_shadow_width(c.pt[i], s ? 18 : 0, 0); lv_obj_set_style_shadow_color(c.pt[i], col(ACC), 0); lv_obj_set_style_shadow_opa(c.pt[i], LV_OPA_50, 0);
        lv_obj_set_style_bg_color(c.chip[i], col(s ? SEL : CARD2), 0); lv_obj_set_style_bg_grad_color(c.chip[i], col(s ? SEL : CARD), 0);
        lv_obj_set_style_border_color(c.chip[i], col(s ? ACC : LINE), 0); lv_obj_set_style_border_width(c.chip[i], s ? 2 : 1, 0);
        lv_obj_set_style_text_color(c.chipLbl[i], col(s ? TEXT : MUTED), 0);
    }
    // a kiválasztott pont értékcímkéje a pont mellett
    char b[12]; snprintf(b, sizeof b, "%+d", cv[c.sel]); if (cv[c.sel] == 0) strcpy(b, "0");
    set_text_if_changed(c.tag, b);
    lv_obj_update_layout(c.tag);
    int tw = lv_obj_get_width(c.tag), th = lv_obj_get_height(c.tag);
    int tx = px(-100 + 50 * c.sel) - tw / 2; if (tx < 0) tx = 0; if (tx > PW - tw) tx = PW - tw;
    int ty = py(cv[c.sel]) - 22 - th; if (ty < 0) ty = py(cv[c.sel]) + 16;
    lv_obj_set_pos(c.tag, tx, ty);

    if (!num_field_busy(c.field)) num_field_set(c.field, cv[c.sel]);
    switch_set(c.sw, on);
    char t[32]; snprintf(t, sizeof t, c.rate ? "CH%d rate 2 curve" : "CH%d curve", c.ch + 1); set_title(c.title, t);
}

void set_points(const int8_t* v) {
    WireChannel w = c.m->ch[c.ch]; bool chg = false; int8_t* cv = pts(w);
    for (int i = 0; i < NPTS; i++) if (cv[i] != v[i]) { cv[i] = v[i]; chg = true; }
    if (chg) { c.link->setChannel((uint8_t)c.ch, w); layout(); }
}
void set_point(int i, int v) {
    int8_t a[NPTS]; memcpy(a, pts(c.m->ch[c.ch]), NPTS); a[i] = (int8_t)clampv(v); set_points(a);
}

void cb_field(int32_t v, void*) { set_point(c.sel, v); }
void cb_switch(bool on, void*) {
    WireChannel w = c.m->ch[c.ch]; if (c.rate) w.dr_curve_on = on; else w.curve_on = on;
    c.link->setChannel((uint8_t)c.ch, w); layout();
}
void cb_chip(lv_event_t* e) { c.sel = (int)(intptr_t)lv_event_get_user_data(e); layout(); }
void cb_reset(lv_event_t*) { static const int8_t lin[NPTS] = { -100, -50, 0, 50, 100 }; set_points(lin); }
void cb_back(lv_event_t*) { curve_close(); if (c.onBack) c.onBack(); }

// Húzás: a kijelölt pont a mozgás mértékével arányosan, relatívan változik (az ujj nem takarja el,
// és egy sima koppintás nem módosít semmit). A vízszintes helyzet rögzített, a bemeneti pontok fixek.
void cb_drag(lv_event_t* e) {
    lv_event_code_t code = lv_event_get_code(e);
    lv_indev_t* in = lv_indev_active(); if (!in) return;
    lv_point_t p; lv_indev_get_point(in, &p);
    lv_area_t a; lv_obj_get_coords(c.plot, &a);
    int lx = p.x - a.x1, ly = p.y - a.y1;
    if (code == LV_EVENT_PRESSED) {
        int best = 0, bd = 1 << 30;
        for (int i = 0; i < NPTS; i++) { int d = abs(lx - px(-100 + 50 * i)); if (d < bd) { bd = d; best = i; } }
        c.sel = best; c.dragging = true; c.moved = false; c.startY = ly; c.startVal = pts(c.m->ch[c.ch])[best];
        layout();
    } else if (code == LV_EVENT_PRESSING && c.dragging) {
        int dy = c.startY - ly;
        if (!c.moved && abs(dy) < 4) return;                     // holtjáték a véletlen mozgás ellen
        c.moved = true;
        int v = c.startVal + (dy * 200 + (dy >= 0 ? IH / 2 : -IH / 2)) / IH;
        set_point(c.sel, v);
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        c.dragging = false;
    }
}

} // namespace

void curve_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)()) {
    c.m = m; c.link = link; c.onBack = onBack;
    c.page = make_plain(parent, 0, 0, SCR_W, CONTENT_H); lv_obj_add_flag(c.page, LV_OBJ_FLAG_HIDDEN);

    // fejléc
    c.back = make_card(c.page, 8, 6, 104, 38, 19); make_pressable(c.back, ACC2); lv_obj_add_flag(c.back, LV_OBJ_FLAG_USER_2);
    lv_obj_t* bl = make_label(c.back, LV_SYMBOL_LEFT "  Back", F16, TEXT); lv_obj_center(bl);
    lv_obj_add_event_cb(c.back, cb_back, LV_EVENT_CLICKED, nullptr);
    c.title = make_title(c.page, "Channel 1 curve", F20, TEXT); lv_obj_set_pos(c.title, 128, 12);
    lv_obj_t* el = make_label(c.page, "On", F14, MUTED); lv_obj_set_pos(el, 360, 15);
    c.sw = switch_create(c.page, false, cb_switch, nullptr); lv_obj_set_pos(c.sw, 396, 4);

    // grafikon
    c.card = make_card(c.page, 8, 54, SCR_W - 16, PH + 24, 18);
    c.plot = make_plain(c.card, (SCR_W - 16 - PW) / 2, 12, PW, PH); lv_obj_add_flag(c.plot, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    lv_obj_t* bg = make_plain(c.plot, 0, 0, PW, PH);
    lv_obj_set_style_radius(bg, R(8), 0); lv_obj_set_style_bg_opa(bg, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(bg, col(WELL), 0);
    lv_obj_set_style_border_width(bg, 1, 0); lv_obj_set_style_border_color(bg, col(LINE), 0);
    lv_obj_remove_flag(bg, LV_OBJ_FLAG_CLICKABLE);
    for (int k = 0; k < 3; k++) {                                // rács: 25 / 50 / 75 %, a középső kiemelve
        int pxv = px(-50 + 50 * k), pyv = py(-50 + 50 * k);
        c.gv[k][0] = { pxv, 0 }; c.gv[k][1] = { pxv, PH };
        c.gh[k][0] = { 0, pyv }; c.gh[k][1] = { PW, pyv };
        lv_opa_t o = k == 1 ? LV_OPA_70 : LV_OPA_30;
        line_obj(c.plot, c.gv[k], 2, 1, LINE, o); line_obj(c.plot, c.gh[k], 2, 1, LINE, o);
    }
    c.diag[0] = { M, PH - M }; c.diag[1] = { PW - M, M };                // referencia: lineáris válasz
    lv_obj_t* d = line_obj(c.plot, c.diag, 2, 1, DIM, LV_OPA_70);
    lv_obj_set_style_line_dash_width(d, 3, 0); lv_obj_set_style_line_dash_gap(d, 4, 0);
    lv_obj_t* il = make_label(c.plot, "IN", F12, DIM); lv_obj_align(il, LV_ALIGN_BOTTOM_RIGHT, -5, -3);
    lv_obj_t* ol = make_label(c.plot, "OUT", F12, DIM); lv_obj_align(ol, LV_ALIGN_TOP_LEFT, 5, 3);
    for (lv_obj_t* l : { il, ol }) lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE);

    c.glow = line_obj(c.plot, c.curvePts, NPTS, 11, ACC, LV_OPA_30);
    c.line = line_obj(c.plot, c.curvePts, NPTS, 3, ACC, LV_OPA_COVER);
    c.markerGlow = dot(c.plot, 24); lv_obj_set_style_bg_opa(c.markerGlow, LV_OPA_30, 0); lv_obj_set_style_bg_color(c.markerGlow, col(0xFFFFFF), 0);
    c.marker = dot(c.plot, 10); lv_obj_set_style_bg_opa(c.marker, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(c.marker, col(0xFFFFFF), 0);
    for (int i = 0; i < NPTS; i++) c.pt[i] = dot(c.plot, 14);
    c.tag = lv_label_create(c.plot);
    lv_obj_set_style_text_font(c.tag, F14, 0); lv_obj_set_style_text_color(c.tag, col(TEXT), 0);
    lv_obj_set_style_bg_opa(c.tag, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(c.tag, col(PTBG), 0);
    lv_obj_set_style_radius(c.tag, R(9), 0); lv_obj_set_style_pad_hor(c.tag, 7, 0); lv_obj_set_style_pad_ver(c.tag, 2, 0);
    lv_obj_set_style_border_width(c.tag, 1, 0); lv_obj_set_style_border_color(c.tag, col(ACC), 0);
    lv_obj_remove_flag(c.tag, LV_OBJ_FLAG_CLICKABLE);

    c.hit = make_plain(c.card, 0, 0, SCR_W - 16, PH + 24);                  // átlátszó érintőréteg legfelül
    lv_obj_add_flag(c.hit, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(c.hit, cb_drag, LV_EVENT_ALL, nullptr);

    // jobb oldal: ponttáblázat, érték, visszaállítás
    const int Y2 = 54 + PH + 24 + 14;   // a grafikon alatt: pontválasztó, érték, visszaállítás
    lv_obj_t* l1 = make_label(c.page, "POINT  (input %)", F12, MUTED); lv_obj_set_pos(l1, 14, Y2);
    static const char* const names[NPTS] = { "-100", "-50", "0", "+50", "+100" };
    for (int i = 0; i < NPTS; i++) {
        c.chip[i] = make_card(c.page, 8 + i * 94, Y2 + 22, 88, 50, 14); make_pressable(c.chip[i], SEL);
        c.chipLbl[i] = make_label(c.chip[i], names[i], F14, MUTED); lv_obj_center(c.chipLbl[i]);
        lv_obj_add_event_cb(c.chip[i], cb_chip, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    }
    lv_obj_t* l2 = make_label(c.page, "OUTPUT", F12, MUTED); lv_obj_set_pos(l2, 14, Y2 + 86);
    static const NumSpec spec = { -100, 100, 1, 0, "%", "Curve output" };
    c.field = num_field_create(c.page, spec, 0, cb_field, nullptr); lv_obj_set_pos(c.field, 8, Y2 + 108);
    c.reset = make_card(c.page, SCR_W - 8 - 200, Y2 + 108, 200, 48, 24); make_pressable(c.reset, ACC2);
    lv_obj_t* rl = make_label(c.reset, LV_SYMBOL_REFRESH "  Linear", F16, TEXT); lv_obj_center(rl);
    lv_obj_add_event_cb(c.reset, cb_reset, LV_EVENT_CLICKED, nullptr);
    lv_obj_t* hp = make_label(c.page, "Drag a point up or down on the graph, or type a value", F12, MUTED); lv_obj_set_pos(hp, 14, Y2 + 166);
}

void curve_open(int ch, int rate) {
    c.ch = ch; c.rate = rate ? 1 : 0; c.sel = 2; c.open = true; c.dragging = false;
    lv_obj_remove_flag(c.page, LV_OBJ_FLAG_HIDDEN);
    layout(); fx_reveal(c.page, FX_FWD);
}
void curve_close() { c.open = false; c.dragging = false; lv_obj_add_flag(c.page, LV_OBJ_FLAG_HIDDEN); }
bool curve_is_open() { return c.open; }
void curve_refresh() { if (c.open) layout(); }

void curve_update() {
    if (!c.open) return;
    const Model& m = *c.m; const WireChannel& w = m.ch[c.ch];
    const WireMix& s = w.src[0];
    bool ok = m.have_fast && s.type == 1 && s.index < m.fast.num_axes && s.index < LINK_MAX_AXES;
    if (!ok) { lv_obj_add_flag(c.marker, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(c.markerGlow, LV_OBJ_FLAG_HIDDEN); return; }
    lv_obj_remove_flag(c.marker, LV_OBJ_FLAG_HIDDEN); lv_obj_remove_flag(c.markerGlow, LV_OBJ_FLAG_HIDDEN);
    int in = clampv((int)((long)m.fast.axes[s.index] * s.weight / 100 * 100 / 32767));   // a bemenet %-ban
    int out = clampv(curveAt(w, in));
    lv_obj_set_pos(c.marker, px(in) - 5, py(out) - 5);
    lv_obj_set_pos(c.markerGlow, px(in) - 12, py(out) - 12);
}

lv_obj_t* curve_page() { return c.page; }
void curve_dbg_point(int i, int* x, int* y) {
    lv_area_t a; lv_obj_get_coords(c.plot, &a);
    *x = a.x1 + px(-100 + 50 * i); *y = a.y1 + py(pts(c.m->ch[c.ch])[i]);
}
lv_obj_t* curve_dbg_chip(int i) { return c.chip[i]; }
lv_obj_t* curve_dbg_reset() { return c.reset; }
lv_obj_t* curve_dbg_back() { return c.back; }
lv_obj_t* curve_dbg_switch() { return c.sw; }
int curve_dbg_selected() { return c.sel; }

} // namespace ui
