#include "timers.h"
#include "fx.h"
#include "theme.h"
#include "widgets.h"
#include <stdio.h>
#include <string.h>

namespace ui {

static const char* const KIND_OPTS[] = { "Countdown", "Count up" };

namespace {
struct Ctx {
    Model* m = nullptr; LinkClient* link = nullptr; void (*onBack)() = nullptr;
    lv_obj_t *page = nullptr, *back = nullptr, *title = nullptr;
    // lista
    lv_obj_t *list = nullptr, *rowBtn[LINK_MAX_TIMERS] = {}, *rowBtnLbl[LINK_MAX_TIMERS] = {}, *rowHint[LINK_MAX_TIMERS] = {};
    // szerkesztő
    lv_obj_t *edit = nullptr, *eList = nullptr, *kind = nullptr, *minF = nullptr, *secF = nullptr, *mcSw = nullptr, *delBtn = nullptr, *startCard = nullptr, *secCard = nullptr;
    int sel = -1; bool open = false;
} c;

template <typename F> void mutate(F f) { if (c.sel < 0) return; WireTimer t = c.m->tm[c.sel]; f(t); c.link->setTimer((uint8_t)c.sel, t); }
void vis(lv_obj_t* o, bool show) { if (show) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }

void show_list();
void show_edit(int i);

void cb_kind(int i, void*) { mutate([&](WireTimer& t) { t.kind = (uint8_t)i; if (i == 0 && t.start_s == 0) t.start_s = 300; }); }
void cb_min(int32_t v, void*) { mutate([&](WireTimer& t) { int s = t.start_s % 60; int x = (int)v * 60 + s; t.start_s = (uint16_t)(x > 5999 ? 5999 : x); }); }
void cb_sec(int32_t v, void*) { mutate([&](WireTimer& t) { int m = t.start_s / 60; int x = m * 60 + (int)v; t.start_s = (uint16_t)(x > 5999 ? 5999 : x); }); }
void cb_mc(bool on, void*) { mutate([&](WireTimer& t) { t.minute_call = on; }); }

void del_done(bool ok, void*) {
    if (!ok || c.sel < 0) return;
    WireTimer t{}; t.enabled = 0; t.kind = 0; t.start_s = 300; t.minute_call = 1;       // az eredeti TimerDef{} alapértékei
    c.link->setTimer((uint8_t)c.sel, t); toast("Timer deleted", WARN); show_list();
}
void del_click(lv_event_t*) {
    char t[32], m[96]; snprintf(t, sizeof t, "Delete timer %d?", c.sel + 1);
    snprintf(m, sizeof m, "Special functions that use this timer will have nothing to control.");
    dialog_confirm(t, m, "Hold to delete", BAD, true, del_done, nullptr);
}
void row_click(lv_event_t* e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (!c.m->tm[i].enabled) { WireTimer t{}; t.enabled = 1; t.kind = 0; t.start_s = 300; t.minute_call = 1; c.link->setTimer((uint8_t)i, t); }
    show_edit(i);
}
void back_click(lv_event_t*) {
    if (c.sel >= 0) { show_list(); return; }
    timers_close(); if (c.onBack) c.onBack();
}
} // namespace

const char* timer_summary(const WireTimer& t, char* b, size_t n) {
    if (!t.enabled) { snprintf(b, n, "Not set"); return b; }
    if (t.kind == 1) snprintf(b, n, "Count up from 00:00%s", t.minute_call ? "  -  minute call" : "");
    else             snprintf(b, n, "Countdown %02d:%02d%s", t.start_s / 60, t.start_s % 60, t.minute_call ? "  -  minute call" : "");
    return b;
}

namespace {
void show_list() {
    c.sel = -1; vis(c.edit, false); vis(c.list, true); set_title(c.title, "Timers"); timers_refresh(); fx_reveal(c.list, FX_BACK);
}
void show_edit(int i) {
    c.sel = i; vis(c.list, false); vis(c.edit, true); lv_obj_scroll_to_y(c.eList, 0, LV_ANIM_OFF);
    char t[24]; snprintf(t, sizeof t, "Timer %d", i + 1); set_title(c.title, t); timers_refresh(); fx_reveal(c.edit, FX_FWD);
}
}

void timers_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)()) {
    c.m = m; c.link = link; c.onBack = onBack;
    if (!parent) return;                            // csak a hivatkozások: az oldal az első megnyitáskor épül fel (ui.cpp, need())
    c.page = make_plain(parent, 0, 0, SCR_W, CONTENT_H); lv_obj_add_flag(c.page, LV_OBJ_FLAG_HIDDEN);
    c.back = back_button(c.page); lv_obj_add_event_cb(c.back, back_click, LV_EVENT_CLICKED, nullptr);
    c.title = make_title(c.page, "Timers", F20, TEXT); lv_obj_set_pos(c.title, 128, SY(12));

    c.list = make_list(c.page, HEAD_H, CONTENT_H - HEAD_H);
    for (int i = 0; i < LINK_MAX_TIMERS; i++) {
        char t[16]; snprintf(t, sizeof t, "Timer %d", i + 1);
        lv_obj_t* r = row_card(c.list, t, "", &c.rowHint[i]); lv_obj_set_width(c.rowHint[i], 290);
        c.rowBtn[i] = pill_button(r, "", 120, ACC); row_right(c.rowBtn[i]); c.rowBtnLbl[i] = lv_obj_get_child(c.rowBtn[i], 0);
        make_pressable(r, SEL);
        lv_obj_add_event_cb(r, row_click, LV_EVENT_CLICKED, (void*)(intptr_t)i);
        lv_obj_add_event_cb(c.rowBtn[i], row_click, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    }
    c.edit = make_plain(c.page, 0, HEAD_H, SCR_W, CONTENT_H - HEAD_H); lv_obj_add_flag(c.edit, LV_OBJ_FLAG_HIDDEN);
    c.eList = make_list(c.edit, 0, CONTENT_H - HEAD_H);
    static const NumSpec sMin = { 0, 99, 1, 0, "min", "Start minutes" };
    static const NumSpec sSec = { 0, 59, 1, 0, "s", "Start seconds" };
    lv_obj_t* r;
    r = row_card(c.eList, "Type", "Down to zero or up");
    c.kind = choice_field_create(r, "Timer type", KIND_OPTS, 2, 0, cb_kind, nullptr); row_right(c.kind);
    r = row_card(c.eList, "Start minutes", "Start time, max 99:59"); c.startCard = r;
    c.minF = num_field_create(r, sMin, 5, cb_min, nullptr); row_right(c.minF);
    r = row_card(c.eList, "Start seconds", nullptr); c.secCard = r;
    c.secF = num_field_create(r, sSec, 0, cb_sec, nullptr); row_right(c.secF);
    r = row_card(c.eList, "Minute call", "Announce every whole minute");
    c.mcSw = switch_create(r, true, cb_mc, nullptr); lv_obj_align(c.mcSw, LV_ALIGN_RIGHT_MID, -14, 0);
    r = row_card(c.eList, "Delete timer", "Remove this timer");
    c.delBtn = pill_button(r, LV_SYMBOL_TRASH "  Delete", 132, BAD); row_right(c.delBtn); lv_obj_add_event_cb(c.delBtn, del_click, LV_EVENT_CLICKED, nullptr);
}

void timers_refresh() {
    if (!c.open) return;
    char b[80];
    for (int i = 0; i < LINK_MAX_TIMERS; i++) {
        timer_summary(c.m->tm[i], b, sizeof b); set_text_if_changed(c.rowHint[i], b);
        set_text_if_changed(c.rowBtnLbl[i], c.m->tm[i].enabled ? "Edit  " LV_SYMBOL_RIGHT : LV_SYMBOL_PLUS "  Add");
    }
    if (c.sel < 0) return;
    const WireTimer& t = c.m->tm[c.sel];
    if (!choice_field_busy(c.kind)) choice_field_set(c.kind, t.kind > 1 ? 0 : t.kind);
    vis(c.startCard, t.kind == 0); vis(c.secCard, t.kind == 0);
    if (!num_field_busy(c.minF)) num_field_set(c.minF, t.start_s / 60);
    if (!num_field_busy(c.secF)) num_field_set(c.secF, t.start_s % 60);
    switch_set(c.mcSw, t.minute_call);
}
void timers_open() { c.open = true; vis(c.page, true); show_list(); }
void timers_close() { if (!c.open) return; c.open = false; c.sel = -1; vis(c.page, false); }
bool timers_is_open() { return c.open; }

lv_obj_t* timers_page() { return c.page; }
lv_obj_t* timers_dbg_back() { return c.back; }
lv_obj_t* timers_dbg_row_button(int i) { return c.rowBtn[i]; }
lv_obj_t* timers_dbg_delete() { return c.delBtn; }
bool      timers_dbg_in_edit() { return c.sel >= 0; }

} // namespace ui
