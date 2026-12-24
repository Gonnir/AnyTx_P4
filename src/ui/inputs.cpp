#include "inputs.h"
#include "srcpick.h"
#include "learn.h"
#include "textkb.h"
#include "fx.h"
#include "theme.h"
#include "widgets.h"
#include <stdio.h>
#include <string.h>

namespace ui {

namespace {
const NumSpec S_W = { -100, 100, 1, 0, "%", "Input weight" };
const NumSpec S_O = { -100, 100, 1, 0, "%", "Input offset" };
const char* const TRIM_N[] = { "Off", "T1", "T2", "T3", "T4", "T5", "T6", "T7", "T8" };

struct Ctx {
    Model* m = nullptr; LinkClient* link = nullptr; void (*onBack)() = nullptr;
    lv_obj_t *page = nullptr, *back = nullptr, *title = nullptr;
    lv_obj_t *list = nullptr, *row[NUM_INPUTS] = {}, *hint[NUM_INPUTS] = {}, *val[NUM_INPUTS] = {};
    lv_obj_t *inp = nullptr, *name = nullptr, *add = nullptr, *lineRow[EXPO_MAX] = {}, *lineHint[EXPO_MAX] = {};
    int lineIdx[EXPO_MAX] = {}, nLines = 0;
    lv_obj_t *edit = nullptr, *src = nullptr, *w = nullptr, *o = nullptr, *cv = nullptr, *sw = nullptr, *swInv = nullptr, *trim = nullptr, *state = nullptr;
    lv_obj_t *learnNew = nullptr, *learnSrc = nullptr, *learnSw = nullptr;
    int sel = -1;          // the input (level 1)
    int line = -1;         // array index of the line (level 2)
    bool open = false; uint32_t sig = 0;
} c;
void vis(lv_obj_t* o, bool show) { if (show) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }
void note(lv_obj_t* list, const char* t) {
    lv_obj_t* n = make_label(list, t, F14, MUTED);
    lv_obj_set_width(n, 452); lv_label_set_long_mode(n, LV_LABEL_LONG_WRAP); lv_obj_set_style_pad_left(n, 6, 0);
}

template <typename F> void mut(F f) {
    if (c.line < 0) return;
    WireExpo e = c.m->expo[c.line]; f(e);
    if (e.sw_type == LSO_NONE) { e.sw_idx = 0; e.flags &= (uint8_t)~EXPO_SW_INV; }
    if (expo_valid(e)) c.link->setExpo((uint8_t)c.line, e);
}
uint32_t line_sig(const WireExpo& e) { return (uint32_t)e.src_type | ((uint32_t)e.sw_type << 8) | ((uint32_t)e.curve.type << 16) |
                                              ((uint32_t)(e.curve.type == CURVE_CUSTOM || e.curve.type == CURVE_FUNC || e.curve.value == 0) << 20) |
                                              ((uint32_t)gv_ref(e.weight) << 21) | ((uint32_t)gv_ref(e.offset) << 22); }
uint32_t input_sig(int in) {
    uint32_t h = 2166136261u;
    for (int k = 0; k < EXPO_MAX; k++) { const WireExpo& e = c.m->expo[k]; if (e.src_type == LSO_NONE || e.chn != in) continue;
        const uint8_t* p = (const uint8_t*)&e; for (size_t j = 0; j < sizeof e; j++) h = (h ^ p[j]) * 16777619u; h = (h ^ (uint32_t)k) * 16777619u; }
    for (int j = 0; j < IO_NAME; j++) h = (h ^ (uint8_t)c.m->in_name[in].name[j]) * 16777619u;
    return h;
}

void build_input(); void build_edit();
void set_level(int lvl, int dir) {
    vis(c.list, lvl == 0); vis(c.inp, lvl == 1); vis(c.edit, lvl == 2);
    char t[40], nm[16];
    if (lvl == 0) snprintf(t, sizeof t, "Inputs");
    else if (lvl == 1) snprintf(t, sizeof t, "Input %s", c.m->inputName((uint8_t)c.sel, nm, sizeof nm));
    else snprintf(t, sizeof t, "%s  line", c.m->inputName((uint8_t)c.sel, nm, sizeof nm));
    set_title(c.title, t);
    if (lvl == 1) { build_input(); lv_obj_scroll_to_y(c.inp, 0, LV_ANIM_OFF); }
    if (lvl == 2) { build_edit(); lv_obj_scroll_to_y(c.edit, 0, LV_ANIM_OFF); }
    else { lv_obj_clean(c.edit); c.src = c.w = c.o = c.cv = c.sw = c.swInv = c.trim = c.state = c.learnSrc = c.learnSw = nullptr; }
    fx_reveal(lvl == 0 ? c.list : lvl == 1 ? c.inp : c.edit, dir > 0 ? FX_FWD : FX_BACK);
    inputs_refresh();
}
int level() { return c.line >= 0 ? 2 : c.sel >= 0 ? 1 : 0; }
void back_click(lv_event_t*) {
    if (c.line >= 0) { c.line = -1; set_level(1, -1); return; }
    if (c.sel >= 0) { c.sel = -1; set_level(0, -1); return; }
    inputs_close(); if (c.onBack) c.onBack();
}

// Swapping with the neighbouring line of the input
void move_line(int dir) {
    int k = c.line, j = k + dir;
    while (j >= 0 && j < EXPO_MAX && !(c.m->expo[j].src_type != LSO_NONE && c.m->expo[j].chn == c.sel)) j += dir;
    if (j < 0 || j >= EXPO_MAX) return;
    WireExpo a = c.m->expo[k], b = c.m->expo[j];
    c.link->setExpo((uint8_t)k, b); c.link->setExpo((uint8_t)j, a);
    c.line = j; build_edit();
}

// ── Learn: the moved stick or the pressed button becomes the source / switch (the codes of TeachResult are LsOp codes) ──
WireExpo new_line() {
    WireExpo e{}; e.chn = (uint8_t)c.sel; e.src_type = LSO_AXIS; e.src_idx = (uint8_t)(c.sel < 16 ? c.sel : 0); e.weight = 100; e.curve = { CURVE_EXPO, 0 };
    if (c.sel < 4) e.trim = (uint8_t)(c.sel + 1);
    return e;
}
void insert_line(const WireExpo& e) {
    int k = expo_insert(*c.m, *c.link, c.sel, e);
    if (k < 0) { toast("All 64 input lines are in use", WARN); return; }
    c.line = k; set_level(2, 1);
}
void learned_new(bool ok, const TeachResult& r, void*) {
    if (!ok || !c.open || level() != 1) return;
    WireExpo e = new_line(); e.src_type = r.type; e.src_idx = r.index;
    if (r.type != LSO_AXIS && r.type != LSO_PAXIS) e.trim = 0;                                       // a switch is not trimmed
    else for (const auto& k : c.m->ctl) if (k.type == r.type && k.idx == r.index && k.trim) e.trim = k.trim;   // the control's own trim, if it was taught
    insert_line(e);
}
void learned_src(bool ok, const TeachResult& r, void*) {
    if (!ok || !c.open || level() != 2) return;
    mut([&](WireExpo& x) { x.src_type = r.type; x.src_idx = r.index; }); inputs_refresh();
}
void learned_sw(bool ok, const TeachResult& r, void*) {
    if (!ok || !c.open || level() != 2) return;
    mut([&](WireExpo& x) { x.sw_type = r.type; x.sw_idx = r.index; }); inputs_refresh();
}
void learn_open(const char* what, TeachKind kind, LearnCb cb) {
    char t[48], nm[16]; snprintf(t, sizeof t, "Learn  -  %s %s", c.m->inputName((uint8_t)c.sel, nm, sizeof nm), what);
    learn_start(t, kind, cb, nullptr, true);
}
lv_obj_t* learn_row(const char* title, const char* hint, lv_event_cb_t click) {
    lv_obj_t* r = row_card(c.edit, title, hint); lv_obj_set_style_bg_color(r, col(SUBROW), 0);
    lv_obj_t* b = pill_button(r, LV_SYMBOL_PLAY "  Learn", 132, ACC); row_right(b);
    lv_obj_add_event_cb(b, click, LV_EVENT_CLICKED, nullptr);
    return b;
}

void build_input() {
    lv_obj_clean(c.inp); c.nLines = 0; c.add = c.name = c.learnNew = nullptr;
    c.sig = input_sig(c.sel);
    char nm[16];
    lv_obj_t* r = row_card(c.inp, "Name", "Shown in mixes and widgets");
    c.name = pill_button(r, c.m->inputName((uint8_t)c.sel, nm, sizeof nm), 160); row_right(c.name);
    lv_obj_add_event_cb(c.name, [](lv_event_t*) {
        char cur[IO_NAME + 1]; io_name(c.m->in_name[c.sel].name, IO_NAME, cur, sizeof cur);
        textkb_open_ex("Input name", cur, IO_NAME, TK_FULL, [](bool ok, const char* t, void*) {
            if (!ok || c.sel < 0) return; WireName w{}; io_set_name(w.name, IO_NAME, t); c.link->setInputName((uint8_t)c.sel, w); }, nullptr);
    }, LV_EVENT_CLICKED, nullptr);
    int n = 0;
    for (int k = 0; k < EXPO_MAX; k++) {
        const WireExpo& e = c.m->expo[k];
        if (e.src_type == LSO_NONE || e.chn != c.sel) continue;
        char t[20], h[96]; snprintf(t, sizeof t, "Line %d", n + 1);
        lv_obj_t* lr = row_card(c.inp, t, expo_text(e, h, sizeof h), &c.lineHint[n]);
        lv_obj_set_width(c.lineHint[n], 380); lv_label_set_long_mode(c.lineHint[n], LV_LABEL_LONG_DOT);
        lv_obj_t* ch = make_label(lr, LV_SYMBOL_RIGHT, F16, DIM); lv_obj_align(ch, LV_ALIGN_RIGHT_MID, -16, 0);
        make_pressable(lr, SEL);
        lv_obj_add_event_cb(lr, [](lv_event_t* ev) { c.line = (int)(intptr_t)lv_event_get_user_data(ev); set_level(2, 1); }, LV_EVENT_CLICKED, (void*)(intptr_t)k);
        c.lineRow[n] = lr; c.lineIdx[n] = k; n++;
    }
    c.nLines = n;
    r = row_card(c.inp, "Add a line", n ? "Used when the lines above are off" : "Pick what drives this input");
    c.add = pill_button(r, LV_SYMBOL_PLUS "  Add", 100, ACC); row_right(c.add);
    c.learnNew = pill_button(r, LV_SYMBOL_PLAY "  Learn", 112, ACC); row_right(c.learnNew, -122);
    lv_obj_add_event_cb(c.learnNew, [](lv_event_t*) { learn_open("source", TEACH_ANY, learned_new); }, LV_EVENT_CLICKED, nullptr);
    lv_obj_add_event_cb(c.add, [](lv_event_t*) { insert_line(new_line()); }, LV_EVENT_CLICKED, nullptr);
    note(c.inp, "The first line whose switch is on gives the input its value (for example a high and a low rate on "
                "two lines, the first one with a switch). A line without a switch is always on.");
}

void build_edit() {
    const WireExpo& e = c.m->expo[c.line];
    c.sig = line_sig(e);
    lv_obj_clean(c.edit);
    c.src = c.w = c.o = c.cv = c.sw = c.swInv = c.trim = c.state = c.learnSrc = c.learnSw = nullptr;
    lv_obj_t* r = row_card(c.edit, "Source", "Stick, pot, switch, trim, GV", &c.state);
    c.src = src_field_create(r, "Input source", SRCK_EXPO, nullptr, e.src_type, e.src_idx,
        [](uint8_t t, uint8_t i, void*) { mut([&](WireExpo& x) { x.src_type = t; x.src_idx = i; }); }, nullptr);
    row_right(c.src);
    c.learnSrc = learn_row("Learn source", "Move it or press it", [](lv_event_t*) { learn_open("source", TEACH_ANY, learned_src); });
    WvalRows wr = wval_rows(c.edit, "Weight", "Negative = reversed", S_W, e.weight, [](int32_t v, void*) { mut([&](WireExpo& x) { x.weight = (int16_t)v; }); }, nullptr);
    c.w = wr.num;
    wr = wval_rows(c.edit, "Offset", "Added after the weight", S_O, e.offset, [](int32_t v, void*) { mut([&](WireExpo& x) { x.offset = (int16_t)v; }); }, nullptr);
    c.o = wr.num;
    CurveRows cr = curve_rows(c.edit, "Applied to the source", e.curve, [](WireCurveRef v, void*) { mut([&](WireExpo& x) { x.curve = v; }); }, nullptr);
    c.cv = cr.val;
    r = row_card(c.edit, "Switch", "This line is used while it is on");
    c.sw = src_field_create(r, "Input switch", SRCK_SWITCHES, "Always", e.sw_type, e.sw_idx,
        [](uint8_t t, uint8_t i, void*) { mut([&](WireExpo& x) { x.sw_type = t; x.sw_idx = i; }); }, nullptr);
    row_right(c.sw);
    c.learnSw = learn_row("Learn switch", "Press or flip it", [](lv_event_t*) { learn_open("switch", TEACH_BUTTON_ONLY, learned_sw); });
    if (e.sw_type != LSO_NONE) {
        r = row_card(c.edit, "Invert switch", "On = while it is NOT active"); lv_obj_set_style_bg_color(r, col(SUBROW), 0);
        c.swInv = switch_create(r, (e.flags & EXPO_SW_INV) != 0, [](bool on, void*) {
            mut([&](WireExpo& x) { if (on) x.flags |= EXPO_SW_INV; else x.flags &= (uint8_t)~EXPO_SW_INV; }); }, nullptr);
        lv_obj_align(c.swInv, LV_ALIGN_RIGHT_MID, -14, 0);
    }
    r = row_card(c.edit, "Trim", "Added to this input");
    c.trim = choice_field_create(r, "Input trim", TRIM_N, 9, e.trim, [](int i, void*) { mut([&](WireExpo& x) { x.trim = (uint8_t)i; }); }, nullptr);
    row_right(c.trim);
    r = row_card(c.edit, "Order", "Earlier lines win");
    lv_obj_t* up = pill_button(r, LV_SYMBOL_UP, 64); lv_obj_align(up, LV_ALIGN_RIGHT_MID, -84, 0);
    lv_obj_t* dn = pill_button(r, LV_SYMBOL_DOWN, 64); row_right(dn);
    lv_obj_add_event_cb(up, [](lv_event_t*) { move_line(-1); }, LV_EVENT_CLICKED, nullptr);
    lv_obj_add_event_cb(dn, [](lv_event_t*) { move_line(1); }, LV_EVENT_CLICKED, nullptr);
    r = row_card(c.edit, "Delete", "Remove this line");
    lv_obj_t* b = pill_button(r, LV_SYMBOL_TRASH "  Delete", 132, BAD); row_right(b);
    lv_obj_add_event_cb(b, [](lv_event_t*) {
        if (c.line < 0) return;
        c.link->setExpo((uint8_t)c.line, WireExpo{}); toast("Input line deleted", WARN);
        c.line = -1; set_level(1, -1);
    }, LV_EVENT_CLICKED, nullptr);
}
} // namespace

const char* expo_text(const WireExpo& e, char* b, size_t n) {
    if (e.src_type == LSO_NONE) { snprintf(b, n, "Not used"); return b; }
    char s[28], w[12], cv[16]; src_name(e.src_type, e.src_idx, s, sizeof s); wval_text(e.weight, w, sizeof w);
    int k = snprintf(b, n, "%s  %s", s, w);
    if (e.offset && k < (int)n) { char o[12]; wval_text(e.offset, o, sizeof o); k += snprintf(b + k, n - k, " %s", o); }
    if (curveref_text(e.curve, cv, sizeof cv)[0] && k < (int)n) k += snprintf(b + k, n - k, "  %s", cv);
    if (e.trim && k < (int)n) k += snprintf(b + k, n - k, "  T%u", e.trim);
    if (e.sw_type != LSO_NONE && k < (int)n) { char t[28]; src_name(e.sw_type, e.sw_idx, t, sizeof t); snprintf(b + k, n - k, "  (%s%s)", (e.flags & EXPO_SW_INV) ? "!" : "", t); }
    return b;
}
int expo_count(const Model& m, int in) { int k = 0; for (const auto& e : m.expo) if (e.src_type != LSO_NONE && e.chn == in) k++; return k; }

int expo_insert(Model& m, LinkClient& link, int in, const WireExpo& e) {
    int last = -1;
    for (int k = 0; k < EXPO_MAX; k++) if (m.expo[k].src_type != LSO_NONE && m.expo[k].chn == in) last = k;
    if (last < 0) {                                 // its first line: to the first free place (the order of the other lines does not matter)
        for (int k = 0; k < EXPO_MAX; k++) if (m.expo[k].src_type == LSO_NONE) { link.setExpo((uint8_t)k, e); return k; }
        return -1;
    }
    int p = last + 1, j = -1;
    for (int k = p; k < EXPO_MAX; k++) if (m.expo[k].src_type == LSO_NONE) { j = k; break; }
    if (j >= 0) {                                    // lines p..j-1 one down, the new one to p
        for (int k = j; k > p; k--) link.setExpo((uint8_t)k, m.expo[k - 1]);
        link.setExpo((uint8_t)p, e); return p;
    }
    for (int k = p - 1; k >= 0; k--) if (m.expo[k].src_type == LSO_NONE) { j = k; break; }
    if (j < 0) return -1;
    for (int k = j; k < p - 1; k++) link.setExpo((uint8_t)k, m.expo[k + 1]);   // j+1..p-1 one up
    link.setExpo((uint8_t)(p - 1), e); return p - 1;
}

void inputs_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)()) {
    c.m = m; c.link = link; c.onBack = onBack;
    if (!parent) return;                            // only the references: the page is built when first opened (ui.cpp, need())
    c.page = make_plain(parent, 0, 0, SCR_W, CONTENT_H); lv_obj_add_flag(c.page, LV_OBJ_FLAG_HIDDEN);
    c.back = back_button(c.page); lv_obj_add_event_cb(c.back, back_click, LV_EVENT_CLICKED, nullptr);
    c.title = make_title(c.page, "Inputs", F20, TEXT); lv_obj_set_pos(c.title, 128, SY(12));
    c.list = make_list(c.page, HEAD_H, CONTENT_H - HEAD_H);
    for (int i = 0; i < NUM_INPUTS; i++) {
        char t[8]; snprintf(t, sizeof t, "I%d", i + 1);
        lv_obj_t* r = row_card(c.list, t, "", &c.hint[i]); c.row[i] = r;
        lv_obj_set_width(c.hint[i], 330); lv_label_set_long_mode(c.hint[i], LV_LABEL_LONG_DOT);
        c.val[i] = make_label(r, "", F16, MUTED); lv_obj_align(c.val[i], LV_ALIGN_RIGHT_MID, -44, 0);
        lv_obj_t* ch = make_label(r, LV_SYMBOL_RIGHT, F16, DIM); lv_obj_align(ch, LV_ALIGN_RIGHT_MID, -16, 0);
        make_pressable(r, SEL);
        lv_obj_add_event_cb(r, [](lv_event_t* e) { c.sel = (int)(intptr_t)lv_event_get_user_data(e); c.line = -1; set_level(1, 1); }, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    }
    note(c.list, "Inputs shape the sticks and switches (rates, expo, curves, trims) before the mixes use them. "
                 "Saved with the model.");
    c.inp = make_list(c.page, HEAD_H, CONTENT_H - HEAD_H); vis(c.inp, false);
    c.edit = make_list(c.page, HEAD_H, CONTENT_H - HEAD_H); vis(c.edit, false);
}

void inputs_refresh() {
    if (!c.open) return;
    char t[96], nm[16];
    int lvl = level();
    if (lvl == 0) {
        for (int i = 0; i < NUM_INPUTS; i++) {
            int n = expo_count(*c.m, i);
            const WireExpo* first = nullptr; for (const auto& e : c.m->expo) if (e.src_type != LSO_NONE && e.chn == i) { first = &e; break; }
            char h[96];
            if (!first) snprintf(h, sizeof h, "%s", c.m->in_name[i].name[0] ? c.m->inputName((uint8_t)i, nm, sizeof nm) : "Not used");
            else { char x[80]; snprintf(h, sizeof h, "%s: %s%s", c.m->inputName((uint8_t)i, nm, sizeof nm), expo_text(*first, x, sizeof x), n > 1 ? "  +" : ""); }
            set_text_if_changed(c.hint[i], h);
            lv_obj_set_style_text_color(c.hint[i], col(n ? TEXT : DIM), 0);
        }
        inputs_update();
        return;
    }
    if (lvl == 1) { if (input_sig(c.sel) != c.sig) build_input(); return; }
    const WireExpo& e = c.m->expo[c.line];
    if (e.src_type == LSO_NONE || e.chn != c.sel) { c.line = -1; set_level(1, -1); return; }
    if (line_sig(e) != c.sig) { build_edit(); return; }
    src_field_set(c.src, e.src_type, e.src_idx); src_field_set(c.sw, e.sw_type, e.sw_idx);
    if (c.w && !num_field_busy(c.w) && !gv_ref(e.weight)) num_field_set(c.w, e.weight);
    if (c.o && !num_field_busy(c.o) && !gv_ref(e.offset)) num_field_set(c.o, e.offset);
    if (c.cv && (e.curve.type == CURVE_EXPO || e.curve.type == CURVE_DIFF) && !num_field_busy(c.cv)) num_field_set(c.cv, e.curve.value);
    if (c.trim && !choice_field_busy(c.trim)) choice_field_set(c.trim, e.trim);
    if (c.swInv) switch_set(c.swInv, (e.flags & EXPO_SW_INV) != 0);
    (void)t;
}

void inputs_update() {
    if (!c.open || !c.m->have_fast) return;
    int lvl = level();
    char b[12];
    if (lvl == 0) {
        for (int i = 0; i < NUM_INPUTS; i++) {
            if (!expo_count(*c.m, i)) { set_text_if_changed(c.val[i], ""); continue; }
            snprintf(b, sizeof b, "%+d", (c.m->fast.inp[i] * 100 + (c.m->fast.inp[i] >= 0 ? 512 : -512)) / 1024);
            set_text_if_changed(c.val[i], b);
        }
    } else if (lvl == 1) {
        uint8_t act = c.m->fast.iline[c.sel];
        for (int k = 0; k < c.nLines; k++) lv_obj_set_style_border_color(c.lineRow[k], col(c.lineIdx[k] == act ? OK : LINE), 0),
                                           lv_obj_set_style_border_width(c.lineRow[k], c.lineIdx[k] == act ? 2 : 1, 0);
    } else if (c.state) {
        bool act = c.m->fast.iline[c.sel] == c.line;
        set_text_if_changed(c.state, act ? "Now: in use" : "Now: not used");
        lv_obj_set_style_text_color(c.state, col(act ? OK : MUTED), 0);
    }
}

void inputs_open(int input) {
    c.open = true; c.sel = input; c.line = -1; vis(c.page, true);
    set_level(input >= 0 ? 1 : 0, 1);
}
void inputs_close() { if (!c.open) return; c.open = false; c.sel = c.line = -1; vis(c.page, false); }
bool inputs_is_open() { return c.open; }
lv_obj_t* inputs_dbg_back() { return c.back; }
lv_obj_t* inputs_dbg_input(int i) { return i >= 0 && i < NUM_INPUTS ? c.row[i] : nullptr; }
lv_obj_t* inputs_dbg_line(int k) { return k >= 0 && k < c.nLines ? c.lineRow[k] : nullptr; }
lv_obj_t* inputs_dbg_add() { return c.add; }
lv_obj_t* inputs_dbg_learn(int what) { return what == 0 ? c.learnNew : what == 1 ? c.learnSrc : c.learnSw; }
lv_obj_t* inputs_dbg_name() { return c.name; }
int       inputs_dbg_level() { return level(); }
int       inputs_dbg_sel_line() { return c.line; }

} // namespace ui
