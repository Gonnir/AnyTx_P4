#include "diag.h"
#include "fx.h"
#include "theme.h"
#include "widgets.h"
#include <stdio.h>
#include <string.h>
#include <stdarg.h>

namespace ui {

enum Tab { TB_USB = 0, TB_RAW, TB_AXES, TB_LINK, TB_N };
static const char* const TAB_NAMES[TB_N] = { "USB", "Raw", "Axes", "Link" };

namespace {
struct Kv { lv_obj_t *row, *val; };
struct Ctx {
    Model* m = nullptr; LinkClient* link = nullptr; void (*onBack)() = nullptr;
    lv_obj_t *page = nullptr, *back = nullptr, *title = nullptr, *tabBtn[TB_N] = {}, *body[TB_N] = {};
    // USB
    lv_obj_t *verdict = nullptr, *verdictCard = nullptr, *verdictDot = nullptr;
    static const int NU = 17; Kv usb[NU]; 
    // raw
    lv_obj_t *hex1 = nullptr, *hex2 = nullptr, *rawInfo = nullptr;
    // axes
    lv_obj_t *axRow[LINK_MAX_AXES] = {}, *axBar[LINK_MAX_AXES] = {}, *axVal[LINK_MAX_AXES] = {}, *btnDot[32] = {}, *btnCap = nullptr;
    // link
    static const int NL = 8; Kv lk[NL]; lv_obj_t *lkVerdict = nullptr;
    int tab = TB_USB; bool open = false; char verdictTxt[80] = {}, hexTxt[64] = {};
} c;

void vis(lv_obj_t* o, bool show) { if (show) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }

Kv kv(lv_obj_t* list, const char* label) {
    lv_obj_t* r = make_card(list, 0, 0, 464, SY(40), SY(12));
    lv_obj_t* l = make_label(r, label, F14, MUTED); lv_obj_align(l, LV_ALIGN_LEFT_MID, 16, 0);
    lv_obj_t* v = make_label(r, "-", F16, TEXT); lv_label_set_long_mode(v, LV_LABEL_LONG_DOT); lv_obj_set_size(v, 250, LH(20));
    lv_obj_set_style_text_align(v, LV_TEXT_ALIGN_RIGHT, 0); lv_obj_align(v, LV_ALIGN_RIGHT_MID, -16, 0);
    return Kv{ r, v };
}
void set_tab(int t) {
    c.tab = t;
    for (int i = 0; i < TB_N; i++) {
        vis(c.body[i], i == t);
        lv_obj_set_style_border_color(c.tabBtn[i], col(i == t ? ACC : LINE), 0);
        lv_obj_set_style_bg_color(c.tabBtn[i], col(i == t ? SEL : CARD2), 0); lv_obj_set_style_bg_grad_color(c.tabBtn[i], col(i == t ? SEL : CARD2), 0);
    }
    fx_reveal(c.body[t], FX_TAB); diag_refresh();
}
void tab_click(lv_event_t* e) { set_tab((int)(intptr_t)lv_event_get_user_data(e)); }
void back_click(lv_event_t*) { diag_close(); if (c.onBack) c.onBack(); }

void setv(Kv& k, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
void setv(Kv& k, const char* fmt, ...) { char b[64]; va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a); set_text_if_changed(k.val, b); }

// the original diagnostic ladder: where the controller gets stuck
const char* usb_verdict(const WireDiag& d, uint32_t* color) {
    *color = WARN;
    if (d.mounts == 0)                       return "USB host not running - no device has enumerated";
    if (d.hid_mounts == 0)                   return "Device enumerated but is not HID";
    if (d.map_axes == 0 && !(d.flags & DG_RAW_MODE)) return "HID mounted but the descriptor gave no axes";
    if (d.reports == 0)                      return "Descriptor parsed but no data is arriving";
    *color = OK;                             return "Data is flowing - check the channel mapping";
}
} // namespace

void diag_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)()) {
    c.m = m; c.link = link; c.onBack = onBack;
    if (!parent) return;                            // only the references: the page is built when first opened (ui.cpp, need())
    c.page = make_plain(parent, 0, 0, SCR_W, CONTENT_H); lv_obj_add_flag(c.page, LV_OBJ_FLAG_HIDDEN);
    c.back = back_button(c.page); lv_obj_add_event_cb(c.back, back_click, LV_EVENT_CLICKED, nullptr);
    c.title = make_title(c.page, "Input info", F20, TEXT); lv_obj_set_pos(c.title, 128, SY(12));
    for (int i = 0; i < TB_N; i++) {
        lv_obj_t* b = pill_button(c.page, TAB_NAMES[i], 62, 0, SY(34)); lv_obj_set_pos(b, 270 + (i % 4) * 0 + 0, 0);
        c.tabBtn[i] = b;
    }
    // the tabs next to the title: 4 × 48 px
    for (int i = 0; i < TB_N; i++) { lv_obj_set_size(c.tabBtn[i], 48, SY(34)); lv_obj_set_pos(c.tabBtn[i], 270 + i * 52, SY(8)); lv_obj_add_event_cb(c.tabBtn[i], tab_click, LV_EVENT_CLICKED, (void*)(intptr_t)i); }
    for (int i = 0; i < TB_N; i++) { c.body[i] = make_list(c.page, HEAD_H, CONTENT_H - HEAD_H); vis(c.body[i], false); }

    // USB
    c.verdictCard = make_card(c.body[TB_USB], 0, 0, 464, SY(52), SY(14));
    c.verdictDot = lv_obj_create(c.verdictCard); lv_obj_remove_style_all(c.verdictDot); lv_obj_set_size(c.verdictDot, SY(14), SY(14)); lv_obj_set_style_radius(c.verdictDot, 7, 0); lv_obj_set_style_bg_opa(c.verdictDot, LV_OPA_COVER, 0); lv_obj_align(c.verdictDot, LV_ALIGN_LEFT_MID, 16, 0);
    c.verdict = make_label(c.verdictCard, "Waiting for data...", F14, TEXT); lv_label_set_long_mode(c.verdict, LV_LABEL_LONG_WRAP); lv_obj_set_width(c.verdict, 410); lv_obj_align(c.verdict, LV_ALIGN_LEFT_MID, 40, 0);
    static const char* const U[Ctx::NU] = { "Device (VID:PID)", "USB mounts", "HID / CDC mounts", "Descriptor length", "Axes / buttons found", "Reports received", "XInput reports", "Last report length", "Report age", "Decoded ok / failed", "Transfer errors", "USB task stalls", "HID recoveries", "Aborted transfers", "XInput endpoints", "Raw mode", "Report ID / PlayStation" };
    for (int i = 0; i < Ctx::NU; i++) c.usb[i] = kv(c.body[TB_USB], U[i]);
    // Raw
    lv_obj_t* rc = make_card(c.body[TB_RAW], 0, 0, 464, SY(120), SY(16));
    lv_obj_t* h = make_label(rc, "Last input report", F14, MUTED); lv_obj_set_pos(h, 16, SY(10));
    c.hex1 = make_label(rc, "", F24, ACC); lv_obj_set_pos(c.hex1, 16, SY(36));
    c.hex2 = make_label(rc, "", F24, ACC); lv_obj_set_pos(c.hex2, 16, SY(72));
    c.rawInfo = make_label(c.body[TB_RAW], "Decode an unknown controller by hand: move one control at a time and watch which byte changes.", F12, MUTED);
    lv_label_set_long_mode(c.rawInfo, LV_LABEL_LONG_WRAP); lv_obj_set_width(c.rawInfo, 450);
    // Axes + buttons
    for (int i = 0; i < LINK_MAX_AXES; i++) {
        lv_obj_t* r = make_card(c.body[TB_AXES], 0, 0, 464, SY(36), SY(12)); c.axRow[i] = r;
        char t[8]; snprintf(t, sizeof t, "A%d", i + 1); lv_obj_t* l = make_label(r, t, F14, MUTED); lv_obj_align(l, LV_ALIGN_LEFT_MID, 14, 0);
        lv_obj_t* b = lv_bar_create(r); lv_obj_set_size(b, 270, SY(10)); lv_obj_align(b, LV_ALIGN_LEFT_MID, 56, 0); lv_bar_set_range(b, -100, 100); lv_bar_set_mode(b, LV_BAR_MODE_SYMMETRICAL);
        lv_obj_set_style_bg_color(b, col(WELL), 0); lv_obj_set_style_bg_color(b, col(ACC), LV_PART_INDICATOR); lv_obj_set_style_radius(b, R(5), 0); lv_obj_set_style_radius(b, R(5), LV_PART_INDICATOR);
        c.axBar[i] = b;
        c.axVal[i] = make_label(r, "0", F14, TEXT); lv_obj_set_width(c.axVal[i], 90); lv_obj_set_style_text_align(c.axVal[i], LV_TEXT_ALIGN_RIGHT, 0); lv_obj_align(c.axVal[i], LV_ALIGN_RIGHT_MID, -14, 0);
    }
    lv_obj_t* bc = make_card(c.body[TB_AXES], 0, 0, 464, SY(100), SY(14));
    c.btnCap = make_label(bc, "Buttons", F14, MUTED); lv_obj_set_pos(c.btnCap, 16, SY(8));
    for (int i = 0; i < 32; i++) {
        lv_obj_t* d = lv_obj_create(bc); lv_obj_remove_style_all(d); lv_obj_set_size(d, SY(20), SY(20)); lv_obj_set_pos(d, 14 + (i % 16) * 27, SY(32) + (i / 16) * SY(30));
        lv_obj_set_style_radius(d, R(10), 0); lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(d, col(WELL), 0); lv_obj_set_style_border_width(d, 1, 0); lv_obj_set_style_border_color(d, col(LINE), 0);
        c.btnDot[i] = d;
    }
    // Link (CRSF)
    c.lkVerdict = make_card(c.body[TB_LINK], 0, 0, 464, SY(52), SY(14));
    c.lk[7].val = make_label(c.lkVerdict, "", F14, TEXT); lv_label_set_long_mode(c.lk[7].val, LV_LABEL_LONG_WRAP); lv_obj_set_width(c.lk[7].val, 430); lv_obj_align(c.lk[7].val, LV_ALIGN_LEFT_MID, 16, 0);
    static const char* const L[7] = { "Module", "Echo verified", "Frames synced", "Receive polarity", "Bytes received", "Good frames", "Bad frames" };
    for (int i = 0; i < 7; i++) c.lk[i] = kv(c.body[TB_LINK], L[i]);
}

void diag_refresh() {
    if (!c.open) return;
    const Model& m = *c.m; const WireDiag& d = m.diag; char b[64];
    if (c.tab == TB_USB) {
        uint32_t colr; const char* v = m.have_diag ? usb_verdict(d, &colr) : "Waiting for data..."; if (!m.have_diag) colr = MUTED;
        set_text_if_changed(c.verdict, v); lv_obj_set_style_bg_color(c.verdictDot, col(colr), 0); snprintf(c.verdictTxt, sizeof c.verdictTxt, "%s", v);
        if (!m.have_diag) return;
        if (d.vid || d.pid) setv(c.usb[0], "%04X:%04X", d.vid, d.pid); else setv(c.usb[0], "none");
        setv(c.usb[1], "%u", d.mounts); setv(c.usb[2], "%u / %u", d.hid_mounts, d.cdc_mounts); setv(c.usb[3], "%u bytes", d.desc_len);
        setv(c.usb[4], "%u / %u", d.map_axes, d.map_btns); setv(c.usb[5], "%lu", (unsigned long)d.reports); setv(c.usb[6], "%lu", (unsigned long)d.xinput_rpts);
        setv(c.usb[7], "%u bytes", d.last_rpt_len); setv(c.usb[8], "%lu ms", (unsigned long)d.report_age_ms); setv(c.usb[9], "%lu / %lu", (unsigned long)d.decode_ok, (unsigned long)d.decode_fail);
        setv(c.usb[10], "%lu", (unsigned long)d.xfer_fail); setv(c.usb[11], "%lu", (unsigned long)d.core1_stall); setv(c.usb[12], "%lu", (unsigned long)d.hid_stuck); setv(c.usb[13], "%lu", (unsigned long)d.aborts);
        setv(c.usb[14], "IN %s  OUT %s", (d.flags & DG_XINPUT_OPEN) ? "open" : "-", (d.flags & DG_XINPUT_OUT) ? "open" : "-");
        setv(c.usb[15], "%s", (d.flags & DG_RAW_MODE) ? "on (descriptor bypassed)" : "off");
        setv(c.usb[16], "%s%s  PS %u", (d.flags & DG_USED_RID) ? "RID" : "no RID", (d.flags & DG_RID_FALLBACK) ? " (ignored)" : "", d.ps_type);
    } else if (c.tab == TB_RAW) {
        char h1[48] = "", h2[48] = ""; int n = d.raw_len > 16 ? 16 : d.raw_len;
        for (int i = 0; i < n; i++) { char t[4]; snprintf(t, sizeof t, "%02X ", d.raw[i]); strcat(i < 8 ? h1 : h2, t); }
        if (!m.have_diag || n == 0) snprintf(h1, sizeof h1, "no report yet");
        set_text_if_changed(c.hex1, h1); set_text_if_changed(c.hex2, h2); snprintf(c.hexTxt, sizeof c.hexTxt, "%s%s", h1, h2);
    } else if (c.tab == TB_AXES) {
        for (int i = 0; i < LINK_MAX_AXES; i++) {
            bool on = m.have_fast && i < m.fast.num_axes; vis(c.axRow[i], on); if (!on) continue;
            int v = m.fast.axes[i]; int pct = v * 100 / 32767; lv_bar_set_value(c.axBar[i], pct, LV_ANIM_OFF);
            snprintf(b, sizeof b, "%d  %d%%", v, pct); set_text_if_changed(c.axVal[i], b);
        }
        int nb = m.have_fast ? m.fast.num_buttons : 0; snprintf(b, sizeof b, "Buttons  %d found", nb); set_text_if_changed(c.btnCap, b);
        for (int i = 0; i < 32; i++) {
            bool on = m.have_fast && (m.fast.buttons >> i) & 1u; bool exists = i < nb;
            lv_obj_set_style_bg_color(c.btnDot[i], col(on ? ACC : WELL), 0); lv_obj_set_style_opa(c.btnDot[i], exists ? LV_OPA_COVER : LV_OPA_30, 0);
        }
    } else {
        setv(c.lk[0], "%s", m.have_diag && d.module[0] ? d.module : "not found");
        setv(c.lk[1], "%s", (d.crsf_flags & CD_ECHO_OK) ? "yes" : "no"); setv(c.lk[2], "%s", (d.crsf_flags & CD_SYNCED) ? "yes" : "no");
        setv(c.lk[3], "%s", (d.crsf_flags & CD_RX_INVERTED) ? "inverted" : "normal");
        setv(c.lk[4], "%lu", (unsigned long)d.crsf_rx_bytes); setv(c.lk[5], "%lu", (unsigned long)d.crsf_rx_frames); setv(c.lk[6], "%lu", (unsigned long)d.crsf_rx_bad);
        const char* v; uint32_t colr = WARN;
        if (!m.have_diag) v = "Waiting for data...";
        else if (d.crsf_flags & CD_FOUND) { v = "Module found and answering"; colr = OK; }
        else if (d.crsf_flags & CD_ECHO_OK) v = "Our own frames are read back, but the module says nothing - the fault is at the module end";
        else if (d.crsf_rx_bytes == 0) v = "Nothing arrives on the line - check the wiring";
        else v = "Bytes arrive but no good frames - wrong polarity or baud rate";
        set_text_if_changed(c.lk[7].val, v); lv_obj_set_style_text_color(c.lk[7].val, col(colr), 0);
    }
}
void diag_update() {}
void diag_open() { c.open = true; vis(c.page, true); c.link->command(CMD_DIAG_STREAM, 1); set_tab(TB_USB); }
void diag_close() { if (!c.open) return; c.open = false; vis(c.page, false); c.link->command(CMD_DIAG_STREAM, 0); }
bool diag_is_open() { return c.open; }

lv_obj_t* diag_dbg_back() { return c.back; }
lv_obj_t* diag_dbg_tab(int i) { return c.tabBtn[i]; }
int diag_dbg_tab_active() { return c.tab; }
const char* diag_dbg_verdict() { return c.verdictTxt; }
const char* diag_dbg_hex() { return c.hexTxt; }

} // namespace ui
