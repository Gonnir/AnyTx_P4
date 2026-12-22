#include "mixes.h"
#include "logic.h"
#include "fx.h"
#include "theme.h"
#include "widgets.h"
#include <stdio.h>
#include <string.h>

namespace ui {

namespace {
const uint8_t     SRC_K[] = { LSO_NONE, MIXL_SRC_MAX, LSO_AXIS, LSO_CHANNEL, LSO_VAXIS, LSO_PAXIS, LSO_BUTTON, LSO_VIRT, LSO_PBTN, LSO_LOGIC };
const char* const SRC_N[] = { "None (line off)", "Fixed 100%", "Input axis", "Channel (before mixes)", "Virtual axis", "Panel pot",
                              "Input button", "Virtual button", "Panel button", "Logic switch" };
const int         NSRC = 10;
const uint8_t     SW_K[] = { LSO_NONE, LSO_BUTTON, LSO_VIRT, LSO_PBTN, LSO_LOGIC };
const char* const SW_N[] = { "Always", "Input button", "Virtual button", "Panel button", "Logic switch" };
const char* const MODE_N[] = { "Add to the channel", "Replace the channel" };
char g_chN[16][6]; const char* g_chO[16];
const NumSpec S_W = { -100, 100, 1, 0, "%", "Mix weight" };
const NumSpec S_O = { -100, 100, 1, 0, "%", "Mix offset" };

struct Ctx {
    Model* m = nullptr; LinkClient* link = nullptr; void (*onBack)() = nullptr;
    lv_obj_t *page = nullptr, *back = nullptr, *title = nullptr, *list = nullptr, *edit = nullptr;
    lv_obj_t *row[MIXL_MAX] = {}, *hint[MIXL_MAX] = {};
    lv_obj_t *dest = nullptr, *srcK = nullptr, *srcI = nullptr, *w = nullptr, *o = nullptr, *mode = nullptr, *swK = nullptr, *swI = nullptr, *swInv = nullptr;
    int sel = -1; bool open = false; uint32_t sig = 0xFFFFFFFF;
} c;
void vis(lv_obj_t* o, bool show) { if (show) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }
int kpos(const uint8_t* k, int n, uint8_t t) { for (int i = 0; i < n; i++) if (k[i] == t) return i; return 0; }

template <typename F> void mut(F f) {
    if (c.sel < 0) return;
    WireMixLine l = c.m->mixl[c.sel]; f(l);
    if (l.src_type == LSO_NONE) l = WireMixLine{};
    if (l.sw_type == LSO_NONE) { l.sw_idx = 0; l.flags &= (uint8_t)~MIXL_SW_INV; }
    if (mixl_valid(l)) c.link->setMixLine((uint8_t)c.sel, l);
}
uint32_t struct_sig(const WireMixLine& l) { return (uint32_t)l.src_type | ((uint32_t)l.sw_type << 8); }

void build_edit();
void set_view(bool edit) {
    vis(c.list, !edit); vis(c.edit, edit);
    char t[32]; if (edit) snprintf(t, sizeof t, "Mix %d", c.sel + 1); else snprintf(t, sizeof t, "Mixes");
    set_title(c.title, t);
    if (edit) { build_edit(); lv_obj_scroll_to_y(c.edit, 0, LV_ANIM_OFF); fx_reveal(c.edit, FX_FWD); } else fx_reveal(c.list, FX_BACK);
    mixes_refresh();
}
void back_click(lv_event_t*) { if (c.sel >= 0) { c.sel = -1; set_view(false); return; } mixes_close(); if (c.onBack) c.onBack(); }
void row_click(lv_event_t* e) { c.sel = (int)(intptr_t)lv_event_get_user_data(e); set_view(true); }

void build_edit() {
    const WireMixLine& l = c.m->mixl[c.sel];
    c.sig = struct_sig(l);
    lv_obj_clean(c.edit);
    c.dest = c.srcK = c.srcI = c.w = c.o = c.mode = c.swK = c.swI = c.swInv = nullptr;
    lv_obj_t* r = row_card(c.edit, "Source", "What to mix in");
    c.srcK = choice_field_create(r, "Mix source", SRC_N, NSRC, kpos(SRC_K, NSRC, l.src_type), [](int i, void*) {
        mut([&](WireMixLine& x) { uint8_t t = SRC_K[i]; if (x.src_type != t) { bool wasOff = x.src_type == LSO_NONE; x.src_type = t; x.src_idx = 0;
            if (wasOff) { x.dest = 0; x.weight = 100; x.offset = 0; x.flags = 0; x.sw_type = LSO_NONE; } } }); }, nullptr);
    row_right(c.srcK);
    if (l.src_type == LSO_NONE) {
        lv_obj_t* n = make_label(c.edit, "Pick a source to use this line. A mix adds a source to a channel on top of the channel's own "
                                        "sources: for example aileron into the flap channel, throttle into elevator, or a fixed offset "
                                        "while a switch is on.", F14, MUTED);
        lv_obj_set_width(n, 452); lv_label_set_long_mode(n, LV_LABEL_LONG_WRAP); lv_obj_set_style_pad_left(n, 6, 0);
        return;
    }
    if (l.src_type != MIXL_SRC_MAX) {
        int n; const char* const* opts = logic_items(l.src_type, &n);
        r = row_card(c.edit, "Source item", SRC_N[kpos(SRC_K, NSRC, l.src_type)]); lv_obj_set_style_bg_color(r, col(SUBROW), 0);
        c.srcI = choice_field_create(r, "Mix source item", opts, n, l.src_idx, [](int i, void*) { mut([&](WireMixLine& x) { x.src_idx = (uint8_t)i; }); }, nullptr);
        row_right(c.srcI);
    }
    r = row_card(c.edit, "Into channel", "The channel this line changes");
    c.dest = choice_field_create(r, "Mix destination", g_chO, 16, l.dest, [](int i, void*) { mut([&](WireMixLine& x) { x.dest = (uint8_t)i; }); }, nullptr);
    row_right(c.dest);
    r = row_card(c.edit, "Weight", "Negative = reversed");
    c.w = num_field_create(r, S_W, l.weight, [](int32_t v, void*) { mut([&](WireMixLine& x) { x.weight = (int8_t)v; }); }, nullptr); row_right(c.w);
    r = row_card(c.edit, "Offset", "Added after the weight");
    c.o = num_field_create(r, S_O, l.offset, [](int32_t v, void*) { mut([&](WireMixLine& x) { x.offset = (int8_t)v; }); }, nullptr); row_right(c.o);
    r = row_card(c.edit, "Mode", "Add, or take over the channel");
    c.mode = choice_field_create(r, "Mix mode", MODE_N, 2, (l.flags & MIXL_REPLACE) ? 1 : 0, [](int i, void*) {
        mut([&](WireMixLine& x) { if (i) x.flags |= MIXL_REPLACE; else x.flags &= (uint8_t)~MIXL_REPLACE; }); }, nullptr);
    row_right(c.mode);
    r = row_card(c.edit, "Only when", "Switch that turns this line on");
    c.swK = choice_field_create(r, "Mix switch source", SW_N, 5, kpos(SW_K, 5, l.sw_type), [](int i, void*) {
        mut([&](WireMixLine& x) { if (x.sw_type != SW_K[i]) { x.sw_type = SW_K[i]; x.sw_idx = 0; } }); }, nullptr);
    row_right(c.swK);
    if (l.sw_type != LSO_NONE) {
        int n; const char* const* opts = logic_items(l.sw_type, &n);
        r = row_card(c.edit, "Switch", SW_N[kpos(SW_K, 5, l.sw_type)]); lv_obj_set_style_bg_color(r, col(SUBROW), 0);
        c.swI = choice_field_create(r, "Mix switch", opts, n, l.sw_idx, [](int i, void*) { mut([&](WireMixLine& x) { x.sw_idx = (uint8_t)i; }); }, nullptr);
        row_right(c.swI);
        r = row_card(c.edit, "Invert switch", "On = while it is NOT active"); lv_obj_set_style_bg_color(r, col(SUBROW), 0);
        c.swInv = switch_create(r, (l.flags & MIXL_SW_INV) != 0, [](bool on, void*) {
            mut([&](WireMixLine& x) { if (on) x.flags |= MIXL_SW_INV; else x.flags &= (uint8_t)~MIXL_SW_INV; }); }, nullptr);
        lv_obj_align(c.swInv, LV_ALIGN_RIGHT_MID, -14, 0);
    }
    r = row_card(c.edit, "Clear", "Turn this line off");
    lv_obj_t* b = pill_button(r, LV_SYMBOL_TRASH "  Clear", 132, BAD); row_right(b);
    lv_obj_add_event_cb(b, [](lv_event_t*) { if (c.sel >= 0) { c.link->setMixLine((uint8_t)c.sel, WireMixLine{}); toast("Mix cleared", WARN); } }, LV_EVENT_CLICKED, nullptr);
}
} // namespace

const char* mixl_text(const WireMixLine& l, char* b, size_t n) {
    if (l.src_type == LSO_NONE) { snprintf(b, n, "Not used"); return b; }
    char s[32];
    if (l.src_type == MIXL_SRC_MAX) snprintf(s, sizeof s, "100%%"); else logic_op_label(l.src_type, l.src_idx, s, sizeof s);
    int k = snprintf(b, n, "CH%u %s %s x %d%%", l.dest + 1, (l.flags & MIXL_REPLACE) ? "=" : "+=", s, l.weight);
    if (l.offset && k > 0 && k < (int)n) k += snprintf(b + k, n - k, " %+d%%", l.offset);
    if (l.sw_type != LSO_NONE && k > 0 && k < (int)n) { char w[32]; logic_op_label(l.sw_type, l.sw_idx, w, sizeof w); snprintf(b + k, n - k, "  (when %s%s)", (l.flags & MIXL_SW_INV) ? "!" : "", w); }
    return b;
}
int mixl_count_to(const Model& m, int ch) { int k = 0; for (const auto& l : m.mixl) if (l.src_type != LSO_NONE && l.dest == ch) k++; return k; }

void mixes_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)()) {
    c.m = m; c.link = link; c.onBack = onBack;
    for (int i = 0; i < 16; i++) { snprintf(g_chN[i], sizeof g_chN[i], "CH%d", i + 1); g_chO[i] = g_chN[i]; }
    c.page = make_plain(parent, 0, 0, SCR_W, CONTENT_H); lv_obj_add_flag(c.page, LV_OBJ_FLAG_HIDDEN);
    c.back = back_button(c.page); lv_obj_add_event_cb(c.back, back_click, LV_EVENT_CLICKED, nullptr);
    c.title = make_title(c.page, "Mixes", F20, TEXT); lv_obj_set_pos(c.title, 128, 12);
    c.list = make_list(c.page, 50, CONTENT_H - 50);
    for (int i = 0; i < MIXL_MAX; i++) {
        char t[12]; snprintf(t, sizeof t, "Mix %d", i + 1);
        lv_obj_t* r = row_card(c.list, t, "", &c.hint[i]); c.row[i] = r;
        lv_obj_set_width(c.hint[i], 380); lv_label_set_long_mode(c.hint[i], LV_LABEL_LONG_DOT);
        lv_obj_t* ch = make_label(r, LV_SYMBOL_RIGHT, F16, DIM); lv_obj_align(ch, LV_ALIGN_RIGHT_MID, -16, 0);
        make_pressable(r, SEL); lv_obj_add_event_cb(r, row_click, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    }
    lv_obj_t* n = make_label(c.list, "Mixes run after each channel's own sources, curve, weight and trim, in this order, and before the "
                                     "servo limits. A channel used as a source gives its value before these mixes. Saved with the model.", F14, MUTED);
    lv_obj_set_width(n, 452); lv_label_set_long_mode(n, LV_LABEL_LONG_WRAP); lv_obj_set_style_pad_left(n, 6, 0);
    c.edit = make_list(c.page, 50, CONTENT_H - 50); vis(c.edit, false);
}

void mixes_refresh() {
    if (!c.open) return;
    char t[96];
    if (c.sel < 0) {
        for (int i = 0; i < MIXL_MAX; i++) {
            set_text_if_changed(c.hint[i], mixl_text(c.m->mixl[i], t, sizeof t));
            lv_obj_set_style_text_color(c.hint[i], col(c.m->mixl[i].src_type ? TEXT : DIM), 0);
        }
        return;
    }
    const WireMixLine& l = c.m->mixl[c.sel];
    if (struct_sig(l) != c.sig) { build_edit(); return; }
    if (c.srcI && !choice_field_busy(c.srcI)) choice_field_set(c.srcI, l.src_idx);
    if (c.dest && !choice_field_busy(c.dest)) choice_field_set(c.dest, l.dest);
    if (c.w && !num_field_busy(c.w)) num_field_set(c.w, l.weight);
    if (c.o && !num_field_busy(c.o)) num_field_set(c.o, l.offset);
    if (c.mode && !choice_field_busy(c.mode)) choice_field_set(c.mode, (l.flags & MIXL_REPLACE) ? 1 : 0);
    if (c.swI && !choice_field_busy(c.swI)) choice_field_set(c.swI, l.sw_idx);
    if (c.swInv) switch_set(c.swInv, (l.flags & MIXL_SW_INV) != 0);
}

void mixes_open() { c.open = true; c.sel = -1; vis(c.page, true); set_view(false); }
void mixes_close() { if (!c.open) return; c.open = false; c.sel = -1; vis(c.page, false); }
bool mixes_is_open() { return c.open; }
lv_obj_t*   mixes_dbg_back() { return c.back; }
lv_obj_t*   mixes_dbg_row(int i) { return i >= 0 && i < MIXL_MAX ? c.row[i] : nullptr; }
const char* mixes_dbg_hint(int i) { return i >= 0 && i < MIXL_MAX ? lv_label_get_text(c.hint[i]) : ""; }
bool        mixes_dbg_in_edit() { return c.sel >= 0; }

} // namespace ui
