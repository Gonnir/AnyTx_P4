#include "findmodel.h"
#include "gpslog.h"
#include "fx.h"
#include "theme.h"
#include "widgets.h"
#include <stdio.h>
#include <string.h>

namespace ui {

namespace {
struct QrBox { lv_obj_t* qr; int32_t lat, lon; bool valid; char url[80]; };
struct Ctx {
    Model* m = nullptr; void (*onBack)() = nullptr;
    lv_obj_t *page = nullptr, *back = nullptr, *title = nullptr, *list = nullptr;
    lv_obj_t *model = nullptr, *age = nullptr, *lat = nullptr, *lon = nullptr, *info = nullptr, *qr = nullptr, *none = nullptr, *qrNote = nullptr, *logLbl = nullptr;
    bool open = false; uint32_t last = 0; char ageTxt[40] = "";
} c;
void vis(lv_obj_t* o, bool show) { if (show) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }
void back_click(lv_event_t*) { findmodel_close(); if (c.onBack) c.onBack(); }
} // namespace

lv_obj_t* gps_qr_create(lv_obj_t* parent, int size) {
    lv_obj_t* box = make_plain(parent, 0, 0, size, size);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(box, lv_color_white(), 0); lv_obj_set_style_radius(box, 8, 0);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE); lv_obj_add_flag(box, LV_OBJ_FLAG_EVENT_BUBBLE);
    QrBox* q = new QrBox{}; q->qr = lv_qrcode_create(box);
    lv_qrcode_set_size(q->qr, size - 16);                        // 8 px white quiet zone all around
    lv_qrcode_set_dark_color(q->qr, lv_color_black()); lv_qrcode_set_light_color(q->qr, lv_color_white());
    lv_obj_center(q->qr); vis(q->qr, false);
    lv_obj_set_user_data(box, q);
    lv_obj_add_event_cb(box, [](lv_event_t* e) { delete (QrBox*)lv_obj_get_user_data((lv_obj_t*)lv_event_get_target(e)); }, LV_EVENT_DELETE, nullptr);
    return box;
}
void gps_qr_set(lv_obj_t* box, int32_t lat, int32_t lon, bool valid) {
    QrBox* q = (QrBox*)lv_obj_get_user_data(box); if (!q) return;
    if (q->valid == valid && (!valid || (q->lat == lat && q->lon == lon))) return;
    q->valid = valid; q->lat = lat; q->lon = lon;
    vis(q->qr, valid);
    if (!valid) { q->url[0] = 0; lv_obj_set_style_bg_opa(box, LV_OPA_20, 0); return; }
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    gps_map_url(lat, lon, q->url, sizeof q->url);
    lv_qrcode_update(q->qr, q->url, (uint32_t)strlen(q->url));
}

void findmodel_build(lv_obj_t* parent, Model* m, void (*onBack)()) {
    c.m = m; c.onBack = onBack;
    if (!parent) return;                            // only the references: the page is built when first opened (ui.cpp, need())
    c.page = make_plain(parent, 0, 0, SCR_W, CONTENT_H); lv_obj_add_flag(c.page, LV_OBJ_FLAG_HIDDEN);
    c.back = back_button(c.page); lv_obj_add_event_cb(c.back, back_click, LV_EVENT_CLICKED, nullptr);
    c.title = make_title(c.page, "Find model", F20, TEXT); lv_obj_set_pos(c.title, 128, SY(12));
    c.list = make_list(c.page, HEAD_H, CONTENT_H - HEAD_H);

    lv_obj_t* card = make_card(c.list, 0, 0, 464, SY(150), SY(16));
    c.model = make_title(card, "", F16, MUTED); lv_obj_set_pos(c.model, 18, SY(12));
    c.age = make_label(card, "", F16, TEXT); lv_obj_set_width(c.age, 220); lv_obj_set_style_text_align(c.age, LV_TEXT_ALIGN_RIGHT, 0); lv_obj_align(c.age, LV_ALIGN_TOP_RIGHT, -18, SY(12));
    c.lat = make_label(card, "", F32, TEXT); lv_obj_set_pos(c.lat, 18, SY(40));
    c.lon = make_label(card, "", F32, TEXT); lv_obj_set_pos(c.lon, 18, SY(80));
    c.info = make_label(card, "", F14, MUTED); lv_obj_set_pos(c.info, 18, SY(124));

    lv_obj_t* qc = make_card(c.list, 0, 0, 464, FORM_QR_PX + SY(36), SY(16));
    c.qr = gps_qr_create(qc, FORM_QR_PX); lv_obj_align(c.qr, LV_ALIGN_TOP_MID, 0, SY(10));
    c.none = make_label(qc, "No GPS position yet.\nIt appears when the receiver sends GPS telemetry\n(a flight controller with a GPS module).", F14, MUTED);
    lv_obj_set_width(c.none, 420); lv_obj_set_style_text_align(c.none, LV_TEXT_ALIGN_CENTER, 0); lv_obj_center(c.none);
    c.qrNote = make_label(c.list, "Scan the code with a phone camera: it opens the position in a map app. The last position is kept "
                                  "after the signal is lost and after a restart.", F14, MUTED);
    lv_obj_set_width(c.qrNote, 452); lv_label_set_long_mode(c.qrNote, LV_LABEL_LONG_WRAP); lv_obj_set_style_pad_left(c.qrNote, 6, 0);
    c.logLbl = make_label(c.list, "", F14, DIM);
    lv_obj_set_width(c.logLbl, 452); lv_label_set_long_mode(c.logLbl, LV_LABEL_LONG_WRAP); lv_obj_set_style_pad_left(c.logLbl, 6, 0);
}

void findmodel_update() {
    if (!c.open) return;
    uint32_t now = lv_tick_get();
    if (c.last && now - c.last < 500) return;
    c.last = now ? now : 1;
    const LastPos& p = gpslog_last(); char b[96];
    set_text_if_changed(c.model, p.valid && p.model[0] ? p.model : (p.valid ? "Model" : ""));
    gps_age_text(p, now, c.ageTxt, sizeof c.ageTxt); set_text_if_changed(c.age, c.ageTxt);
    lv_obj_set_style_text_color(c.age, col(p.live ? OK : (p.valid ? WARN : MUTED)), 0);
    if (p.valid) {
        set_text_if_changed(c.lat, gps_coord_text(p.lat, true, b, sizeof b));
        set_text_if_changed(c.lon, gps_coord_text(p.lon, false, b, sizeof b));
        snprintf(b, sizeof b, "GPS altitude %d m  -  %u satellites  -  %u.%u km/h", p.galt_m, p.sats, p.gspd_dkmh / 10, p.gspd_dkmh % 10);
        set_text_if_changed(c.info, b);
    } else { set_text_if_changed(c.lat, "--"); set_text_if_changed(c.lon, ""); set_text_if_changed(c.info, ""); }
    gps_qr_set(c.qr, p.lat, p.lon, p.valid); vis(c.none, !p.valid);
    if (gpslog_logging()) snprintf(b, sizeof b, "Logging to SD: logs/%s (%lu rows)", gpslog_file(), (unsigned long)gpslog_lines());
    else snprintf(b, sizeof b, "Flight log: not recording now (System > Flight log)");
    set_text_if_changed(c.logLbl, b);
}

void findmodel_open() { c.open = true; c.last = 0; vis(c.page, true); lv_obj_scroll_to_y(c.list, 0, LV_ANIM_OFF); fx_reveal(c.list, FX_FWD); findmodel_update(); }
void findmodel_close() { if (!c.open) return; c.open = false; vis(c.page, false); }
bool findmodel_is_open() { return c.open; }
lv_obj_t*   findmodel_dbg_back() { return c.back; }
const char* findmodel_dbg_url() { QrBox* q = c.qr ? (QrBox*)lv_obj_get_user_data(c.qr) : nullptr; return q ? q->url : ""; }
const char* findmodel_dbg_age() { return c.ageTxt; }

} // namespace ui
