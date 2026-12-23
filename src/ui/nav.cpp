// Physical controls: focus frame + key/encoder -> the same LVGL events as with touch. See nav.h.
#include "nav.h"
#include "theme.h"
#include "widgets.h"
#include <string.h>

namespace ui {
namespace {

constexpr int MAXC = 96;
constexpr uint32_t LONG_OK_MS = 600, LONG_BACK_MS = 800, REPEAT_DELAY_MS = 420, REPEAT_MS = 90;
constexpr int SCR_WIDTH = SCR_W;

struct Cand { lv_obj_t* o; int x, y; bool drop; };
Cand cs[MAXC]; int nc = 0;

struct St {
    bool (*blocked)() = nullptr; void (*home)() = nullptr;
    lv_obj_t* focus = nullptr; bool shown = false, editing = false;
    int lastX = 0, lastY = 0;
    bool okDown = false, okLong = false; uint32_t okT = 0; lv_obj_t* pressed = nullptr;
    bool backDown = false, backLong = false; uint32_t backT = 0;
    int heldDir = 0; uint32_t heldNext = 0; int heldReps = 0;     // UP (-1) / DOWN (+1) held
    uint32_t lastRot = 0;
} S;

lv_style_t stRing, stEdit; bool stInit = false;
void init_styles() {
    if (stInit) return; stInit = true;
    lv_style_init(&stRing);
    lv_style_set_outline_width(&stRing, 3); lv_style_set_outline_pad(&stRing, 1);
    lv_style_set_outline_color(&stRing, col(ACC)); lv_style_set_outline_opa(&stRing, LV_OPA_COVER);
    lv_style_init(&stEdit);
    lv_style_set_outline_width(&stEdit, 4); lv_style_set_outline_pad(&stEdit, 1);
    lv_style_set_outline_color(&stEdit, col(OK)); lv_style_set_outline_opa(&stEdit, LV_OPA_COVER);
}

bool is_hidden_chain(lv_obj_t* o) { for (; o; o = lv_obj_get_parent(o)) if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return true; return false; }

// does it have an event handler that reacts to a press? (against the pagers' LV_EVENT_ALL: they get NAV_NOFOCUS)
bool actionable(lv_obj_t* o) {
    if (lv_obj_check_type(o, &lv_switch_class)) return true;
    uint32_t n = lv_obj_get_event_count(o);
    for (uint32_t i = 0; i < n; i++) {
        lv_event_dsc_t* d = lv_obj_get_event_dsc(o, i);
        uint32_t f = d->filter & ~(uint32_t)LV_EVENT_PREPROCESS;
        if (f == LV_EVENT_CLICKED || f == LV_EVENT_PRESSED || f == LV_EVENT_SHORT_CLICKED || f == LV_EVENT_ALL || f == LV_EVENT_RELEASED) return true;
    }
    return false;
}
bool is_cand(lv_obj_t* o) {
    if (lv_obj_has_flag(o, NAV_NOFOCUS) || !lv_obj_has_flag(o, LV_OBJ_FLAG_CLICKABLE)) return false;
    return lv_obj_has_flag(o, NAV_IS_NUM) || actionable(o);
}

lv_obj_t* modal_root() {                               // the topmost full-screen window background on the top layer (the toast is not one)
    lv_obj_t* top = lv_layer_top(); lv_obj_t* r = nullptr;
    for (uint32_t i = 0; i < lv_obj_get_child_count(top); i++) {
        lv_obj_t* c = lv_obj_get_child(top, (int32_t)i);
        if (lv_obj_has_flag(c, LV_OBJ_FLAG_HIDDEN)) continue;
        if (lv_obj_get_width(c) >= SCR_WIDTH - 2 && lv_obj_get_height(c) >= 300) r = c;
    }
    return r;
}

void collect(lv_obj_t* o, lv_obj_t* scope, int sx, int sy) {
    if (nc >= MAXC || lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return;
    if (o != scope && is_cand(o)) {
        lv_area_t a; lv_obj_get_coords(o, &a);
        if (a.x2 >= 0 && a.x1 < SCR_WIDTH && lv_area_get_width(&a) > 2 && lv_area_get_height(&a) > 2) { cs[nc].o = o; cs[nc].x = a.x1 + sx; cs[nc].y = a.y1 + sy; cs[nc].drop = false; nc++; }
    }
    sx += lv_obj_get_scroll_x(o); sy += lv_obj_get_scroll_y(o);
    uint32_t n = lv_obj_get_child_count(o);
    for (uint32_t i = 0; i < n && nc < MAXC; i++) collect(lv_obj_get_child(o, (int32_t)i), scope, sx, sy);
}

bool is_desc(lv_obj_t* d, lv_obj_t* a) { for (lv_obj_t* p = lv_obj_get_parent(d); p; p = lv_obj_get_parent(p)) if (p == a) return true; return false; }

// The focusable elements in reading order: from left to right by rows (elements whose tops are within ±14 px go into one row).
// A contained element has priority: if there is another one inside a pressable element, that is used instead of the outer one.
void rescan() {
    nc = 0;
    lv_obj_t* scope = modal_root();
    lv_obj_t* root = scope ? scope : lv_screen_active();
    collect(root, scope, 0, 0);
    for (int i = 0; i < nc; i++) for (int j = 0; j < nc; j++) if (i != j && is_desc(cs[j].o, cs[i].o)) { cs[i].drop = true; break; }
    int m = 0; for (int i = 0; i < nc; i++) if (!cs[i].drop) cs[m++] = cs[i]; nc = m;
    for (int i = 1; i < nc; i++) { Cand t = cs[i]; int j = i - 1; while (j >= 0 && cs[j].y > t.y) { cs[j + 1] = cs[j]; j--; } cs[j + 1] = t; }
    int i = 0;
    while (i < nc) {
        int j = i + 1; while (j < nc && cs[j].y - cs[i].y <= 14) j++;
        for (int a = i + 1; a < j; a++) { Cand t = cs[a]; int b = a - 1; while (b >= i && cs[b].x > t.x) { cs[b + 1] = cs[b]; b--; } cs[b + 1] = t; }
        i = j;
    }
}

int index_of(lv_obj_t* o) { for (int i = 0; i < nc; i++) if (cs[i].o == o) return i; return -1; }

void focus_deleted(lv_event_t* e) { if (lv_event_get_target_obj(e) == S.focus) { S.focus = nullptr; S.editing = false; } }   // the state of the frame stays: the next key selects a new one near the old place

void ring_off() {
    if (S.focus && lv_obj_is_valid(S.focus)) {
        lv_obj_remove_style(S.focus, &stRing, LV_PART_MAIN); lv_obj_remove_style(S.focus, &stEdit, LV_PART_MAIN);
        lv_obj_remove_event_cb(S.focus, focus_deleted);
    }
}
void ring_on(lv_obj_t* o, bool edit) {
    init_styles();
    lv_obj_remove_style(o, &stRing, LV_PART_MAIN); lv_obj_remove_style(o, &stEdit, LV_PART_MAIN);
    lv_obj_add_style(o, edit ? &stEdit : &stRing, LV_PART_MAIN);
}
void set_focus(lv_obj_t* o) {
    if (o != S.focus) {
        ring_off(); S.editing = false; S.focus = o;
        if (o) {
            lv_obj_add_event_cb(o, focus_deleted, LV_EVENT_DELETE, nullptr);
            lv_area_t a; lv_obj_get_coords(o, &a); S.lastX = a.x1; S.lastY = a.y1;
            lv_obj_scroll_to_view_recursive(o, LV_ANIM_ON);
        }
    }
    if (S.focus) { ring_on(S.focus, S.editing); S.shown = true; }
}

// New screen/tab: the first element in the content area (not Back/status bar/tab bar)
lv_obj_t* default_focus() {
    for (int i = 0; i < nc; i++) { lv_area_t a; lv_obj_get_coords(cs[i].o, &a); if (!lv_obj_has_flag(cs[i].o, NAV_IS_BACK) && a.y1 >= 40 && a.y2 <= 270) return cs[i].o; }
    for (int i = 0; i < nc; i++) if (!lv_obj_has_flag(cs[i].o, NAV_IS_BACK)) return cs[i].o;
    return nc ? cs[0].o : nullptr;
}
// The element nearest to the place of the old focus (if the old one disappeared but the screen stayed similar)
lv_obj_t* nearest(int x, int y) {
    int best = -1; long bd = 0;
    for (int i = 0; i < nc; i++) { lv_area_t a; lv_obj_get_coords(cs[i].o, &a); long dx = a.x1 - x, dy = a.y1 - y, d = dx * dx + dy * dy; if (best < 0 || d < bd) { best = i; bd = d; } }
    return best < 0 ? nullptr : cs[best].o;
}

void press(lv_obj_t* o) { lv_obj_add_state(o, LV_STATE_PRESSED); lv_obj_send_event(o, LV_EVENT_PRESSED, nullptr); S.pressed = o; }
void release(lv_obj_t* o, bool click) {
    if (!o || !lv_obj_is_valid(o)) return;
    lv_obj_remove_state(o, LV_STATE_PRESSED);
    lv_obj_send_event(o, LV_EVENT_RELEASED, nullptr);
    if (click && lv_obj_is_valid(o)) lv_obj_send_event(o, LV_EVENT_CLICKED, nullptr);
}
void tap(lv_obj_t* o) { press(o); S.pressed = nullptr; release(o, true); }

bool begin() {            // is the focus valid; if not, selects the new one. true: the focus was visible (and valid) already
    rescan();
    int i = S.focus && lv_obj_is_valid(S.focus) ? index_of(S.focus) : -1;
    bool had = S.shown && i >= 0;
    if (i < 0) {
        lv_obj_t* f = nullptr;
        if (modal_root()) {                                // in a window Cancel/Back is the default (a confirmation should not be accidental)
            for (int k = 0; k < nc && !f; k++) if (lv_obj_has_flag(cs[k].o, NAV_IS_BACK)) f = cs[k].o;
            if (!f && nc) f = cs[0].o;
        } else f = (S.shown && !S.focus) ? nearest(S.lastX, S.lastY) : default_focus();   // the nearest one in place of a deleted element; the first content element on a screen change
        S.focus = nullptr; if (f) set_focus(f);
    } else if (!S.shown) set_focus(S.focus);
    return had;
}

void move(int d) {
    if (!nc) return;
    int i = index_of(S.focus); if (i < 0) i = 0;
    i = ((i + d) % nc + nc) % nc;
    set_focus(cs[i].o);
}

void nudge(int dir, int mult) {
    if (S.focus && lv_obj_is_valid(S.focus) && lv_obj_has_flag(S.focus, NAV_IS_NUM)) num_field_nudge(S.focus, dir, mult);
}

void go_home_all() { if (S.home) S.home(); }

void back_action() {
    if (S.editing) { S.editing = false; if (S.focus) ring_on(S.focus, false); return; }
    rescan();
    for (int i = 0; i < nc; i++) if (lv_obj_has_flag(cs[i].o, NAV_IS_BACK)) { tap(cs[i].o); return; }
    lv_obj_t* m = modal_root();
    if (m) { lv_obj_send_event(m, LV_EVENT_CLICKED, nullptr); return; }     // e.g. the background of the picker sheet
    go_home_all();                                                         // on a main tab, without a Back button: back to Home
}

void do_up_down(int dir, int mult) {       // dir: -1 = UP, +1 = DOWN
    if (S.editing) nudge(-dir, mult); else move(dir);
}

} // namespace

void nav_init(bool (*blocked)(), void (*go_home)()) { S.blocked = blocked; S.home = go_home; }
bool nav_visible() { return S.shown; }
void nav_hide() { if (!S.shown) return; ring_off(); S.shown = false; S.editing = false; S.focus = nullptr; }

void nav_key(NavKey k, bool down) {
    if (S.blocked && S.blocked()) return;
    lv_display_trigger_activity(nullptr);                // the display wakes up / the dimming is reset
    uint32_t now = lv_tick_get();
    switch (k) {
    case NAV_UP: case NAV_DOWN: {
        int dir = k == NAV_UP ? -1 : 1;
        if (!down) { if (S.heldDir == dir) S.heldDir = 0; return; }
        bool had = begin();
        if (!had) return;                                 // the first touch only shows the frame
        do_up_down(dir, 1);
        S.heldDir = dir; S.heldNext = now + REPEAT_DELAY_MS; S.heldReps = 0;
        break; }
    case NAV_OK:
        if (down) {
            if (S.okDown) return;
            bool had = begin(); if (!had) { S.okDown = false; return; }
            S.okDown = true; S.okLong = false; S.okT = now;
            if (S.focus && !lv_obj_has_flag(S.focus, NAV_IS_NUM)) press(S.focus);
        } else {
            if (!S.okDown) return;
            S.okDown = false;
            lv_obj_t* f = S.focus;
            if (S.pressed) { lv_obj_t* p = S.pressed; S.pressed = nullptr; release(p, true); }
            else if (f && lv_obj_is_valid(f) && lv_obj_has_flag(f, NAV_IS_NUM) && !S.okLong) { S.editing = !S.editing; ring_on(f, S.editing); }
        }
        break;
    case NAV_BACK:
        if (down) { S.backDown = true; S.backLong = false; S.backT = now; }
        else if (S.backDown) { S.backDown = false; if (!S.backLong) back_action(); }
        break;
    }
}

void nav_rotate(int delta, uint32_t now_ms) {
    if (!delta || (S.blocked && S.blocked())) return;
    lv_display_trigger_activity(nullptr);
    uint32_t dt = now_ms - S.lastRot; S.lastRot = now_ms;
    bool had = begin();
    if (!had) return;
    int steps = delta < 0 ? -delta : delta, dir = delta < 0 ? -1 : 1;
    int mult = dt < 25 ? 10 : (dt < 60 ? 4 : 1);
    for (int i = 0; i < steps; i++) { if (S.editing) nudge(dir, mult); else move(dir); }
}

void nav_update() {
    uint32_t now = lv_tick_get();
    if (S.shown) {                                        // the frame disappears on touch
        for (lv_indev_t* in = lv_indev_get_next(nullptr); in; in = lv_indev_get_next(in))
            if (lv_indev_get_type(in) == LV_INDEV_TYPE_POINTER && lv_indev_get_state(in) == LV_INDEV_STATE_PRESSED) { nav_hide(); break; }
    }
    if (S.okDown && !S.okLong && now - S.okT >= LONG_OK_MS && S.focus && lv_obj_is_valid(S.focus) && lv_obj_has_flag(S.focus, NAV_IS_NUM)) {
        S.okLong = true; S.editing = false; ring_on(S.focus, false); num_field_keypad(S.focus);
    }
    if (S.backDown && !S.backLong && now - S.backT >= LONG_BACK_MS) { S.backLong = true; S.editing = false; go_home_all(); }
    if (S.heldDir && now >= S.heldNext) {
        S.heldReps++; S.heldNext = now + REPEAT_MS;
        int mult = S.heldReps < 8 ? 1 : (S.heldReps < 20 ? 4 : 10);
        if (S.focus && lv_obj_is_valid(S.focus)) do_up_down(S.heldDir, mult);
    }
}

lv_obj_t* dbg_nav_focus() { return S.focus; }
int       dbg_nav_count() { rescan(); return nc; }
lv_obj_t* dbg_nav_item(int i) { return (i >= 0 && i < nc) ? cs[i].o : nullptr; }
bool      dbg_nav_editing() { return S.editing; }

} // namespace ui
