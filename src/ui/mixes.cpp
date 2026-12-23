#include "mixes.h"
#include "srcpick.h"
#include "curvemini.h"
#include "fx.h"
#include "theme.h"
#include "widgets.h"
#include <stdio.h>
#include <string.h>

namespace ui {

namespace {
const NumSpec S_W  = { -500, 500, 1, 0, "%", "Mix weight" };
const NumSpec S_O  = { -500, 500, 1, 0, "%", "Mix offset" };
const NumSpec S_DU = { 0, 250, 1, 1, "s", "Mix delay up" };
const NumSpec S_DD = { 0, 250, 1, 1, "s", "Mix delay down" };
const NumSpec S_SU = { 0, 250, 1, 1, "s", "Mix slow up" };
const NumSpec S_SD = { 0, 250, 1, 1, "s", "Mix slow down" };
const char* const MLT_N[] = { "Add", "Multiply", "Replace" };
const char* const MLT_S[] = { "+=", "*=", ":=" };

struct Ctx {
    Model* m = nullptr; LinkClient* link = nullptr; void (*onBack)() = nullptr;
    lv_obj_t *page = nullptr, *back = nullptr, *title = nullptr;
    lv_obj_t *list = nullptr, *row[NUM_OUTPUTS] = {}, *hint[NUM_OUTPUTS] = {};
    lv_obj_t *chPage = nullptr, *add = nullptr, *lineRow[MIXL_MAX] = {}; int lineIdx[MIXL_MAX] = {}, nLines = 0;
    lv_obj_t *edit = nullptr, *w = nullptr, *o = nullptr, *cv = nullptr, *mlt = nullptr, *swInv = nullptr, *trim = nullptr, *tgl = nullptr,
             *du = nullptr, *dd = nullptr, *su = nullptr, *sd = nullptr;
    lv_obj_t *bar = nullptr, *mini = nullptr;
    void (*openCurve)(int idx) = nullptr;
    int sel = -1, line = -1; bool open = false, direct = false; uint32_t sig = 0;
} c;
void vis(lv_obj_t* o, bool show) { if (show) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }
void note(lv_obj_t* list, const char* t) {
    lv_obj_t* n = make_label(list, t, F14, MUTED);
    lv_obj_set_width(n, 452); lv_label_set_long_mode(n, LV_LABEL_LONG_WRAP); lv_obj_set_style_pad_left(n, 6, 0);
}
template <typename F> void mut(F f) {
    if (c.line < 0) return;
    WireMixLine l = c.m->mixl[c.line]; f(l);
    if (l.sw_type == LSO_NONE) { l.sw_idx = 0; l.flags &= (uint8_t)~MIXL_SW_INV; }
    if (!ls_op_bool(l.src_type)) l.flags &= (uint8_t)~MIXL_STICKY;
    if (mixl_valid(l)) c.link->setMixLine((uint8_t)c.line, l);
}
uint32_t line_sig(const WireMixLine& l) {
    return (uint32_t)l.src_type | ((uint32_t)l.sw_type << 8) | ((uint32_t)l.curve.type << 16) |
           ((uint32_t)(l.curve.type == CURVE_CUSTOM || l.curve.type == CURVE_FUNC || l.curve.value == 0) << 20) |
           ((uint32_t)gv_ref(l.weight) << 21) | ((uint32_t)gv_ref(l.offset) << 22) | ((uint32_t)l.dest << 24);
}
uint32_t ch_sig(int ch) {
    uint32_t h = 2166136261u;
    for (int k = 0; k < MIXL_MAX; k++) { const WireMixLine& l = c.m->mixl[k]; if (l.src_type == LSO_NONE || l.dest != ch) continue;
        const uint8_t* p = (const uint8_t*)&l; for (size_t j = 0; j < sizeof l; j++) h = (h ^ p[j]) * 16777619u; h = (h ^ (uint32_t)k) * 16777619u; }
    return h;
}
int level() { return c.line >= 0 ? 2 : c.sel >= 0 ? 1 : 0; }

void build_ch(); void build_edit();
void set_level(int lvl, int dir) {
    vis(c.list, lvl == 0); vis(c.chPage, lvl == 1); vis(c.edit, lvl == 2);
    char t[40], nm[16];
    if (lvl == 0) snprintf(t, sizeof t, "Mixes");
    else snprintf(t, sizeof t, lvl == 1 ? "%s" : "%s  mix", c.m->outputName((uint8_t)c.sel, nm, sizeof nm));
    set_title(c.title, t);
    vis(c.bar, lvl > 0);                              // the channel's live output in the header
    if (lvl > 0) live_bar_set(c.bar, c.m->chPercent((uint8_t)c.sel));
    if (lvl == 1) { build_ch(); lv_obj_scroll_to_y(c.chPage, 0, LV_ANIM_OFF); }
    if (lvl == 2) { build_edit(); lv_obj_scroll_to_y(c.edit, 0, LV_ANIM_OFF); }
    else { lv_obj_clean(c.edit); c.w = c.o = c.cv = c.mlt = c.swInv = c.trim = c.tgl = c.du = c.dd = c.su = c.sd = c.mini = nullptr; }   // the fields of the hidden editor should not stay
    fx_reveal(lvl == 0 ? c.list : lvl == 1 ? c.chPage : c.edit, dir > 0 ? FX_FWD : FX_BACK);
    mixes_refresh();
}
void back_click(lv_event_t*) {
    if (c.line >= 0) { c.line = -1; set_level(1, -1); return; }
    if (c.sel >= 0 && !c.direct) { c.sel = -1; set_level(0, -1); return; }
    mixes_close(); if (c.onBack) c.onBack();
}
void move_line(int dir) {
    int k = c.line, j = k + dir;
    while (j >= 0 && j < MIXL_MAX && !(c.m->mixl[j].src_type != LSO_NONE && c.m->mixl[j].dest == c.sel)) j += dir;
    if (j < 0 || j >= MIXL_MAX) return;
    WireMixLine a = c.m->mixl[k], b = c.m->mixl[j];
    c.link->setMixLine((uint8_t)k, b); c.link->setMixLine((uint8_t)j, a);
    c.line = j; build_edit();
}

void build_ch() {
    lv_obj_clean(c.chPage); c.nLines = 0; c.add = nullptr;
    c.sig = ch_sig(c.sel);
    int n = 0;
    for (int k = 0; k < MIXL_MAX; k++) {
        const WireMixLine& l = c.m->mixl[k];
        if (l.src_type == LSO_NONE || l.dest != c.sel) continue;
        char t[20], h[96]; snprintf(t, sizeof t, "Mix %d", n + 1);
        lv_obj_t* hl; lv_obj_t* lr = row_card(c.chPage, t, mixl_text(l, h, sizeof h), &hl);
        lv_obj_set_width(hl, 380); lv_label_set_long_mode(hl, LV_LABEL_LONG_DOT);
        lv_obj_t* ch = make_label(lr, LV_SYMBOL_RIGHT, F16, DIM); lv_obj_align(ch, LV_ALIGN_RIGHT_MID, -16, 0);
        make_pressable(lr, SEL);
        lv_obj_add_event_cb(lr, [](lv_event_t* ev) { c.line = (int)(intptr_t)lv_event_get_user_data(ev); set_level(2, 1); }, LV_EVENT_CLICKED, (void*)(intptr_t)k);
        c.lineRow[n] = lr; c.lineIdx[n] = k; n++;
    }
    c.nLines = n;
    lv_obj_t* r = row_card(c.chPage, "Add a mix", n ? "Runs after the lines above" : "Pick what drives this channel");
    c.add = pill_button(r, LV_SYMBOL_PLUS "  Add", 132, ACC); row_right(c.add);
    lv_obj_add_event_cb(c.add, [](lv_event_t*) {
        WireMixLine l{}; l.dest = (uint8_t)c.sel; l.src_type = LSO_INPUT; l.src_idx = (uint8_t)c.sel; l.weight = 100; l.curve = { CURVE_DIFF, 0 };
        int k = mixl_insert(*c.m, *c.link, c.sel, l);
        if (k < 0) { toast("All 64 mix lines are in use", WARN); return; }
        c.line = k; set_level(2, 1);
    }, LV_EVENT_CLICKED, nullptr);
    note(c.chPage, "The lines run in this order. Add sums them, Multiply scales the result so far, Replace takes over "
                   "(for example while a switch is on). The channel's limits and direction are on the Channels tab.");
}

void build_edit() {
    const WireMixLine& l = c.m->mixl[c.line];
    c.sig = line_sig(l);
    lv_obj_clean(c.edit);
    c.w = c.o = c.cv = c.mlt = c.swInv = c.trim = c.tgl = c.du = c.dd = c.su = c.sd = c.mini = nullptr;
    lv_obj_t* r = row_card(c.edit, "Source", "Input, stick, switch, channel, GV");
    lv_obj_t* f = src_field_create(r, "Mix source", SRCK_MIX, nullptr, l.src_type, l.src_idx,
        [](uint8_t t, uint8_t i, void*) { mut([&](WireMixLine& x) { x.src_type = t; x.src_idx = i; }); }, nullptr);
    row_right(f);
    if (l.src_type == LSO_INPUT) {
        r = row_card(c.edit, "Include trim", "The input's trim is added"); lv_obj_set_style_bg_color(r, col(SUBROW), 0);
        c.trim = switch_create(r, !(l.flags & MIXL_NO_TRIM), [](bool on, void*) {
            mut([&](WireMixLine& x) { if (on) x.flags &= (uint8_t)~MIXL_NO_TRIM; else x.flags |= MIXL_NO_TRIM; }); }, nullptr);
        lv_obj_align(c.trim, LV_ALIGN_RIGHT_MID, -14, 0);
    }
    if (ls_op_bool(l.src_type)) {
        r = row_card(c.edit, "Toggle", "Each press flips on / off"); lv_obj_set_style_bg_color(r, col(SUBROW), 0);
        c.tgl = switch_create(r, (l.flags & MIXL_STICKY) != 0, [](bool on, void*) {
            mut([&](WireMixLine& x) { if (on) x.flags |= MIXL_STICKY; else x.flags &= (uint8_t)~MIXL_STICKY; }); }, nullptr);
        lv_obj_align(c.tgl, LV_ALIGN_RIGHT_MID, -14, 0);
    }
    WvalRows wr = wval_rows(c.edit, "Weight", "Negative = reversed", S_W, l.weight, [](int32_t v, void*) { mut([&](WireMixLine& x) { x.weight = (int16_t)v; }); }, nullptr);
    c.w = wr.num;
    wr = wval_rows(c.edit, "Offset", "Added after the weight", S_O, l.offset, [](int32_t v, void*) { mut([&](WireMixLine& x) { x.offset = (int16_t)v; }); }, nullptr);
    c.o = wr.num;
    CurveRows cr = curve_rows(c.edit, "Applied to the source", l.curve, [](WireCurveRef v, void*) { mut([&](WireMixLine& x) { x.curve = v; }); }, nullptr);
    c.cv = cr.val;
    if (cr.val) {                                     // the curve in small with the live dot of the source; tapping a CVn opens its editor
        c.mini = curve_mini_create(c.edit, c.m);
        lv_obj_set_style_bg_color(c.mini, col(SUBROW), 0);
        curve_mini_set(c.mini, l.curve, src_live_value(*c.m, l.src_type, l.src_idx));
        make_pressable(c.mini, SEL);
        lv_obj_add_event_cb(c.mini, [](lv_event_t*) {
            if (c.line < 0) return;
            const WireCurveRef& r = c.m->mixl[c.line].curve;
            int k = r.value < 0 ? -r.value : r.value;
            if (r.type == CURVE_CUSTOM && k >= 1 && k <= CURVE_MAX && c.openCurve) c.openCurve(k - 1);
        }, LV_EVENT_CLICKED, nullptr);
    }
    r = row_card(c.edit, "Multiplex", "How it combines with the lines above");
    c.mlt = choice_field_create(r, "Mix multiplex", MLT_N, 3, l.mltpx, [](int i, void*) { mut([&](WireMixLine& x) { x.mltpx = (uint8_t)i; }); }, nullptr);
    row_right(c.mlt);
    r = row_card(c.edit, "Switch", "This line works while it is on");
    f = src_field_create(r, "Mix switch", SRCK_SWITCHES, "Always", l.sw_type, l.sw_idx,
        [](uint8_t t, uint8_t i, void*) { mut([&](WireMixLine& x) { x.sw_type = t; x.sw_idx = i; }); }, nullptr);
    row_right(f);
    if (l.sw_type != LSO_NONE) {
        r = row_card(c.edit, "Invert switch", "On = while it is NOT active"); lv_obj_set_style_bg_color(r, col(SUBROW), 0);
        c.swInv = switch_create(r, (l.flags & MIXL_SW_INV) != 0, [](bool on, void*) {
            mut([&](WireMixLine& x) { if (on) x.flags |= MIXL_SW_INV; else x.flags &= (uint8_t)~MIXL_SW_INV; }); }, nullptr);
        lv_obj_align(c.swInv, LV_ALIGN_RIGHT_MID, -14, 0);
        r = row_card(c.edit, "Delay up", "Wait after the switch turns on"); lv_obj_set_style_bg_color(r, col(SUBROW), 0);
        c.du = num_field_create(r, S_DU, l.delay_up, [](int32_t v, void*) { mut([&](WireMixLine& x) { x.delay_up = (uint8_t)v; }); }, nullptr); row_right(c.du);
        r = row_card(c.edit, "Delay down", "Wait after it turns off"); lv_obj_set_style_bg_color(r, col(SUBROW), 0);
        c.dd = num_field_create(r, S_DD, l.delay_dn, [](int32_t v, void*) { mut([&](WireMixLine& x) { x.delay_dn = (uint8_t)v; }); }, nullptr); row_right(c.dd);
    }
    r = row_card(c.edit, "Slow up", "Seconds for the full travel");
    c.su = num_field_create(r, S_SU, l.slow_up, [](int32_t v, void*) { mut([&](WireMixLine& x) { x.slow_up = (uint8_t)v; }); }, nullptr); row_right(c.su);
    r = row_card(c.edit, "Slow down", "Seconds for the full travel");
    c.sd = num_field_create(r, S_SD, l.slow_dn, [](int32_t v, void*) { mut([&](WireMixLine& x) { x.slow_dn = (uint8_t)v; }); }, nullptr); row_right(c.sd);
    r = row_card(c.edit, "Order", "Earlier lines run first");
    lv_obj_t* up = pill_button(r, LV_SYMBOL_UP, 64); lv_obj_align(up, LV_ALIGN_RIGHT_MID, -84, 0);
    lv_obj_t* dn = pill_button(r, LV_SYMBOL_DOWN, 64); row_right(dn);
    lv_obj_add_event_cb(up, [](lv_event_t*) { move_line(-1); }, LV_EVENT_CLICKED, nullptr);
    lv_obj_add_event_cb(dn, [](lv_event_t*) { move_line(1); }, LV_EVENT_CLICKED, nullptr);
    r = row_card(c.edit, "Delete", "Remove this mix line");
    lv_obj_t* b = pill_button(r, LV_SYMBOL_TRASH "  Delete", 132, BAD); row_right(b);
    lv_obj_add_event_cb(b, [](lv_event_t*) {
        if (c.line < 0) return;
        c.link->setMixLine((uint8_t)c.line, WireMixLine{}); toast("Mix line deleted", WARN);
        c.line = -1; set_level(1, -1);
    }, LV_EVENT_CLICKED, nullptr);
}
} // namespace

const char* mixl_text(const WireMixLine& l, char* b, size_t n) {
    if (l.src_type == LSO_NONE) { snprintf(b, n, "Not used"); return b; }
    char s[28], w[12], cv[16]; src_name(l.src_type, l.src_idx, s, sizeof s); wval_text(l.weight, w, sizeof w);
    int k = snprintf(b, n, "%s %s  %s", MLT_S[l.mltpx < 3 ? l.mltpx : 0], s, w);
    if (l.offset && k < (int)n) { char o[12]; wval_text(l.offset, o, sizeof o); k += snprintf(b + k, n - k, " %s", o); }
    if (curveref_text(l.curve, cv, sizeof cv)[0] && k < (int)n) k += snprintf(b + k, n - k, "  %s", cv);
    if ((l.slow_up || l.slow_dn) && k < (int)n) k += snprintf(b + k, n - k, "  slow");
    if (l.sw_type != LSO_NONE && k < (int)n) { char t[28]; src_name(l.sw_type, l.sw_idx, t, sizeof t); snprintf(b + k, n - k, "  (%s%s)", (l.flags & MIXL_SW_INV) ? "!" : "", t); }
    return b;
}
int mixl_count_to(const Model& m, int ch) { int k = 0; for (const auto& l : m.mixl) if (l.src_type != LSO_NONE && l.dest == ch) k++; return k; }

int mixl_insert(Model& m, LinkClient& link, int ch, const WireMixLine& l) {
    int last = -1;
    for (int k = 0; k < MIXL_MAX; k++) if (m.mixl[k].src_type != LSO_NONE && m.mixl[k].dest == ch) last = k;
    if (last < 0) {                                 // its first line: to the first free place (the order of the other lines does not matter)
        for (int k = 0; k < MIXL_MAX; k++) if (m.mixl[k].src_type == LSO_NONE) { link.setMixLine((uint8_t)k, l); return k; }
        return -1;
    }
    int p = last + 1, j = -1;
    for (int k = p; k < MIXL_MAX; k++) if (m.mixl[k].src_type == LSO_NONE) { j = k; break; }
    if (j >= 0) { for (int k = j; k > p; k--) link.setMixLine((uint8_t)k, m.mixl[k - 1]); link.setMixLine((uint8_t)p, l); return p; }
    for (int k = p - 1; k >= 0; k--) if (m.mixl[k].src_type == LSO_NONE) { j = k; break; }
    if (j < 0) return -1;
    for (int k = j; k < p - 1; k++) link.setMixLine((uint8_t)k, m.mixl[k + 1]);
    link.setMixLine((uint8_t)(p - 1), l); return p - 1;
}

void mixes_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)()) {
    c.m = m; c.link = link; c.onBack = onBack;
    if (!parent) return;                            // only the references: the page is built when first opened (ui.cpp, need())
    c.page = make_plain(parent, 0, 0, SCR_W, CONTENT_H); lv_obj_add_flag(c.page, LV_OBJ_FLAG_HIDDEN);
    c.back = back_button(c.page); lv_obj_add_event_cb(c.back, back_click, LV_EVENT_CLICKED, nullptr);
    c.title = make_title(c.page, "Mixes", F20, TEXT); lv_obj_set_pos(c.title, 128, SY(12));
    lv_obj_set_width(c.title, 170); lv_label_set_long_mode(c.title, LV_LABEL_LONG_DOT);
    c.bar = live_bar_create(c.page, 304, 13, 110); vis(c.bar, false);
    c.list = make_list(c.page, HEAD_H, CONTENT_H - HEAD_H);
    for (int i = 0; i < NUM_OUTPUTS; i++) {
        char t[8]; snprintf(t, sizeof t, "CH%d", i + 1);
        lv_obj_t* r = row_card(c.list, t, "", &c.hint[i]); c.row[i] = r;
        lv_obj_set_width(c.hint[i], 380); lv_label_set_long_mode(c.hint[i], LV_LABEL_LONG_DOT);
        lv_obj_t* ch = make_label(r, LV_SYMBOL_RIGHT, F16, DIM); lv_obj_align(ch, LV_ALIGN_RIGHT_MID, -16, 0);
        make_pressable(r, SEL);
        lv_obj_add_event_cb(r, [](lv_event_t* e) { c.sel = (int)(intptr_t)lv_event_get_user_data(e); c.line = -1; set_level(1, 1); }, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    }
    note(c.list, "Mixes route the inputs (and any stick, switch, channel or GV) into the channels. Saved with the model.");
    c.chPage = make_list(c.page, HEAD_H, CONTENT_H - HEAD_H); vis(c.chPage, false);
    c.edit = make_list(c.page, HEAD_H, CONTENT_H - HEAD_H); vis(c.edit, false);
}

void mixes_refresh() {
    if (!c.open) return;
    int lvl = level();
    if (lvl == 0) {
        for (int i = 0; i < NUM_OUTPUTS; i++) {
            char h[110], x[90], nm[16]; int n = mixl_count_to(*c.m, i);
            const WireMixLine* first = nullptr; for (const auto& l : c.m->mixl) if (l.src_type != LSO_NONE && l.dest == i) { first = &l; break; }
            if (!first) snprintf(h, sizeof h, "%s", "No mix");
            else snprintf(h, sizeof h, "%s %s%s", c.m->outputName((uint8_t)i, nm, sizeof nm), mixl_text(*first, x, sizeof x), n > 1 ? "  +" : "");
            set_text_if_changed(c.hint[i], h);
            lv_obj_set_style_text_color(c.hint[i], col(n ? TEXT : DIM), 0);
        }
        return;
    }
    if (lvl == 1) { if (ch_sig(c.sel) != c.sig) build_ch(); return; }
    const WireMixLine& l = c.m->mixl[c.line];
    if (l.src_type == LSO_NONE || l.dest != c.sel) { c.line = -1; set_level(1, -1); return; }
    if (line_sig(l) != c.sig) { build_edit(); return; }
    if (c.w && !num_field_busy(c.w) && !gv_ref(l.weight)) num_field_set(c.w, l.weight);
    if (c.o && !num_field_busy(c.o) && !gv_ref(l.offset)) num_field_set(c.o, l.offset);
    if (c.cv && (l.curve.type == CURVE_EXPO || l.curve.type == CURVE_DIFF) && !num_field_busy(c.cv)) num_field_set(c.cv, l.curve.value);
    if (c.mlt && !choice_field_busy(c.mlt)) choice_field_set(c.mlt, l.mltpx);
    if (c.swInv) switch_set(c.swInv, (l.flags & MIXL_SW_INV) != 0);
    if (c.trim) switch_set(c.trim, !(l.flags & MIXL_NO_TRIM));
    if (c.tgl) switch_set(c.tgl, (l.flags & MIXL_STICKY) != 0);
    if (c.du && !num_field_busy(c.du)) num_field_set(c.du, l.delay_up);
    if (c.dd && !num_field_busy(c.dd)) num_field_set(c.dd, l.delay_dn);
    if (c.su && !num_field_busy(c.su)) num_field_set(c.su, l.slow_up);
    if (c.sd && !num_field_busy(c.sd)) num_field_set(c.sd, l.slow_dn);
}

// Live values (the channel bar and the dot of the curve): in every frame while the mixer is open
void mixes_update() {
    if (!c.open || !c.m->have_fast) return;
    if (c.sel >= 0) live_bar_set(c.bar, c.m->chPercent((uint8_t)c.sel));
    if (c.mini && c.line >= 0) { const WireMixLine& l = c.m->mixl[c.line]; curve_mini_set(c.mini, l.curve, src_live_value(*c.m, l.src_type, l.src_idx)); }
}
void mixes_set_curve_opener(void (*fn)(int idx)) { c.openCurve = fn; }
void mixes_suspend() { if (c.open) vis(c.page, false); }
void mixes_resume() {
    if (!c.open) return;
    vis(c.page, true);
    if (level() == 2) { build_edit(); fx_reveal(c.edit, FX_BACK); } else if (level() == 1) { build_ch(); fx_reveal(c.chPage, FX_BACK); }
    mixes_refresh();
}
lv_obj_t*   mixes_dbg_mini() { return c.mini; }
const char* mixes_dbg_bar_text() { return live_bar_text(c.bar); }
bool        mixes_dbg_bar_visible() { return c.bar && !lv_obj_has_flag(c.bar, LV_OBJ_FLAG_HIDDEN); }

void mixes_open(int ch) { c.open = true; c.direct = ch >= 0; c.sel = ch; c.line = -1; vis(c.page, true); set_level(ch >= 0 ? 1 : 0, 1); }
void mixes_close() { if (!c.open) return; c.open = false; c.sel = c.line = -1; vis(c.page, false); }
bool mixes_is_open() { return c.open; }
lv_obj_t*   mixes_dbg_back() { return c.back; }
lv_obj_t*   mixes_dbg_row(int i) { return i >= 0 && i < NUM_OUTPUTS ? c.row[i] : nullptr; }
lv_obj_t*   mixes_dbg_line(int k) { return k >= 0 && k < c.nLines ? c.lineRow[k] : nullptr; }
lv_obj_t*   mixes_dbg_add() { return c.add; }
const char* mixes_dbg_hint(int i) { return i >= 0 && i < NUM_OUTPUTS ? lv_label_get_text(c.hint[i]) : ""; }
int         mixes_dbg_level() { return level(); }
int         mixes_dbg_sel_line() { return c.line; }
bool        mixes_dbg_in_edit() { return c.line >= 0; }

} // namespace ui
