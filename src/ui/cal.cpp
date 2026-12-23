#include "cal.h"
#include "fx.h"
#include "theme.h"
#include "widgets.h"
#include <stdio.h>
#include <string.h>

namespace ui {

namespace {
constexpr int CELL_W = 112, CELL_H = SY(28), TRACK_W = 78, DOT = 10, GRID_Y = SY(66);
struct Cell { lv_obj_t *box, *lbl, *track, *range, *dot; };
struct Ctx {
    Model* m = nullptr; LinkClient* link = nullptr; void (*onBack)() = nullptr;
    lv_obj_t *page = nullptr, *back = nullptr, *axesLbl = nullptr, *list = nullptr, *deadband = nullptr, *startBtn = nullptr, *resetBtn = nullptr, *startHint = nullptr;
    lv_obj_t *wiz = nullptr, *wTitle = nullptr, *wText = nullptr, *wCount = nullptr, *next = nullptr, *cancel = nullptr, *nextLbl = nullptr;
    Cell cell[LINK_MAX_AXES];
    int16_t mn[LINK_MAX_AXES], mx[LINK_MAX_AXES];
    int step = 0; bool open = false;
} c;

int xmap(int v) { return (int)(((int32_t)v + 32768) * (TRACK_W - DOT) / 65535); }

void set_bypass(bool on) { c.link->command(CMD_CAL_BYPASS, on ? 1 : 0); }

void show_step() {
    if (c.step == 1) {
        set_text_if_changed(c.wTitle, "Step 1 of 2");
        set_text_if_changed(c.wText, "Move every stick and slider to all of its extremes.");
        set_text_if_changed(c.nextLbl, "Next  " LV_SYMBOL_RIGHT);
    } else {
        set_text_if_changed(c.wTitle, "Step 2 of 2");
        set_text_if_changed(c.wText, "Let everything go and rest at the centre, then save.");
        set_text_if_changed(c.nextLbl, LV_SYMBOL_OK "  Save");
    }
}
void wiz_end() {
    if (!c.step) return;
    c.step = 0; set_bypass(false); lv_obj_add_flag(c.wiz, LV_OBJ_FLAG_HIDDEN);
}
void wiz_start() {
    for (int i = 0; i < LINK_MAX_AXES; i++) { c.mn[i] = 32767; c.mx[i] = -32768; }
    int n = c.m->fast.num_axes;
    for (int i = 0; i < LINK_MAX_AXES; i++) {
        if (i < n) lv_obj_remove_flag(c.cell[i].box, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(c.cell[i].box, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_width(c.cell[i].range, 1); lv_obj_set_x(c.cell[i].range, TRACK_W / 2);
    }
    c.step = 1; set_bypass(true); show_step();
    lv_obj_remove_flag(c.wiz, LV_OBJ_FLAG_HIDDEN); fx_reveal(c.wiz, FX_FWD);
}
void wiz_save() {
    int db = c.m->cal[0].deadband; int n = c.m->fast.num_axes;
    for (int i = 0; i < LINK_MAX_AXES; i++) {
        WireCal w; w.min = -32768; w.center = 0; w.max = 32767; w.deadband = (uint8_t)db;
        if (i < n && (int32_t)c.mx[i] - c.mn[i] > 8000) { w.min = c.mn[i]; w.max = c.mx[i]; w.center = c.m->fast.axes[i]; }
        c.link->setCal((uint8_t)i, w);
    }
    wiz_end(); toast(LV_SYMBOL_OK "  Calibration stored", OK);
}
void next_click(lv_event_t*) { if (c.step == 1) { c.step = 2; show_step(); } else if (c.step == 2) wiz_save(); }
void cancel_click(lv_event_t*) { wiz_end(); }
void start_click(lv_event_t*) {
    if (c.m->fast.num_axes == 0) { toast(LV_SYMBOL_WARNING "  No axes detected - connect an input", WARN); return; }
    wiz_start();
}
void cb_deadband(int32_t v, void*) {
    for (int i = 0; i < LINK_MAX_AXES; i++) { WireCal w = c.m->cal[i]; w.deadband = (uint8_t)v; c.link->setCal((uint8_t)i, w); }
}
void reset_done(bool ok, void*) {
    if (!ok) return;
    for (int i = 0; i < LINK_MAX_AXES; i++) { WireCal w; w.min = -32768; w.center = 0; w.max = 32767; w.deadband = 0; c.link->setCal((uint8_t)i, w); }
    toast("Calibration reset", WARN);
}
void reset_click(lv_event_t*) {
    dialog_confirm("Reset calibration?", "All axes return to their raw, uncalibrated range and the deadband is cleared.",
                   "Hold to reset", BAD, true, reset_done, nullptr);
}
void back_click(lv_event_t*) { cal_close(); if (c.onBack) c.onBack(); }
} // namespace

void cal_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)()) {
    c.m = m; c.link = link; c.onBack = onBack;
    if (!parent) return;                            // only the references: the page is built when first opened (ui.cpp, need())
    c.page = make_plain(parent, 0, 0, SCR_W, CONTENT_H); lv_obj_add_flag(c.page, LV_OBJ_FLAG_HIDDEN);
    c.back = back_button(c.page); lv_obj_add_event_cb(c.back, back_click, LV_EVENT_CLICKED, nullptr);
    lv_obj_t* t = make_label(c.page, "Calibration", F20, TEXT); lv_obj_set_pos(t, 128, SY(12));
    c.axesLbl = make_label(c.page, "", F14, MUTED); lv_obj_set_width(c.axesLbl, 150); lv_obj_set_style_text_align(c.axesLbl, LV_TEXT_ALIGN_RIGHT, 0); lv_obj_set_pos(c.axesLbl, 314, SY(16));
    c.list = make_list(c.page, HEAD_H, CONTENT_H - HEAD_H);
    static const NumSpec sDb = { 0, 25, 1, 0, "%", "Deadband" };
    lv_obj_t* r;
    r = row_card(c.list, "Deadband", "Ignores jitter around centre"); c.deadband = num_field_create(r, sDb, 0, cb_deadband, nullptr); row_right(c.deadband);
    r = row_card(c.list, "Calibrate sticks", "Two quick steps", &c.startHint);
    c.startBtn = pill_button(r, "Start  " LV_SYMBOL_RIGHT, 112, ACC); row_right(c.startBtn); lv_obj_add_event_cb(c.startBtn, start_click, LV_EVENT_CLICKED, nullptr);
    r = row_card(c.list, "Reset calibration", "Back to the raw axis range");
    c.resetBtn = pill_button(r, LV_SYMBOL_REFRESH "  Reset", 132, BAD); row_right(c.resetBtn); lv_obj_add_event_cb(c.resetBtn, reset_click, LV_EVENT_CLICKED, nullptr);

    // wizard: a layer covering the whole page
    c.wiz = make_plain(c.page, 0, 0, SCR_W, CONTENT_H); lv_obj_add_flag(c.wiz, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_bg_opa(c.wiz, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(c.wiz, col(BG0), 0);
    lv_obj_add_flag(c.wiz, LV_OBJ_FLAG_CLICKABLE);
    c.wTitle = make_label(c.wiz, "Step 1 of 2", F20, TEXT); lv_obj_set_pos(c.wTitle, 16, SY(8));
    c.wCount = make_label(c.wiz, "", F14, ACC); lv_obj_set_width(c.wCount, 180); lv_obj_set_style_text_align(c.wCount, LV_TEXT_ALIGN_RIGHT, 0); lv_obj_set_pos(c.wCount, 284, SY(12));
    c.wText = make_label(c.wiz, "", F14, MUTED); lv_obj_set_width(c.wText, 448); lv_obj_set_pos(c.wText, 16, SY(38));
    for (int i = 0; i < LINK_MAX_AXES; i++) {
        Cell& k = c.cell[i]; int col_ = i % 4, row_ = i / 4;
        k.box = make_plain(c.wiz, 8 + col_ * 118, GRID_Y + row_ * CELL_H, CELL_W, CELL_H);
        char n[8]; snprintf(n, sizeof n, "A%d", i + 1);
        k.lbl = make_label(k.box, n, F12, MUTED); lv_obj_set_pos(k.lbl, 0, SY(6));
        k.track = make_plain(k.box, 28, SY(9), TRACK_W, DOT + 2);
        lv_obj_set_style_radius(k.track, R(6), 0); lv_obj_set_style_bg_opa(k.track, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(k.track, col(WELL), 0);
        lv_obj_set_style_border_width(k.track, 1, 0); lv_obj_set_style_border_color(k.track, col(LINE), 0);
        k.range = make_plain(k.track, TRACK_W / 2, 1, 1, DOT); lv_obj_set_style_radius(k.range, R(5), 0);
        lv_obj_set_style_bg_opa(k.range, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(k.range, col(SEL), 0);
        k.dot = make_plain(k.track, 0, 0, DOT, DOT); lv_obj_set_style_radius(k.dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(k.dot, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(k.dot, col(ACC), 0);
        lv_obj_add_flag(k.box, LV_OBJ_FLAG_HIDDEN);
    }
    c.cancel = pill_button(c.wiz, "Cancel", 130, 0, SY(44)); lv_obj_add_flag(c.cancel, LV_OBJ_FLAG_USER_2); lv_obj_set_pos(c.cancel, 16, CONTENT_H - SY(44) - SY(8));
    lv_obj_add_event_cb(c.cancel, cancel_click, LV_EVENT_CLICKED, nullptr);
    c.next = pill_button(c.wiz, "", 176, ACC, SY(44)); lv_obj_set_pos(c.next, SCR_W - 16 - 176, CONTENT_H - SY(44) - SY(8));
    c.nextLbl = lv_obj_get_child(c.next, 0); lv_obj_add_event_cb(c.next, next_click, LV_EVENT_CLICKED, nullptr);
}

void cal_refresh() {
    if (!c.open) return;
    if (!num_field_busy(c.deadband)) num_field_set(c.deadband, c.m->cal[0].deadband);
}
void cal_open() { c.open = true; c.step = 0; lv_obj_add_flag(c.wiz, LV_OBJ_FLAG_HIDDEN); lv_obj_remove_flag(c.page, LV_OBJ_FLAG_HIDDEN); cal_refresh(); fx_reveal(c.page, FX_FWD); }
void cal_close() { if (!c.open) return; wiz_end(); c.open = false; lv_obj_add_flag(c.page, LV_OBJ_FLAG_HIDDEN); }
bool cal_is_open() { return c.open; }
int  cal_wizard_step() { return c.step; }

void cal_update() {
    if (!c.open) return;
    char b[40]; const WireFast& f = c.m->fast;
    snprintf(b, sizeof b, "Axes detected: %d", f.num_axes); set_text_if_changed(c.axesLbl, b);
    if (!c.step) return;
    int seen = 0, n = f.num_axes < LINK_MAX_AXES ? f.num_axes : LINK_MAX_AXES;
    for (int i = 0; i < n; i++) {
        int16_t v = f.axes[i];
        if (c.step == 1) { if (v < c.mn[i]) c.mn[i] = v; if (v > c.mx[i]) c.mx[i] = v; }
        bool ok = (int32_t)c.mx[i] - c.mn[i] > 8000; if (ok) seen++;
        Cell& k = c.cell[i];
        lv_obj_set_x(k.dot, xmap(v));
        if (c.mx[i] >= c.mn[i]) {
            int x0 = xmap(c.mn[i]), x1 = xmap(c.mx[i]) + DOT; lv_obj_set_x(k.range, x0); lv_obj_set_width(k.range, x1 - x0 > 1 ? x1 - x0 : 1);
        }
        lv_obj_set_style_bg_color(k.range, col(ok ? 0x1E7F5E : SEL), 0);
        lv_obj_set_style_text_color(k.lbl, col(ok ? OK : MUTED), 0);
    }
    snprintf(b, sizeof b, "Detected %d of %d", seen, n); set_text_if_changed(c.wCount, b);
}

lv_obj_t* cal_page() { return c.page; }
lv_obj_t* cal_dbg_back() { return c.back; }
lv_obj_t* cal_dbg_start() { return c.startBtn; }
lv_obj_t* cal_dbg_reset() { return c.resetBtn; }
lv_obj_t* cal_dbg_next() { return c.next; }
lv_obj_t* cal_dbg_cancel() { return c.cancel; }

} // namespace ui
