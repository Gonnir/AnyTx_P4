#include "widgets.h"
#include "fx.h"
#include "nav.h"
#include "theme.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <initializer_list>

namespace ui {

// ═══ common helpers ═══════════════════════════════════════════════════════════
static void fmt_value(char* out, size_t n, int32_t v, uint8_t dec) {
    if (!dec) { snprintf(out, n, "%ld", (long)v); return; }
    long div = 1; for (uint8_t i = 0; i < dec; i++) div *= 10;
    long a = v < 0 ? -(long)v : (long)v;
    snprintf(out, n, "%s%ld.%0*ld", v < 0 ? "-" : "", a / div, (int)dec, a % div);
}

// registry by name (only for testing, costs nothing)
static lv_obj_t* g_reg[192]; static const char* g_reg_name[192]; static int g_reg_n = 0;
static void reg_add(lv_obj_t* o, const char* name) { if (g_reg_n < 192) { g_reg[g_reg_n] = o; g_reg_name[g_reg_n++] = name; } }
static void reg_del(lv_obj_t* o) { for (int i = 0; i < g_reg_n; i++) if (g_reg[i] == o) { g_reg[i] = g_reg[--g_reg_n]; g_reg_name[i] = g_reg_name[g_reg_n]; return; } }
void dbg_register_field(lv_obj_t* o, const char* name) { reg_add(o, name); }
void dbg_unregister_field(lv_obj_t* o) { reg_del(o); }
lv_obj_t* dbg_find_field(const char* title) {
    for (int i = 0; i < g_reg_n; i++) if (g_reg_name[i] && strcmp(g_reg_name[i], title) == 0) return g_reg[i];
    return nullptr;
}

// ═══ keypad ════════════════════════════════════════════════════════════
namespace {
struct Keypad {
    bool open = false;
    lv_obj_t *backdrop = nullptr, *panel = nullptr, *valbox = nullptr, *val = nullptr, *unit = nullptr,
             *hint = nullptr, *btn_pm = nullptr, *btn_dot = nullptr;
    NumSpec spec{};
    char    buf[16] = {0};
    bool    fresh = false;                       // the first key press overwrites the old value
    void  (*done)(bool ok, int32_t v, void* user) = nullptr;
    void*   user = nullptr;
} kp;

// Typed text → scaled integer. false if there is no digit in it.
bool kp_parse(int32_t* out) {
    const char* s = kp.buf; bool neg = false;
    if (*s == '-') { neg = true; s++; }
    long ip = 0, fp = 0; int fd = 0, digits = 0; bool dot = false;
    for (; *s; s++) {
        if (*s == '.') { dot = true; continue; }
        if (*s < '0' || *s > '9') return false;
        digits++;
        if (!dot) ip = ip * 10 + (*s - '0');
        else if (fd < kp.spec.decimals) { fp = fp * 10 + (*s - '0'); fd++; }
    }
    if (!digits) return false;
    while (fd < kp.spec.decimals) { fp *= 10; fd++; }
    long mul = 1; for (int i = 0; i < kp.spec.decimals; i++) mul *= 10;
    long v = ip * mul + fp; *out = (int32_t)(neg ? -v : v);
    return true;
}

void kp_refresh() {
    int32_t v; bool ok = kp_parse(&v);
    bool inrange = ok && v >= kp.spec.min && v <= kp.spec.max;
    set_text_if_changed(kp.val, kp.buf[0] ? kp.buf : "-");
    lv_obj_set_style_text_color(kp.val, col(!ok ? DIM : (inrange ? TEXT : BAD)), 0);
    lv_obj_set_style_bg_opa(kp.val, kp.fresh ? LV_OPA_40 : LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_color(kp.valbox, col(!ok || inrange ? ACC : BAD), 0);
    lv_obj_set_style_text_color(kp.hint, col(ok && !inrange ? BAD : MUTED), 0);
}

void kp_close(bool ok) {
    if (!kp.open) return;
    int32_t v = 0; bool valid = ok && kp_parse(&v);
    kp.open = false;
    lv_obj_t* bd = kp.backdrop; kp.backdrop = nullptr;
    auto done = kp.done; void* user = kp.user;
    lv_obj_delete_async(bd);
    if (done) done(valid, v, user);
}

void shake_exec(void* o, int32_t t) {         // t: 0..1000
    int32_t amp = 9 * (1000 - t) / 1000;
    int32_t x = (int32_t)lv_trigo_sin((int16_t)((t * 3 * 360 / 1000) % 360)) * amp / 32767;
    lv_obj_set_style_translate_x((lv_obj_t*)o, x, 0);
}
void shake(lv_obj_t* o) {
    lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, o); lv_anim_set_exec_cb(&a, shake_exec);
    lv_anim_set_values(&a, 0, 1000); lv_anim_set_duration(&a, 340); lv_anim_start(&a);
}

void kp_key(lv_event_t* e) {
    int k = (int)(intptr_t)lv_event_get_user_data(e);
    size_t n = strlen(kp.buf);
    if (k >= '0' && k <= '9') {
        if (kp.fresh) {                              // the first digit overwrites the old value but keeps the sign
            bool neg = kp.buf[0] == '-'; kp.buf[0] = neg ? '-' : 0; kp.buf[neg ? 1 : 0] = 0; n = neg ? 1 : 0; kp.fresh = false;
        }
        // after "0" / "-0" the new digit goes in place of the zero (no "045")
        if ((n == 1 && kp.buf[0] == '0') || (n == 2 && kp.buf[0] == '-' && kp.buf[1] == '0')) { kp.buf[n - 1] = 0; n--; }
        // at most 7 digits, the number of decimals is limited
        int digits = 0, fracd = 0; bool dot = false;
        for (size_t i = 0; i < n; i++) { if (kp.buf[i] == '.') dot = true; else if (kp.buf[i] != '-') { digits++; if (dot) fracd++; } }
        if (digits < 7 && (!dot || fracd < kp.spec.decimals)) { kp.buf[n] = (char)k; kp.buf[n + 1] = 0; }
    } else if (k == '.') {
        if (kp.spec.decimals == 0) return;
        if (kp.fresh) { strcpy(kp.buf, "0"); kp.fresh = false; n = 1; }
        if (!strchr(kp.buf, '.') && n < 12) { if (!n || (n == 1 && kp.buf[0] == '-')) strcat(kp.buf, "0"); strcat(kp.buf, "."); }
    } else if (k == 'B') {
        if (kp.fresh) { kp.fresh = false; }
        if (n) kp.buf[n - 1] = 0;
    } else if (k == 'C') { kp.buf[0] = 0; kp.fresh = false;
    } else if (k == 'S') {
        if (kp.spec.min >= 0) return;
        if (kp.buf[0] == '-') memmove(kp.buf, kp.buf + 1, n); else if (n < 14) { memmove(kp.buf + 1, kp.buf, n + 1); kp.buf[0] = '-'; }
    } else if (k == 'K') {
        int32_t v; bool ok = kp_parse(&v);
        if (!ok || v < kp.spec.min || v > kp.spec.max) { shake(kp.valbox); kp_refresh(); return; }
        kp_close(true); return;
    } else if (k == 'X') { kp_close(false); return; }
    kp_refresh();
}

lv_obj_t* kp_button(lv_obj_t* parent, int x, int y, int w, int h, const char* text, int key, uint32_t bg, const lv_font_t* font = F24) {
    lv_obj_t* b = lv_obj_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_set_pos(b, x, y); lv_obj_set_size(b, w, h);
    lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(b, R(14), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, col(bg), 0);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_set_style_border_color(b, col(LINE), 0);
    lv_obj_set_style_border_opa(b, LV_OPA_60, 0);
    make_pressable(b, ACC2);
    lv_obj_t* l = make_label(b, text, font, TEXT); lv_obj_center(l);
    lv_obj_add_event_cb(b, kp_key, LV_EVENT_CLICKED, (void*)(intptr_t)key);
    if (key == 'X') lv_obj_add_flag(b, NAV_IS_BACK);
    return b;
}
} // namespace

bool keypad_is_open() { return kp.open; }

static void keypad_open(const NumSpec& spec, int32_t cur, void (*done)(bool, int32_t, void*), void* user) {
    if (kp.open) return;
    kp.spec = spec; kp.done = done; kp.user = user; kp.open = true; kp.fresh = true;
    fmt_value(kp.buf, sizeof kp.buf, cur, spec.decimals);

    lv_obj_t* bd = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(bd);
    lv_obj_set_size(bd, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_opa(bd, LV_OPA_80, 0);
    lv_obj_set_style_bg_color(bd, col(0x02040A), 0);
    lv_obj_add_flag(bd, LV_OBJ_FLAG_CLICKABLE);               // swallows touches from the background
    kp.backdrop = bd;
    // If the keypad is not closed by kp_close() (but something else deletes the top layer), it should not stay "open":
    // an open keypad shows every number field as "busy", and they would never be refreshed again.
    lv_obj_add_event_cb(bd, [](lv_event_t* e) {
        if (kp.backdrop == lv_event_get_target(e)) { kp.backdrop = nullptr; kp.open = false; }
    }, LV_EVENT_DELETE, nullptr);

    lv_obj_t* p = make_card(bd, 0, 0, 452, SY(300), SY(22));
    lv_obj_set_style_border_color(p, col(ACC), 0); lv_obj_set_style_border_opa(p, LV_OPA_40, 0);
    lv_obj_set_style_shadow_width(p, 36, 0); lv_obj_set_style_shadow_color(p, col(ACC), 0); lv_obj_set_style_shadow_opa(p, LV_OPA_20, 0);
    lv_obj_center(p); kp.panel = p;

    // left column: title, value, range, cancel
    lv_obj_t* t = make_label(p, spec.title ? spec.title : "Value", F16, MUTED);
    lv_obj_set_pos(t, 16, SY(14)); lv_obj_set_width(t, 150);
    lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);

    kp.valbox = make_card(p, 14, SY(44), 156, SY(76), SY(14));
    lv_obj_set_style_bg_color(kp.valbox, col(WELL), 0); lv_obj_set_style_bg_grad_color(kp.valbox, col(WELL), 0);
    lv_obj_set_style_border_width(kp.valbox, 2, 0); lv_obj_set_style_border_color(kp.valbox, col(ACC), 0); lv_obj_set_style_border_opa(kp.valbox, LV_OPA_COVER, 0);
    kp.val = make_label(kp.valbox, "", F32, TEXT);
    lv_obj_set_style_radius(kp.val, R(6), 0); lv_obj_set_style_bg_color(kp.val, col(ACC), 0); lv_obj_set_style_pad_hor(kp.val, 6, 0);
    lv_obj_align(kp.val, LV_ALIGN_RIGHT_MID, spec.unit && spec.unit[0] ? -34 : -10, 0);
    kp.unit = make_label(kp.valbox, spec.unit ? spec.unit : "", F16, MUTED);
    lv_obj_align(kp.unit, LV_ALIGN_RIGHT_MID, -10, 3);

    char h[64], lo[16], hi[16];
    fmt_value(lo, sizeof lo, spec.min, spec.decimals); fmt_value(hi, sizeof hi, spec.max, spec.decimals);
    snprintf(h, sizeof h, "Allowed range\n%s to %s %s", lo, hi, spec.unit ? spec.unit : "");
    kp.hint = make_label(p, h, F14, MUTED); lv_obj_set_pos(kp.hint, 16, SY(130)); lv_obj_set_width(kp.hint, 150);

    kp_button(p, 14, 236, 156, 50, "Cancel", 'X', CARD2, F16);

    // right side: 4×4 number keypad
    const int X0 = 182, Y0 = SY(14), W = 58, H = SY(64), G = 8;
    auto pos = [&](int c, int r, int cw, const char* tx, int key, uint32_t bg, const lv_font_t* f = F24) {
        return kp_button(p, X0 + c * (W + G), Y0 + r * (H + SY(G)), cw * W + (cw - 1) * G, H, tx, key, bg, f); };
    pos(0,0,1,"7",'7',CARD2); pos(1,0,1,"8",'8',CARD2); pos(2,0,1,"9",'9',CARD2); pos(3,0,1,LV_SYMBOL_BACKSPACE,'B',KEYX);
    pos(0,1,1,"4",'4',CARD2); pos(1,1,1,"5",'5',CARD2); pos(2,1,1,"6",'6',CARD2); pos(3,1,1,"CLR",'C',KEYX, F16);
    pos(0,2,1,"1",'1',CARD2); pos(1,2,1,"2",'2',CARD2); pos(2,2,1,"3",'3',CARD2);
    kp.btn_pm = pos(3,2,1,"+/-",'S',CARD2, F16);
    if (spec.decimals == 0) { pos(0,3,3,"0",'0',CARD2); kp.btn_dot = nullptr; }
    else { pos(0,3,2,"0",'0',CARD2); kp.btn_dot = pos(2,3,1,".",'.',CARD2); }
    lv_obj_t* ok = pos(3,3,1,LV_SYMBOL_OK,'K',KOK);
    lv_obj_set_style_border_color(ok, col(OK), 0); lv_obj_set_style_border_opa(ok, LV_OPA_COVER, 0);

    if (spec.min >= 0) lv_obj_set_style_opa(kp.btn_pm, LV_OPA_30, 0);
    kp_refresh();
    fade_in(p, 140);
}

void number_prompt(const NumSpec& spec, int32_t cur, void (*done)(bool, int32_t, void*), void* user) { keypad_open(spec, cur, done, user); }

// ═══ number field ════════════════════════════════════════════════════════════════
namespace {
struct NumState {
    NumSpec spec; int32_t v; NumCb cb; void* user;
    lv_obj_t *box, *minus, *plus, *mid, *lbl, *unit;
    lv_timer_t* rep = nullptr; int dir = 0; uint32_t t0 = 0, last = 0; int reps = 0; bool held = false;
};

void ns_render(NumState* s) {
    char b[24]; fmt_value(b, sizeof b, s->v, s->spec.decimals);
    set_text_if_changed(s->lbl, b);
}

void ns_apply(NumState* s, int32_t nv, bool fire) {
    if (nv < s->spec.min) nv = s->spec.min;
    if (nv > s->spec.max) nv = s->spec.max;
    if (nv == s->v) return;
    s->v = nv; ns_render(s);
    if (fire && s->cb) s->cb(nv, s->user);
}

// acceleration: after 10 repeats five times, after 30 ten times the step (adjusted to the range)
int32_t ns_step(NumState* s) {
    int mult = s->reps < 10 ? 1 : (s->reps < 30 ? 5 : 10);
    int32_t steps = (s->spec.max - s->spec.min) / (s->spec.step ? s->spec.step : 1);
    int maxm = steps / 20; if (maxm < 1) maxm = 1;
    if (mult > maxm) mult = maxm;
    return s->spec.step * mult;
}

void ns_rep_cb(lv_timer_t* t) {
    NumState* s = (NumState*)lv_timer_get_user_data(t);
    uint32_t now = lv_tick_get();
    if (now - s->t0 < 400) return;                       // the repeat starts after holding briefly
    uint32_t interval = s->reps < 10 ? 100 : 70;
    if (now - s->last < interval) return;
    s->last = now; s->reps++;
    ns_apply(s, s->v + s->dir * ns_step(s), true);
}

void ns_stop(NumState* s) {
    if (s->rep) { lv_timer_delete(s->rep); s->rep = nullptr; }
    s->dir = 0; s->held = false;
}

void ns_btn(lv_event_t* e) {
    NumState* s = (NumState*)lv_event_get_user_data(e);
    lv_obj_t* tgt = (lv_obj_t*)lv_event_get_target(e);
    lv_event_code_t c = lv_event_get_code(e);
    if (c == LV_EVENT_PRESSED) {
        s->dir = (tgt == s->plus) ? 1 : -1; s->reps = 0; s->t0 = s->last = lv_tick_get(); s->held = true;
        ns_apply(s, s->v + s->dir * s->spec.step, true);   // the first step happens immediately
        if (!s->rep) s->rep = lv_timer_create(ns_rep_cb, 20, s);
    } else if (c == LV_EVENT_RELEASED || c == LV_EVENT_PRESS_LOST) {
        ns_stop(s);
    }
}

void ns_kp_done(bool ok, int32_t v, void* user) {
    NumState* s = (NumState*)user;
    if (!lv_obj_is_valid(s->box)) return;
    if (ok) ns_apply(s, v, true);
}

void ns_mid(lv_event_t* e) {
    NumState* s = (NumState*)lv_event_get_user_data(e);
    keypad_open(s->spec, s->v, ns_kp_done, s);
}

void ns_delete(lv_event_t* e) {
    NumState* s = (NumState*)lv_event_get_user_data(e);
    ns_stop(s); reg_del(s->box); delete s;
}

lv_obj_t* round_btn(lv_obj_t* parent, int x, const char* sym, uint32_t bg) {
    lv_obj_t* b = lv_obj_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, 56, FIELD_H - SY(4)); lv_obj_set_pos(b, x, 0);
    lv_obj_remove_flag(b, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SCROLL_CHAIN));
    lv_obj_set_style_radius(b, R(22), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, col(bg), 0);
    lv_obj_set_style_bg_grad_color(b, col(bg), 0);
    make_pressable(b, ACC);
    lv_obj_t* l = make_label(b, sym, F20, TEXT); lv_obj_center(l);
    return b;
}

lv_obj_t* well(lv_obj_t* parent) {            // common frame of the sunken field
    lv_obj_t* box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, FIELD_W, FIELD_H);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(box, R(FIELD_H / 2), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(box, col(WELL), 0);
    lv_obj_set_style_border_width(box, 1, 0);
    lv_obj_set_style_border_color(box, col(LINE), 0);
    lv_obj_set_style_pad_all(box, 2, 0);
    return box;
}
} // namespace
lv_obj_t* well_create(lv_obj_t* parent) { return well(parent); }

lv_obj_t* num_field_create(lv_obj_t* parent, const NumSpec& spec, int32_t value, NumCb cb, void* user) {
    NumState* s = new NumState(); s->spec = spec; s->cb = cb; s->user = user;
    s->v = value < spec.min ? spec.min : (value > spec.max ? spec.max : value);
    lv_obj_t* box = well(parent); s->box = box;
    s->minus = round_btn(box, 0, LV_SYMBOL_MINUS, CARD2);
    s->plus  = round_btn(box, FIELD_W - 4 - 56, LV_SYMBOL_PLUS, KALT);
    s->mid = lv_obj_create(box); lv_obj_remove_style_all(s->mid);
    lv_obj_set_size(s->mid, FIELD_W - 4 - 2 * 60, FIELD_H - SY(4)); lv_obj_set_pos(s->mid, 60, 0);
    lv_obj_remove_flag(s->mid, LV_OBJ_FLAG_SCROLLABLE); lv_obj_add_flag(s->mid, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_flex_flow(s->mid, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s->mid, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(s->mid, 4, 0);
    s->lbl  = make_label(s->mid, "", F20, TEXT);
    s->unit = make_label(s->mid, spec.unit ? spec.unit : "", F14, MUTED);
    ns_render(s);
    for (lv_obj_t* b : { s->minus, s->plus }) {
        lv_obj_add_event_cb(b, ns_btn, LV_EVENT_PRESSED, s);
        lv_obj_add_event_cb(b, ns_btn, LV_EVENT_RELEASED, s);
        lv_obj_add_event_cb(b, ns_btn, LV_EVENT_PRESS_LOST, s);
    }
    lv_obj_add_event_cb(s->mid, ns_mid, LV_EVENT_CLICKED, s);
    lv_obj_add_event_cb(box, ns_delete, LV_EVENT_DELETE, s);
    for (lv_obj_t* b : { s->minus, s->plus, s->mid }) lv_obj_add_flag(b, NAV_NOFOCUS);   // with the buttons/encoder the whole field is a single element
    lv_obj_add_flag(box, NAV_IS_NUM);
    lv_obj_set_user_data(box, s);
    reg_add(box, spec.title);
    return box;
}
void    num_field_set(lv_obj_t* f, int32_t v) { NumState* s = (NumState*)lv_obj_get_user_data(f); if (v < s->spec.min) v = s->spec.min; if (v > s->spec.max) v = s->spec.max; s->v = v; ns_render(s); }
int32_t num_field_get(lv_obj_t* f) { return ((NumState*)lv_obj_get_user_data(f))->v; }
void    num_field_nudge(lv_obj_t* f, int dir, int mult) {
    NumState* s = (NumState*)lv_obj_get_user_data(f);
    int32_t steps = (s->spec.max - s->spec.min) / (s->spec.step ? s->spec.step : 1);
    int maxm = steps / 20; if (maxm < 1) maxm = 1;
    if (mult < 1) mult = 1; if (mult > maxm) mult = maxm;
    ns_apply(s, s->v + (dir < 0 ? -1 : 1) * mult * s->spec.step, true);
}
void    num_field_keypad(lv_obj_t* f) { NumState* s = (NumState*)lv_obj_get_user_data(f); keypad_open(s->spec, s->v, ns_kp_done, s); }
bool    num_field_busy(lv_obj_t* f) { NumState* s = (NumState*)lv_obj_get_user_data(f); return s->held || kp.open; }

// ═══ picker (enum) ═════════════════════════════════════════════════════════
namespace {
struct ChState {
    const char* title; const char* const* opts; int n; int cur; ChoiceCb cb; void* user;
    lv_obj_t *box, *lbl;
};
struct Sheet { bool open = false; lv_obj_t* backdrop = nullptr; ChState* st = nullptr; lv_obj_t* list = nullptr; } sheet;

void cs_render(ChState* s) { if (s->lbl) set_text_if_changed(s->lbl, s->opts[s->cur]); }
void cs_apply(ChState* s, int idx, bool fire) {
    if (idx < 0) idx = s->n - 1; if (idx >= s->n) idx = 0;      // wraps around
    if (idx == s->cur) return;
    s->cur = idx; cs_render(s); if (fire && s->cb) s->cb(idx, s->user);
}
void cs_arrow(lv_event_t* e) {
    ChState* s = (ChState*)lv_event_get_user_data(e);
    lv_obj_t* t = (lv_obj_t*)lv_event_get_target(e);
    cs_apply(s, s->cur + (lv_obj_get_x(t) < 20 ? -1 : 1), true);
}
void sheet_pick(lv_event_t* e) {
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    ChState* s = sheet.st; sheet.open = false;
    lv_obj_delete_async(sheet.backdrop); sheet.backdrop = nullptr;
    if (s && (!s->box || lv_obj_is_valid(s->box))) cs_apply(s, idx, true);
}
void sheet_cancel(lv_event_t*) { if (!sheet.open) return; sheet.open = false; lv_obj_delete_async(sheet.backdrop); sheet.backdrop = nullptr; }
void cs_open_state(ChState* s) {
    if (sheet.open) return;
    sheet.open = true; sheet.st = s;
    lv_obj_t* bd = lv_obj_create(lv_layer_top()); lv_obj_remove_style_all(bd);
    lv_obj_set_size(bd, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_opa(bd, LV_OPA_80, 0); lv_obj_set_style_bg_color(bd, col(0x02040A), 0);
    lv_obj_add_flag(bd, LV_OBJ_FLAG_CLICKABLE); lv_obj_add_event_cb(bd, sheet_cancel, LV_EVENT_CLICKED, nullptr);
    sheet.backdrop = bd;
    int itemH = SY(58), maxVis = FORM_SHEET_ROWS, vis = s->n < maxVis ? s->n : maxVis;
    const int top = SY(48), pitch = itemH + SY(8);
    int h = top + vis * pitch + 6;
    lv_obj_t* p = make_card(bd, 0, 0, 340, h, SY(22));
    lv_obj_set_style_border_color(p, col(ACC), 0); lv_obj_set_style_border_opa(p, LV_OPA_40, 0);
    lv_obj_center(p);
    lv_obj_t* t = make_label(p, s->title ? s->title : "Select", F16, MUTED); lv_obj_set_pos(t, 20, SY(16));
    if (s->n > vis) { char hb[24]; snprintf(hb, sizeof hb, "%d options  " LV_SYMBOL_DOWN, s->n); lv_obj_t* hl = make_label(p, hb, F14, ACC); lv_obj_align(hl, LV_ALIGN_TOP_RIGHT, -20, SY(18)); }   // there are more items to scroll to
    lv_obj_t* list = lv_obj_create(p); lv_obj_remove_style_all(list);
    lv_obj_set_pos(list, 10, SY(48)); lv_obj_set_size(list, 320, vis * pitch);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN); lv_obj_set_style_pad_row(list, SY(8), 0);
    scroll_style(list);
    sheet.list = list;
    for (int i = 0; i < s->n; i++) {
        bool cur = i == s->cur;
        lv_obj_t* b = lv_obj_create(list); lv_obj_remove_style_all(b);
        lv_obj_set_size(b, 308, itemH); lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(b, LV_OBJ_FLAG_SCROLL_CHAIN);
        lv_obj_set_style_radius(b, R(14), 0);
        lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(b, col(cur ? SEL : CARD2), 0); lv_obj_set_style_bg_grad_color(b, col(cur ? SEL : CARD2), 0);
        lv_obj_set_style_border_width(b, cur ? 2 : 1, 0); lv_obj_set_style_border_color(b, col(cur ? ACC : LINE), 0);
        make_pressable(b, ACC2);
        lv_obj_t* l = make_label(b, s->opts[i], F20, TEXT); lv_obj_align(l, LV_ALIGN_LEFT_MID, 18, 0);
        if (cur) { lv_obj_t* ck = make_label(b, LV_SYMBOL_OK, F20, ACC); lv_obj_align(ck, LV_ALIGN_RIGHT_MID, -16, 0); }
        lv_obj_add_event_cb(b, sheet_pick, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    }
    fade_in(p, 140);
}
void cs_open(lv_event_t* e) { cs_open_state((ChState*)lv_event_get_user_data(e)); }
ChState adhoc{};
void cs_delete(lv_event_t* e) { ChState* s = (ChState*)lv_event_get_user_data(e); reg_del(s->box); delete s; }
} // namespace

lv_obj_t* choice_field_create(lv_obj_t* parent, const char* title, const char* const* opts, int n, int cur, ChoiceCb cb, void* user) {
    // A single drop-down field: a tap opens a list sliding up, from which the wanted value can be chosen directly
    // (no stepping with arrows, so e.g. changing Input device does not restart at the modes in between either).
    ChState* s = new ChState{ title, opts, n, cur, cb, user, nullptr, nullptr };
    lv_obj_t* box = well(parent); s->box = box;
    lv_obj_add_flag(box, LV_OBJ_FLAG_CLICKABLE); make_pressable(box, ACC2);
    s->lbl = make_label(box, "", F14, TEXT);
    lv_label_set_long_mode(s->lbl, LV_LABEL_LONG_DOT); lv_obj_set_width(s->lbl, FIELD_W - 4 - 56);
    lv_obj_set_style_text_align(s->lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s->lbl, LV_ALIGN_LEFT_MID, 12, 0);
    lv_obj_t* ch = make_label(box, LV_SYMBOL_DOWN, F14, ACC); lv_obj_align(ch, LV_ALIGN_RIGHT_MID, -14, 0);
    cs_render(s);
    lv_obj_add_event_cb(box, cs_open, LV_EVENT_CLICKED, s);
    lv_obj_add_event_cb(box, cs_delete, LV_EVENT_DELETE, s);
    lv_obj_set_user_data(box, s);
    reg_add(box, title);
    return box;
}
void choice_sheet_open(const char* title, const char* const* opts, int n, int cur, ChoiceCb cb, void* user) {
    if (sheet.open) return;
    adhoc = ChState{ title, opts, n, cur, cb, user, nullptr, nullptr };   // box == nullptr: no field, only the list
    cs_open_state(&adhoc);
}
lv_obj_t* choice_dbg_item(int i) { return (sheet.open && sheet.list && lv_obj_is_valid(sheet.list)) ? lv_obj_get_child(sheet.list, i) : nullptr; }
int choice_dbg_cur(lv_obj_t* f) { ChState* s = (ChState*)lv_obj_get_user_data(f); return s ? s->cur : -1; }
int choice_dbg_count(lv_obj_t* f) { ChState* s = (ChState*)lv_obj_get_user_data(f); return s ? s->n : 0; }
bool choice_dbg_is(lv_obj_t* f) {
    if (!f || lv_obj_get_child_count(f) != 2) return false;
    lv_obj_t* c = lv_obj_get_child(f, 1);
    return lv_obj_check_type(c, &lv_label_class) && strcmp(lv_label_get_text(c), LV_SYMBOL_DOWN) == 0;
}
void choice_field_set(lv_obj_t* f, int idx) { ChState* s = (ChState*)lv_obj_get_user_data(f); if (idx >= 0 && idx < s->n) { s->cur = idx; cs_render(s); } }
bool choice_field_busy(lv_obj_t* f) { (void)f; return sheet.open; }

// ═══ switch ════════════════════════════════════════════════════════════════
namespace { struct SwState { SwitchCb cb; void* user; }; 
void sw_ev(lv_event_t* e) { SwState* s = (SwState*)lv_event_get_user_data(e); if (s->cb) s->cb(lv_obj_has_state((lv_obj_t*)lv_event_get_target(e), LV_STATE_CHECKED), s->user); }
void sw_del(lv_event_t* e) { delete (SwState*)lv_event_get_user_data(e); } }

lv_obj_t* switch_create(lv_obj_t* parent, bool on, SwitchCb cb, void* user) {
    lv_obj_t* sw = lv_switch_create(parent);
    lv_obj_set_size(sw, SY(76), SY(40));
    lv_obj_set_style_bg_color(sw, col(WELL), 0);
    lv_obj_set_style_border_width(sw, 1, 0); lv_obj_set_style_border_color(sw, col(LINE), 0);
    lv_obj_set_style_bg_color(sw, col(KOK), LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(sw, col(SWKNOB), LV_PART_KNOB);
    lv_obj_set_style_bg_color(sw, col(OK), LV_PART_KNOB | LV_STATE_CHECKED);
    lv_obj_set_style_pad_all(sw, -4, LV_PART_KNOB);   // negative: the knob stays INSIDE the track (a positive one would enlarge it)
    if (on) lv_obj_add_state(sw, LV_STATE_CHECKED);
    SwState* s = new SwState{ cb, user };
    lv_obj_add_event_cb(sw, sw_ev, LV_EVENT_VALUE_CHANGED, s);
    lv_obj_add_event_cb(sw, sw_del, LV_EVENT_DELETE, s);
    return sw;
}
void switch_set(lv_obj_t* sw, bool on) {
    if (on) lv_obj_add_state(sw, LV_STATE_CHECKED); else lv_obj_remove_state(sw, LV_STATE_CHECKED);
}

// ═══ common page elements ══════════════════════════════════════════════════════
static void card_bar_draw(lv_event_t* e) {
    lv_layer_t* layer = lv_event_get_layer(e); lv_obj_t* o = lv_event_get_target_obj(e);
    lv_area_t a; lv_obj_get_coords(o, &a); a.x2 = a.x1 + 3;
    lv_draw_rect_dsc_t d; lv_draw_rect_dsc_init(&d); d.bg_color = col(ACC); d.bg_opa = LV_OPA_COVER;
    lv_draw_rect(layer, &d, &a);
}
static void upcase(char* d, size_t n, const char* s) {
    size_t i = 0;
    for (; s && s[i] && i + 1 < n; i++) { char c = s[i]; d[i] = (c >= 'a' && c <= 'z') ? (char)(c - 32) : c; }
    d[i] = 0;
}
void set_title(lv_obj_t* lbl, const char* txt) { char b[128]; upcase(b, sizeof b, txt); fx_title(lbl, b); }   // "decoded" on a change
lv_obj_t* make_title(lv_obj_t* parent, const char* txt, const lv_font_t* f, uint32_t color) { char b[128]; upcase(b, sizeof b, txt); return make_label(parent, b, f, color); }

lv_obj_t* row_card(lv_obj_t* list, const char* title, const char* hint, lv_obj_t** hintOut) {
    lv_obj_t* r = make_card(list, 0, 0, 464, SY(64), SY(16));
    if (g_cardBar) lv_obj_add_event_cb(r, card_bar_draw, LV_EVENT_DRAW_POST, nullptr);   // accent bar on the left edge of the card (no extra child object, the indexing of the rows does not change)
    lv_obj_t* t = make_title(r, title, F16, TEXT);
    lv_obj_align(t, LV_ALIGN_LEFT_MID, 18, hint ? -SY(10) : 0);
    if (hint) {
        lv_obj_t* h = make_label(r, hint, F12, MUTED);
        lv_label_set_long_mode(h, LV_LABEL_LONG_DOT); lv_obj_set_size(h, 196, LH(16));   // fixed height: a long text ends in "..." and does not wrap
        lv_obj_align(h, LV_ALIGN_LEFT_MID, 18, SY(12));
        if (hintOut) *hintOut = h;
    }
    return r;
}
// Scrollable list: there is momentum (throwing), but no elastic overscroll: the list stops at its start and at its
// bottom and does not bounce back. A thin scroll bar at the side shows where we are (visible only if there is something to scroll).
void scroll_style(lv_obj_t* l) {
    lv_obj_remove_flag(l, LV_OBJ_FLAG_SCROLL_ELASTIC);
    lv_obj_add_flag(l, LV_OBJ_FLAG_SCROLL_MOMENTUM);
    lv_obj_set_scrollbar_mode(l, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_width(l, 5, LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(l, R(3), LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(l, col(ACC), LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(l, LV_OPA_60, LV_PART_SCROLLBAR);
    lv_obj_set_style_pad_right(l, 2, LV_PART_SCROLLBAR);
}
lv_obj_t* make_list(lv_obj_t* parent, int y, int h) {
    lv_obj_t* l = lv_obj_create(parent); lv_obj_remove_style_all(l);
    lv_obj_set_pos(l, 0, y); lv_obj_set_size(l, SCR_W, h);
    lv_obj_set_flex_flow(l, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_hor(l, 8, 0); lv_obj_set_style_pad_ver(l, SY(8), 0); lv_obj_set_style_pad_row(l, SY(8), 0);
    scroll_style(l);
    lv_obj_set_scroll_dir(l, LV_DIR_VER);
    return l;
}
lv_obj_t* pill_button(lv_obj_t* parent, const char* text, int w, uint32_t accent, int h) {
    lv_obj_t* b = make_card(parent, 0, 0, w, h, h / 2); make_pressable(b, accent ? accent : ACC2);
    bool solid = g_solidBtn && accent;
    if (solid) {                                            // solid button with dark text (square/neon themes)
        uint32_t prs = accent == BAD ? 0x7A2A36 : (accent == WARN ? 0x8A6A1C : ACC2);
        lv_obj_set_style_bg_color(b, col(accent), 0); lv_obj_set_style_bg_grad_color(b, col(accent), 0);
        lv_obj_set_style_border_width(b, 0, 0);
        lv_obj_set_style_bg_color(b, col(prs), LV_STATE_PRESSED); lv_obj_set_style_bg_grad_color(b, col(prs), LV_STATE_PRESSED);
    } else if (accent) {
        uint32_t top = accent == BAD ? 0x4A1E27 : (accent == WARN ? 0x4A3A12 : KALT);
        uint32_t bot = accent == BAD ? 0x34151C : (accent == WARN ? 0x33280C : 0x0F3342);
        uint32_t prs = accent == BAD ? 0x7A2A36 : (accent == WARN ? 0x7A5F1C : 0x1D6E8A);
        lv_obj_set_style_bg_color(b, col(top), 0); lv_obj_set_style_bg_grad_color(b, col(bot), 0);
        lv_obj_set_style_border_color(b, col(accent), 0); lv_obj_set_style_border_opa(b, LV_OPA_70, 0);
        lv_obj_set_style_bg_color(b, col(prs), LV_STATE_PRESSED); lv_obj_set_style_bg_grad_color(b, col(prs), LV_STATE_PRESSED);
    }
    lv_obj_t* l = make_title(b, text, F16, solid ? (accent == BAD ? 0xFFFFFF : BTX) : TEXT); lv_obj_center(l);
    return b;
}
lv_obj_t* back_button(lv_obj_t* parent) {
    lv_obj_t* b = make_card(parent, 8, SY(6), 104, SY(38), SY(19)); make_pressable(b, ACC2); lv_obj_add_flag(b, NAV_IS_BACK);
    lv_obj_t* l = make_title(b, LV_SYMBOL_LEFT "  Back", F16, TEXT); lv_obj_center(l);
    return b;
}
void row_right(lv_obj_t* f, int dx) { lv_obj_align(f, LV_ALIGN_RIGHT_MID, dx, 0); }

// ═══ confirmation window ════════════════════════════════════════════════════════
namespace {
struct Dlg {
    bool open = false, hold = false, holding = false; uint32_t t0 = 0;
    lv_obj_t *backdrop = nullptr, *okBtn = nullptr, *cancelBtn = nullptr, *fill = nullptr, *okLbl = nullptr;
    lv_timer_t* tm = nullptr; DialogCb cb = nullptr; void* user = nullptr; uint32_t color = ACC;
} dlg;
constexpr uint32_t HOLD_MS = 650;
constexpr int OKW = 170;

void dlg_close(bool ok) {
    if (!dlg.open) return;
    dlg.open = false; dlg.holding = false;
    if (dlg.tm) { lv_timer_delete(dlg.tm); dlg.tm = nullptr; }
    lv_obj_delete_async(dlg.backdrop); dlg.backdrop = nullptr; dlg.okBtn = dlg.cancelBtn = dlg.fill = nullptr;
    DialogCb cb = dlg.cb; void* u = dlg.user; dlg.cb = nullptr;
    if (cb) cb(ok, u);
}
void dlg_tick(lv_timer_t*) {
    if (!dlg.holding || !dlg.fill) return;
    uint32_t el = lv_tick_get() - dlg.t0; int w = el >= HOLD_MS ? OKW : (int)(el * OKW / HOLD_MS);
    lv_obj_set_width(dlg.fill, w < 1 ? 1 : w);
    if (el >= HOLD_MS) dlg_close(true);
}
void dlg_ok_ev(lv_event_t* e) {
    lv_event_code_t c = lv_event_get_code(e);
    if (!dlg.open) return;
    if (!dlg.hold) { if (c == LV_EVENT_CLICKED) dlg_close(true); return; }
    if (c == LV_EVENT_PRESSED) { dlg.holding = true; dlg.t0 = lv_tick_get(); }
    else if (c == LV_EVENT_RELEASED || c == LV_EVENT_PRESS_LOST) {
        dlg.holding = false; if (dlg.fill) lv_obj_set_width(dlg.fill, 1);
    }
}
void dlg_cancel_ev(lv_event_t*) { dlg_close(false); }
} // namespace

void dialog_confirm(const char* title, const char* msg, const char* okLabel, uint32_t okColor, bool hold, DialogCb cb, void* user) {
    if (dlg.open) return;
    dlg = Dlg{}; dlg.open = true; dlg.hold = hold; dlg.cb = cb; dlg.user = user; dlg.color = okColor;
    lv_obj_t* bd = lv_obj_create(lv_layer_top()); lv_obj_remove_style_all(bd);
    lv_obj_set_size(bd, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_opa(bd, LV_OPA_80, 0); lv_obj_set_style_bg_color(bd, col(0x02040A), 0);
    lv_obj_add_flag(bd, LV_OBJ_FLAG_CLICKABLE); dlg.backdrop = bd;
    lv_obj_t* p = make_card(bd, 0, 0, 380, SY(214), SY(24));
    lv_obj_set_style_border_color(p, col(okColor), 0); lv_obj_set_style_border_opa(p, LV_OPA_50, 0);
    lv_obj_set_style_shadow_width(p, 36, 0); lv_obj_set_style_shadow_color(p, col(okColor), 0); lv_obj_set_style_shadow_opa(p, LV_OPA_20, 0);
    lv_obj_center(p);
    lv_obj_t* t = make_title(p, title, F20, TEXT); lv_obj_set_pos(t, 24, SY(18));
    lv_obj_t* m = make_label(p, msg, F14, MUTED); lv_obj_set_width(m, 332); lv_obj_set_pos(m, 24, SY(54));
    lv_label_set_long_mode(m, LV_LABEL_LONG_WRAP);
    // buttons
    dlg.cancelBtn = pill_button(p, "Cancel", 130, 0, SY(48)); lv_obj_set_pos(dlg.cancelBtn, 24, SY(214) - SY(48) - SY(18));
    lv_obj_add_event_cb(dlg.cancelBtn, dlg_cancel_ev, LV_EVENT_CLICKED, nullptr); lv_obj_add_flag(dlg.cancelBtn, NAV_IS_BACK);
    lv_obj_t* ok = pill_button(p, okLabel, OKW, okColor, SY(48)); lv_obj_set_pos(ok, 380 - 24 - OKW - 2, SY(214) - SY(48) - SY(18));
    lv_obj_add_flag(ok, LV_OBJ_FLAG_OVERFLOW_VISIBLE); lv_obj_set_style_clip_corner(ok, true, 0);
    dlg.okBtn = ok;
    if (hold) {
        lv_obj_t* f = make_plain(ok, 0, 0, 1, SY(48)); lv_obj_set_style_radius(f, R(24), 0);
        lv_obj_set_style_bg_opa(f, LV_OPA_50, 0); lv_obj_set_style_bg_color(f, col(okColor), 0);
        lv_obj_remove_flag(f, LV_OBJ_FLAG_CLICKABLE); lv_obj_move_background(f); dlg.fill = f;
        lv_obj_t* hint = make_label(p, "Hold the button to confirm", F12, DIM); lv_obj_set_pos(hint, 24, SY(214) - SY(48) - SY(18) - SY(22));
        dlg.tm = lv_timer_create(dlg_tick, 20, nullptr);
    }
    lv_obj_add_event_cb(ok, dlg_ok_ev, LV_EVENT_ALL, nullptr);
    fade_in(p, 140);
}
bool dialog_is_open() { return dlg.open; }
lv_obj_t* dbg_dialog_ok() { return dlg.okBtn; }
lv_obj_t* dbg_dialog_cancel() { return dlg.cancelBtn; }

} // namespace ui
