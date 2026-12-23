#include "output.h"
#include "fx.h"
#include "theme.h"
#include "widgets.h"
#include <stdio.h>
#include <string.h>

namespace ui {

static const char* const OUT_OPTS[]  = { "CRSF (ELRS)", "PPM trainer", "USB joystick" };
static const char* const WIRE_OPTS[] = { "2 pin  TX/RX", "2 pin  1-wire", "1 pin  " FORM_PIN_TX };
static const char* const POL_OPTS[]  = { "Positive", "Negative" };

namespace {
struct Ctx {
    Model* m = nullptr; LinkClient* link = nullptr; void (*onBack)() = nullptr;
    lv_obj_t *page = nullptr, *back = nullptr, *title = nullptr, *list = nullptr, *status = nullptr, *statusCard = nullptr;
    lv_obj_t *out = nullptr, *inv = nullptr, *wire = nullptr, *autoPol = nullptr, *ch = nullptr, *frame = nullptr, *pulse = nullptr, *pol = nullptr;
    lv_obj_t *cInv = nullptr, *cWire = nullptr, *cAuto = nullptr, *cCh = nullptr, *cFrame = nullptr, *cPulse = nullptr, *cPol = nullptr, *cNote = nullptr;
    lv_obj_t *cJoyMap = nullptr, *cJoyIn = nullptr, *cJoyPort = nullptr, *cJoyBtn = nullptr, *running = nullptr, *runCard = nullptr;
    bool open = false; int pendingWire = 0; int pendingOut = 0;
} c;

void vis(lv_obj_t* o, bool show) { if (show) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }
template <typename F> void mut(F f) { WireGlobal g = c.m->global; f(g); c.link->setGlobal(g); }
int wire_of(const WireGlobal& g) { return g.crsf_single_pin ? 2 : g.crsf_half_duplex ? 1 : 0; }

void wire_done(bool ok, void*) {
    if (!ok) { output_refresh(); return; }
    int st = c.pendingWire;
    mut([&](WireGlobal& g) { g.crsf_half_duplex = st >= 1; g.crsf_single_pin = st == 2; });
    c.link->commit(false); c.link->command(CMD_REBOOT, 0);                  // the original also saves and restarts
    toast(LV_SYMBOL_REFRESH "  Restarting AnyTx", WARN);
}
void wire_cb(int i, void*) {
    if (i == wire_of(c.m->global)) return;
    c.pendingWire = i;
    dialog_confirm("Change wiring?", "The new wiring is saved and AnyTx restarts to apply it. Reconnect the module first.", "Save and restart", WARN, false, wire_done, nullptr);
}
void out_done(bool ok, void*) {
    if (!ok) { output_refresh(); return; }
    mut([&](WireGlobal& g) { g.out_mode = (uint8_t)c.pendingOut; });          // the RP saves and restarts
    toast(LV_SYMBOL_REFRESH "  Restarting AnyTx", WARN);
}
void out_cb(int i, void*) {
    if (i == c.m->global.out_mode) return;
    c.pendingOut = i;
    // if the active profile has its own output, changing the device default does not restart now
    if (profile_effective_out(c.m->prof.out_sel, (uint8_t)i) == c.m->slow.out_mode) {
        mut([&](WireGlobal& g) { g.out_mode = (uint8_t)i; });
        toast(c.m->prof.out_sel ? "Saved - the active profile keeps its own output" : "Saved", OK);
        return;
    }
    dialog_confirm("Change output type?", i == 2 ? "AnyTx restarts as a USB joystick: plug the " FORM_USB_PORT " into the PC. USB controllers can't be used as input in this mode."
                                        : "The output type is saved and AnyTx restarts to apply it.", "Save and restart", WARN, false, out_done, nullptr);
}
void back_click(lv_event_t*) { output_close(); if (c.onBack) c.onBack(); }
} // namespace

void output_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)()) {
    c.m = m; c.link = link; c.onBack = onBack;
    if (!parent) return;                            // only the references: the page is built when first opened (ui.cpp, need())
    c.page = make_plain(parent, 0, 0, SCR_W, CONTENT_H); lv_obj_add_flag(c.page, LV_OBJ_FLAG_HIDDEN);
    c.back = back_button(c.page); lv_obj_add_event_cb(c.back, back_click, LV_EVENT_CLICKED, nullptr);
    c.title = make_title(c.page, "Output setup", F20, TEXT); lv_obj_set_pos(c.title, 128, SY(12));
    c.list = make_list(c.page, HEAD_H, CONTENT_H - HEAD_H);
    static const NumSpec sCh = { 2, 16, 1, 0, "", "PPM channels" };
    static const NumSpec sFr = { 5000, 40000, 500, 0, "us", "PPM frame" };
    static const NumSpec sPu = { 100, 1000, 50, 0, "us", "PPM pulse" };
    lv_obj_t* r;
    r = row_card(c.list, "Output", "Device default; a profile can override it");
    c.out = choice_field_create(r, "Output type", OUT_OPTS, (int)(sizeof OUT_OPTS / sizeof *OUT_OPTS), 0, out_cb, nullptr); row_right(c.out);
    r = row_card(c.list, "Running now", "", &c.running); c.runCard = r; lv_obj_set_width(c.running, 400);
    r = row_card(c.list, "Connection", "", &c.status); c.statusCard = r; lv_obj_set_width(c.status, 400);
    // CRSF
    r = row_card(c.list, "Inverted", "Line polarity of the CRSF signal"); c.cInv = r;
    c.inv = switch_create(r, false, [](bool on, void*) { mut([&](WireGlobal& g) { g.crsf_invert = on; }); }, nullptr); lv_obj_align(c.inv, LV_ALIGN_RIGHT_MID, -14, 0);
    r = row_card(c.list, "Wiring", "How the module is connected"); c.cWire = r;
    c.wire = choice_field_create(r, "CRSF wiring", WIRE_OPTS, 3, 0, wire_cb, nullptr); row_right(c.wire);
    r = row_card(c.list, "Auto polarity", "Find the receive polarity by itself"); c.cAuto = r;
    c.autoPol = switch_create(r, true, [](bool on, void*) { mut([&](WireGlobal& g) { g.crsf_auto_pol = on; }); }, nullptr); lv_obj_align(c.autoPol, LV_ALIGN_RIGHT_MID, -14, 0);
    // PPM
    r = row_card(c.list, "PPM channels", "Channels in each frame"); c.cCh = r;
    c.ch = num_field_create(r, sCh, 8, [](int32_t v, void*) { mut([&](WireGlobal& g) { g.ppm_channels = (uint8_t)v; }); }, nullptr); row_right(c.ch);
    r = row_card(c.list, "PPM frame", "Whole frame length"); c.cFrame = r;
    c.frame = num_field_create(r, sFr, 22500, [](int32_t v, void*) { mut([&](WireGlobal& g) { g.ppm_frame_us = (uint16_t)v; }); }, nullptr); row_right(c.frame);
    r = row_card(c.list, "PPM pulse", "Separator pulse width"); c.cPulse = r;
    c.pulse = num_field_create(r, sPu, 300, [](int32_t v, void*) { mut([&](WireGlobal& g) { g.ppm_pulse_us = (uint16_t)v; }); }, nullptr); row_right(c.pulse);
    r = row_card(c.list, "PPM polarity", "Idle level of the signal"); c.cPol = r;
    c.pol = choice_field_create(r, "PPM polarity", POL_OPTS, 2, 0, [](int i, void*) { mut([&](WireGlobal& g) { g.ppm_invert = (uint8_t)i; }); }, nullptr); row_right(c.pol);
    r = row_card(c.list, "Trainer port", FORM_PIN_TX " drives the radio's trainer input"); c.cNote = r;
    // USB joystick
    auto info = [&](const char* t, const char* txt) { lv_obj_t* l; lv_obj_t* rr = row_card(c.list, t, "", &l); lv_obj_set_width(l, 410);
                                                      lv_label_set_long_mode(l, LV_LABEL_LONG_DOT); lv_label_set_text(l, txt); lv_obj_set_style_text_color(l, col(MUTED), 0); return rr; };
    c.cJoyPort = info("USB port", FORM_USB_PORT " to the PC - no driver needed");
    c.cJoyMap  = info("Axes", "CH1-8  ->  X, Y, Z, Rx, Ry, Rz, Slider, Dial");
    c.cJoyBtn  = info("Buttons", "CH9-16 above +50%  ->  1-8,  below -50%  ->  9-16");
    c.cJoyIn   = info("Inputs", "Panel I/O, ADS1115, Pot/Btn UART, virtual (no USB)");
}

void output_refresh() {
    if (!c.open) return;
    const WireGlobal& g = c.m->global; const int run = c.m->slow.out_mode;
    // the setup rows belong to the running output (there is nothing to set for the joystick), the state is that of the running one too
    bool ppm = run == 1, joy = run == 2, crsf = !ppm && !joy;
    { char rb[80];
      if (c.m->prof.out_sel >= 1 && c.m->prof.out_sel <= 3) snprintf(rb, sizeof rb, "%s  -  set by the active profile", out_name(run));
      else snprintf(rb, sizeof rb, "%s  -  device default", out_name(run));
      set_text_if_changed(c.running, rb); }
    if (!choice_field_busy(c.out)) choice_field_set(c.out, g.out_mode < 3 ? g.out_mode : 0);
    vis(c.statusCard, !ppm); vis(c.cInv, crsf); vis(c.cWire, crsf); vis(c.cAuto, crsf);
    vis(c.cCh, ppm); vis(c.cFrame, ppm); vis(c.cPulse, ppm); vis(c.cPol, ppm); vis(c.cNote, ppm);
    vis(c.cJoyPort, joy); vis(c.cJoyMap, joy); vis(c.cJoyBtn, joy); vis(c.cJoyIn, joy);
    switch_set(c.inv, g.crsf_invert); switch_set(c.autoPol, g.crsf_auto_pol);
    if (!choice_field_busy(c.wire)) choice_field_set(c.wire, wire_of(g));
    if (!num_field_busy(c.ch)) num_field_set(c.ch, g.ppm_channels < 2 ? 2 : g.ppm_channels);
    if (!num_field_busy(c.frame)) num_field_set(c.frame, g.ppm_frame_us);
    if (!num_field_busy(c.pulse)) num_field_set(c.pulse, g.ppm_pulse_us);
    if (!choice_field_busy(c.pol)) choice_field_set(c.pol, g.ppm_invert ? 1 : 0);
    const Model& m = *c.m; char b[64];
    if (joy) { if (m.flag(LF_MODULE)) snprintf(b, sizeof b, LV_SYMBOL_OK "  PC connected - \"AnyTx Joystick\""); else snprintf(b, sizeof b, "Not connected - plug the " FORM_USB_PORT " into the PC"); }
    else if (m.flag(LF_MODULE)) snprintf(b, sizeof b, LV_SYMBOL_OK "  ELRS module answering"); else snprintf(b, sizeof b, "No answer from the module - check wiring and polarity");
    set_text_if_changed(c.status, b);
    lv_obj_set_style_text_color(c.status, col(m.flag(LF_MODULE) ? OK : WARN), 0);
}
void output_open() { c.open = true; vis(c.page, true); lv_obj_scroll_to_y(c.list, 0, LV_ANIM_OFF); output_refresh(); fx_reveal(c.list, FX_FWD); }
void output_close() { if (!c.open) return; c.open = false; vis(c.page, false); }
bool output_is_open() { return c.open; }

lv_obj_t* output_dbg_back() { return c.back; }
lv_obj_t* output_dbg_status() { return c.status; }
bool output_dbg_visible(const char* t) {
    lv_obj_t* o = nullptr;
    if (!strcmp(t, "Inverted")) o = c.cInv; else if (!strcmp(t, "Wiring")) o = c.cWire; else if (!strcmp(t, "Auto polarity")) o = c.cAuto;
    else if (!strcmp(t, "Axes")) o = c.cJoyMap; else if (!strcmp(t, "USB port")) o = c.cJoyPort;
   
    else if (!strcmp(t, "PPM channels")) o = c.cCh; else if (!strcmp(t, "PPM frame")) o = c.cFrame; else if (!strcmp(t, "PPM pulse")) o = c.cPulse; else if (!strcmp(t, "PPM polarity")) o = c.cPol;
    return o && !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN);
}

} // namespace ui
