#include "curve.h"
#include "fx.h"
#include "theme.h"
#include "widgets.h"
#include "textkb.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <initializer_list>

namespace ui {
namespace {

constexpr int PW = FORM_CURVE_W, PH = FORM_CURVE_H, M = 14;   // a graph that is easy to drag with a finger; M: inner margin so that the end points fit too
constexpr int CARD_W = PW + 24;                         // the graph's card; a free strip next to it for scrolling
constexpr int IW = PW - 2 * M, IH = PH - 2 * M;            // size of the drawing area
constexpr int NS = 61;                                     // the curve is drawn from this many samples (the smooth curve too)

struct Ctx {
    Model* m = nullptr; LinkClient* link = nullptr; void (*onBack)() = nullptr;
    lv_obj_t *page = nullptr, *title = nullptr, *back = nullptr;
    lv_obj_t *list = nullptr, *row[CURVE_MAX] = {}, *hint[CURVE_MAX] = {};
    lv_obj_t *edit = nullptr, *card = nullptr, *plot = nullptr, *hit = nullptr, *line = nullptr, *glow = nullptr, *pt[CURVE_PTS] = {}, *tag = nullptr;
    lv_obj_t *ptLbl = nullptr, *prev = nullptr, *next = nullptr, *yF = nullptr, *xF = nullptr, *xRow = nullptr, *nF = nullptr, *typeF = nullptr, *smF = nullptr, *name = nullptr, *reset = nullptr;
    lv_point_precise_t smp[NS], diag[2], gv[3][2], gh[3][2];
    int  idx = -1, sel = 0;
    bool open = false, dragging = false, moved = false, direct = false;
    int  startY = 0, startVal = 0;
} c;

inline int px(int v) { return M + ((v + 100) * IW + 100) / 200; }
inline int py(int v) { return M + ((100 - v) * IH + 100) / 200; }
inline int clampv(int v) { return v < -100 ? -100 : (v > 100 ? 100 : v); }
void vis(lv_obj_t* o, bool show) { if (show) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }
const WireCurve& cur() { return c.m->curve[c.idx]; }
int ptx(const WireCurve& w, int i) { return (int)(crv_pt_x(w, i) * 100 / CRV_RESX); }   // x of the point in %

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
const char* const TYPE_N[] = { "Standard (even x)", "Custom (move x)" };
const NumSpec S_Y = { -100, 100, 1, 0, "%", "Curve point y" };
const NumSpec S_X = { -99, 99, 1, 0, "%", "Curve point x" };
const NumSpec S_N = { 2, CURVE_PTS, 1, 0, "", "Curve points" };

void put(const WireCurve& w) { if (curve_valid(w)) c.link->setCurve((uint8_t)c.idx, w); }

void layout() {
    if (c.idx < 0) return;
    const WireCurve& w = cur();
    for (int k = 0; k < NS; k++) {
        int x = -100 + 200 * k / (NS - 1);
        int y = (int)(crv_custom(x * CRV_RESX / 100, w) * 100 / CRV_RESX);
        c.smp[k].x = px(x); c.smp[k].y = py(y);
    }
    lv_line_set_points(c.line, c.smp, NS); lv_line_set_points(c.glow, c.smp, NS);
    if (c.sel >= w.points) c.sel = w.points - 1;
    for (int i = 0; i < CURVE_PTS; i++) {
        if (i >= w.points) { vis(c.pt[i], false); continue; }
        vis(c.pt[i], true);
        bool s = i == c.sel; int sz = s ? 22 : 14;
        lv_obj_set_size(c.pt[i], sz, sz); lv_obj_set_pos(c.pt[i], px(ptx(w, i)) - sz / 2, py(w.y[i]) - sz / 2);
        lv_obj_set_style_bg_opa(c.pt[i], LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(c.pt[i], col(s ? ACC : PTBG), 0);
        lv_obj_set_style_border_width(c.pt[i], 3, 0);
        lv_obj_set_style_border_color(c.pt[i], col(s ? 0xCFF7FF : ACC), 0);
        lv_obj_set_style_shadow_width(c.pt[i], s ? 18 : 0, 0); lv_obj_set_style_shadow_color(c.pt[i], col(ACC), 0); lv_obj_set_style_shadow_opa(c.pt[i], LV_OPA_50, 0);
    }
    char b[24]; snprintf(b, sizeof b, "%+d", w.y[c.sel]); if (w.y[c.sel] == 0) strcpy(b, "0");
    set_text_if_changed(c.tag, b);
    lv_obj_update_layout(c.tag);
    int tw = lv_obj_get_width(c.tag), th = lv_obj_get_height(c.tag);
    int tx = px(ptx(w, c.sel)) - tw / 2; if (tx < 0) tx = 0; if (tx > PW - tw) tx = PW - tw;
    int ty = py(w.y[c.sel]) - 22 - th; if (ty < 0) ty = py(w.y[c.sel]) + 16;
    lv_obj_set_pos(c.tag, tx, ty);
    snprintf(b, sizeof b, "Point %d / %d", c.sel + 1, w.points); set_text_if_changed(c.ptLbl, b);
    if (!num_field_busy(c.yF)) num_field_set(c.yF, w.y[c.sel]);
    bool inner = w.type == 1 && c.sel > 0 && c.sel < w.points - 1;
    vis(c.xRow, inner);
    if (inner && !num_field_busy(c.xF)) num_field_set(c.xF, w.x[c.sel - 1]);
    if (!num_field_busy(c.nF)) num_field_set(c.nF, w.points);
    if (!choice_field_busy(c.typeF)) choice_field_set(c.typeF, w.type);
    switch_set(c.smF, w.smooth != 0);
    char nm[CURVE_NAME + 1]; io_name(w.name, CURVE_NAME, nm, sizeof nm);
    lv_label_set_text(lv_obj_get_child(c.name, 0), nm[0] ? nm : "(none)");
    char t[32]; snprintf(t, sizeof t, nm[0] ? "CV%d  %s" : "Curve CV%d", c.idx + 1, nm); set_title(c.title, t);
}

// When the number of points or the kind changes: samples of the old curve at the new points (the shape is kept), evenly spaced x for custom
WireCurve resample(const WireCurve& w, int points, int type) {
    WireCurve n = w; n.points = (uint8_t)points; n.type = (uint8_t)type;
    memset(n.y, 0, sizeof n.y); memset(n.x, 0, sizeof n.x);
    for (int i = 0; i < points; i++) {
        int x = -100 + 200 * i / (points - 1);
        if (type == 1 && i > 0 && i < points - 1) n.x[i - 1] = (int8_t)x;
        n.y[i] = (int8_t)clampv((int)(crv_custom(x * CRV_RESX / 100, w) * 100 / CRV_RESX));
    }
    return n;
}

void set_y(int i, int v) { WireCurve w = cur(); if (w.y[i] == clampv(v)) return; w.y[i] = (int8_t)clampv(v); put(w); layout(); }
void set_x(int i, int v) {                     // the x of the inner point clamped between its neighbours
    WireCurve w = cur(); if (w.type != 1 || i <= 0 || i >= w.points - 1) return;
    int lo = ptx(w, i - 1) + 1, hi = ptx(w, i + 1) - 1; if (v < lo) v = lo; if (v > hi) v = hi;
    w.x[i - 1] = (int8_t)v; put(w); layout();
}

// Dragging: the output of the nearest point changes relatively, in proportion to the movement
void cb_drag(lv_event_t* e) {
    lv_event_code_t code = lv_event_get_code(e);
    lv_indev_t* in = lv_indev_active(); if (!in || c.idx < 0) return;
    lv_point_t p; lv_indev_get_point(in, &p);
    lv_area_t a; lv_obj_get_coords(c.plot, &a);
    int lx = p.x - a.x1, ly = p.y - a.y1;
    const WireCurve& w = cur();
    if (code == LV_EVENT_PRESSED) {
        int best = 0, bd = 1 << 30;
        for (int i = 0; i < w.points; i++) { int d = abs(lx - px(ptx(w, i))); if (d < bd) { bd = d; best = i; } }
        c.sel = best; c.dragging = true; c.moved = false; c.startY = ly; c.startVal = w.y[best];
        layout();
    } else if (code == LV_EVENT_PRESSING && c.dragging) {
        int dy = c.startY - ly;
        if (!c.moved && abs(dy) < 4) return;
        c.moved = true;
        set_y(c.sel, c.startVal + (dy * 200 + (dy >= 0 ? IH / 2 : -IH / 2)) / IH);
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) c.dragging = false;
}

void set_view(bool edit) {
    vis(c.list, !edit); vis(c.edit, edit);
    if (edit) { lv_obj_scroll_to_y(c.edit, 0, LV_ANIM_OFF); layout(); fx_reveal(c.edit, FX_FWD); }
    else { set_title(c.title, "Curves"); fx_reveal(c.list, FX_BACK); curve_refresh(); }
}
void cb_back(lv_event_t*) {
    if (c.idx >= 0 && !c.direct) { c.idx = -1; set_view(false); return; }
    curve_close(); if (c.onBack) c.onBack();
}

void build_edit(lv_obj_t* parent) {
    c.edit = make_list(parent, HEAD_H, CONTENT_H - HEAD_H);
    // The graph on the left (the page does not move while dragging), an empty strip on the right: there the page can be scrolled with a finger
    lv_obj_t* wrap = make_plain(c.edit, 0, 0, SCR_W - 16, PH + SY(24)); lv_obj_remove_flag(wrap, LV_OBJ_FLAG_SCROLLABLE);
    c.card = make_card(wrap, 0, 0, CARD_W, PH + SY(24), SY(18));
    c.plot = make_plain(c.card, 12, SY(12), PW, PH); lv_obj_add_flag(c.plot, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    lv_obj_t* bg = make_plain(c.plot, 0, 0, PW, PH);
    lv_obj_set_style_radius(bg, R(8), 0); lv_obj_set_style_bg_opa(bg, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(bg, col(WELL), 0);
    lv_obj_set_style_border_width(bg, 1, 0); lv_obj_set_style_border_color(bg, col(LINE), 0);
    lv_obj_remove_flag(bg, LV_OBJ_FLAG_CLICKABLE);
    for (int k = 0; k < 3; k++) {
        int pxv = px(-50 + 50 * k), pyv = py(-50 + 50 * k);
        c.gv[k][0] = { (lv_value_precise_t)pxv, 0 }; c.gv[k][1] = { (lv_value_precise_t)pxv, PH };
        c.gh[k][0] = { 0, (lv_value_precise_t)pyv }; c.gh[k][1] = { PW, (lv_value_precise_t)pyv };
        lv_opa_t o = k == 1 ? LV_OPA_70 : LV_OPA_30;
        line_obj(c.plot, c.gv[k], 2, 1, LINE, o); line_obj(c.plot, c.gh[k], 2, 1, LINE, o);
    }
    c.diag[0] = { M, PH - M }; c.diag[1] = { PW - M, M };
    lv_obj_t* d = line_obj(c.plot, c.diag, 2, 1, DIM, LV_OPA_70);
    lv_obj_set_style_line_dash_width(d, 3, 0); lv_obj_set_style_line_dash_gap(d, 4, 0);
    c.glow = line_obj(c.plot, c.smp, NS, 11, ACC, LV_OPA_30);
    c.line = line_obj(c.plot, c.smp, NS, 3, ACC, LV_OPA_COVER);
    for (int i = 0; i < CURVE_PTS; i++) c.pt[i] = dot(c.plot, 14);
    c.tag = lv_label_create(c.plot);
    lv_obj_set_style_text_font(c.tag, F14, 0); lv_obj_set_style_text_color(c.tag, col(TEXT), 0);
    lv_obj_set_style_bg_opa(c.tag, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(c.tag, col(PTBG), 0);
    lv_obj_set_style_radius(c.tag, R(9), 0); lv_obj_set_style_pad_hor(c.tag, 7, 0); lv_obj_set_style_pad_ver(c.tag, 2, 0);
    lv_obj_set_style_border_width(c.tag, 1, 0); lv_obj_set_style_border_color(c.tag, col(ACC), 0);
    lv_obj_remove_flag(c.tag, LV_OBJ_FLAG_CLICKABLE);
    c.hit = make_plain(c.card, 0, 0, CARD_W, PH + SY(24));
    lv_obj_add_flag(c.hit, LV_OBJ_FLAG_CLICKABLE); lv_obj_remove_flag(c.hit, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SCROLL_CHAIN));
    lv_obj_add_event_cb(c.hit, cb_drag, LV_EVENT_ALL, nullptr);

    lv_obj_t* r = row_card(c.edit, "Point", "", &c.ptLbl);
    c.prev = pill_button(r, LV_SYMBOL_LEFT, 64); lv_obj_align(c.prev, LV_ALIGN_RIGHT_MID, -84, 0);
    c.next = pill_button(r, LV_SYMBOL_RIGHT, 64); row_right(c.next);
    lv_obj_add_event_cb(c.prev, [](lv_event_t*) { if (c.sel > 0) { c.sel--; layout(); } }, LV_EVENT_CLICKED, nullptr);
    lv_obj_add_event_cb(c.next, [](lv_event_t*) { if (c.sel < cur().points - 1) { c.sel++; layout(); } }, LV_EVENT_CLICKED, nullptr);
    r = row_card(c.edit, "Output (y)", "Drag on the graph, or type");
    c.yF = num_field_create(r, S_Y, 0, [](int32_t v, void*) { set_y(c.sel, v); }, nullptr); row_right(c.yF);
    c.xRow = row_card(c.edit, "Input (x)", "Custom curves only"); lv_obj_set_style_bg_color(c.xRow, col(SUBROW), 0);
    c.xF = num_field_create(c.xRow, S_X, 0, [](int32_t v, void*) { set_x(c.sel, v); }, nullptr); row_right(c.xF);
    r = row_card(c.edit, "Points", "2 to 17");
    c.nF = num_field_create(r, S_N, 5, [](int32_t v, void*) { WireCurve w = cur(); if (v == w.points) return; put(resample(w, v, w.type)); layout(); }, nullptr); row_right(c.nF);
    r = row_card(c.edit, "Type", "Even x, or movable x");
    c.typeF = choice_field_create(r, "Curve type", TYPE_N, 2, 0, [](int i, void*) { WireCurve w = cur(); if (i == w.type) return; put(resample(w, w.points, i)); layout(); }, nullptr); row_right(c.typeF);
    r = row_card(c.edit, "Smooth", "Rounded between the points");
    c.smF = switch_create(r, false, [](bool on, void*) { WireCurve w = cur(); w.smooth = on ? 1 : 0; put(w); layout(); }, nullptr);
    lv_obj_align(c.smF, LV_ALIGN_RIGHT_MID, -14, 0);
    r = row_card(c.edit, "Name", "Up to 6 characters");
    c.name = pill_button(r, "", 160); row_right(c.name);
    lv_obj_add_event_cb(c.name, [](lv_event_t*) {
        char nm[CURVE_NAME + 1]; io_name(cur().name, CURVE_NAME, nm, sizeof nm);
        textkb_open_ex("Curve name", nm, CURVE_NAME, TK_FULL, [](bool ok, const char* t, void*) {
            if (!ok || c.idx < 0) return; WireCurve w = cur(); io_set_name(w.name, CURVE_NAME, t); put(w); layout(); }, nullptr);
    }, LV_EVENT_CLICKED, nullptr);
    r = row_card(c.edit, "Reset", "Straight line, same points");
    c.reset = pill_button(r, LV_SYMBOL_REFRESH "  Linear", 160); row_right(c.reset);
    lv_obj_add_event_cb(c.reset, [](lv_event_t*) {
        WireCurve w = cur(), lin = curve_default(); lin.points = 2; lin.y[0] = -100; lin.y[1] = 100;
        WireCurve n = resample(lin, w.points, w.type); memcpy(n.name, w.name, CURVE_NAME); n.smooth = w.smooth; put(n); layout();
    }, LV_EVENT_CLICKED, nullptr);
    vis(c.edit, false);
}

} // namespace

void curve_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)()) {
    c.m = m; c.link = link; c.onBack = onBack;
    if (!parent) return;                            // only the references: the page is built when first opened (ui.cpp, need())
    c.page = make_plain(parent, 0, 0, SCR_W, CONTENT_H); lv_obj_add_flag(c.page, LV_OBJ_FLAG_HIDDEN);
    c.back = back_button(c.page); lv_obj_add_event_cb(c.back, cb_back, LV_EVENT_CLICKED, nullptr);
    c.title = make_title(c.page, "Curves", F20, TEXT); lv_obj_set_pos(c.title, 128, SY(12));
    c.list = make_list(c.page, HEAD_H, CONTENT_H - HEAD_H);
    for (int i = 0; i < CURVE_MAX; i++) {
        char t[8]; snprintf(t, sizeof t, "CV%d", i + 1);
        lv_obj_t* r = row_card(c.list, t, "", &c.hint[i]); c.row[i] = r;
        lv_obj_t* ch = make_label(r, LV_SYMBOL_RIGHT, F16, DIM); lv_obj_align(ch, LV_ALIGN_RIGHT_MID, -16, 0);
        make_pressable(r, SEL);
        lv_obj_add_event_cb(r, [](lv_event_t* e) { c.idx = (int)(intptr_t)lv_event_get_user_data(e); c.sel = 0; set_view(true); }, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    }
    lv_obj_t* n = make_label(c.list, "Custom curves for inputs, mixes and outputs (pick \"Curve\" there). Saved with the model.", F14, MUTED);
    lv_obj_set_width(n, 452); lv_label_set_long_mode(n, LV_LABEL_LONG_WRAP); lv_obj_set_style_pad_left(n, 6, 0);
    build_edit(c.page);
}

void curve_open(int idx, bool direct) {
    c.open = true; c.idx = idx; c.sel = 0; c.dragging = false; c.direct = direct && idx >= 0;
    lv_obj_remove_flag(c.page, LV_OBJ_FLAG_HIDDEN);
    set_view(idx >= 0);
}
void curve_close() { if (!c.page) return; c.open = false; c.direct = false; c.dragging = false; c.idx = -1; lv_obj_add_flag(c.page, LV_OBJ_FLAG_HIDDEN); }
bool curve_is_open() { return c.open; }
void curve_refresh() {
    if (!c.open) return;
    if (c.idx >= 0) { layout(); return; }
    for (int i = 0; i < CURVE_MAX; i++) {
        const WireCurve& w = c.m->curve[i]; char nm[CURVE_NAME + 1], h[64]; io_name(w.name, CURVE_NAME, nm, sizeof nm);
        bool used = false;
        for (const auto& e : c.m->expo) if (e.src_type && e.curve.type == CURVE_CUSTOM && (e.curve.value == i + 1 || e.curve.value == -(i + 1))) used = true;
        for (const auto& l : c.m->mixl) if (l.src_type && l.curve.type == CURVE_CUSTOM && (l.curve.value == i + 1 || l.curve.value == -(i + 1))) used = true;
        for (const auto& o : c.m->out) if (o.curve == i + 1 || o.curve == -(i + 1)) used = true;
        snprintf(h, sizeof h, "%s%s%d points, %s%s%s", nm, nm[0] ? "  -  " : "", w.points, w.type ? "custom" : "standard", w.smooth ? ", smooth" : "", used ? "  (in use)" : "");
        set_text_if_changed(c.hint[i], h);
        lv_obj_set_style_text_color(c.hint[i], col(used ? TEXT : MUTED), 0);
    }
}
void curve_update() {}

lv_obj_t* curve_page() { return c.page; }
int curve_dbg_scroll() { return c.edit ? lv_obj_get_scroll_y(c.edit) : 0; }
void curve_dbg_point(int i, int* x, int* y) {
    lv_area_t a; lv_obj_get_coords(c.plot, &a);
    *x = a.x1 + px(ptx(cur(), i)); *y = a.y1 + py(cur().y[i]);
}
lv_obj_t* curve_dbg_row(int i) { return i >= 0 && i < CURVE_MAX ? c.row[i] : nullptr; }
lv_obj_t* curve_dbg_reset() { return c.reset; }
lv_obj_t* curve_dbg_back() { return c.back; }
lv_obj_t* curve_dbg_next() { return c.next; }
int curve_dbg_selected() { return c.sel; }
int curve_dbg_index() { return c.idx; }

} // namespace ui
