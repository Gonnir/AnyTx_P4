#include "wireless.h"
#include "fx.h"
#include "theme.h"
#include "widgets.h"
#include "textkb.h"
#include <stdio.h>
#include <string.h>

namespace ui {

static const char* const MODE_OPTS[] = { "Off", "Hotspot", "Join network" };
static const char* const OFF_OPTS[]  = { "Never", "5 min", "15 min", "30 min", "60 min" };
static const uint8_t OFF_MIN[] = { 0, 5, 15, 30, 60 };

namespace {
struct Ctx {
    WifiCtl* w = nullptr; void (*onBack)() = nullptr; bool open = false;
    lv_obj_t *page = nullptr, *back = nullptr, *title = nullptr, *list = nullptr;
    lv_obj_t *mode = nullptr, *card = nullptr, *line[4] = {}, *rNet = nullptr, *netBtn = nullptr, *rPass = nullptr, *passBtn = nullptr;
    lv_obj_t *rKey = nullptr, *keyLbl = nullptr, *newKey = nullptr, *rOff = nullptr, *off = nullptr, *rNote = nullptr;
    bool scanWait = false; uint32_t lastUpd = 0; uint8_t seenOff = 0; bool seenOffInit = false;
    char pendSsid[40] = {}; bool pendSecure = true;
    char lbl[18][56] = {}; const char* ptr[18] = {}; int nitems = 0; bool lastWasNet[18] = {};
    char text[4][96] = {};
} c;

void vis(lv_obj_t* o, bool show) { if (show) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }
void setline(int i, const char* t, uint32_t color) { set_text_if_changed(c.line[i], t); lv_obj_set_style_text_color(c.line[i], col(color), 0); snprintf(c.text[i], sizeof c.text[i], "%s", t); }

// ── network selection and password ─────────────────────────────────────────────────
void pass_done(bool ok, const char* text, void*) {
    if (!ok) return;
    c.w->setStation(c.pendSsid, text);                       // empty password = open network
    wireless_refresh();
}
void open_pass_kb(lv_timer_t* t) {
    lv_timer_delete(t);
    char title[64]; snprintf(title, sizeof title, "Password for %.30s", c.pendSsid);
    textkb_open_ex(title, "", 63, TK_FULL | TK_MASK, pass_done, nullptr);
}
void open_name_kb(lv_timer_t* t);
void name_done(bool ok, const char* text, void*) {
    if (!ok || !text[0]) return;
    snprintf(c.pendSsid, sizeof c.pendSsid, "%s", text); c.pendSecure = true;
    lv_timer_t* t = lv_timer_create(open_pass_kb, 60, nullptr); lv_timer_set_repeat_count(t, 1);
}
void open_name_kb(lv_timer_t* t) { lv_timer_delete(t); textkb_open_ex("Network name", "", 32, TK_FULL, name_done, nullptr); }
void net_picked(int i, void*) {
    if (i < 0 || i >= c.nitems) return;
    if (!c.lastWasNet[i]) { lv_timer_t* t = lv_timer_create(open_name_kb, 60, nullptr); lv_timer_set_repeat_count(t, 1); return; }   // "Other network..."
    WifiScanItem it; if (!c.w->scanItem(i, it)) return;          // the items of the list are 1:1 the search results, with "Other network..." at the end 
    snprintf(c.pendSsid, sizeof c.pendSsid, "%s", it.ssid); c.pendSecure = it.secure;
    if (!it.secure) { c.w->setStation(it.ssid, ""); wireless_refresh(); return; }
    lv_timer_t* t = lv_timer_create(open_pass_kb, 60, nullptr); lv_timer_set_repeat_count(t, 1);
}
void show_scan_sheet() {
    c.nitems = 0;
    int n = c.w->scanCount();
    for (int i = 0; i < n && c.nitems < 16; i++) {
        WifiScanItem it; if (!c.w->scanItem(i, it)) continue;
        snprintf(c.lbl[c.nitems], sizeof c.lbl[0], "%.30s   %d dBm%s", it.ssid, (int)it.rssi, it.secure ? "" : "  (open)");
        c.lastWasNet[c.nitems] = true; c.ptr[c.nitems] = c.lbl[c.nitems]; c.nitems++;
    }
    snprintf(c.lbl[c.nitems], sizeof c.lbl[0], "Other network...");
    c.lastWasNet[c.nitems] = false; c.ptr[c.nitems] = c.lbl[c.nitems]; c.nitems++;
    choice_sheet_open("Choose a network", c.ptr, c.nitems, -1, net_picked, nullptr);
}
void net_click(lv_event_t*) {
    if (c.w->status().mode != WIFI_M_STA) return;
    c.w->scanStart(); c.scanWait = true; toast("Scanning for networks...", ACC);
}
void pass_click(lv_event_t*) {
    const char* s = c.w->stationSsid(); if (!s[0]) { toast("Choose a network first", WARN); return; }
    snprintf(c.pendSsid, sizeof c.pendSsid, "%s", s); c.pendSecure = true;
    textkb_open_ex("Network password", "", 63, TK_FULL | TK_MASK, pass_done, nullptr);
}
void key_done(bool ok, void*) { if (ok) { c.w->newKey(); wireless_refresh(); toast("New access key", OK); } }
void key_click(lv_event_t*) {
    dialog_confirm("New access key?", "Every connected browser is disconnected, and in hotspot mode the Wi-Fi password changes too.", "New key", WARN, false, key_done, nullptr);
}
void mode_cb(int i, void*) { c.w->setMode((uint8_t)i); wireless_refresh(); }
void off_cb(int i, void*) { if (i >= 0 && i < 5) c.w->setAutoOffMin(OFF_MIN[i]); wireless_refresh(); }
void back_click(lv_event_t*) { wireless_close(); if (c.onBack) c.onBack(); }
} // namespace

void wireless_build(lv_obj_t* parent, WifiCtl* wifi, void (*onBack)()) {
    c.w = wifi; c.onBack = onBack;
    if (!parent) return;                            // only the references: the page is built when first opened (ui.cpp, need())
    c.page = make_plain(parent, 0, 0, SCR_W, CONTENT_H); lv_obj_add_flag(c.page, LV_OBJ_FLAG_HIDDEN);
    c.back = back_button(c.page); lv_obj_add_event_cb(c.back, back_click, LV_EVENT_CLICKED, nullptr);
    c.title = make_title(c.page, "Wireless", F20, TEXT); lv_obj_set_pos(c.title, 128, SY(12));
    c.list = make_list(c.page, HEAD_H, CONTENT_H - HEAD_H);
    lv_obj_t* r;
    r = row_card(c.list, "Wi-Fi", "For the Companion web app");
    c.mode = choice_field_create(r, "Wi-Fi", MODE_OPTS, 3, 0, mode_cb, nullptr); row_right(c.mode);
    // status card: four rows
    c.card = make_card(c.list, 0, 0, 464, SY(104), SY(16));
    for (int i = 0; i < 4; i++) {
        c.line[i] = make_label(c.card, " ", i == 0 ? F16 : F14, i == 0 ? TEXT : MUTED);
        lv_label_set_long_mode(c.line[i], LV_LABEL_LONG_DOT); lv_obj_set_size(c.line[i], 430, i == 0 ? SY(20) : SY(18));
        lv_obj_set_pos(c.line[i], 18, i == 0 ? SY(10) : SY(36) + (i - 1) * SY(21));
    }
    c.rNet = row_card(c.list, "Network", "Home network to join");
    c.netBtn = pill_button(c.rNet, "Choose  " LV_SYMBOL_RIGHT, 200, ACC); row_right(c.netBtn);
    lv_obj_add_event_cb(c.netBtn, net_click, LV_EVENT_CLICKED, nullptr);
    c.rPass = row_card(c.list, "Password", "Of that network");
    c.passBtn = pill_button(c.rPass, "Set  " LV_SYMBOL_RIGHT, 200, ACC); row_right(c.passBtn);
    lv_obj_add_event_cb(c.passBtn, pass_click, LV_EVENT_CLICKED, nullptr);
    c.rKey = row_card(c.list, "Access key", "Asked by the web app");
    c.keyLbl = make_label(c.rKey, " ", F20, ACC); lv_obj_align(c.keyLbl, LV_ALIGN_RIGHT_MID, -150, 0);
    c.newKey = pill_button(c.rKey, LV_SYMBOL_REFRESH "  New", 124, WARN); lv_obj_align(c.newKey, LV_ALIGN_RIGHT_MID, -10, 0);
    lv_obj_add_event_cb(c.newKey, key_click, LV_EVENT_CLICKED, nullptr);
    c.rOff = row_card(c.list, "Switch off when idle", "No device connected");
    c.off = choice_field_create(c.rOff, "Switch off when idle", OFF_OPTS, 5, 2, off_cb, nullptr); row_right(c.off);
    c.rNote = make_card(c.list, 0, 0, 464, SY(64), SY(16));
    lv_obj_t* n = make_label(c.rNote, "Wi-Fi shares the 2.4 GHz band with a 2.4 GHz ELRS module. Switch it off before you fly; it is always off after a restart.", F12, MUTED);
    lv_label_set_long_mode(n, LV_LABEL_LONG_WRAP); lv_obj_set_width(n, 430); lv_obj_align(n, LV_ALIGN_LEFT_MID, 18, 0);
}

void wireless_refresh() {
    if (!c.open || !c.w) return;
    WifiStatus s = c.w->status(); char b[96];
    if (!choice_field_busy(c.mode)) choice_field_set(c.mode, s.mode <= 2 ? s.mode : 0);
    int oi = 2; for (int i = 0; i < 5; i++) if (OFF_MIN[i] == s.autoOffMin) oi = i;
    if (!choice_field_busy(c.off)) choice_field_set(c.off, oi);
    bool sta = s.mode == WIFI_M_STA, on = s.mode != WIFI_M_OFF;
    vis(c.rNet, sta); vis(c.rPass, sta); vis(c.rKey, on); vis(c.rOff, on);
    lv_label_set_text(lv_obj_get_child(c.netBtn, 0), s.ssid[0] && sta ? s.ssid : "Choose  " LV_SYMBOL_RIGHT);
    lv_label_set_text(lv_obj_get_child(c.passBtn, 0), s.hasPass ? "Change  " LV_SYMBOL_RIGHT : "Set  " LV_SYMBOL_RIGHT);
    set_text_if_changed(c.keyLbl, s.key[0] ? s.key : " ");
    for (int i = 1; i < 4; i++) setline(i, " ", MUTED);
    if (s.mode == WIFI_M_OFF) { setline(0, "Wi-Fi is off", MUTED); setline(1, "Choose Hotspot or Join network to turn it on.", MUTED); setline(2, "It is always off after a restart.", DIM); }
    else if (s.mode == WIFI_M_AP) {
        if (s.state == WIFI_S_READY) {
            setline(0, LV_SYMBOL_WIFI "  Hotspot ready", OK);
            snprintf(b, sizeof b, "Join  %s   (password = access key)", s.ssid); setline(1, b, TEXT);
            snprintf(b, sizeof b, "Open  http://%s", s.ip[0] ? s.ip : "192.168.4.1"); setline(2, b, ACC);
            if (s.sessions) snprintf(b, sizeof b, "Companion connected");
            else if (s.stations) snprintf(b, sizeof b, "%d device%s joined", s.stations, s.stations == 1 ? "" : "s");
            else snprintf(b, sizeof b, "No device joined yet");
            setline(3, b, MUTED);
        } else if (s.state == WIFI_S_FAILED) setline(0, "Could not start the hotspot", BAD);
        else setline(0, "Starting the hotspot...", ACC);
    } else {
        if (!s.ssid[0]) { setline(0, "Choose a network", WARN); setline(1, "Tap Network below to pick one from the list.", MUTED); }
        else if (s.state == WIFI_S_READY) {
            snprintf(b, sizeof b, LV_SYMBOL_WIFI "  Connected to %.26s", s.ssid); setline(0, b, OK);
            snprintf(b, sizeof b, "Signal %d dBm", (int)s.rssi); setline(1, b, MUTED);
            if (s.host[0]) snprintf(b, sizeof b, "Open  http://%s   or   http://%s", s.ip, s.host); else snprintf(b, sizeof b, "Open  http://%s", s.ip);
            setline(2, b, ACC);
            setline(3, s.sessions ? "Companion connected" : "Companion not connected", MUTED);
        } else if (s.state == WIFI_S_FAILED) { snprintf(b, sizeof b, "Could not join %.26s", s.ssid); setline(0, b, BAD); setline(1, "Check the password, or move closer to the router.", MUTED); setline(2, "It keeps trying in the background.", DIM); }
        else { snprintf(b, sizeof b, "Connecting to %.26s...", s.ssid); setline(0, b, ACC); }
    }
    if (on && s.state == WIFI_S_READY && s.idleLeftS && !s.sessions && !s.stations) {
        snprintf(b, sizeof b, "Switches off in %d min", (s.idleLeftS + 59) / 60); setline(3, b, DIM);
    }
}

void wireless_update() {
    if (!c.open || !c.w) return;
    if (c.scanWait && !c.w->scanBusy()) { c.scanWait = false; show_scan_sheet(); }
    uint32_t now = lv_tick_get(); if (now - c.lastUpd < 500) return; c.lastUpd = now;
    WifiStatus s = c.w->status();
    if (c.seenOffInit && s.autoOffCount != c.seenOff) toast("Wi-Fi switched off (idle)", MUTED);
    c.seenOff = s.autoOffCount; c.seenOffInit = true;
    wireless_refresh();
}
void wireless_summary(char* out, size_t n) {
    if (!c.w) { snprintf(out, n, "-"); return; }
    WifiStatus s = c.w->status();
    if (s.mode == WIFI_M_OFF) snprintf(out, n, "Off");
    else if (s.mode == WIFI_M_AP) snprintf(out, n, s.state == WIFI_S_READY ? "Hotspot %s" : "Hotspot starting", s.ssid);
    else if (!s.ssid[0]) snprintf(out, n, "Choose a network");
    else if (s.state == WIFI_S_READY) snprintf(out, n, "On %.20s", s.ssid);
    else snprintf(out, n, s.state == WIFI_S_FAILED ? "Cannot join %.14s" : "Joining %.18s", s.ssid);
}
void wireless_open() { c.open = true; c.scanWait = false; vis(c.page, true); lv_obj_scroll_to_y(c.list, 0, LV_ANIM_OFF); c.seenOffInit = false; wireless_refresh(); fx_reveal(c.list, FX_FWD); }
void wireless_close() { if (!c.open) return; c.open = false; vis(c.page, false); }
bool wireless_is_open() { return c.open; }

lv_obj_t* wireless_dbg_back() { return c.back; }
lv_obj_t* wireless_dbg_mode() { return c.mode; }
lv_obj_t* wireless_dbg_net() { return c.netBtn; }
lv_obj_t* wireless_dbg_pass() { return c.passBtn; }
lv_obj_t* wireless_dbg_newkey() { return c.newKey; }
lv_obj_t* wireless_dbg_autooff() { return c.off; }
bool wireless_dbg_visible(const char* w) {
    lv_obj_t* o = !strcmp(w, "Network") ? c.rNet : !strcmp(w, "Password") ? c.rPass : !strcmp(w, "Key") ? c.rKey : !strcmp(w, "Auto-off") ? c.rOff : nullptr;
    return o && !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN);
}
const char* wireless_dbg_line(int i) { return i >= 0 && i < 4 ? c.text[i] : ""; }

} // namespace ui
