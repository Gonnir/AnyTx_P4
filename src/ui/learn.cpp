#include "learn.h"
#include "srcpick.h"
#include "theme.h"
#include "widgets.h"
#include <stdio.h>

namespace ui {

namespace {
struct Ln {
    Model* m = nullptr; bool active = false, panel = false; TeachKind kind = TEACH_ANY; TeachDetector det;
    LearnCb cb = nullptr; void* user = nullptr;
    const char* hintTxt = ""; lv_obj_t *backdrop = nullptr, *bar = nullptr, *hint = nullptr, *cancel = nullptr, *ring = nullptr;
} L;

void finish(bool ok, const TeachResult& r) {
    if (!L.active) return;
    L.active = false;
    lv_obj_delete_async(L.backdrop); L.backdrop = L.bar = L.hint = L.cancel = L.ring = nullptr;
    LearnCb cb = L.cb; void* u = L.user; L.cb = nullptr;
    if (cb) cb(ok, r, u);
}
void cancel_ev(lv_event_t*) { learn_cancel(); }
}

void learn_init(Model* m) { L.m = m; }
bool learn_active() { return L.active; }
void learn_cancel() { finish(false, TeachResult{}); }
lv_obj_t* dbg_learn_cancel() { return L.cancel; }

void learn_start(const char* title, TeachKind kind, LearnCb cb, void* user, bool panel) {
    if (L.active || !L.m) return;
    L.active = true; L.kind = kind; L.cb = cb; L.user = user; L.panel = panel; L.det.begin(L.m->fast, kind, panel);
    lv_obj_t* bd = lv_obj_create(lv_layer_top()); lv_obj_remove_style_all(bd);
    lv_obj_set_size(bd, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_opa(bd, LV_OPA_80, 0); lv_obj_set_style_bg_color(bd, col(0x02040A), 0);
    lv_obj_add_flag(bd, LV_OBJ_FLAG_CLICKABLE); L.backdrop = bd;
    lv_obj_t* p = make_card(bd, 0, 0, 392, SY(214), SY(24));
    lv_obj_set_style_border_color(p, col(ACC), 0); lv_obj_set_style_border_opa(p, LV_OPA_50, 0);
    lv_obj_set_style_shadow_width(p, 40, 0); lv_obj_set_style_shadow_color(p, col(ACC), 0); lv_obj_set_style_shadow_opa(p, LV_OPA_20, 0);
    lv_obj_center(p);
    lv_obj_t* t = make_label(p, title, F20, TEXT); lv_obj_set_pos(t, 24, SY(18));
    const char* h = kind == TEACH_BUTTON_ONLY ? "Press the button you want to use."
                  : kind == TEACH_AXIS_ONLY   ? "Move the stick or slider you want to use."
                                              : "Move an axis or press a button.";
    L.hintTxt = h; L.hint = make_label(p, h, F14, MUTED); lv_obj_set_pos(L.hint, 24, SY(52));
    // pulsing ring as an attention signal
    lv_obj_t* r = make_plain(p, 24, SY(90), SY(18), SY(18)); lv_obj_set_style_radius(r, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(r, col(ACC), 0);
    lv_obj_set_style_shadow_width(r, 14, 0); lv_obj_set_style_shadow_color(r, col(ACC), 0); lv_obj_set_style_shadow_opa(r, LV_OPA_60, 0);
    L.ring = r;
    lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, r);
    lv_anim_set_exec_cb(&a, [](void* o, int32_t v) { lv_obj_set_style_opa((lv_obj_t*)o, (lv_opa_t)v, 0); });
    lv_anim_set_values(&a, 255, 70); lv_anim_set_duration(&a, 600); lv_anim_set_playback_duration(&a, 600);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE); lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out); lv_anim_start(&a);
    lv_obj_t* wl = make_label(p, kind == TEACH_BUTTON_ONLY ? "Waiting for a button..." : "Waiting for input...", F14, TEXT); lv_obj_set_pos(wl, 54, SY(90));
    L.bar = make_bar(p, 344, SY(10), false, ACC2, ACC, 0, 100); lv_obj_set_pos(L.bar, 24, SY(126));
    if (kind == TEACH_BUTTON_ONLY) lv_obj_add_flag(L.bar, LV_OBJ_FLAG_HIDDEN);
    L.cancel = pill_button(p, "Cancel", 130, 0, SY(48)); lv_obj_set_pos(L.cancel, 392 - 24 - 130 - 2, SY(214) - SY(48) - SY(18));
    lv_obj_add_event_cb(L.cancel, cancel_ev, LV_EVENT_CLICKED, nullptr); lv_obj_add_flag(L.cancel, LV_OBJ_FLAG_USER_2);
    fade_in(p, 140);
}

void learn_update() {
    if (!L.active || !L.m) return;
    if (L.det.update(L.m->fast, lv_tick_get())) {
        TeachResult r = L.det.result(); char b[40], nm[28];                  // SRC_* = LSO_*
        snprintf(b, sizeof b, LV_SYMBOL_OK "  %s", src_name(r.type, r.index, nm, sizeof nm));
        finish(true, r); toast(b, OK);
        return;
    }
    bool conn = L.m->flag(LF_CONNECTED);                      // the original's "No input detected!" signal
    if (L.panel) for (const auto& p : L.m->pio) if (p.func) conn = true;   // the panel's own pots and buttons work without a controller
    if (L.hint) {
        set_text_if_changed(L.hint, !conn ? "No input detected! Connect a controller." : L.hintTxt);
        lv_obj_set_style_text_color(L.hint, col(conn ? MUTED : WARN), 0);
    }
    if (L.bar && !lv_obj_has_flag(L.bar, LV_OBJ_FLAG_HIDDEN)) lv_bar_set_value(L.bar, (int)(L.det.progress() * 100), LV_ANIM_OFF);
}

} // namespace ui
