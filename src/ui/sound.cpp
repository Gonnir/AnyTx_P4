#include "sound.h"
#include "fx.h"
#include "theme.h"
#include "widgets.h"
#include "learn.h"
#include "soundpick.h"
#include <stdio.h>
#include <string.h>
#include <initializer_list>

namespace ui {

static const char* const EVT[LINK_SOUND_EVENTS] = {
    "Startup", "Link up", "Link lost", "Throttle warning", "Signal low", "Signal critical", "Trim max", "Trim min",
    "Trim centre", "Inactivity", "Minute", "Minutes", "Timer over",
};
static const char* const EVT_HINT[LINK_SOUND_EVENTS] = {
    "Power-up", "1st: \"connected\"", "Link dropped", "Throttle not low",
    "Link quality low", "Link quality critical", "Trim upper limit", "Trim lower limit",
    "Trim at centre", "Idle alert", "After \"1\"", "After the number", "Timers 1-3: own number",
};
static const char* const DIR_OPTS[] = { "Rising", "Falling" };

enum View { V_MAIN = 0, V_EVENTS, V_TRIGS, V_TRIG, V_BEEPS };

namespace {
struct Ctx {
    Model* m = nullptr; LinkClient* link = nullptr; void (*onBack)() = nullptr; SoundPreviewFn preview = nullptr;
    lv_obj_t *page = nullptr, *back = nullptr, *title = nullptr;
    lv_obj_t *main = nullptr, *voice = nullptr, *vol = nullptr, *evBtn = nullptr, *trBtn = nullptr;
    lv_obj_t *events = nullptr, *evField[LINK_SOUND_EVENTS] = {}, *evPlay[LINK_SOUND_EVENTS] = {};
    lv_obj_t *trigs = nullptr, *trRow[LINK_MAX_TRIGGERS] = {}, *trRowT[LINK_MAX_TRIGGERS] = {}, *trRowH[LINK_MAX_TRIGGERS] = {}, *trRowBtn[LINK_MAX_TRIGGERS] = {}, *trRowBtnLbl[LINK_MAX_TRIGGERS] = {};
    lv_obj_t *edit = nullptr, *eList = nullptr, *srcHint = nullptr, *learnBtn = nullptr, *clrBtn = nullptr, *dirCard = nullptr, *dirF = nullptr, *thrCard = nullptr, *thrF = nullptr, *trkF = nullptr, *playBtn = nullptr, *delCard = nullptr, *delBtn = nullptr;
    lv_obj_t *bpOn = nullptr, *bpLvlRow = nullptr, *bpLvl = nullptr, *bpTrimRow = nullptr, *bpTrim = nullptr, *bpCdRow = nullptr, *bpCd = nullptr, *bpFbRow = nullptr, *bpFb = nullptr;
    lv_obj_t *beeps = nullptr, *bpBtn = nullptr, *bpHint = nullptr, *bpRow = nullptr;
    BeepPreviewFn beepPreview = nullptr;
    int view = V_MAIN, sel = -1; bool open = false;
} c;
// countdown: the selectable values (s); 0 = off
const char* const CD_OPTS[] = { "Off", "5 s", "10 s", "20 s", "30 s" };
const uint8_t     CD_VALS[] = { 0, 5, 10, 20, 30 };

void vis(lv_obj_t* o, bool show) { if (show) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }
template <typename F> void mut(F f) { WireSound v = c.m->sound; f(v); c.link->setSound(v); }
template <typename F> void mut_trig(F f) { if (c.sel < 0) return; WireSound v = c.m->sound; f(v.triggers[c.sel]); c.link->setSound(v); }
void set_view(int v);

void ev_track_cb(uint16_t v, void* u) { int i = (int)(intptr_t)u; mut([&](WireSound& s) { s.event_track[i] = v; }); }
void ev_play_click(lv_event_t* e) { int i = (int)(intptr_t)lv_event_get_user_data(e); sound_preview(c.m->sound.event_track[i]); }
PanelPrefs* g_prefs = nullptr; void (*g_prefsChanged)() = nullptr;
lv_obj_t *batField[2] = {nullptr, nullptr};
void bat_track_cb(uint16_t v, void* u) { if (!g_prefs) return; (((int)(intptr_t)u) ? g_prefs->bat_snd_crit : g_prefs->bat_snd_low) = v; if (g_prefsChanged) g_prefsChanged(); }
void bat_play_click(lv_event_t* e) { if (g_prefs) sound_preview(((int)(intptr_t)lv_event_get_user_data(e)) ? g_prefs->bat_snd_crit : g_prefs->bat_snd_low); }
template <typename F> void mut_prefs(F f) { if (!g_prefs) return; f(*g_prefs); prefs_sanitize(*g_prefs); if (g_prefsChanged) g_prefsChanged(); sound_refresh(); }
void beep_test(lv_event_t*) { if (c.beepPreview) c.beepPreview(BEEP_TEST, 0); }
void tr_open(lv_event_t* e) { c.sel = (int)(intptr_t)lv_event_get_user_data(e); set_view(V_TRIG); }

void learned(bool ok, const TeachResult& r, void*) {
    if (!ok || !c.open || c.sel < 0) return;
    if (r.type != SRC_AXIS && r.type != SRC_BUTTON) return;
    mut_trig([&](WireSoundTrig& t) {
        t.type = r.type; t.index = r.index;
        if (r.type == SRC_AXIS) {                                 // as in Special Functions: in the direction of the deflection, 4000 units from the end point
            if (r.seen_max > -(int32_t)r.seen_min) { t.rising = 1; int x = r.seen_max - 4000; t.threshold = (int16_t)(x < -32000 ? -32000 : (x > 32000 ? 32000 : x)); }
            else                                   { t.rising = 0; int x = r.seen_min + 4000; t.threshold = (int16_t)(x < -32000 ? -32000 : (x > 32000 ? 32000 : x)); }
        } else { t.threshold = 0; t.rising = 1; }
    });
}
void learn_click(lv_event_t*) { char t[40]; snprintf(t, sizeof t, "Learn  -  trigger %d", c.sel + 1); learn_start(t, TEACH_ANY, learned, nullptr); }
void clr_click(lv_event_t*) { mut_trig([](WireSoundTrig& t) { t.type = SRC_NONE; t.index = 0; t.threshold = 0; t.rising = 1; }); }
void dir_cb(int i, void*) { mut_trig([&](WireSoundTrig& t) { t.rising = i == 0; }); }
void thr_cb(int32_t v, void*) { mut_trig([&](WireSoundTrig& t) { t.threshold = (int16_t)(v * 32767 / 100); }); }
void trk_cb(uint16_t v, void*) { mut_trig([&](WireSoundTrig& t) { t.track = v; }); }
void play_click(lv_event_t*) { if (c.sel >= 0) sound_preview(c.m->sound.triggers[c.sel].track); }
void del_done(bool ok, void*) {
    if (!ok || c.sel < 0) return;
    WireSound v = c.m->sound; v.triggers[c.sel] = WireSoundTrig{}; c.link->setSound(v); toast("Trigger cleared", WARN); set_view(V_TRIGS);
}
void del_click(lv_event_t*) {
    char t[32]; snprintf(t, sizeof t, "Clear trigger %d?", c.sel + 1);
    dialog_confirm(t, "The source and its sound assignment are removed.", "Hold to clear", BAD, true, del_done, nullptr);
}
void back_click(lv_event_t*) {
    if (c.view == V_TRIG) { set_view(V_TRIGS); return; }
    if (c.view == V_EVENTS || c.view == V_TRIGS || c.view == V_BEEPS) { set_view(V_MAIN); return; }
    sound_close(); if (c.onBack) c.onBack();
}
void set_view(int v) {
    c.view = v;
    vis(c.main, v == V_MAIN); vis(c.events, v == V_EVENTS); vis(c.trigs, v == V_TRIGS); vis(c.edit, v == V_TRIG); vis(c.beeps, v == V_BEEPS);
    char t[32];
    switch (v) {
        case V_EVENTS: snprintf(t, sizeof t, "Sound events"); break;
        case V_TRIGS:  snprintf(t, sizeof t, "Sound triggers"); break;
        case V_TRIG:   snprintf(t, sizeof t, "Trigger %d", c.sel + 1); break;
        case V_BEEPS:  snprintf(t, sizeof t, "Beeps"); break;
        default:       snprintf(t, sizeof t, "Sound setup"); break;
    }
    set_title(c.title, t);
    if (v == V_TRIG) lv_obj_scroll_to_y(c.eList, 0, LV_ANIM_OFF);
    sound_refresh();
    lv_obj_t* shown = v == V_MAIN ? c.main : v == V_EVENTS ? c.events : v == V_TRIGS ? c.trigs : v == V_BEEPS ? c.beeps : c.edit; fx_reveal(shown, v == V_MAIN ? FX_BACK : FX_FWD);
}
} // namespace

const char* sound_event_label(int i) { return i >= 0 && i < LINK_SOUND_EVENTS ? EVT[i] : "?"; }
void sound_set_preview(SoundPreviewFn fn) { c.preview = fn; }
void sound_preview(uint16_t track) {
    if (!track) { toast("Sound is off (track 0)", WARN); return; }
    if (c.preview) c.preview(track);
    char b[40]; snprintf(b, sizeof b, LV_SYMBOL_PLAY "  Playing %u", track); toast(b, ACC);
}

static const char* trig_src_text(const WireSoundTrig& t, char* b, size_t n) {
    if (t.type == SRC_AXIS) snprintf(b, n, "Axis %d", t.index + 1);
    else if (t.type == SRC_BUTTON) snprintf(b, n, "Button %d", t.index + 1);
    else snprintf(b, n, "Not set");
    return b;
}

void sound_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)()) {
    c.m = m; c.link = link; c.onBack = onBack;
    if (!parent) return;                            // only the references: the page is built when first opened (ui.cpp, need())
    c.page = make_plain(parent, 0, 0, SCR_W, CONTENT_H); lv_obj_add_flag(c.page, LV_OBJ_FLAG_HIDDEN);
    c.back = back_button(c.page); lv_obj_add_event_cb(c.back, back_click, LV_EVENT_CLICKED, nullptr);
    c.title = make_title(c.page, "Sound setup", F20, TEXT); lv_obj_set_pos(c.title, 128, SY(12));
    lv_obj_t* r;
    static const NumSpec sVol = { 0, 30, 1, 0, "", "Voice volume" };
    static const NumSpec sThr = { -100, 100, 5, 0, "%", "Trigger fire level" };

    // main page
    c.main = make_list(c.page, HEAD_H, CONTENT_H - HEAD_H);
    r = row_card(c.main, "Voice", "Spoken alerts and sounds");
    c.voice = switch_create(r, true, [](bool on, void*) { mut([&](WireSound& v) { v.enabled = on; }); }, nullptr); lv_obj_align(c.voice, LV_ALIGN_RIGHT_MID, -14, 0);
    r = row_card(c.main, "Volume", "0 = silent, 30 = loudest");
    c.vol = num_field_create(r, sVol, 20, [](int32_t v, void*) { mut([&](WireSound& s) { s.volume = (uint8_t)v; }); }, nullptr); row_right(c.vol);
    r = row_card(c.main, "Events", "Track played for each alert");
    c.evBtn = pill_button(r, "Open  " LV_SYMBOL_RIGHT, 112, ACC); row_right(c.evBtn); lv_obj_add_event_cb(c.evBtn, [](lv_event_t*) { set_view(V_EVENTS); }, LV_EVENT_CLICKED, nullptr);
    r = row_card(c.main, "Triggers", "Play a track from a button or axis");
    c.trBtn = pill_button(r, "Open  " LV_SYMBOL_RIGHT, 112, ACC); row_right(c.trBtn); lv_obj_add_event_cb(c.trBtn, [](lv_event_t*) { set_view(V_TRIGS); }, LV_EVENT_CLICKED, nullptr);

    // beeping: the panel's tone generator (without a separate buzzer); the panel's own setting
    static const NumSpec sBl = { 10, 100, 10, 0, "%", "Beep volume" };
    r = row_card(c.main, "Beeps", "", &c.bpHint); c.bpRow = r; lv_obj_set_width(c.bpHint, 290); lv_label_set_long_mode(c.bpHint, LV_LABEL_LONG_DOT);
    lv_obj_set_style_bg_color(r, col(SUBROW), 0); make_pressable(r, SEL);
    c.bpBtn = pill_button(r, "Open  " LV_SYMBOL_RIGHT, 112, ACC); row_right(c.bpBtn);
    for (lv_obj_t* o : { r, c.bpBtn }) lv_obj_add_event_cb(o, [](lv_event_t*) { set_view(V_BEEPS); }, LV_EVENT_CLICKED, nullptr);
    c.beeps = make_list(c.page, HEAD_H, CONTENT_H - HEAD_H); vis(c.beeps, false);
    r = row_card(c.beeps, "Beeps", "Tones without sound files");
    c.bpOn = switch_create(r, true, [](bool on, void*) { mut_prefs([&](PanelPrefs& p) { p.beep_on = on; }); }, nullptr); lv_obj_align(c.bpOn, LV_ALIGN_RIGHT_MID, -14, 0);
    r = row_card(c.beeps, "Beep volume", "Of the volume"); c.bpLvlRow = r;
    { lv_obj_t* tb = pill_button(r, LV_SYMBOL_PLAY, 52, 0); lv_obj_align(tb, LV_ALIGN_RIGHT_MID, -10 - FIELD_W - 8, 0); lv_obj_add_event_cb(tb, beep_test, LV_EVENT_CLICKED, nullptr); }
    c.bpLvl = num_field_create(r, sBl, 60, [](int32_t v, void*) { mut_prefs([&](PanelPrefs& p) { p.beep_level = (uint8_t)v; }); if (c.beepPreview) c.beepPreview(BEEP_TEST, 0); }, nullptr); row_right(c.bpLvl);
    r = row_card(c.beeps, "Trim beeps", "Pitch follows the trim"); c.bpTrimRow = r;
    c.bpTrim = switch_create(r, true, [](bool on, void*) { mut_prefs([&](PanelPrefs& p) { p.beep_trim = on; }); }, nullptr); lv_obj_align(c.bpTrim, LV_ALIGN_RIGHT_MID, -14, 0);
    r = row_card(c.beeps, "Countdown", "Before a timer ends"); c.bpCdRow = r;
    c.bpCd = choice_field_create(r, "Countdown beeps", CD_OPTS, 5, 2, [](int i, void*) { mut_prefs([&](PanelPrefs& p) { p.beep_countdown = CD_VALS[i]; }); }, nullptr); row_right(c.bpCd);
    r = row_card(c.beeps, "Missing file", "Beep instead (no SD)"); c.bpFbRow = r;
    c.bpFb = switch_create(r, true, [](bool on, void*) { mut_prefs([&](PanelPrefs& p) { p.beep_fallback = on; }); }, nullptr); lv_obj_align(c.bpFb, LV_ALIGN_RIGHT_MID, -14, 0);

    // events
    c.events = make_list(c.page, HEAD_H, CONTENT_H - HEAD_H); vis(c.events, false);
    for (int i = 0; i < LINK_SOUND_EVENTS; i++) {
        lv_obj_t* h; r = row_card(c.events, EVT[i], EVT_HINT[i], &h); lv_obj_set_width(h, 140);
        c.evPlay[i] = pill_button(r, LV_SYMBOL_PLAY, 52, 0); lv_obj_align(c.evPlay[i], LV_ALIGN_RIGHT_MID, -10 - FIELD_W - 8, 0);
        lv_obj_add_event_cb(c.evPlay[i], ev_play_click, LV_EVENT_CLICKED, (void*)(intptr_t)i);
        char tt[32]; snprintf(tt, sizeof tt, "Track: %s", EVT[i]);
        c.evField[i] = sound_field_create(r, tt, 0, ev_track_cb, (void*)(intptr_t)i); row_right(c.evField[i]);
    }
    for (int k = 0; k < 2; k++) {                                         // battery alarms (the panel's own setting, for the levels of Settings > Battery)
        lv_obj_t* h; r = row_card(c.events, k ? "Critical batt." : "Low battery", k ? "Repeats every 30 s" : "Warning level", &h); lv_obj_set_width(h, 140);
        lv_obj_t* pb = pill_button(r, LV_SYMBOL_PLAY, 52, 0); lv_obj_align(pb, LV_ALIGN_RIGHT_MID, -10 - FIELD_W - 8, 0);
        lv_obj_add_event_cb(pb, bat_play_click, LV_EVENT_CLICKED, (void*)(intptr_t)k);
        batField[k] = sound_field_create(r, k ? "Track: critical battery" : "Track: low battery", 0, bat_track_cb, (void*)(intptr_t)k); row_right(batField[k]);
    }

    // trigger list
    c.trigs = make_list(c.page, HEAD_H, CONTENT_H - HEAD_H); vis(c.trigs, false);
    for (int i = 0; i < LINK_MAX_TRIGGERS; i++) {
        char t[16]; snprintf(t, sizeof t, "Trigger %d", i + 1);
        r = row_card(c.trigs, t, "", &c.trRowH[i]); lv_obj_set_width(c.trRowH[i], 290); c.trRow[i] = r; c.trRowT[i] = lv_obj_get_child(r, 0);
        c.trRowBtn[i] = pill_button(r, "", 120, ACC); row_right(c.trRowBtn[i]); c.trRowBtnLbl[i] = lv_obj_get_child(c.trRowBtn[i], 0);
        make_pressable(r, SEL);
        lv_obj_add_event_cb(r, tr_open, LV_EVENT_CLICKED, (void*)(intptr_t)i);
        lv_obj_add_event_cb(c.trRowBtn[i], tr_open, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    }

    // trigger editor
    c.edit = make_plain(c.page, 0, HEAD_H, SCR_W, CONTENT_H - HEAD_H); vis(c.edit, false);
    c.eList = make_list(c.edit, 0, CONTENT_H - HEAD_H);
    r = row_card(c.eList, "Source", "", &c.srcHint);
    c.clrBtn = pill_button(r, LV_SYMBOL_CLOSE, 52, 0); row_right(c.clrBtn); lv_obj_add_event_cb(c.clrBtn, clr_click, LV_EVENT_CLICKED, nullptr);
    c.learnBtn = pill_button(r, LV_SYMBOL_PLAY "  Learn", 112, ACC); lv_obj_align(c.learnBtn, LV_ALIGN_RIGHT_MID, -70, 0); lv_obj_add_event_cb(c.learnBtn, learn_click, LV_EVENT_CLICKED, nullptr);
    r = row_card(c.eList, "Direction", "Which way the axis fires"); c.dirCard = r;
    c.dirF = choice_field_create(r, "Trigger fire direction", DIR_OPTS, 2, 0, dir_cb, nullptr); row_right(c.dirF);
    r = row_card(c.eList, "Level", "Axis position that fires it"); c.thrCard = r;
    c.thrF = num_field_create(r, sThr, 0, thr_cb, nullptr); row_right(c.thrF);
    r = row_card(c.eList, "Sound", "Pick a file from the SD card");
    c.playBtn = pill_button(r, LV_SYMBOL_PLAY, 52, 0); lv_obj_align(c.playBtn, LV_ALIGN_RIGHT_MID, -10 - FIELD_W - 8, 0); lv_obj_add_event_cb(c.playBtn, play_click, LV_EVENT_CLICKED, nullptr);
    c.trkF = sound_field_create(r, "Trigger sound track", 0, trk_cb, nullptr); row_right(c.trkF);
    r = row_card(c.eList, "Clear trigger", "Remove source and sound"); c.delCard = r;
    c.delBtn = pill_button(r, LV_SYMBOL_TRASH "  Clear", 132, BAD); row_right(c.delBtn); lv_obj_add_event_cb(c.delBtn, del_click, LV_EVENT_CLICKED, nullptr);
}

void sound_refresh() {
    if (!c.open) return;
    const WireSound& s = c.m->sound; char b[64];
    if (g_prefs) for (int k = 0; k < 2; k++) if (!sound_field_busy(batField[k])) sound_field_set(batField[k], k ? g_prefs->bat_snd_crit : g_prefs->bat_snd_low);
    switch_set(c.voice, s.enabled); if (!num_field_busy(c.vol)) num_field_set(c.vol, s.volume);
    if (g_prefs) {
        const PanelPrefs& p = *g_prefs;
        switch_set(c.bpOn, p.beep_on); vis(c.bpLvlRow, p.beep_on); vis(c.bpTrimRow, p.beep_on); vis(c.bpCdRow, p.beep_on); vis(c.bpFbRow, p.beep_on);
        if (!num_field_busy(c.bpLvl)) num_field_set(c.bpLvl, p.beep_level);
        switch_set(c.bpTrim, p.beep_trim); switch_set(c.bpFb, p.beep_fallback);
        int ci = 0; for (int i = 0; i < 5; i++) if (CD_VALS[i] == p.beep_countdown) ci = i;
        if (!choice_field_busy(c.bpCd)) choice_field_set(c.bpCd, ci);
        if (!p.beep_on) snprintf(b, sizeof b, "Off");
        else { int k = snprintf(b, sizeof b, "%u%%", p.beep_level); if (p.beep_trim) k += snprintf(b + k, sizeof b - k, ", trim");
               if (p.beep_countdown) k += snprintf(b + k, sizeof b - k, ", countdown %u s", p.beep_countdown); if (p.beep_fallback) snprintf(b + k, sizeof b - k, ", missing file"); }
        set_text_if_changed(c.bpHint, b);
    } else vis(c.bpRow, false);                                                    // no panel prefs: nothing to set
    for (int i = 0; i < LINK_SOUND_EVENTS; i++) if (!sound_field_busy(c.evField[i])) sound_field_set(c.evField[i], s.event_track[i]);
    for (int i = 0; i < LINK_MAX_TRIGGERS; i++) {
        const WireSoundTrig& t = s.triggers[i]; char src[24]; trig_src_text(t, src, sizeof src);
        if (t.type == SRC_NONE) snprintf(b, sizeof b, "Not set"); else { char tl[SoundIndex::NAME + 12]; sound_label(t.track, tl, sizeof tl); snprintf(b, sizeof b, "%s  ->  %s", src, tl); }
        set_text_if_changed(c.trRowH[i], b);
        set_text_if_changed(c.trRowBtnLbl[i], t.type == SRC_NONE ? LV_SYMBOL_PLUS "  Set" : "Edit  " LV_SYMBOL_RIGHT);
    }
    if (c.sel >= 0) {
        const WireSoundTrig& t = s.triggers[c.sel]; bool axis = t.type == SRC_AXIS;
        char src[24]; trig_src_text(t, src, sizeof src); set_text_if_changed(c.srcHint, t.type == SRC_NONE ? "Not set - tap Learn" : src);
        vis(c.dirCard, axis); vis(c.thrCard, axis);
        if (!choice_field_busy(c.dirF)) choice_field_set(c.dirF, t.rising ? 0 : 1);
        if (!num_field_busy(c.thrF)) num_field_set(c.thrF, (t.threshold * 100 + (t.threshold >= 0 ? 16383 : -16383)) / 32767);
        if (!sound_field_busy(c.trkF)) sound_field_set(c.trkF, t.track);
    }
}
void sound_update() {}
void sound_set_prefs(PanelPrefs* p, void (*changed)()) { g_prefs = p; g_prefsChanged = changed; }
void sound_set_beep_preview(BeepPreviewFn fn) { c.beepPreview = fn; }
lv_obj_t* sound_dbg_beep_switch() { return c.bpOn; }
lv_obj_t* sound_dbg_beeps() { return c.bpBtn; }
lv_obj_t* sound_dbg_voice() { return c.voice; }
bool sound_dbg_beep_rows_visible() { return c.bpTrimRow && !lv_obj_has_flag(c.bpTrimRow, LV_OBJ_FLAG_HIDDEN); }
void sound_play_battery(int level) {
    if (!g_prefs || !c.m || !c.m->sound.enabled || !c.preview) return;
    uint16_t t = level >= 2 ? g_prefs->bat_snd_crit : g_prefs->bat_snd_low;
    if (t) c.preview(t);
}
void sound_open() { c.open = true; c.sel = -1; vis(c.page, true); set_view(V_MAIN); }
void sound_close() { if (!c.open) return; c.open = false; c.sel = -1; vis(c.page, false); }
bool sound_is_open() { return c.open; }

lv_obj_t* sound_dbg_back() { return c.back; }
lv_obj_t* sound_dbg_events() { return c.evBtn; }
lv_obj_t* sound_dbg_triggers() { return c.trBtn; }
lv_obj_t* sound_dbg_play(int i) { return c.evPlay[i]; }
lv_obj_t* sound_dbg_trig_row(int i) { return c.trRowBtn[i]; }
lv_obj_t* sound_dbg_trig_learn() { return c.learnBtn; }
lv_obj_t* sound_dbg_trig_play() { return c.playBtn; }
lv_obj_t* sound_dbg_trig_clear() { return c.delBtn; }
int       sound_dbg_view() { return c.view; }

} // namespace ui
