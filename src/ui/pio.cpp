#include "pio.h"
#include "fx.h"
#include "theme.h"
#include "widgets.h"
#include "iox.h"
#include <stdio.h>
#include <string.h>

namespace ui {

// ═══════════════════════════════════════════════════════════════════════════════
//  System > Panel I/O
//    main view:  "Use in this model" switch, below it the 7 pins: function (Off / Button / Pot), live value;
//              below them the state of the I2C ADS1115 and its four inputs (Off / Pot)
//              finally the RP2040 I/O expander: state, its pressed buttons, four potentiometers
//    pin view:   function, direction, live value with a bar; for a potentiometer deadband and calibration (end points, centre)
// ═══════════════════════════════════════════════════════════════════════════════
namespace {
constexpr int WW = SCR_W - 16;
const char* const FUNC_D[] = { "Off", "Button" };
const char* const FUNC_A[] = { "Off", "Button", "Pot / axis" };
const char* const DIR_BTN[] = { "To GND", "To 3V3" };
const char* const DIR_AX[]  = { "Normal", "Reversed" };
const char* const FUNC_ADS[] = { "Off", "Pot / axis" };      // for the ADS the picker's 1 = PF_AXIS
// titles of the fields ("IO49 function"): persistent text is needed, the picker keeps the pointer
const char* slot_title(int i, bool dir) {
    static char t[2][LINK_PANEL_SLOTS][28];
    snprintf(t[dir][i], sizeof t[0][0], "%s %s", pio_pin_name(i), dir ? "direction" : "function"); return t[dir][i];
}
const NumSpec DB_SPEC = { 0, 25, 1, 0, "%", "Deadband" };

struct Ctx {
    Model* m = nullptr; LinkClient* link = nullptr; void (*onBack)() = nullptr;
    lv_obj_t *page = nullptr, *title = nullptr, *back = nullptr, *list = nullptr;
    bool open = false, dirty = false; int edit = -1;
    lv_obj_t *live[LINK_PANEL_SLOTS] = {}, *editBtn[LINK_PANEL_SLOTS] = {}, *use = nullptr, *adsState = nullptr, *ioxState = nullptr, *ioxBtns = nullptr;
    lv_obj_t *dLive = nullptr, *dBar = nullptr, *calBtn = nullptr, *calLbl = nullptr, *calText = nullptr, *calReset = nullptr;
    int calStep = 0; int16_t cmin = 4095, cmax = 0;
    uint32_t seenRev = 0;
} c;

bool analog(int i) { return i >= 3; }
bool ads(int i) { return linkSlotIsAds((uint8_t)i); }
bool iox(int i) { return linkSlotIsIox((uint8_t)i); }
bool potOnly(int i) { return i >= LINK_PANEL_PINS; }        // ADS or expander: no "Button"
int  rawMax(int i) { return potOnly(i) ? 32767 : 4095; }
// list of the function picker and conversion between the selected index <-> PF_* (no "Button" for the ADS)
const char* const* func_opts(int i, int* n) { if (potOnly(i)) { *n = 2; return FUNC_ADS; } *n = analog(i) ? 3 : 2; return analog(i) ? FUNC_A : FUNC_D; }
int  func_to_idx(int i, uint8_t f) { if (f > PF_AXIS) f = PF_OFF; return potOnly(i) ? (f == PF_AXIS ? 1 : 0) : f; }
uint8_t idx_to_func(int i, int k) { return potOnly(i) ? (k ? PF_AXIS : PF_OFF) : (uint8_t)k; }
void ads_state_text(char* b, size_t n) {
    uint8_t a = c.m->have_fast ? c.m->fast.ads_addr : 0;
    if (a >= 0x48) snprintf(b, n, "Found at 0x%02X", a);
    else if (a == 1) snprintf(b, n, "Not found - check SDA, SCL, 3V3, GND");
    else snprintf(b, n, "Not used (no input set to Pot)");
}
uint8_t iox_status() { return c.m->have_fast ? c.m->fast.iox : 0; }
void iox_state_text(char* b, size_t n) {
    uint8_t s = iox_status();
    if (s == 2) snprintf(b, n, "Connected");
    else if (s == 1) snprintf(b, n, "Not found - " BOARD_IOX_WIRE ", and GND");
    else snprintf(b, n, "Off - the input device uses this serial port");
}
void iox_btn_text(char* b, size_t n) {
    if (iox_status() != 2) { snprintf(b, n, "-"); return; }
    uint32_t v = c.m->fast.pio_btn >> LINK_PANEL_PINS; int k = 0; b[0] = 0;
    for (int i = 0; i < IOX_BTNS && k < (int)n - 8; i++) if ((v >> i) & 1u) k += snprintf(b + k, n - k, "%sGP%d", k ? ", " : "Pressed: ", IOX_BTN_GPIO0 + i);
    if (!k) snprintf(b, n, "None pressed");
}
void vis(lv_obj_t* o, bool s) { if (!o) return; if (s) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }
lv_obj_t* sec(const char* t) { lv_obj_t* l = make_title(c.list, t, F14, ACC); lv_obj_set_style_pad_top(l, SY(10), 0); lv_obj_set_style_pad_left(l, 6, 0); return l; }
lv_obj_t* note(const char* t) { lv_obj_t* l = make_label(c.list, t, F14, DIM); lv_obj_set_width(l, WW - 12); lv_obj_set_style_pad_left(l, 6, 0); return l; }

void set_pin(int i, const WirePanelPin& w) { c.link->setPanelPin((uint8_t)i, w); }
void live_text(int i, char* b, size_t n) {
    const WirePanelPin& p = c.m->pio[i];
    if (!c.m->have_fast) { snprintf(b, n, "-"); return; }
    if (ads(i) && p.func == PF_AXIS && c.m->fast.ads_addr < 0x48) { snprintf(b, n, "No ADS1115"); return; }
    if (iox(i) && p.func == PF_AXIS && iox_status() != 2) { snprintf(b, n, "No expander"); return; }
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
    sec(BOARD_PANEL_TITLE);
    for (int i = 0; i < LINK_PANEL_SLOTS; i++) {
        if (!pio_src_here(true, i)) continue;                    // no such pin on this board
        const WirePanelPin& p = c.m->pio[i];
        if (i == LINK_PANEL_PINS) {
            sec(BOARD_ADS_TITLE);
            r = row_card(c.list, "ADS1115", "", &c.adsState); lv_obj_set_width(c.adsState, 400);
        }
        if (i == LINK_PANEL_IOX0) {
            sec("RP2040 I/O expander");
            r = row_card(c.list, "Expander", "", &c.ioxState); lv_obj_set_width(c.ioxState, 400);
            r = row_card(c.list, "Buttons GP2-GP15", "", &c.ioxBtns); lv_obj_set_width(c.ioxBtns, 430); lv_label_set_long_mode(c.ioxBtns, LV_LABEL_LONG_DOT);
        }
        snprintf(t, sizeof t, "%s%s", pio_pin_name(i), (analog(i) && !potOnly(i)) ? "  (analog)" : "");
        r = row_card(c.list, t, "", &c.live[i]); lv_obj_set_width(c.live[i], 190); lv_label_set_long_mode(c.live[i], LV_LABEL_LONG_DOT);
        int nf; const char* const* fo = func_opts(i, &nf);
        lv_obj_t* f = choice_field_create(r, slot_title(i, false), fo, nf, func_to_idx(i, p.func), [](int k, void* u) {
            int idx = (int)(intptr_t)u; WirePanelPin w = c.m->pio[idx]; w.func = idx_to_func(idx, k); set_pin(idx, w); c.dirty = true;
        }, (void*)(intptr_t)i);
        lv_obj_set_width(f, 150); row_right(f);
        lv_obj_t* lbl = lv_obj_get_child(f, 0); if (lbl) lv_obj_set_width(lbl, 150 - 4 - 56);
        if (p.func != PF_OFF) {
            c.editBtn[i] = pill_button(r, LV_SYMBOL_EDIT, 52, 0); lv_obj_align(c.editBtn[i], LV_ALIGN_RIGHT_MID, -10 - 150 - 8, 0);
            lv_obj_add_event_cb(c.editBtn[i], [](lv_event_t* e) { c.edit = (int)(intptr_t)lv_event_get_user_data(e); c.calStep = 0; c.dirty = true; }, LV_EVENT_CLICKED, (void*)(intptr_t)i);
        }
    }
    note("One pin = one button or one pot (" BOARD_PANEL_EITHER " can be either). Buttons switch to GND (internal pull-up) or "
         "to 3V3; pots go between 3V3 and GND with the wiper on the pin. In a channel pick Input type = Panel pot / "
         "Panel button. The pins are read every 0.5 ms.");
    note("ADS1115: VDD to 3V3 (not 5 V), GND, SDA, SCL; ADDR to GND. Pots between 3V3 and GND, wipers on A0-A3. "
         "16-bit and quiet, but it measures one input at a time: about 1.3 ms per input in use, so switch "
         "off the ones you do not need.");
    note("Expander (RP2040-Zero): 5V, GND, " BOARD_IOX_WIRE ". Buttons and switches between GP2-GP15 and GND, always on; "
         "pots between 3V3 and GND, wipers on GP26-GP29. If it stops answering while a model uses it, the channels go to failsafe.");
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
    lv_obj_t* f = choice_field_create(r, slot_title(i, false), fo, nf, func_to_idx(i, p.func), [](int k, void*) {
        WirePanelPin w = c.m->pio[c.edit]; w.func = idx_to_func(c.edit, k); set_pin(c.edit, w); c.dirty = true; }, nullptr); row_right(f);
    if (p.func == PF_OFF) return;
    r = row_card(c.list, ax ? "Direction" : "Button switches", ax ? "" : "GND: internal pull-up");
    f = choice_field_create(r, slot_title(i, true), ax ? DIR_AX : DIR_BTN, 2, p.invert ? 1 : 0, [](int k, void*) {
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
        if (iox(c.edit)) { w.min = 800; w.center = 16380; w.max = 31960; }
        else if (ads(c.edit)) { w.min = 200; w.center = 13200; w.max = 26200; } else { w.min = 100; w.center = 2048; w.max = 3995; }
        set_pin(c.edit, w); c.calStep = 0; cal_show();
    }, LV_EVENT_CLICKED, nullptr);
    cal_show();
}

void rebuild() {
    c.dirty = false;
    memset(c.live, 0, sizeof c.live); memset(c.editBtn, 0, sizeof c.editBtn);
    c.use = c.dLive = c.dBar = c.calBtn = c.calLbl = c.calText = c.calReset = c.adsState = c.ioxState = c.ioxBtns = nullptr;
    int y = lv_obj_get_scroll_y(c.list);
    lv_obj_clean(c.list);
    if (c.edit >= LINK_PANEL_SLOTS) c.edit = -1;
    if (c.edit < 0) { set_title(c.title, "Panel I/O"); build_main(); }
    else { char t[24]; snprintf(t, sizeof t, "Panel I/O  -  %s", pio_pin_name(c.edit)); set_title(c.title, t); build_pin(); }
    lv_obj_update_layout(c.list); lv_obj_scroll_to_y(c.list, y, LV_ANIM_OFF);
}
} // namespace

const char* pio_pin_name(int i) {
    static char n[LINK_PANEL_SLOTS][16];
    if (i < 0 || i >= LINK_PANEL_SLOTS) return "IO?";
    if (iox(i))      snprintf(n[i], sizeof n[0], "Exp GP%d", IOX_ADC_GPIO0 + i - LINK_PANEL_IOX0);
    else if (ads(i)) snprintf(n[i], sizeof n[0], "ADS A%d", i - LINK_PANEL_PINS);
    else if (LINK_PANEL_GPIO[i] >= 0) snprintf(n[i], sizeof n[0], "IO%d", LINK_PANEL_GPIO[i]);
    else             snprintf(n[i], sizeof n[0], "No pin %d", i + 1);         // can occur in a model saved on another board
    return n[i];
}
const char* pio_src_label(int i, bool axis, char* b, size_t n) {
    if (!axis && i >= LINK_PANEL_PINS) snprintf(b, n, "Exp GP%d", IOX_BTN_GPIO0 + i - LINK_PANEL_PINS);
    else if (i >= LINK_PANEL_PINS) snprintf(b, n, "%s", pio_pin_name(i));
    else snprintf(b, n, "%s %s", pio_pin_name(i), axis ? "pot" : "button");
    return b;
}
bool pio_src_here(bool axis, int i) { (void)axis; return i >= LINK_PANEL_PINS || LINK_PANEL_GPIO[i] >= 0; }
int pio_src_at(bool axis, int pos) {
    int n = axis ? LINK_PANEL_SLOTS : LINK_PANEL_BTNS;
    for (int i = 0; i < n; i++) if (pio_src_here(axis, i) && pos-- == 0) return i;
    return -1;
}
int pio_src_pos(bool axis, int idx) {
    for (int k = 0, i; (i = pio_src_at(axis, k)) >= 0; k++) if (i == idx) return k;
    return -1;
}
const char* const* pio_opts(int* cnt) {
    static char txt[LINK_PANEL_BTNS][24]; static const char* opts[LINK_PANEL_BTNS];
    int k = 0;
    for (int i; (i = pio_src_at(false, k)) >= 0; k++) {
        char nm[16]; uint8_t f = c.m && i < LINK_PANEL_PINS ? c.m->pio[i].func : (uint8_t)PF_BUTTON;
        if (i < LINK_PANEL_PINS) snprintf(nm, sizeof nm, "%s", pio_pin_name(i)); else pio_src_label(i, false, nm, sizeof nm);
        snprintf(txt[k], sizeof txt[k], "%s  (%s)", nm, f == PF_AXIS ? "pot" : (f == PF_BUTTON ? "button" : "off"));
        opts[k] = txt[k];
    }
    if (cnt) *cnt = k;
    return opts;
}

void pio_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)()) {
    c.m = m; c.link = link; c.onBack = onBack;
    if (!parent) return;                            // only the references: the page is built when first opened (ui.cpp, need())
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
    char b[64];
    if (c.edit < 0) {
        for (int i = 0; i < LINK_PANEL_SLOTS; i++) if (c.live[i]) { live_text(i, b, sizeof b); set_text_if_changed(c.live[i], b); }
        if (c.ioxState) {
            iox_state_text(b, sizeof b); set_text_if_changed(c.ioxState, b);
            lv_obj_set_style_text_color(c.ioxState, col(iox_status() == 2 ? OK : (iox_status() == 1 ? WARN : DIM)), 0);
            char lb[96]; iox_btn_text(lb, sizeof lb); set_text_if_changed(c.ioxBtns, lb);
        }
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
lv_obj_t* pio_dbg_iox_state() { return c.ioxState; }
lv_obj_t* pio_dbg_iox_btns() { return c.ioxBtns; }
lv_obj_t* pio_dbg_title() { return c.title; }
lv_obj_t* pio_dbg_btn(const char* what, int i) {
    if (!strcmp(what, "edit"))     return (i >= 0 && i < LINK_PANEL_SLOTS) ? c.editBtn[i] : nullptr;
    if (!strcmp(what, "use"))      return c.use;
    if (!strcmp(what, "calstart") || !strcmp(what, "calnext")) return c.calBtn;
    if (!strcmp(what, "calreset")) return c.calReset;
    return nullptr;
}

} // namespace ui
