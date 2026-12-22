#include "mixsrc.h"
#include "fx.h"
#include "theme.h"
#include "widgets.h"
#include "learn.h"
#include "home.h"
#include "pio.h"
#include "logic.h"
#include <stdio.h>
#include <string.h>

namespace ui {

static const char* const TYPE_OPTS[]   = { "None", "Axis", "Button", "Virtual button", "Virtual axis", "Panel pot", "Panel button", "Logic switch" };
static const uint8_t TYPE_OF[8] = { SRC_NONE, SRC_AXIS, SRC_BUTTON, SRC_VIRT, SRC_VAXIS, SRC_PAXIS, SRC_PBTN, SRC_LOGIC };   // választó-index -> forrástípus
static int type_idx(uint8_t t) { for (int i = 0; i < 8; i++) if (TYPE_OF[i] == t) return i; return 0; }
static const char* const TARGET_OPTS[] = { "Low", "Middle", "High" };
static const char* const BMODE_OPTS[]  = { "Momentary", "Sticky" };

namespace {
struct Ctx {
    Model* m = nullptr; LinkClient* link = nullptr; void (*onBack)() = nullptr;
    lv_obj_t *page = nullptr, *title = nullptr, *bar = nullptr, *val = nullptr, *back = nullptr, *list = nullptr;
    lv_obj_t *typeCard = nullptr, *learnCard = nullptr, *axisCard = nullptr, *btnCard = nullptr, *virtCard = nullptr, *virtF = nullptr, *vaxCard = nullptr, *vaxF = nullptr, *pioCard = nullptr, *pioF = nullptr, *pioWarn = nullptr, *paxCard = nullptr, *paxF = nullptr, *paxWarn = nullptr, *lsCard = nullptr, *lsF = nullptr, *wCard = nullptr, *tgtCard = nullptr, *modeCard = nullptr, *clearCard = nullptr;
    lv_obj_t *type = nullptr, *learnBtn = nullptr, *learnHint = nullptr, *axisF = nullptr, *btnF = nullptr, *weight = nullptr, *target = nullptr, *mode = nullptr, *clearBtn = nullptr;
    int ch = 0, slot = 0; bool open = false; int lastType = -1;
} c;

inline WireMix& cur() { return c.m->ch[c.ch].src[c.slot]; }
template <typename F> void mutate(F f) { WireChannel w = c.m->ch[c.ch]; f(w.src[c.slot]); c.link->setChannel((uint8_t)c.ch, w); }

void vis(lv_obj_t* o, bool show) { if (show) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }

void layout_visibility(int type) {
    bool btnLike = type == SRC_BUTTON || type == SRC_VIRT || type == SRC_PBTN || type == SRC_LOGIC;
    vis(c.lsCard, type == SRC_LOGIC);
    vis(c.axisCard, type == SRC_AXIS); vis(c.btnCard, type == SRC_BUTTON); vis(c.virtCard, type == SRC_VIRT); vis(c.vaxCard, type == SRC_VAXIS);
    vis(c.pioCard, type == SRC_PBTN); vis(c.paxCard, type == SRC_PAXIS);
    vis(c.wCard, type != SRC_NONE); vis(c.tgtCard, btnLike); vis(c.modeCard, btnLike && type != SRC_LOGIC);   // a logikai kapcsolónak nincs sticky módja (arra a Sticky függvény való)
    vis(c.clearCard, type != SRC_NONE);
}

void cb_type(int i, void*) {
    mutate([&](WireMix& s) {
        s.type = TYPE_OF[i < 8 ? i : 0];
        if (s.type == SRC_LOGIC && s.index >= LS_MAX) s.index = 0;
        if (s.type == SRC_LOGIC) s.btn_mode = BTN_MOMENTARY;
        uint8_t lim = s.type == SRC_PAXIS ? LINK_PANEL_SLOTS : LINK_PANEL_PINS;      // potméter: JP1-láb vagy ADS-bemenet
        if ((s.type == SRC_PAXIS || s.type == SRC_PBTN) && s.index >= lim) s.index = 0;
        if (s.type == SRC_PAXIS || s.type == SRC_PBTN) {                  // az első megfelelő funkciójú láb
            uint8_t want = s.type == SRC_PAXIS ? PF_AXIS : PF_BUTTON;
            if (c.m->pio[s.index].func != want) for (uint8_t k = 0; k < lim; k++) if (c.m->pio[k].func == want) { s.index = k; break; }
        }
        if (s.type == SRC_AXIS && s.index >= LINK_MAX_AXES) s.index = 0;
        if (s.type == SRC_VIRT && s.index >= LINK_MAX_VIRT) s.index = 0;
        if (s.type == SRC_VAXIS && s.index >= LINK_MAX_VAXIS) s.index = 0;
        if (s.type != SRC_NONE && s.weight == 0) s.weight = 100;
    });
}
void cb_axis(int32_t v, void*)   { mutate([&](WireMix& s) { s.index = (uint8_t)(v - 1); }); }
void cb_btn(int32_t v, void*)    { mutate([&](WireMix& s) { s.index = (uint8_t)(v - 1); }); }
void cb_virt(int i, void*)       { mutate([&](WireMix& s) { s.index = (uint8_t)i; }); }
void cb_vax(int i, void*)        { mutate([&](WireMix& s) { s.index = (uint8_t)i; }); }
void cb_pio(int i, void*)        { mutate([&](WireMix& s) { s.index = (uint8_t)i; }); }
void cb_weight(int32_t v, void*) { mutate([&](WireMix& s) { s.weight = (int8_t)v; }); }
void cb_target(int i, void*)     { mutate([&](WireMix& s) { s.target = (uint8_t)i; }); }
void cb_mode(int i, void*)       { mutate([&](WireMix& s) { s.btn_mode = (uint8_t)i; }); }

void learned(bool ok, const TeachResult& r, void*) {
    if (!ok || !c.open) return;
    mutate([&](WireMix& s) { s.type = r.type; s.index = r.index; if (s.weight == 0) s.weight = 100; });
}
void learn_click(lv_event_t*) {
    char t[64]; snprintf(t, sizeof t, "Learn  -  CH%d source %d", c.ch + 1, c.slot + 1);
    learn_start(t, TEACH_ANY, learned, nullptr);
}
void clear_done(bool ok, void*) {
    if (!ok || !c.open) return;
    mutate([&](WireMix& s) { s = WireMix{}; s.weight = 100; s.target = TGT_HIGH; });
}
void clear_click(lv_event_t*) {
    dialog_confirm("Clear this source?", "The input will no longer drive this channel. Weight and mode go back to defaults.",
                   "Hold to clear", BAD, true, clear_done, nullptr);
}
void back_click(lv_event_t*) { mixsrc_close(); if (c.onBack) c.onBack(); }
} // namespace

const char* src_label(const WireMix& s, char* b, size_t n) {
    if (s.type == SRC_AXIS)        snprintf(b, n, "Axis %d", s.index + 1);
    else if (s.type == SRC_BUTTON) snprintf(b, n, "Button %d", s.index + 1);
    else if (s.type == SRC_VIRT)   virt_label(s.index, b, n);
    else if (s.type == SRC_VAXIS)  vax_label(s.index, b, n);
    else if (s.type == SRC_PAXIS || s.type == SRC_PBTN) pio_src_label(s.index, s.type == SRC_PAXIS, b, n);
    else if (s.type == SRC_LOGIC)  snprintf(b, n, "Logic L%d", s.index + 1);
    else                           snprintf(b, n, "Not assigned");
    return b;
}
const char* src_summary(const WireMix& s, char* b, size_t n) {
    char l[24]; src_label(s, l, sizeof l);
    if (s.type == SRC_AXIS || s.type == SRC_VAXIS || s.type == SRC_PAXIS) snprintf(b, n, "%s  -  weight %+d%%", l, s.weight);
    else if (s.type == SRC_BUTTON || s.type == SRC_VIRT || s.type == SRC_PBTN || s.type == SRC_LOGIC) snprintf(b, n, "%s  -  to %s%s", l, TARGET_OPTS[s.target > 2 ? 2 : s.target], s.btn_mode == BTN_STICKY ? ", sticky" : "");
    else                           snprintf(b, n, "Tap to assign an input");
    return b;
}

void mixsrc_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)()) {
    c.m = m; c.link = link; c.onBack = onBack;
    c.page = make_plain(parent, 0, 0, SCR_W, CONTENT_H); lv_obj_add_flag(c.page, LV_OBJ_FLAG_HIDDEN);
    c.back = back_button(c.page); lv_obj_add_event_cb(c.back, back_click, LV_EVENT_CLICKED, nullptr);
    c.title = make_title(c.page, "CH1 - Source 1", F20, TEXT); lv_obj_set_pos(c.title, 128, 12);
    c.bar = make_bar(c.page, 84, 10, true, ACC2, ACC, -100, 100); lv_obj_set_pos(c.bar, 308, 19);
    c.val = make_label(c.page, "", F14, TEXT); lv_obj_set_width(c.val, 60); lv_obj_set_style_text_align(c.val, LV_TEXT_ALIGN_RIGHT, 0); lv_obj_set_pos(c.val, 402, 16);

    c.list = make_list(c.page, 50, CONTENT_H - 50);
    static const NumSpec sAx = { 1, LINK_MAX_AXES, 1, 0, "", "Axis number" };
    static const NumSpec sBt = { 1, 32, 1, 0, "", "Button number" };
    static const NumSpec sWt = { -100, 100, 1, 0, "%", "Source weight" };
    lv_obj_t* r;
    r = row_card(c.list, "Input type", "What drives this channel"); c.typeCard = r;
    c.type = choice_field_create(r, "Input type", TYPE_OPTS, 8, 0, cb_type, nullptr); row_right(c.type);
    r = row_card(c.list, "Learn input", "", &c.learnHint); c.learnCard = r;
    c.learnBtn = pill_button(r, LV_SYMBOL_PLAY "  Learn", 132, ACC); row_right(c.learnBtn);
    lv_obj_add_event_cb(c.learnBtn, learn_click, LV_EVENT_CLICKED, nullptr);
    r = row_card(c.list, "Axis number", "Or pick it by number"); c.axisCard = r;
    c.axisF = num_field_create(r, sAx, 1, cb_axis, nullptr); row_right(c.axisF);
    r = row_card(c.list, "Button number", "Or pick it by number"); c.btnCard = r;
    c.btnF = num_field_create(r, sBt, 1, cb_btn, nullptr); row_right(c.btnF);
    r = row_card(c.list, "Virtual button", "On the home screen"); c.virtCard = r;
    c.virtF = choice_field_create(r, "Virtual button", home_virt_opts(), LINK_MAX_VIRT, 0, cb_virt, nullptr); row_right(c.virtF);
    r = row_card(c.list, "Virtual axis", "Slider / 6-pos switch on screen"); c.vaxCard = r;
    c.vaxF = choice_field_create(r, "Virtual axis", home_vax_opts(), LINK_MAX_VAXIS, 0, cb_vax, nullptr); row_right(c.vaxF);
    r = row_card(c.list, "Panel pin", "", &c.pioWarn); c.pioCard = r;                 // System > Panel I/O
    c.pioF = choice_field_create(r, "Panel pin", pio_opts(), LINK_PANEL_PINS, 0, cb_pio, nullptr); row_right(c.pioF);
    r = row_card(c.list, "Panel pot", "", &c.paxWarn); c.paxCard = r;                 // JP1 IO49-52 vagy ADS1115 A0-A3
    c.paxF = choice_field_create(r, "Panel pot", pio_opts(), LINK_PANEL_SLOTS, 0, cb_pio, nullptr); row_right(c.paxF);
    r = row_card(c.list, "Logic switch", "Model > Logic switches"); c.lsCard = r;
    c.lsF = choice_field_create(r, "Mix logic switch", logic_ls_opts(), LS_MAX, 0, cb_virt, nullptr); row_right(c.lsF);
    r = row_card(c.list, "Weight", "Negative = reversed"); c.wCard = r;
    c.weight = num_field_create(r, sWt, 100, cb_weight, nullptr); row_right(c.weight);
    r = row_card(c.list, "Pushes toward", "Where the button drives the channel"); c.tgtCard = r;
    c.target = choice_field_create(r, "Pushes toward", TARGET_OPTS, 3, 2, cb_target, nullptr); row_right(c.target);
    r = row_card(c.list, "Button action", "Sticky toggles on each press"); c.modeCard = r;
    c.mode = choice_field_create(r, "Button action", BMODE_OPTS, 2, 0, cb_mode, nullptr); row_right(c.mode);
    r = row_card(c.list, "Clear source", "Remove the assignment"); c.clearCard = r;
    c.clearBtn = pill_button(r, LV_SYMBOL_TRASH "  Clear", 132, BAD); row_right(c.clearBtn);
    lv_obj_add_event_cb(c.clearBtn, clear_click, LV_EVENT_CLICKED, nullptr);
}

void mixsrc_refresh() {
    if (!c.open) return;
    const WireMix& s = cur(); char b[40];
    snprintf(b, sizeof b, "CH%d - Source %d", c.ch + 1, c.slot + 1); set_title(c.title, b);
    int t = (s.type <= SRC_BUTTON || (s.type >= SRC_VIRT && s.type <= SRC_LOGIC)) ? s.type : SRC_NONE;
    if (t != c.lastType) { c.lastType = t; layout_visibility(t); }
    if (!choice_field_busy(c.type)) choice_field_set(c.type, type_idx((uint8_t)t));
    home_virt_opts();                                                     // a nevek frissítése (a szerkesztőben átnevezhetők)
    if (t == SRC_VIRT && !choice_field_busy(c.virtF)) choice_field_set(c.virtF, s.index < LINK_MAX_VIRT ? s.index : 0);
    logic_ls_opts();
    if (t == SRC_LOGIC && !choice_field_busy(c.lsF)) choice_field_set(c.lsF, s.index < LS_MAX ? s.index : 0);
    home_vax_opts();
    if (t == SRC_VAXIS && !choice_field_busy(c.vaxF)) choice_field_set(c.vaxF, s.index < LINK_MAX_VAXIS ? s.index : 0);
    pio_opts();
    if ((t == SRC_PAXIS && s.index < LINK_PANEL_SLOTS) || (t == SRC_PBTN && s.index < LINK_PANEL_PINS)) {
        lv_obj_t* f = t == SRC_PAXIS ? c.paxF : c.pioF; lv_obj_t* w = t == SRC_PAXIS ? c.paxWarn : c.pioWarn;
        if (!choice_field_busy(f)) choice_field_set(f, s.index);
        uint8_t want = t == SRC_PAXIS ? PF_AXIS : PF_BUTTON; const char* h = "";
        if (c.m->pio[s.index].func != want) h = t == SRC_PAXIS ? "Not set up as a pot!" : "Not set up as a button!";
        else if (!c.m->prof.panel_io) h = "Off in this model!";
        else if (linkSlotIsAds(s.index) && c.m->have_fast && c.m->fast.ads_addr < 0x48) h = "ADS1115 not found!";
        set_text_if_changed(w, h);
        lv_obj_set_style_text_color(w, col(WARN), 0);
    }
    char l[24]; src_label(s, l, sizeof l);
    snprintf(b, sizeof b, "Now: %s", l); set_text_if_changed(c.learnHint, b);
    if (t == SRC_AXIS   && !num_field_busy(c.axisF)) num_field_set(c.axisF, s.index + 1);
    if (t == SRC_BUTTON && !num_field_busy(c.btnF))  num_field_set(c.btnF, s.index + 1);
    if (!num_field_busy(c.weight)) num_field_set(c.weight, s.weight);
    if (!choice_field_busy(c.target)) choice_field_set(c.target, s.target > 2 ? 2 : s.target);
    if (!choice_field_busy(c.mode))   choice_field_set(c.mode, s.btn_mode > 1 ? 0 : s.btn_mode);
}

void mixsrc_open(int ch, int slot) {
    c.ch = ch; c.slot = slot; c.open = true; c.lastType = -1;
    lv_obj_remove_flag(c.page, LV_OBJ_FLAG_HIDDEN); mixsrc_refresh(); fx_reveal(c.page, FX_FWD);
    lv_obj_scroll_to_y(c.list, 0, LV_ANIM_OFF);
}
void mixsrc_close() { if (!c.open) return; c.open = false; lv_obj_add_flag(c.page, LV_OBJ_FLAG_HIDDEN); }
bool mixsrc_is_open() { return c.open; }

void mixsrc_update() {
    if (!c.open) return;
    const WireMix& s = cur(); const WireFast& f = c.m->fast; char b[16];
    if (s.type == SRC_AXIS && s.index < f.num_axes) {
        int v = f.axes[s.index] * 100 / 32768; lv_bar_set_value(c.bar, v, LV_ANIM_OFF);
        snprintf(b, sizeof b, "%+d", v); set_text_if_changed(c.val, b);
    } else if (s.type == SRC_BUTTON) {
        bool on = s.index < 32 && ((f.buttons >> s.index) & 1u);
        lv_bar_set_value(c.bar, on ? 100 : 0, LV_ANIM_OFF); set_text_if_changed(c.val, on ? "ON" : "off");
        lv_obj_set_style_text_color(c.val, col(on ? OK : MUTED), 0);
    } else { lv_bar_set_value(c.bar, 0, LV_ANIM_OFF); set_text_if_changed(c.val, ""); }
}

lv_obj_t* mixsrc_page() { return c.page; }
lv_obj_t* mixsrc_dbg_back() { return c.back; }
lv_obj_t* mixsrc_dbg_learn() { return c.learnBtn; }
lv_obj_t* mixsrc_dbg_clear() { return c.clearBtn; }

} // namespace ui
