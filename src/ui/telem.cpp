#include "telem.h"
#include "fx.h"
#include "theme.h"
#include "widgets.h"
#include "soundpick.h"
#include "sound.h"
#include <stdio.h>
#include <string.h>

namespace ui {

namespace {
// a riasztásban választható szenzorok: csak a számszerűek
uint8_t     g_numSens[TS_COUNT]; int g_numN = 0;
const char* g_numOpts[TS_COUNT];
const char* const CMP_OPTS[2] = { "Falls below", "Rises above" };
NumSpec     g_specs[TS_COUNT];                          // küszöb-mező szenzoronként (tartomány, tizedesek, egység)

struct Ctx {
    Model* m = nullptr; LinkClient* link = nullptr; void (*onBack)() = nullptr;
    lv_obj_t *page = nullptr, *back = nullptr, *title = nullptr;
    lv_obj_t *main = nullptr, *none = nullptr, *row[TS_COUNT] = {}, *val[TS_COUNT] = {};
    lv_obj_t *aRow[TELEM_MAX_ALARMS] = {}, *aHint[TELEM_MAX_ALARMS] = {}, *aBtn[TELEM_MAX_ALARMS] = {};
    lv_obj_t *edit = nullptr, *sensF = nullptr, *cmpF = nullptr, *thrRow = nullptr, *thrF = nullptr, *sndF = nullptr, *cmpRow = nullptr, *sndRow = nullptr;
    int thrSensor = -1, sel = -1; bool open = false; uint32_t lastMs = 0;
    char dbg[48] = "";
} c;

void vis(lv_obj_t* o, bool show) { if (show) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }

void alarm_text(const WireTAlarm& a, char* b, size_t n) {
    if (!a.sensor || a.sensor >= TS_COUNT) { snprintf(b, n, "Not set"); return; }
    const TelemSensor& s = TELEM_SENSORS[a.sensor]; char v[20]; telem_fmt_num(a.value, s.dec, v, sizeof v);
    snprintf(b, n, "%s %s %s%s%s  -  %s", s.name, a.above ? ">" : "<", v, s.unit[0] ? " " : "", s.unit, a.track ? "sound" : "beep");
}
// alapküszöb egy újonnan választott szenzorhoz (a jellemző riasztási érték)
int32_t default_value(uint8_t s) {
    switch (s) { case TS_VOLT: return 105; case TS_BATPCT: return 20; case TS_USED: return 1800; case TS_LQ: return 50; case TS_RSSI: return -100;
                 case TS_ALT: return 1200; case TS_SATS: return 6; default: { const TelemSensor& t = TELEM_SENSORS[s]; return t.lo > 0 ? t.lo : (t.hi < 0 ? t.hi : 0); } }
}
template <typename F> void mut(F f) { if (c.sel < 0) return; WireTAlarm a = c.m->talarm[c.sel]; f(a); if (talarm_valid(a)) c.link->setTAlarm((uint8_t)c.sel, a); }

void set_view(bool edit) {
    vis(c.main, !edit); vis(c.edit, edit);
    char t[32]; if (edit) snprintf(t, sizeof t, "Telemetry  -  Alarm %d", c.sel + 1); else snprintf(t, sizeof t, "Telemetry");
    set_title(c.title, t);
    telem_refresh();
}
void back_click(lv_event_t*) {
    if (lv_obj_has_flag(c.edit, LV_OBJ_FLAG_HIDDEN)) { c.open = false; vis(c.page, false); if (c.onBack) c.onBack(); }
    else { c.sel = -1; set_view(false); }
}
void alarm_open(lv_event_t* e) { c.sel = (int)(intptr_t)lv_event_get_user_data(e); set_view(true); }

// a küszöb-mező a szenzor tartományával és tizedeseivel; szenzorváltáskor újraépül
void ensure_thr_field(uint8_t s) {
    if (c.thrSensor == s && c.thrF) return;
    if (c.thrF) { lv_obj_delete(c.thrF); c.thrF = nullptr; }
    c.thrSensor = s;
    if (!s) return;
    c.thrF = num_field_create(c.thrRow, g_specs[s], c.m->talarm[c.sel].value, [](int32_t v, void*) { mut([&](WireTAlarm& a) { a.value = v; }); }, nullptr);
    row_right(c.thrF);
}
} // namespace

void telem_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)()) {
    c.m = m; c.link = link; c.onBack = onBack;
    g_numN = 0; g_numSens[g_numN] = TS_NONE; g_numOpts[g_numN] = "None"; g_numN++;    // a lista eleje: nincs (az üres riasztás)
    for (int s = 1; s < TS_COUNT; s++) {
        const TelemSensor& t = TELEM_SENSORS[s];
        if (t.numeric) { g_numSens[g_numN] = (uint8_t)s; g_numOpts[g_numN] = t.name; g_numN++; }
        int step = (t.dec == 1 && t.hi >= 1000) ? 1 : 1;
        g_specs[s] = NumSpec{ t.lo, t.hi, step, t.dec, t.unit, "Alarm threshold" };
    }
    if (!parent) return;                            // csak a hivatkozások: az oldal az első megnyitáskor épül fel (ui.cpp, need())
    c.page = make_plain(parent, 0, 0, SCR_W, CONTENT_H); lv_obj_add_flag(c.page, LV_OBJ_FLAG_HIDDEN);
    c.back = back_button(c.page); lv_obj_add_event_cb(c.back, back_click, LV_EVENT_CLICKED, nullptr);
    c.title = make_title(c.page, "Telemetry", F20, TEXT); lv_obj_set_pos(c.title, 128, SY(12));

    // főoldal: élő értékek + riasztások
    c.main = make_list(c.page, HEAD_H, CONTENT_H - HEAD_H);
    auto sec = [&](const char* t) { lv_obj_t* l = make_title(c.main, t, F14, ACC); lv_obj_set_style_pad_top(l, SY(10), 0); lv_obj_set_style_pad_left(l, 6, 0); };
    sec("Sensors");
    c.none = make_label(c.main, "No telemetry yet. It comes from the receiver through the ELRS module: a flight controller, "
                                "or a receiver with a voltage sensor.", F14, MUTED);
    lv_obj_set_width(c.none, 452); lv_label_set_long_mode(c.none, LV_LABEL_LONG_WRAP); lv_obj_set_style_pad_left(c.none, 6, 0);
    for (int s = 1; s < TS_COUNT; s++) {
        lv_obj_t* r = row_card(c.main, TELEM_SENSORS[s].name, ""); c.row[s] = r;
        c.val[s] = make_label(r, "--", s == TS_GPS || s == TS_FMODE ? F20 : F24, TEXT);
        lv_obj_align(c.val[s], LV_ALIGN_RIGHT_MID, -16, 0);
        vis(r, false);
    }
    sec("Alarms");
    for (int i = 0; i < TELEM_MAX_ALARMS; i++) {
        char t[16]; snprintf(t, sizeof t, "Alarm %d", i + 1);
        lv_obj_t* r = row_card(c.main, t, "", &c.aHint[i]); c.aRow[i] = r;
        lv_obj_set_width(c.aHint[i], 300); lv_label_set_long_mode(c.aHint[i], LV_LABEL_LONG_DOT);
        c.aBtn[i] = pill_button(r, "Edit  " LV_SYMBOL_RIGHT, 112, ACC); row_right(c.aBtn[i]);
        make_pressable(r, SEL);
        lv_obj_add_event_cb(r, alarm_open, LV_EVENT_CLICKED, (void*)(intptr_t)i);
        lv_obj_add_event_cb(c.aBtn[i], alarm_open, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    }
    { lv_obj_t* n = make_label(c.main, "An alarm sounds when its sensor stays past the threshold for 1 s, then every 15 s while it lasts. "
                                       "Alarms are saved with the model.", F14, MUTED);
      lv_obj_set_width(n, 452); lv_label_set_long_mode(n, LV_LABEL_LONG_WRAP); lv_obj_set_style_pad_left(n, 6, 0); }

    // riasztás-szerkesztő
    c.edit = make_list(c.page, HEAD_H, CONTENT_H - HEAD_H); vis(c.edit, false);
    lv_obj_t* r = row_card(c.edit, "Sensor", "What to watch");
    c.sensF = choice_field_create(r, "Alarm sensor", g_numOpts, g_numN, 0, [](int i, void*) {
        uint8_t s = g_numSens[i];
        mut([&](WireTAlarm& a) { if (a.sensor != s) { a.sensor = s; a.value = s ? default_value(s) : 0; a.above = 0; a.track = 0; } });
    }, nullptr); row_right(c.sensF);
    r = row_card(c.edit, "Condition", "When it sounds"); c.cmpRow = r;
    c.cmpF = choice_field_create(r, "Alarm condition", CMP_OPTS, 2, 0, [](int i, void*) { mut([&](WireTAlarm& a) { a.above = (uint8_t)i; }); }, nullptr); row_right(c.cmpF);
    c.thrRow = row_card(c.edit, "Threshold", "In the sensor's unit");
    r = row_card(c.edit, "Sound", "What it plays"); c.sndRow = r;
    c.sndF = sound_field_create(r, "Alarm sound", 0, [](uint16_t v, void*) { mut([&](WireTAlarm& a) { a.track = v; }); }, nullptr); row_right(c.sndF);
    sound_field_zero_label(c.sndF, "Alert beep", "Alert beep (default)");
    r = row_card(c.edit, "Clear alarm", "Remove this alarm");
    { lv_obj_t* b = pill_button(r, LV_SYMBOL_TRASH "  Clear", 132, BAD); row_right(b);
      lv_obj_add_event_cb(b, [](lv_event_t*) { if (c.sel < 0) return; c.link->setTAlarm((uint8_t)c.sel, WireTAlarm{}); toast(LV_SYMBOL_OK "  Alarm cleared", OK); }, LV_EVENT_CLICKED, nullptr); }
}

void telem_refresh() {
    if (!c.open) return;
    char b[80];
    for (int i = 0; i < TELEM_MAX_ALARMS; i++) { alarm_text(c.m->talarm[i], b, sizeof b); set_text_if_changed(c.aHint[i], b); }
    if (c.sel >= 0) {
        const WireTAlarm& a = c.m->talarm[c.sel];
        int si = -1; for (int k = 0; k < g_numN; k++) if (g_numSens[k] == a.sensor) si = k;
        if (!choice_field_busy(c.sensF)) choice_field_set(c.sensF, si < 0 ? 0 : si);
        bool set = a.sensor != 0;
        vis(c.cmpRow, set); vis(c.thrRow, set); vis(c.sndRow, set);
        if (!set) {                                                     // üres riasztás: a szenzor kiválasztása kezdi
            if (lv_obj_has_flag(c.thrRow, LV_OBJ_FLAG_HIDDEN) && c.thrF) { lv_obj_delete(c.thrF); c.thrF = nullptr; c.thrSensor = -1; }
            return;
        }
        if (!choice_field_busy(c.cmpF)) choice_field_set(c.cmpF, a.above ? 1 : 0);
        ensure_thr_field(a.sensor);
        if (c.thrF && !num_field_busy(c.thrF)) num_field_set(c.thrF, a.value);
        if (!sound_field_busy(c.sndF)) sound_field_set(c.sndF, a.track);
    }
}

void telem_update() {
    if (!c.open || lv_tick_elaps(c.lastMs) < 250) return;
    c.lastMs = lv_tick_get();
    const WireTelem& t = c.m->telem; bool any = false;
    for (int s = 1; s < TS_COUNT; s++) {
        bool seen = c.m->have_telem && telem_seen(t, (uint8_t)s);
        vis(c.row[s], seen); any |= seen;
        if (!seen) continue;
        char b[40]; telem_format(t, (uint8_t)s, b, sizeof b);
        set_text_if_changed(c.val[s], b);
        int32_t v; bool fresh = (s == TS_FMODE) ? (t.fresh & TG_FMODE) : (s == TS_GPS) ? (t.fresh & TG_GPS) : telem_get(t, (uint8_t)s, &v);
        lv_obj_set_style_text_color(c.val[s], col(fresh ? TEXT : DIM), 0);
    }
    vis(c.none, !any);
}

void telem_open() { c.open = true; c.sel = -1; c.lastMs = 0; vis(c.page, true); set_view(false); telem_update(); }
void telem_close() { if (!c.open) return; c.open = false; c.sel = -1; vis(c.page, false); }
bool telem_is_open() { return c.open; }

lv_obj_t* telem_dbg_back() { return c.back; }
lv_obj_t* telem_dbg_alarm_row(int i) { return i >= 0 && i < TELEM_MAX_ALARMS ? c.aBtn[i] : nullptr; }
const char* telem_dbg_value(int s) {
    if (s <= 0 || s >= TS_COUNT || lv_obj_has_flag(c.row[s], LV_OBJ_FLAG_HIDDEN)) return "";
    snprintf(c.dbg, sizeof c.dbg, "%s", lv_label_get_text(c.val[s])); return c.dbg;
}
const char* telem_dbg_alarm_hint(int i) { return i >= 0 && i < TELEM_MAX_ALARMS ? lv_label_get_text(c.aHint[i]) : ""; }
bool telem_dbg_in_edit() { return c.open && !lv_obj_has_flag(c.edit, LV_OBJ_FLAG_HIDDEN); }

} // namespace ui
