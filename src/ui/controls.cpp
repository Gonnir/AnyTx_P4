#include "controls.h"
#include "learn.h"
#include "textkb.h"
#include "home.h"
#include "pio.h"
#include "inputs.h"
#include "mixes.h"
#include "srcpick.h"
#include "fx.h"
#include "theme.h"
#include "widgets.h"
#include <stdio.h>
#include <string.h>

namespace ui {

namespace {
struct Ctx {
    Model* m = nullptr; LinkClient* link = nullptr; void (*onBack)() = nullptr;
    lv_obj_t *page = nullptr, *back = nullptr, *title = nullptr, *list = nullptr, *teach = nullptr, *make = nullptr;
    lv_obj_t *ctlHead = nullptr, *row[CTL_MAX] = {}, *hint[CTL_MAX] = {}, *trow[TRIM_MAX] = {}, *thint[TRIM_MAX] = {};
    bool open = false;
    // the wizard
    int step = 0; WireControl pend{}; int slot = -1; int trim = 0; uint8_t up = TRIM_BTN_NONE;
    int act = -1;           // for the menu of the control's row
} c;
void vis(lv_obj_t* o, bool show) { if (show) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }

const char* kind_name(uint8_t t) { return t == LSO_AXIS ? "Axis" : t == LSO_PAXIS ? "Panel pot" : t == LSO_PBTN ? "Panel button" : "Button"; }
void raw_name(uint8_t t, uint8_t i, char* b, size_t n) {
    if (t == LSO_PAXIS || t == LSO_PBTN) pio_src_label(i, t == LSO_PAXIS, b, n);
    else snprintf(b, n, "%s %d", kind_name(t), i + 1);
}
int find_ctl(uint8_t t, uint8_t i) { for (int k = 0; k < CTL_MAX; k++) if (c.m->ctl[k].type == t && c.m->ctl[k].idx == i) return k; return -1; }
int free_ctl() { for (int k = 0; k < CTL_MAX; k++) if (c.m->ctl[k].type == LSO_NONE) return k; return -1; }
int free_trim() {
    for (int t = 1; t <= TRIM_MAX; t++) {
        bool used = false; for (const auto& k : c.m->ctl) if (k.type && k.trim == t) used = true;
        if (!used && c.m->tbtn.up[t - 1] == TRIM_BTN_NONE && c.m->tbtn.dn[t - 1] == TRIM_BTN_NONE) return t;
    }
    return 0;
}
uint8_t code_of(const TeachResult& r) { return r.type == SRC_PBTN ? (uint8_t)(TRIM_BTN_PANEL0 + r.index) : r.index; }
bool is_axis(uint8_t t) { return t == LSO_AXIS || t == LSO_PAXIS; }

// ── the steps of the wizard (chained with lv_async_call so that the pop-ups do not open from each other's events) ──
void w_learn(void*);
void w_end() { c.step = 0; controls_refresh(); }
void w_more(void*) {
    c.step = 5;
    dialog_confirm("Teach another control?", "Sticks, pots, switches and buttons you teach get a name that the input, mix and switch pickers show.",
                   "Next", ACC, false, [](bool ok, void*) { if (ok) lv_async_call(w_learn, nullptr); else w_end(); }, nullptr);
}
void w_trim_dn(void*) {
    c.step = 4;
    char t[48]; char nm[CTL_NAME + 1]; snprintf(t, sizeof t, "%s: trim down button", io_name(c.pend.name, CTL_NAME, nm, sizeof nm));
    learn_start(t, TEACH_BUTTON_ONLY, [](bool ok, const TeachResult& r, void*) {
        if (ok && c.trim) {
            WireTrimBtns b = c.m->tbtn; b.up[c.trim - 1] = c.up; b.dn[c.trim - 1] = code_of(r); c.link->setTrimBtns(b);
            WireControl k = c.m->ctl[c.slot]; k.trim = (uint8_t)c.trim; c.link->setControl((uint8_t)c.slot, k);
            char m[40]; snprintf(m, sizeof m, LV_SYMBOL_OK "  Trim T%d taught", c.trim); toast(m, OK);
        }
        lv_async_call(w_more, nullptr);
    }, nullptr, true);
}
void w_trim_up(void*) {
    c.step = 3;
    char t[48]; char nm[CTL_NAME + 1]; snprintf(t, sizeof t, "%s: trim up button", io_name(c.pend.name, CTL_NAME, nm, sizeof nm));
    learn_start(t, TEACH_BUTTON_ONLY, [](bool ok, const TeachResult& r, void*) {
        if (!ok) { lv_async_call(w_more, nullptr); return; }
        c.up = code_of(r); lv_async_call(w_trim_dn, nullptr);
    }, nullptr, true);
}
void w_trim_ask(void*) {
    c.step = 3;
    char nm[CTL_NAME + 1], m[96]; snprintf(m, sizeof m, "Teach two buttons that trim %s up and down?", io_name(c.pend.name, CTL_NAME, nm, sizeof nm));
    dialog_confirm("Trim buttons", m, "Teach", ACC, false, [](bool ok, void*) {
        if (!ok) { lv_async_call(w_more, nullptr); return; }
        c.trim = c.m->ctl[c.slot].trim ? c.m->ctl[c.slot].trim : free_trim();
        if (!c.trim) { toast("All 8 trims are in use", WARN); lv_async_call(w_more, nullptr); return; }
        lv_async_call(w_trim_up, nullptr);
    }, nullptr);
}
void w_name(void*) {
    c.step = 2;
    char def[CTL_NAME + 1]; raw_name(c.pend.type, c.pend.idx, def, sizeof def);
    int k = find_ctl(c.pend.type, c.pend.idx);
    if (k >= 0 && c.m->ctl[k].name[0]) io_name(c.m->ctl[k].name, CTL_NAME, def, sizeof def);
    textkb_open_ex("Name this control", def, CTL_NAME, TK_FULL, [](bool ok, const char* t, void*) {
        if (!ok) { w_end(); return; }
        int k = find_ctl(c.pend.type, c.pend.idx); if (k < 0) k = free_ctl();
        if (k < 0) { toast("All 24 controls are in use", WARN); w_end(); return; }
        WireControl w = k >= 0 && c.m->ctl[k].type ? c.m->ctl[k] : WireControl{};
        w.type = c.pend.type; w.idx = c.pend.idx; io_set_name(w.name, CTL_NAME, t[0] ? t : "?");
        c.link->setControl((uint8_t)k, w); c.slot = k; c.pend = w;
        lv_async_call(is_axis(w.type) ? w_trim_ask : w_more, nullptr);
    }, nullptr);
}
void w_learn(void*) {
    c.step = 1;
    learn_start("Teach a control", TEACH_ANY, [](bool ok, const TeachResult& r, void*) {
        if (!ok) { w_end(); return; }
        c.pend = WireControl{}; c.pend.type = r.type; c.pend.idx = r.index;
        lv_async_call(w_name, nullptr);
    }, nullptr, true);
}

// ── menus of the rows ──
const char* const CTL_MENU[] = { "Rename", "Teach its trim buttons", "Delete" };
const char* const TRIM_MENU[] = { "Learn the up button", "Learn the down button", "Up: screen / panel button", "Down: screen / panel button", "Clear both" };
void ctl_menu(int i, void*) {
    int k = c.act; if (k < 0 || !c.m->ctl[k].type) return;
    c.pend = c.m->ctl[k]; c.slot = k;
    if (i == 0) lv_async_call(w_name, nullptr);
    else if (i == 1) { if (is_axis(c.pend.type)) lv_async_call(w_trim_ask, nullptr); else toast("Only sticks and pots have trims", WARN); }
    else {
        WireControl z{}; c.link->setControl((uint8_t)k, z); toast("Control removed", WARN);
    }
}
void pick_screen_btn(bool dn, int t) {
    static const char* opts[LINK_MAX_VIRT + LINK_PANEL_BTNS]; static char pl[LINK_PANEL_BTNS][24];
    const char* const* vo = home_virt_opts(); for (int i = 0; i < LINK_MAX_VIRT; i++) opts[i] = vo[i];
    int np = 0;
    for (int i; (i = pio_src_at(false, np)) >= 0; np++) {
        if (i < LINK_PANEL_PINS) snprintf(pl[np], sizeof pl[0], "Panel %s", pio_pin_name(i)); else pio_src_label(i, false, pl[np], sizeof pl[0]);
        opts[LINK_MAX_VIRT + np] = pl[np];
    }
    c.act = t; c.up = dn ? 1 : 0;
    int cur = 0; uint8_t code = dn ? c.m->tbtn.dn[t] : c.m->tbtn.up[t];
    if (code >= TRIM_BTN_VIRT0 && code < TRIM_BTN_VIRT0 + LINK_MAX_VIRT) cur = code - TRIM_BTN_VIRT0;
    else if (code >= TRIM_BTN_PANEL0 && code < TRIM_BTN_PANEL0 + LINK_PANEL_BTNS) { int k = pio_src_pos(false, code - TRIM_BTN_PANEL0); if (k >= 0) cur = LINK_MAX_VIRT + k; }
    choice_sheet_open(dn ? "Trim down button" : "Trim up button", opts, LINK_MAX_VIRT + np, cur, [](int i, void*) {
        int s = i < LINK_MAX_VIRT ? 0 : pio_src_at(false, i - LINK_MAX_VIRT); if (s < 0) return;
        uint8_t code = (uint8_t)(i < LINK_MAX_VIRT ? TRIM_BTN_VIRT0 + i : TRIM_BTN_PANEL0 + s);
        WireTrimBtns b = c.m->tbtn; if (c.up) b.dn[c.act] = code; else b.up[c.act] = code; c.link->setTrimBtns(b);
    }, nullptr);
}
void trim_menu(int i, void*) {
    int t = c.act; if (t < 0) return;
    if (i == 0 || i == 1) {
        char ti[40]; snprintf(ti, sizeof ti, "T%d trim %s button", t + 1, i ? "down" : "up");
        c.up = (uint8_t)i;
        static char tt[40]; snprintf(tt, sizeof tt, "%s", ti);
        lv_async_call([](void*) { learn_start(tt, TEACH_BUTTON_ONLY, [](bool ok, const TeachResult& r, void*) {
            if (!ok) return; WireTrimBtns b = c.m->tbtn; if (c.up) b.dn[c.act] = code_of(r); else b.up[c.act] = code_of(r); c.link->setTrimBtns(b);
        }, nullptr, true); }, nullptr);
    } else if (i == 2 || i == 3) { static int dn; dn = i == 3; lv_async_call([](void*) { pick_screen_btn(dn != 0, c.act); }, nullptr); }   // after the menu has closed
    else { WireTrimBtns b = c.m->tbtn; b.up[t] = b.dn[t] = TRIM_BTN_NONE; c.link->setTrimBtns(b); }
}

void back_click(lv_event_t*) { controls_close(); if (c.onBack) c.onBack(); }
} // namespace

const char* trim_btn_label(uint8_t v, char* b, size_t n) {
    if (v == TRIM_BTN_NONE) snprintf(b, n, "-");
    else if (v >= TRIM_BTN_VIRT0 && v < TRIM_BTN_VIRT0 + LINK_MAX_VIRT) virt_label(v - TRIM_BTN_VIRT0, b, n);
    else if (v >= TRIM_BTN_PANEL0 && v < TRIM_BTN_PANEL0 + LINK_PANEL_BTNS) src_name(LSO_PBTN, (uint8_t)(v - TRIM_BTN_PANEL0), b, n);
    else src_name(LSO_BUTTON, v, b, n);
    return b;
}

void controls_make_inputs(Model& m, LinkClient& link) {
    for (int k = 0; k < EXPO_MAX; k++) if (m.expo[k].src_type) link.setExpo((uint8_t)k, WireExpo{});
    for (int k = 0; k < MIXL_MAX; k++) if (m.mixl[k].src_type) link.setMixLine((uint8_t)k, WireMixLine{});
    int n = 0;
    for (const auto& ct : m.ctl) {
        if (!(ct.type == LSO_AXIS || ct.type == LSO_PAXIS) || n >= NUM_INPUTS) continue;
        WireName nm{}; for (int j = 0; j < IO_NAME && j < CTL_NAME; j++) nm.name[j] = ct.name[j];
        link.setInputName((uint8_t)n, nm);
        WireExpo e{}; e.chn = (uint8_t)n; e.src_type = ct.type; e.src_idx = ct.idx; e.weight = 100; e.curve = { CURVE_EXPO, 0 }; e.trim = ct.trim;
        link.setExpo((uint8_t)n, e);
        WireMixLine l{}; l.dest = (uint8_t)n; l.src_type = LSO_INPUT; l.src_idx = (uint8_t)n; l.weight = 100; l.curve = { CURVE_DIFF, 0 };
        link.setMixLine((uint8_t)n, l);
        WireOutput o = m.out[n]; io_set_name(o.name, IO_NAME, ""); memcpy(o.name, nm.name, IO_NAME); link.setOutput((uint8_t)n, o);
        n++;
    }
}

void controls_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)()) {
    c.m = m; c.link = link; c.onBack = onBack;
    if (!parent) return;                            // only the references: the page is built when first opened (ui.cpp, need())
    c.page = make_plain(parent, 0, 0, SCR_W, CONTENT_H); lv_obj_add_flag(c.page, LV_OBJ_FLAG_HIDDEN);
    c.back = back_button(c.page); lv_obj_add_event_cb(c.back, back_click, LV_EVENT_CLICKED, nullptr);
    c.title = make_title(c.page, "Controls", F20, TEXT); lv_obj_set_pos(c.title, 128, SY(12));
    c.list = make_list(c.page, HEAD_H, CONTENT_H - HEAD_H);
    lv_obj_t* r = row_card(c.list, "Teach wizard", "Move / press each control, name it");
    c.teach = pill_button(r, LV_SYMBOL_PLAY "  Start", 132, ACC); row_right(c.teach);
    lv_obj_add_event_cb(c.teach, [](lv_event_t*) { w_learn(nullptr); }, LV_EVENT_CLICKED, nullptr);
    for (int i = 0; i < CTL_MAX; i++) {
        lv_obj_t* cr = row_card(c.list, "", "", &c.hint[i]); c.row[i] = cr;
        make_pressable(cr, SEL);
        lv_obj_add_event_cb(cr, [](lv_event_t* e) { c.act = (int)(intptr_t)lv_event_get_user_data(e);
            choice_sheet_open("Control", CTL_MENU, 3, 0, ctl_menu, nullptr); }, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    }
    lv_obj_t* h = make_label(c.list, "TRIM BUTTONS", F12, MUTED); lv_obj_set_style_pad_left(h, 8, 0);
    for (int t = 0; t < TRIM_MAX; t++) {
        char tt[6]; snprintf(tt, sizeof tt, "T%d", t + 1);
        lv_obj_t* tr = row_card(c.list, tt, "", &c.thint[t]); c.trow[t] = tr;
        lv_obj_set_width(c.thint[t], 380); lv_label_set_long_mode(c.thint[t], LV_LABEL_LONG_DOT);
        make_pressable(tr, SEL);
        lv_obj_add_event_cb(tr, [](lv_event_t* e) { c.act = (int)(intptr_t)lv_event_get_user_data(e);
            choice_sheet_open("Trim buttons", TRIM_MENU, 5, 0, trim_menu, nullptr); }, LV_EVENT_CLICKED, (void*)(intptr_t)t);
    }
    r = row_card(c.list, "Inputs from controls", "Replace the model's inputs and mixes");
    c.make = pill_button(r, "Create", 132); row_right(c.make);
    lv_obj_add_event_cb(c.make, [](lv_event_t*) {
        dialog_confirm("Create inputs?", "Each taught stick and pot becomes an input (I1, I2, ...) with its trim, mixed 1:1 into CH1, CH2, ... "
                       "The model's current inputs and mixes are replaced.", "Hold to create", WARN, true,
                       [](bool ok, void*) { if (ok) { controls_make_inputs(*c.m, *c.link); toast(LV_SYMBOL_OK "  Inputs and mixes created", OK); } }, nullptr);
    }, LV_EVENT_CLICKED, nullptr);
    lv_obj_t* n = make_label(c.list, "Controls belong to the input device (saved with it on the SD card), so every model of this "
                                     "input device sees the same names and trim buttons.", F14, MUTED);
    lv_obj_set_width(n, 452); lv_label_set_long_mode(n, LV_LABEL_LONG_WRAP); lv_obj_set_style_pad_left(n, 6, 0);
}

void controls_refresh() {
    if (!c.open) return;
    int shown = 0;
    for (int i = 0; i < CTL_MAX; i++) {
        const WireControl& k = c.m->ctl[i];
        vis(c.row[i], k.type != LSO_NONE);
        if (!k.type) continue;
        shown++;
        char nm[CTL_NAME + 1], raw[28], h[64];
        io_name(k.name, CTL_NAME, nm, sizeof nm); raw_name(k.type, k.idx, raw, sizeof raw);
        { char up[CTL_NAME + 1]; int j = 0; for (; nm[j]; j++) up[j] = (nm[j] >= 'a' && nm[j] <= 'z') ? (char)(nm[j] - 32) : nm[j]; up[j] = 0;
          lv_obj_t* t = lv_obj_get_child(c.row[i], 0); if (t) set_text_if_changed(t, up); }
        if (k.trim) snprintf(h, sizeof h, "%s  -  trim T%d", raw, k.trim); else snprintf(h, sizeof h, "%s", raw);
        set_text_if_changed(c.hint[i], h);
    }
    (void)shown;
    for (int t = 0; t < TRIM_MAX; t++) {
        char u[28], d[28], h[100], owner[CTL_NAME + 1] = "";
        for (const auto& k : c.m->ctl) if (k.type && k.trim == t + 1) io_name(k.name, CTL_NAME, owner, sizeof owner);
        trim_btn_label(c.m->tbtn.up[t], u, sizeof u); trim_btn_label(c.m->tbtn.dn[t], d, sizeof d);
        snprintf(h, sizeof h, "%s%sup %s  /  down %s", owner, owner[0] ? ":  " : "", u, d);
        set_text_if_changed(c.thint[t], h);
    }
}

void controls_open() { c.open = true; vis(c.page, true); controls_refresh(); fx_reveal(c.page, FX_FWD); }
void controls_close() { if (!c.open) return; c.open = false; vis(c.page, false); }
bool controls_is_open() { return c.open; }
lv_obj_t* controls_dbg_back() { return c.back; }
lv_obj_t* controls_dbg_teach() { return c.teach; }
lv_obj_t* controls_dbg_row(int i) { return i >= 0 && i < CTL_MAX ? c.row[i] : nullptr; }
lv_obj_t* controls_dbg_trim(int t) { return t >= 0 && t < TRIM_MAX ? c.trow[t] : nullptr; }
lv_obj_t* controls_dbg_make() { return c.make; }
int       controls_dbg_step() { return c.step; }

} // namespace ui
