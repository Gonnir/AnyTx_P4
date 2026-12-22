#include "pio.h"
#include "fx.h"
#include "theme.h"
#include "widgets.h"
#include <stdio.h>
#include <string.h>

namespace ui {

// ═══════════════════════════════════════════════════════════════════════════════
//  System > Panel I/O
//    főnézet:  "Use in this model" kapcsoló, alatta a 7 láb: funkció (Off / Button / Pot), élő érték;
//              alatta az I2C-s ADS1115 állapota és a négy bemenete (Off / Pot)
//    lábnézet: funkció, irány, élő érték sávval; potméternél holtsáv és kalibrálás (végállások, közép)
// ═══════════════════════════════════════════════════════════════════════════════
namespace {
constexpr int WW = SCR_W - 16;
const char* const FUNC_D[] = { "Off", "Button" };
const char* const FUNC_A[] = { "Off", "Button", "Pot / axis" };
const char* const DIR_BTN[] = { "To GND", "To 3V3" };
const char* const DIR_AX[]  = { "Normal", "Reversed" };
const char* const FUNC_ADS[] = { "Off", "Pot / axis" };      // az ADS-nél a választó 1 = PF_AXIS
const char* const FUNC_T[LINK_PANEL_SLOTS] = { "IO28 function", "IO29 function", "IO34 function", "IO49 function", "IO50 function", "IO51 function", "IO52 function",
                                               "ADS A0 function", "ADS A1 function", "ADS A2 function", "ADS A3 function" };
const char* const DIR_T[LINK_PANEL_SLOTS]  = { "IO28 direction", "IO29 direction", "IO34 direction", "IO49 direction", "IO50 direction", "IO51 direction", "IO52 direction",
                                               "ADS A0 direction", "ADS A1 direction", "ADS A2 direction", "ADS A3 direction" };
const NumSpec DB_SPEC = { 0, 25, 1, 0, "%", "Deadband" };

struct Ctx {
    Model* m = nullptr; LinkClient* link = nullptr; void (*onBack)() = nullptr;
    lv_obj_t *page = nullptr, *title = nullptr, *back = nullptr, *list = nullptr;
    bool open = false, dirty = false; int edit = -1;
    lv_obj_t *live[LINK_PANEL_SLOTS] = {}, *editBtn[LINK_PANEL_SLOTS] = {}, *use = nullptr, *adsState = nullptr;
    lv_obj_t *dLive = nullptr, *dBar = nullptr, *calBtn = nullptr, *calLbl = nullptr, *calText = nullptr, *calReset = nullptr;
    int calStep = 0; int16_t cmin = 4095, cmax = 0;
    uint32_t seenRev = 0;
} c;

bool analog(int i) { return i >= 3; }
bool ads(int i) { return linkSlotIsAds((uint8_t)i); }
int  rawMax(int i) { return ads(i) ? 32767 : 4095; }
// a funkció-választó listája és a választott index <-> PF_* átváltás (az ADS-nél nincs "Button")
const char* const* func_opts(int i, int* n) { if (ads(i)) { *n = 2; return FUNC_ADS; } *n = analog(i) ? 3 : 2; return analog(i) ? FUNC_A : FUNC_D; }
int  func_to_idx(int i, uint8_t f) { if (f > PF_AXIS) f = PF_OFF; return ads(i) ? (f == PF_AXIS ? 1 : 0) : f; }
uint8_t idx_to_func(int i, int k) { return ads(i) ? (k ? PF_AXIS : PF_OFF) : (uint8_t)k; }
void ads_state_text(char* b, size_t n) {
    uint8_t a = c.m->have_fast ? c.m->fast.ads_addr : 0;
    if (a >= 0x48) snprintf(b, n, "Found at 0x%02X", a);
    else if (a == 1) snprintf(b, n, "Not found - check SDA, SCL, 3V3, GND");
    else snprintf(b, n, "Not used (no input set to Pot)");
}
void vis(lv_obj_t* o, bool s) { if (!o) return; if (s) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }
lv_obj_t* sec(const char* t) { lv_obj_t* l = make_title(c.list, t, F14, ACC); lv_obj_set_style_pad_top(l, SY(10), 0); lv_obj_set_style_pad_left(l, 6, 0); return l; }
lv_obj_t* note(const char* t) { lv_obj_t* l = make_label(c.list, t, F14, DIM); lv_obj_set_width(l, WW - 12); lv_obj_set_style_pad_left(l, 6, 0); return l; }

void set_pin(int i, const WirePanelPin& w) { c.link->setPanelPin((uint8_t)i, w); }
void live_text(int i, char* b, size_t n) {
    const WirePanelPin& p = c.m->pio[i];
    if (!c.m->have_fast) { snprintf(b, n, "-"); return; }
    if (ads(i) && p.func == PF_AXIS && c.m->fast.ads_addr < 0x48) { snprintf(b, n, "No ADS1115"); return; }
    if (p.func == PF_BUTTON) snprintf(b, n, "%s", (c.m->fast.pio_btn >> i) & 1u ? "PRESSED" : "released");
    else if (p.func == PF_AXIS) { int pct = (int)c.m->fast.pio_val[i] * 100 / 32767; snprintf(b, n, "%d  -  %+d%%", c.m->fast.pio_raw[i], pct); }
    else snprintf(b, n, "Not used");
}

void cal_show() {
    if (!c.calText) return;
    if (c.calStep == 1) { set_text_if_changed(c.calText, "Move the pot to both ends, then tap Next."); set_text_if_changed(c.calLbl, "Next  " LV_SYMBOL_RIGHT); }
    else if (c.calStep == 2) { set_text_if_changed(c.calText, "Set it to the centre, then tap Save."); set_text_if_changed(c.calLbl, LV_SYMBOL_OK "  Save"); }
    else { char b[64]; const WirePanelPin& p = c.m->pio[c.edit]; snprintf(b, sizeof b, "min %d  centre %d  max %d", p.min, p.center, p.max); set_text_if_changed(c.calText, b); set_text_if_changed(c.calLbl, "Start"); }
}

void build_main() {
    char t[48]; lv_obj_t* r;
    r = row_card(c.list, "Use in this model", "Per profile");
    c.use = switch_create(r, c.m->prof.panel_io != 0, [](bool on, void*) {
        WireProfileMeta pm = c.m->prof; pm.panel_io = on ? 1 : 0; c.link->setProfileMeta(pm);
    }, nullptr);
    lv_obj_align(c.use, LV_ALIGN_RIGHT_MID, -14, 0);
    sec("JP1 pins");
    for (int i = 0; i < LINK_PANEL_SLOTS; i++) {
        const WirePanelPin& p = c.m->pio[i];
        if (i == LINK_PANEL_PINS) {
            sec("ADS1115 (I2C: JP1 SDA / SCL)");
            r = row_card(c.list, "ADS1115", "", &c.adsState); lv_obj_set_width(c.adsState, 400);
        }
        snprintf(t, sizeof t, "%s%s", pio_pin_name(i), (analog(i) && !ads(i)) ? "  (analog)" : "");
        r = row_card(c.list, t, "", &c.live[i]); lv_obj_set_width(c.live[i], 190); lv_label_set_long_mode(c.live[i], LV_LABEL_LONG_DOT);
        int nf; const char* const* fo = func_opts(i, &nf);
        lv_obj_t* f = choice_field_create(r, FUNC_T[i], fo, nf, func_to_idx(i, p.func), [](int k, void* u) {
            int idx = (int)(intptr_t)u; WirePanelPin w = c.m->pio[idx]; w.func = idx_to_func(idx, k); set_pin(idx, w); c.dirty = true;
        }, (void*)(intptr_t)i);
        lv_obj_set_width(f, 150); row_right(f);
        lv_obj_t* lbl = lv_obj_get_child(f, 0); if (lbl) lv_obj_set_width(lbl, 150 - 4 - 56);
        if (p.func != PF_OFF) {
            c.editBtn[i] = pill_button(r, LV_SYMBOL_EDIT, 52, 0); lv_obj_align(c.editBtn[i], LV_ALIGN_RIGHT_MID, -10 - 150 - 8, 0);
            lv_obj_add_event_cb(c.editBtn[i], [](lv_event_t* e) { c.edit = (int)(intptr_t)lv_event_get_user_data(e); c.calStep = 0; c.dirty = true; }, LV_EVENT_CLICKED, (void*)(intptr_t)i);
        }
    }
    note("One pin = one button or one pot (IO49-52 can be either). Buttons switch to GND (internal pull-up) or "
         "to 3V3; pots go between 3V3 and GND with the wiper on the pin. In a channel pick Input type = Panel pot / "
         "Panel button. The pins are read every 0.5 ms.");
    note("ADS1115: VDD to 3V3 (not 5 V), GND, SDA, SCL; ADDR to GND. Pots between 3V3 and GND, wipers on A0-A3. "
         "16-bit and quiet, but it measures one input at a time: about 1.3 ms per input in use, so switch "
         "off the ones you do not need.");
}

void build_pin() {
    int i = c.edit; const WirePanelPin& p = c.m->pio[i]; lv_obj_t* r; char t[48];
    bool ax = p.func == PF_AXIS;
    snprintf(t, sizeof t, "%s  -  %s", pio_pin_name(i), ax ? "pot / axis" : (p.func == PF_BUTTON ? "button" : "off"));
    sec(t);
    r = row_card(c.list, "Live value", "", &c.dLive); lv_obj_set_width(c.dLive, 200);
    if (ax) { c.dBar = make_bar(r, 150, SY(12), true, BAR2, BAR, -100, 100); lv_obj_align(c.dBar, LV_ALIGN_RIGHT_MID, -16, 0); }
    r = row_card(c.list, "Function", "");
    int nf; const char* const* fo = func_opts(i, &nf);
    lv_obj_t* f = choice_field_create(r, FUNC_T[i], fo, nf, func_to_idx(i, p.func), [](int k, void*) {
        WirePanelPin w = c.m->pio[c.edit]; w.func = idx_to_func(c.edit, k); set_pin(c.edit, w); c.dirty = true; }, nullptr); row_right(f);
    if (p.func == PF_OFF) return;
    r = row_card(c.list, ax ? "Direction" : "Button switches", ax ? "" : "GND: internal pull-up");
    f = choice_field_create(r, DIR_T[i], ax ? DIR_AX : DIR_BTN, 2, p.invert ? 1 : 0, [](int k, void*) {
        WirePanelPin w = c.m->pio[c.edit]; w.invert = (uint8_t)k; set_pin(c.edit, w); c.dirty = true; }, nullptr); row_right(f);
    if (!ax) { note("The change is taken at once (no delay), further changes are ignored for 15 ms against contact bounce."); return; }
    r = row_card(c.list, "Deadband", "Around the centre");
    f = num_field_create(r, DB_SPEC, p.deadband, [](int32_t v, void*) { WirePanelPin w = c.m->pio[c.edit]; w.deadband = (uint8_t)v; set_pin(c.edit, w); }, nullptr); row_right(f);
    r = row_card(c.list, "Calibration", "", &c.calText); lv_obj_set_width(c.calText, 290); lv_label_set_long_mode(c.calText, LV_LABEL_LONG_WRAP);
    c.calBtn = pill_button(r, "Start", 112, ACC); row_right(c.calBtn); c.calLbl = lv_obj_get_child(c.calBtn, 0);
    lv_obj_add_event_cb(c.calBtn, [](lv_event_t*) {
        if (c.calStep == 0) { c.calStep = 1; c.cmin = (int16_t)rawMax(c.edit); c.cmax = 0; }
        else if (c.calStep == 1) {
            if (c.cmax - c.cmin < rawMax(c.edit) / 10) { toast(LV_SYMBOL_WARNING "  Move the pot further - range too small", WARN); return; }
            c.calStep = 2;
        } else {
            WirePanelPin w = c.m->pio[c.edit]; int16_t ctr = c.m->fast.pio_raw[c.edit];
            if (ctr <= c.cmin || ctr >= c.cmax) ctr = (int16_t)((c.cmin + c.cmax) / 2);
            w.min = c.cmin; w.max = c.cmax; w.center = ctr; set_pin(c.edit, w);
            c.calStep = 0; toast(LV_SYMBOL_OK "  Calibration stored", OK);
        }
        cal_show();
    }, LV_EVENT_CLICKED, nullptr);
    r = row_card(c.list, "Reset calibration", "Back to full range");
    c.calReset = pill_button(r, LV_SYMBOL_REFRESH "  Reset", 112, WARN); row_right(c.calReset);
    lv_obj_add_event_cb(c.calReset, [](lv_event_t*) {
        WirePanelPin w = c.m->pio[c.edit];
        if (ads(c.edit)) { w.min = 200; w.center = 13200; w.max = 26200; } else { w.min = 100; w.center = 2048; w.max = 3995; }
        set_pin(c.edit, w); c.calStep = 0; cal_show();
    }, LV_EVENT_CLICKED, nullptr);
    cal_show();
}

void rebuild() {
    c.dirty = false;
    memset(c.live, 0, sizeof c.live); memset(c.editBtn, 0, sizeof c.editBtn);
    c.use = c.dLive = c.dBar = c.calBtn = c.calLbl = c.calText = c.calReset = c.adsState = nullptr;
    int y = lv_obj_get_scroll_y(c.list);
    lv_obj_clean(c.list);
    if (c.edit >= LINK_PANEL_SLOTS) c.edit = -1;
    if (c.edit < 0) { set_title(c.title, "Panel I/O"); build_main(); }
    else { char t[24]; snprintf(t, sizeof t, "Panel I/O  -  %s", pio_pin_name(c.edit)); set_title(c.title, t); build_pin(); }
    lv_obj_update_layout(c.list); lv_obj_scroll_to_y(c.list, y, LV_ANIM_OFF);
}
} // namespace

const char* pio_pin_name(int i) {
    static const char* const N[LINK_PANEL_SLOTS] = { "IO28", "IO29", "IO34", "IO49", "IO50", "IO51", "IO52", "ADS A0", "ADS A1", "ADS A2", "ADS A3" };
    return (i >= 0 && i < LINK_PANEL_SLOTS) ? N[i] : "IO?";
}
const char* pio_src_label(int i, bool axis, char* b, size_t n) {
    if (ads(i)) snprintf(b, n, "%s", pio_pin_name(i)); else snprintf(b, n, "%s %s", pio_pin_name(i), axis ? "pot" : "button");
    return b;
}
const char* const* pio_opts() {
    static char txt[LINK_PANEL_SLOTS][24]; static const char* opts[LINK_PANEL_SLOTS];
    for (int i = 0; i < LINK_PANEL_SLOTS; i++) {
        uint8_t f = c.m ? c.m->pio[i].func : 0;
        snprintf(txt[i], sizeof txt[i], "%s  (%s)", pio_pin_name(i), f == PF_AXIS ? "pot" : (f == PF_BUTTON ? "button" : "off"));
        opts[i] = txt[i];
    }
    return opts;
}

void pio_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)()) {
    c.m = m; c.link = link; c.onBack = onBack;
    if (!parent) return;                            // csak a hivatkozások: az oldal az első megnyitáskor épül fel (ui.cpp, need())
    c.page = make_plain(parent, 0, 0, SCR_W, CONTENT_H); vis(c.page, false);
    c.back = back_button(c.page);
    lv_obj_add_event_cb(c.back, [](lv_event_t*) {
        if (c.edit >= 0) { c.edit = -1; c.calStep = 0; c.dirty = true; return; }
        pio_close(); if (c.onBack) c.onBack();
    }, LV_EVENT_CLICKED, nullptr);
    c.title = make_title(c.page, "Panel I/O", F20, TEXT); lv_obj_set_pos(c.title, 128, SY(12));
    c.list = make_list(c.page, HEAD_H, CONTENT_H - HEAD_H);
}
void pio_open() { c.open = true; c.edit = -1; c.calStep = 0; rebuild(); lv_obj_scroll_to_y(c.list, 0, LV_ANIM_OFF); vis(c.page, true); fx_reveal(c.page, FX_FWD); c.seenRev = c.m->rev; }
void pio_close() { c.open = false; c.calStep = 0; if (c.page) vis(c.page, false); }
bool pio_is_open() { return c.open; }
void pio_refresh() { if (c.open && c.use) switch_set(c.use, c.m->prof.panel_io != 0); }

void pio_update() {
    if (!c.open) return;
    if (c.dirty) { int prev = c.edit; rebuild(); static int last = -2; if (prev != last) lv_obj_scroll_to_y(c.list, 0, LV_ANIM_OFF); last = c.edit; }
    char b[48];
    if (c.edit < 0) {
        for (int i = 0; i < LINK_PANEL_SLOTS; i++) if (c.live[i]) { live_text(i, b, sizeof b); set_text_if_changed(c.live[i], b); }
        if (c.adsState) {
            ads_state_text(b, sizeof b); set_text_if_changed(c.adsState, b);
            uint8_t a = c.m->have_fast ? c.m->fast.ads_addr : 0;
            lv_obj_set_style_text_color(c.adsState, col(a >= 0x48 ? OK : (a == 1 ? WARN : DIM)), 0);
        }
    }
    else {
        int i = c.edit; live_text(i, b, sizeof b); if (c.dLive) set_text_if_changed(c.dLive, b);
        if (c.dBar) lv_bar_set_value(c.dBar, (int)c.m->fast.pio_val[i] * 100 / 32767, LV_ANIM_OFF);
        if (c.calStep == 1) {
            int16_t r = c.m->fast.pio_raw[i];
            if (r < c.cmin) c.cmin = r;
            if (r > c.cmax) c.cmax = r;
            snprintf(b, sizeof b, "Move the pot to both ends, then tap Next.  %d .. %d", c.cmin, c.cmax);
            set_text_if_changed(c.calText, b);
        }
    }
}

lv_obj_t* pio_dbg_list() { return c.list; }
lv_obj_t* pio_dbg_back() { return c.back; }
lv_obj_t* pio_dbg_live(int i) { return (i >= 0 && i < LINK_PANEL_SLOTS) ? c.live[i] : nullptr; }
lv_obj_t* pio_dbg_ads_state() { return c.adsState; }
lv_obj_t* pio_dbg_title() { return c.title; }
lv_obj_t* pio_dbg_btn(const char* what, int i) {
    if (!strcmp(what, "edit"))     return (i >= 0 && i < LINK_PANEL_SLOTS) ? c.editBtn[i] : nullptr;
    if (!strcmp(what, "use"))      return c.use;
    if (!strcmp(what, "calstart") || !strcmp(what, "calnext")) return c.calBtn;
    if (!strcmp(what, "calreset")) return c.calReset;
    return nullptr;
}

} // namespace ui
