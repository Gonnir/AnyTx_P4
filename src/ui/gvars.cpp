#include "gvars.h"
#include "textkb.h"
#include "fx.h"
#include "theme.h"
#include "widgets.h"
#include <stdio.h>
#include <string.h>

namespace ui {

namespace {
const char* const PREC_N[] = { "Whole number", "One decimal" };
struct Ctx {
    Model* m = nullptr; LinkClient* link = nullptr; void (*onBack)() = nullptr;
    lv_obj_t *page = nullptr, *back = nullptr, *title = nullptr, *list = nullptr, *row[GVAR_MAX] = {}, *hint[GVAR_MAX] = {};
    lv_obj_t *edit = nullptr, *val = nullptr, *mn = nullptr, *mx = nullptr, *prec = nullptr, *pop = nullptr, *name = nullptr;
    int sel = -1; bool open = false; uint32_t sig = 0;
    NumSpec sv, smin, smax;
} c;
void vis(lv_obj_t* o, bool show) { if (show) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }
template <typename F> void mut(F f) {
    if (c.sel < 0) return;
    WireGVar g = c.m->gv[c.sel]; f(g);
    if (g.min > g.max) g.max = g.min;
    if (g.value < g.min) g.value = g.min; if (g.value > g.max) g.value = g.max;
    if (gvar_valid(g)) c.link->setGVar((uint8_t)c.sel, g);
}
uint32_t sig(const WireGVar& g) { return (uint32_t)g.prec | ((uint32_t)(uint16_t)g.min << 8) | ((uint32_t)(uint16_t)g.max << 20); }

void build_edit() {
    const WireGVar& g = c.m->gv[c.sel];
    c.sig = sig(g);
    lv_obj_clean(c.edit);
    c.sv   = NumSpec{ g.min, g.max, 1, g.prec, "", "GV value" };
    c.smin = NumSpec{ -1024, 1024, 1, g.prec, "", "GV minimum" };
    c.smax = NumSpec{ -1024, 1024, 1, g.prec, "", "GV maximum" };
    lv_obj_t* r = row_card(c.edit, "Value", "Now");
    c.val = num_field_create(r, c.sv, g.value, [](int32_t v, void*) { mut([&](WireGVar& x) { x.value = (int16_t)v; }); }, nullptr); row_right(c.val);
    r = row_card(c.edit, "Minimum", "Lowest value");
    c.mn = num_field_create(r, c.smin, g.min, [](int32_t v, void*) { mut([&](WireGVar& x) { x.min = (int16_t)v; }); }, nullptr); row_right(c.mn);
    r = row_card(c.edit, "Maximum", "Highest value");
    c.mx = num_field_create(r, c.smax, g.max, [](int32_t v, void*) { mut([&](WireGVar& x) { x.max = (int16_t)v; }); }, nullptr); row_right(c.mx);
    r = row_card(c.edit, "Precision", "As a weight it is rounded");
    c.prec = choice_field_create(r, "GV precision", PREC_N, 2, g.prec, [](int i, void*) { mut([&](WireGVar& x) { x.prec = (uint8_t)i; }); }, nullptr); row_right(c.prec);
    r = row_card(c.edit, "Popup", "Show the value when it changes");
    c.pop = switch_create(r, g.popup != 0, [](bool on, void*) { mut([&](WireGVar& x) { x.popup = on ? 1 : 0; }); }, nullptr);
    lv_obj_align(c.pop, LV_ALIGN_RIGHT_MID, -14, 0);
    char nm[CURVE_NAME + 1]; io_name(g.name, CURVE_NAME, nm, sizeof nm);
    r = row_card(c.edit, "Name", "Up to 6 characters");
    c.name = pill_button(r, nm[0] ? nm : "(none)", 160); row_right(c.name);
    lv_obj_add_event_cb(c.name, [](lv_event_t*) {
        char cur[CURVE_NAME + 1]; io_name(c.m->gv[c.sel].name, CURVE_NAME, cur, sizeof cur);
        textkb_open_ex("GV name", cur, CURVE_NAME, TK_FULL, [](bool ok, const char* t, void*) {
            if (!ok || c.sel < 0) return; mut([&](WireGVar& x) { io_set_name(x.name, CURVE_NAME, t); }); }, nullptr);
    }, LV_EVENT_CLICKED, nullptr);
    lv_obj_t* n = make_label(c.edit, "Use it as a weight or offset (GVn / -GVn) in inputs and mixes, or as a source. "
                                     "The Adjust GV special function sets it from a switch or a stick.", F14, MUTED);
    lv_obj_set_width(n, 452); lv_label_set_long_mode(n, LV_LABEL_LONG_WRAP); lv_obj_set_style_pad_left(n, 6, 0);
}
void set_view(bool edit) {
    vis(c.list, !edit); vis(c.edit, edit);
    char t[24]; if (edit) snprintf(t, sizeof t, "GV%d", c.sel + 1); else snprintf(t, sizeof t, "Global variables");
    set_title(c.title, t);
    if (edit) { build_edit(); fx_reveal(c.edit, FX_FWD); } else fx_reveal(c.list, FX_BACK);
    gvars_refresh();
}
void back_click(lv_event_t*) { if (c.sel >= 0) { c.sel = -1; set_view(false); return; } gvars_close(); if (c.onBack) c.onBack(); }
} // namespace

const char* gvar_value_text(const WireGVar& g, int v, char* b, size_t n) {
    if (g.prec) snprintf(b, n, "%s%d.%d", v < 0 ? "-" : "", (v < 0 ? -v : v) / 10, (v < 0 ? -v : v) % 10);
    else snprintf(b, n, "%d", v);
    return b;
}

void gvars_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)()) {
    c.m = m; c.link = link; c.onBack = onBack;
    if (!parent) return;                            // csak a hivatkozások: az oldal az első megnyitáskor épül fel (ui.cpp, need())
    c.page = make_plain(parent, 0, 0, SCR_W, CONTENT_H); lv_obj_add_flag(c.page, LV_OBJ_FLAG_HIDDEN);
    c.back = back_button(c.page); lv_obj_add_event_cb(c.back, back_click, LV_EVENT_CLICKED, nullptr);
    c.title = make_title(c.page, "Global variables", F20, TEXT); lv_obj_set_pos(c.title, 128, SY(12));
    c.list = make_list(c.page, HEAD_H, CONTENT_H - HEAD_H);
    for (int i = 0; i < GVAR_MAX; i++) {
        char t[8]; snprintf(t, sizeof t, "GV%d", i + 1);
        lv_obj_t* r = row_card(c.list, t, "", &c.hint[i]); c.row[i] = r;
        lv_obj_t* ch = make_label(r, LV_SYMBOL_RIGHT, F16, DIM); lv_obj_align(ch, LV_ALIGN_RIGHT_MID, -16, 0);
        make_pressable(r, SEL);
        lv_obj_add_event_cb(r, [](lv_event_t* e) { c.sel = (int)(intptr_t)lv_event_get_user_data(e); set_view(true); }, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    }
    c.edit = make_list(c.page, HEAD_H, CONTENT_H - HEAD_H); vis(c.edit, false);
}

void gvars_refresh() {
    if (!c.open) return;
    if (c.sel < 0) {
        for (int i = 0; i < GVAR_MAX; i++) {
            const WireGVar& g = c.m->gv[i]; char nm[CURVE_NAME + 1], v[12], h[48]; io_name(g.name, CURVE_NAME, nm, sizeof nm);
            snprintf(h, sizeof h, "%s%s%s", nm, nm[0] ? "  =  " : "= ", gvar_value_text(g, g.value, v, sizeof v));
            set_text_if_changed(c.hint[i], h);
        }
        return;
    }
    const WireGVar& g = c.m->gv[c.sel];
    if (sig(g) != c.sig) { build_edit(); return; }
    if (!num_field_busy(c.val)) num_field_set(c.val, g.value);
    if (!num_field_busy(c.mn)) num_field_set(c.mn, g.min);
    if (!num_field_busy(c.mx)) num_field_set(c.mx, g.max);
    switch_set(c.pop, g.popup != 0);
}
void gvars_open() { c.open = true; c.sel = -1; vis(c.page, true); set_view(false); }
void gvars_close() { if (!c.open) return; c.open = false; c.sel = -1; vis(c.page, false); }
bool gvars_is_open() { return c.open; }
lv_obj_t* gvars_dbg_back() { return c.back; }
lv_obj_t* gvars_dbg_row(int i) { return i >= 0 && i < GVAR_MAX ? c.row[i] : nullptr; }
bool      gvars_dbg_in_edit() { return c.sel >= 0; }

} // namespace ui
