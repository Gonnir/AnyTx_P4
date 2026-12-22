#include "sf.h"
#include "fx.h"
#include "theme.h"
#include "widgets.h"
#include "learn.h"
#include "soundpick.h"
#include "home.h"
#include "pio.h"
#include "logic.h"
#include "srcpick.h"
#include <stdio.h>
#include <string.h>

namespace ui {

static const char* const SRC_OPTS[]  = { "Input", "Channel", "Virtual button", "Panel button", "Logic switch" };
static int src_idx(uint8_t t) { return t == SRC_CHANNEL ? 1 : (t == SRC_VIRT ? 2 : (t == SRC_PBTN ? 3 : (t == SRC_LOGIC ? 4 : 0))); }
static const char* const BTN_OPTS[]  = { "Pressed / on", "Released / off" };
static const char* const LVL_OPTS[]  = { "Above level", "Below level" };
static const char* const FUNC_OPTS[] = { "Override CH", "Adjust GV", "Play sound", "Say value", "Set timer", "Run timer", "Start timer", "Stop timer", "Reset timer", "Volume" };
// a lista sorrendje (az eredeti SF_PICK_ORDER); a mentett SFType-számozás nem rendezhető át
static const uint8_t FUNC_PICK[] = { SF_OVERRIDE, SF_ADJUST_GV, SF_PLAY_SOUND, SF_SAY_VALUE, SF_TIMER_SET, SF_TIMER_RUN, SF_TIMER_START, SF_TIMER_STOP, SF_TIMER_RESET, SF_VOLUME };
static const int NFUNC = 10;
// Say value: a számszerű telemetria-szenzorok
static uint8_t g_saySens[TS_COUNT]; static const char* g_sayOpts[TS_COUNT]; static int g_sayN = 0;
static int say_pos(uint8_t s) { for (int i = 0; i < g_sayN; i++) if (g_saySens[i] == s) return i; return 0; }
// Adjust GV (EdgeTX): melyik GV, hogyan (érték / forrás / léptetés)
static const char* const GV_OPTS[GVAR_MAX] = { "GV1", "GV2", "GV3", "GV4", "GV5", "GV6", "GV7", "GV8", "GV9" };
static const char* const GVM_OPTS[3] = { "Set to a value", "Take a source's value", "Step on each trigger" };

static int pick_index(uint8_t type) { for (int i = 0; i < NFUNC; i++) if (FUNC_PICK[i] == type) return i; return 0; }
static bool fires_above(const WireSF& f) { return f.trig_rising == (f.fire_active != 0); }       // aktív = az "above" oldalon, ha rising
static int  axis_pct(int raw) { return (raw * 100 + (raw >= 0 ? 16383 : -16383)) / 32767; }

namespace {
struct Ctx {
    Model* m = nullptr; LinkClient* link = nullptr; void (*onBack)() = nullptr;
    lv_obj_t *page = nullptr, *back = nullptr, *title = nullptr, *count = nullptr;
    // lista
    lv_obj_t *list = nullptr, *row[LINK_MAX_SF] = {}, *rowT[LINK_MAX_SF] = {}, *rowH[LINK_MAX_SF] = {}, *addCard = nullptr, *addBtn = nullptr, *emptyCard = nullptr;
    // szerkesztő
    lv_obj_t *edit = nullptr, *eList = nullptr;
    lv_obj_t *srcCard, *virtCard, *pinCard, *trigCard, *chCard, *fbCard, *flCard, *lvlCard, *fnCard, *ovChCard, *ovPctCard, *sndCard, *tiCard, *tmCard, *tsCard, *vminCard, *vmaxCard, *delCard;
    lv_obj_t *src, *virtF, *pinF, *trigHint, *learnBtn, *clrBtn, *chF, *fb, *fl, *lvl, *fn, *ovCh, *ovPct, *snd, *ti, *tmin, *tsec, *vmin, *vmax, *delBtn;
    lv_obj_t *gvCard = nullptr, *gvF = nullptr, *gvmCard = nullptr, *gvmF = nullptr, *gvvCard = nullptr, *gvvF = nullptr, *gvsCard = nullptr, *gvsF = nullptr, *lsCard = nullptr, *lsF = nullptr, *sayCard = nullptr, *sayF = nullptr, *repCard = nullptr, *repF = nullptr;
    int sel = -1; bool open = false; uint32_t sig = 0xFFFFFFFF;
} c;

void vis(lv_obj_t* o, bool show) { if (show) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }
WireSF blank() { WireSF f{}; f.fire_active = 1; f.trig_rising = 1; f.vol_max = 30; f.timer_set_s = 330; return f; }
template <typename F> void mutate(F fn) { if (c.sel < 0) return; WireSF f = c.m->sf[c.sel]; fn(f); c.link->setSF((uint8_t)c.sel, f); }

void show_list();
void show_edit(int i);

void cb_src(int i, void*) {
    mutate([&](WireSF& f) {
        if (src_idx(f.trig_type) == i) return;
        f.trig_type = i == 1 ? SRC_CHANNEL : (i == 2 ? SRC_VIRT : (i == 3 ? SRC_PBTN : (i == 4 ? SRC_LOGIC : SRC_NONE))); f.trig_index = i == 3 ? (uint8_t)pio_src_at(false, 0) : 0; f.trig_threshold = 0; f.trig_rising = 1; f.fire_active = 1;
    });
}
void learned(bool ok, const TeachResult& r, void*) {
    if (!ok || !c.open) return;
    mutate([&](WireSF& f) {
        f.trig_type = r.type; f.trig_index = r.index; f.fire_active = 1;
        if (r.type == SRC_AXIS) {                                 // az eredeti szabálya: a kitérés irányába, a végponttól 4000 egységre
            if (r.seen_max > -(int32_t)r.seen_min) { f.trig_rising = 1; int t = r.seen_max - 4000; f.trig_threshold = (int16_t)(t < -32000 ? -32000 : (t > 32000 ? 32000 : t)); }
            else                                   { f.trig_rising = 0; int t = r.seen_min + 4000; f.trig_threshold = (int16_t)(t < -32000 ? -32000 : (t > 32000 ? 32000 : t)); }
        }
    });
}
void learn_click(lv_event_t*) { char t[40]; snprintf(t, sizeof t, "Learn  -  function %d trigger", c.sel + 1); learn_start(t, TEACH_ANY, learned, nullptr); }
void cb_virt(int i, void*) { mutate([&](WireSF& f) { f.trig_index = (uint8_t)i; }); }
void cb_pin(int i, void*)  { int s = pio_src_at(false, i); if (s >= 0) mutate([&](WireSF& f) { f.trig_index = (uint8_t)s; }); }
void cb_ls(int i, void*)   { mutate([&](WireSF& f) { f.trig_index = (uint8_t)i; }); }
void clr_click(lv_event_t*) { mutate([](WireSF& f) { f.trig_type = SRC_NONE; f.trig_index = 0; }); }
void cb_ch(int32_t v, void*) { mutate([&](WireSF& f) { f.trig_index = (uint8_t)(v - 1); }); }
void cb_fb(int i, void*) { mutate([&](WireSF& f) { f.fire_active = i == 0; }); }
void cb_fl(int i, void*) { mutate([&](WireSF& f) { f.fire_active = 1; f.trig_rising = i == 0; }); }
void cb_lvl(int32_t v, void*) { mutate([&](WireSF& f) { f.trig_threshold = (int16_t)(f.trig_type == SRC_CHANNEL ? v : v * 32767 / 100); }); }
void cb_fn(int i, void*) {
    mutate([&](WireSF& f) {
        f.type = FUNC_PICK[i];
        if (f.type == SF_SAY_VALUE) { if (f.override_ch == TS_NONE || f.override_ch >= TS_COUNT || !TELEM_SENSORS[f.override_ch].numeric) f.override_ch = TS_VOLT; f.timer_set_s = 0; }
        else if (f.type == SF_ADJUST_GV) { if (f.override_ch >= GVAR_MAX) f.override_ch = 0; f.timer_idx = 0; f.sound_track = 0; f.vol_min = LSO_AXIS; f.vol_max = 0; }
        else if (f.override_ch >= LINK_NUM_CHANNELS) f.override_ch = 0;             // a szenzor csak a Say value-nál
        if (f.type == SF_TIMER_SET && f.timer_set_s == 0) f.timer_set_s = 330;
    });
}
void cb_say(int i, void*)       { mutate([&](WireSF& f) { f.override_ch = g_saySens[i < g_sayN ? i : 0]; }); }
void cb_rep(int32_t v, void*)   { mutate([&](WireSF& f) { f.timer_set_s = (uint16_t)v; }); }
void cb_gv(int i, void*)        { mutate([&](WireSF& f) { f.override_ch = (uint8_t)i; }); }
void cb_gvm(int i, void*)       { mutate([&](WireSF& f) { f.timer_idx = (uint8_t)i; if (i == 2 && (int16_t)f.sound_track == 0) f.sound_track = 1; }); }
void cb_gvv(int32_t v, void*)   { mutate([&](WireSF& f) { f.sound_track = (uint16_t)(int16_t)v; }); }
void cb_gvs(uint8_t t, uint8_t i, void*) { mutate([&](WireSF& f) { f.vol_min = t; f.vol_max = i; }); }
void cb_ovch(int32_t v, void*)  { mutate([&](WireSF& f) { f.override_ch = (uint8_t)(v - 1); }); }
void cb_ovpct(int32_t v, void*) { mutate([&](WireSF& f) { f.override_pct = (int8_t)v; }); }
void cb_snd(uint16_t v, void*)  { mutate([&](WireSF& f) { f.sound_track = v; }); }
void cb_ti(int32_t v, void*)    { mutate([&](WireSF& f) { f.timer_idx = (uint8_t)(v - 1); }); }
void cb_tmin(int32_t v, void*)  { mutate([&](WireSF& f) { int x = (int)v * 60 + f.timer_set_s % 60; f.timer_set_s = (uint16_t)(x > 5999 ? 5999 : x); }); }
void cb_tsec(int32_t v, void*)  { mutate([&](WireSF& f) { int x = (f.timer_set_s / 60) * 60 + (int)v; f.timer_set_s = (uint16_t)(x > 5999 ? 5999 : x); }); }
void cb_vmin(int32_t v, void*)  { mutate([&](WireSF& f) { f.vol_min = (uint8_t)v; }); }
void cb_vmax(int32_t v, void*)  { mutate([&](WireSF& f) { f.vol_max = (uint8_t)v; }); }

void del_done(bool ok, void*) {
    if (!ok || c.sel < 0) return;
    c.link->setSF((uint8_t)c.sel, WireSF{}); toast("Function deleted", WARN); show_list();
}
void del_click(lv_event_t*) { dialog_confirm("Delete this function?", "The row is removed. Timers and channels it controlled go back to normal.", "Hold to delete", BAD, true, del_done, nullptr); }
void row_click(lv_event_t* e) { show_edit((int)(intptr_t)lv_event_get_user_data(e)); }
void add_click(lv_event_t*) {
    for (int i = 0; i < LINK_MAX_SF; i++) if (c.m->sf[i].type == SF_NONE) {
        WireSF f = blank(); f.type = SF_PLAY_SOUND; c.link->setSF((uint8_t)i, f); show_edit(i); return;
    }
    toast(LV_SYMBOL_WARNING "  All 12 function slots are used", WARN);
}
void back_click(lv_event_t*) {
    if (c.sel >= 0) { show_list(); return; }
    sf_close(); if (c.onBack) c.onBack();
}

void show_list() { c.sel = -1; vis(c.edit, false); vis(c.list, true); vis(c.count, true); set_title(c.title, "Special functions"); sf_refresh(); fx_reveal(c.list, FX_BACK); }
void show_edit(int i) {
    c.sel = i; vis(c.list, false); vis(c.edit, true); vis(c.count, false); lv_obj_scroll_to_y(c.eList, 0, LV_ANIM_OFF);
    char t[24]; snprintf(t, sizeof t, "Function %d", i + 1); set_title(c.title, t); c.sig = 0xFFFFFFFF; sf_refresh(); fx_reveal(c.edit, FX_FWD);
}
} // namespace

const char* sf_trigger_text(const WireSF& f, char* b, size_t n) {
    bool vol = f.type == SF_VOLUME;
    switch (f.trig_type) {
        case SRC_BUTTON: snprintf(b, n, "Button %d %s", f.trig_index + 1, vol ? "" : (f.fire_active ? "pressed" : "released")); break;
        case SRC_PBTN: { char v[24]; pio_src_label(f.trig_index, false, v, sizeof v); snprintf(b, n, "%s %s", v, vol ? "" : (f.fire_active ? "pressed" : "released")); break; }
        case SRC_VIRT: { char v[24]; virt_label(f.trig_index, v, sizeof v); snprintf(b, n, "%s %s", v, vol ? "" : (f.fire_active ? "pressed" : "released")); break; }
        case SRC_LOGIC: snprintf(b, n, "L%d %s", f.trig_index + 1, vol ? "" : (f.fire_active ? "on" : "off")); break;
        case SRC_AXIS:
            if (vol) snprintf(b, n, "Axis %d", f.trig_index + 1);
            else     snprintf(b, n, "Axis %d %s %d%%", f.trig_index + 1, fires_above(f) ? "above" : "below", axis_pct(f.trig_threshold));
            break;
        case SRC_CHANNEL:
            if (vol) snprintf(b, n, "CH%d output", f.trig_index + 1);
            else     snprintf(b, n, "CH%d %s %d%%", f.trig_index + 1, fires_above(f) ? "above" : "below", f.trig_threshold);
            break;
        default: snprintf(b, n, "No trigger set"); break;
    }
    return b;
}
const char* sf_function_text(const WireSF& f, char* b, size_t n) {
    switch (f.type) {
        case SF_OVERRIDE:    snprintf(b, n, "Override CH%d to %+d%%", f.override_ch + 1, f.override_pct); break;
        case SF_ADJUST_GV: {
            int v = (int16_t)f.sound_track;
            if (f.timer_idx == 1) { char s[24]; src_name(f.vol_min, f.vol_max, s, sizeof s); snprintf(b, n, "GV%d = %s", f.override_ch + 1, s); }
            else if (f.timer_idx == 2) snprintf(b, n, "GV%d %+d", f.override_ch + 1, v);
            else snprintf(b, n, "GV%d = %d", f.override_ch + 1, v);
            break; }
        case SF_SAY_VALUE:   if (f.timer_set_s) snprintf(b, n, "Say %s, every %d s", f.override_ch < TS_COUNT ? TELEM_SENSORS[f.override_ch].name : "?", f.timer_set_s);
                             else snprintf(b, n, "Say %s", f.override_ch < TS_COUNT ? TELEM_SENSORS[f.override_ch].name : "?"); break;
        case SF_PLAY_SOUND:  if (f.sound_track) { char t[48]; sound_label(f.sound_track, t, sizeof t); snprintf(b, n, "Play: %s", t); } else snprintf(b, n, "Play sound (none chosen)"); break;
        case SF_TIMER_SET:   snprintf(b, n, "Set timer %d to %02d:%02d", f.timer_idx + 1, f.timer_set_s / 60, f.timer_set_s % 60); break;
        case SF_TIMER_RUN:   snprintf(b, n, "Run timer %d while active", f.timer_idx + 1); break;
        case SF_TIMER_START: snprintf(b, n, "Start timer %d", f.timer_idx + 1); break;
        case SF_TIMER_STOP:  snprintf(b, n, "Stop timer %d", f.timer_idx + 1); break;
        case SF_TIMER_RESET: snprintf(b, n, "Reset timer %d", f.timer_idx + 1); break;
        case SF_VOLUME:      snprintf(b, n, "Volume %d to %d", f.vol_min, f.vol_max); break;
        default:             snprintf(b, n, "(empty)"); break;
    }
    return b;
}

void sf_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)()) {
    c.m = m; c.link = link; c.onBack = onBack;
    if (!parent) return;                            // csak a hivatkozások: az oldal az első megnyitáskor épül fel (ui.cpp, need())
    c.page = make_plain(parent, 0, 0, SCR_W, CONTENT_H); lv_obj_add_flag(c.page, LV_OBJ_FLAG_HIDDEN);
    c.back = back_button(c.page); lv_obj_add_event_cb(c.back, back_click, LV_EVENT_CLICKED, nullptr);
    c.title = make_title(c.page, "Special functions", F20, TEXT); lv_obj_set_pos(c.title, 128, SY(12));
    c.count = make_label(c.page, "", F14, MUTED); lv_obj_set_width(c.count, 80); lv_obj_set_style_text_align(c.count, LV_TEXT_ALIGN_RIGHT, 0); lv_obj_set_pos(c.count, 384, SY(16));

    // ── lista ──
    c.list = make_list(c.page, HEAD_H, CONTENT_H - HEAD_H);
    c.emptyCard = make_card(c.list, 0, 0, 464, SY(64), SY(16));
    { lv_obj_t* l = make_label(c.emptyCard, "No functions yet. Tap \"Add function\" to create one.", F14, MUTED); lv_obj_center(l); }
    for (int i = 0; i < LINK_MAX_SF; i++) {
        lv_obj_t* r = make_card(c.list, 0, 0, 464, SY(64), SY(16)); make_pressable(r, SEL); c.row[i] = r;
        c.rowT[i] = make_label(r, "", F16, TEXT); lv_label_set_long_mode(c.rowT[i], LV_LABEL_LONG_DOT); lv_obj_set_size(c.rowT[i], 400, LH(20)); lv_obj_align(c.rowT[i], LV_ALIGN_LEFT_MID, 18, -SY(11));
        c.rowH[i] = make_label(r, "", F14, MUTED); lv_label_set_long_mode(c.rowH[i], LV_LABEL_LONG_DOT); lv_obj_set_size(c.rowH[i], 400, LH(18)); lv_obj_align(c.rowH[i], LV_ALIGN_LEFT_MID, 18, SY(12));
        lv_obj_t* ch = make_label(r, LV_SYMBOL_RIGHT, F16, DIM); lv_obj_align(ch, LV_ALIGN_RIGHT_MID, -16, 0);
        lv_obj_add_event_cb(r, row_click, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    }
    c.addCard = make_card(c.list, 0, 0, 464, SY(64), SY(16));
    c.addBtn = pill_button(c.addCard, LV_SYMBOL_PLUS "  Add function", 220, ACC, SY(44)); lv_obj_center(c.addBtn);
    lv_obj_add_event_cb(c.addBtn, add_click, LV_EVENT_CLICKED, nullptr);

    // ── szerkesztő ──
    c.edit = make_plain(c.page, 0, HEAD_H, SCR_W, CONTENT_H - HEAD_H); lv_obj_add_flag(c.edit, LV_OBJ_FLAG_HIDDEN);
    c.eList = make_list(c.edit, 0, CONTENT_H - HEAD_H);
    static const NumSpec sCh   = { 1, 16, 1, 0, "", "Trigger channel" };
    static const NumSpec sLvl  = { -100, 100, 5, 0, "%", "Trigger level" };
    static const NumSpec sOvCh = { 1, 16, 1, 0, "", "Override channel" };
    static const NumSpec sOvP  = { -100, 100, 5, 0, "%", "Override value" };
    static const NumSpec sTi   = { 1, 4, 1, 0, "", "Timer number" };
    static const NumSpec sTMin = { 0, 99, 1, 0, "min", "Set minutes" };
    static const NumSpec sTSec = { 0, 59, 1, 0, "s", "Set seconds" };
    static const NumSpec sVMin = { 0, 30, 1, 0, "", "Volume at min" };
    static const NumSpec sVMax = { 0, 30, 1, 0, "", "Volume at max" };
    lv_obj_t* r;
    r = row_card(c.eList, "Trigger source", "A controller input or a channel"); c.srcCard = r;
    c.src = choice_field_create(r, "Trigger source", SRC_OPTS, 5, 0, cb_src, nullptr); row_right(c.src);
    r = row_card(c.eList, "Logic switch", "Model > Logic switches"); c.lsCard = r;
    c.lsF = choice_field_create(r, "SF logic switch", logic_ls_opts(), LS_MAX, 0, cb_ls, nullptr); row_right(c.lsF);
    r = row_card(c.eList, "Panel pin", "System > Panel I/O"); c.pinCard = r;
    int np; const char* const* po = pio_opts(&np);
    c.pinF = choice_field_create(r, "SF panel pin", po, np, 0, cb_pin, nullptr); row_right(c.pinF);
    r = row_card(c.eList, "Virtual button", "On the home screen"); c.virtCard = r;
    c.virtF = choice_field_create(r, "SF virtual button", home_virt_opts(), LINK_MAX_VIRT, 0, cb_virt, nullptr); row_right(c.virtF);
    r = row_card(c.eList, "Trigger", "", &c.trigHint); c.trigCard = r;
    c.clrBtn = pill_button(r, LV_SYMBOL_CLOSE, 52, 0); row_right(c.clrBtn); lv_obj_add_event_cb(c.clrBtn, clr_click, LV_EVENT_CLICKED, nullptr);
    c.learnBtn = pill_button(r, LV_SYMBOL_PLAY "  Learn", 112, ACC); lv_obj_align(c.learnBtn, LV_ALIGN_RIGHT_MID, -70, 0); lv_obj_add_event_cb(c.learnBtn, learn_click, LV_EVENT_CLICKED, nullptr);
    r = row_card(c.eList, "Channel", "Which channel's output to watch"); c.chCard = r;
    c.chF = num_field_create(r, sCh, 1, cb_ch, nullptr); row_right(c.chF);
    r = row_card(c.eList, "Fires when", "Button state that triggers it"); c.fbCard = r;
    c.fb = choice_field_create(r, "Fires when", BTN_OPTS, 2, 0, cb_fb, nullptr); row_right(c.fb);
    r = row_card(c.eList, "Fires when ", "Side of the level that triggers it"); c.flCard = r;
    c.fl = choice_field_create(r, "Fires when (level)", LVL_OPTS, 2, 0, cb_fl, nullptr); row_right(c.fl);
    r = row_card(c.eList, "Level", "Threshold, percent of full travel"); c.lvlCard = r;
    c.lvl = num_field_create(r, sLvl, 0, cb_lvl, nullptr); row_right(c.lvl);
    r = row_card(c.eList, "Function", "What this row does"); c.fnCard = r;
    c.fn = choice_field_create(r, "Function", FUNC_OPTS, NFUNC, 1, cb_fn, nullptr); row_right(c.fn);
    r = row_card(c.eList, "Override channel", "Channel to force"); c.ovChCard = r;
    c.ovCh = num_field_create(r, sOvCh, 1, cb_ovch, nullptr); row_right(c.ovCh);
    static const NumSpec sGvv = { -1024, 1024, 1, 0, "", "GV value" };
    r = row_card(c.eList, "Global variable", "Model > Global variables"); c.gvCard = r;
    c.gvF = choice_field_create(r, "Adjust GV variable", GV_OPTS, GVAR_MAX, 0, cb_gv, nullptr); row_right(c.gvF);
    r = row_card(c.eList, "Mode", "How the value changes"); c.gvmCard = r;
    c.gvmF = choice_field_create(r, "Adjust GV mode", GVM_OPTS, 3, 0, cb_gvm, nullptr); row_right(c.gvmF);
    r = row_card(c.eList, "Value", "Raw GV units (a decimal GV: x10)"); c.gvvCard = r;
    c.gvvF = num_field_create(r, sGvv, 0, cb_gvv, nullptr); row_right(c.gvvF);
    r = row_card(c.eList, "Source", "Its value goes into the GV"); c.gvsCard = r;
    c.gvsF = src_field_create(r, "Adjust GV source", SRCK_ANALOG, nullptr, LSO_AXIS, 0, cb_gvs, nullptr); row_right(c.gvsF);
    r = row_card(c.eList, "Override value", "Held while the condition holds"); c.ovPctCard = r;
    c.ovPct = num_field_create(r, sOvP, 0, cb_ovpct, nullptr); row_right(c.ovPct);
    g_sayN = 0; for (int k = 1; k < TS_COUNT; k++) if (TELEM_SENSORS[k].numeric) { g_saySens[g_sayN] = (uint8_t)k; g_sayOpts[g_sayN] = TELEM_SENSORS[k].name; g_sayN++; }
    static const NumSpec sRep = { 0, 600, 5, 0, "s", "Say repeat" };
    r = row_card(c.eList, "Sensor", "Telemetry value to say"); c.sayCard = r;
    c.sayF = choice_field_create(r, "Say sensor", g_sayOpts, g_sayN, 0, cb_say, nullptr); row_right(c.sayF);
    r = row_card(c.eList, "Repeat every", "0 = once when it starts"); c.repCard = r;
    c.repF = num_field_create(r, sRep, 0, cb_rep, nullptr); row_right(c.repF);
    r = row_card(c.eList, "Sound track", "Pick a file from the SD card"); c.sndCard = r;
    c.snd = sound_field_create(r, "Sound track", 0, cb_snd, nullptr); row_right(c.snd);
    r = row_card(c.eList, "Timer", "Which timer (1-4)"); c.tiCard = r;
    c.ti = num_field_create(r, sTi, 1, cb_ti, nullptr); row_right(c.ti);
    r = row_card(c.eList, "Set to (minutes)", "Timer value to assign"); c.tmCard = r;
    c.tmin = num_field_create(r, sTMin, 5, cb_tmin, nullptr); row_right(c.tmin);
    r = row_card(c.eList, "Set to (seconds)", nullptr); c.tsCard = r;
    c.tsec = num_field_create(r, sTSec, 30, cb_tsec, nullptr); row_right(c.tsec);
    r = row_card(c.eList, "Volume at minimum", "Axis at its lowest position"); c.vminCard = r;
    c.vmin = num_field_create(r, sVMin, 0, cb_vmin, nullptr); row_right(c.vmin);
    r = row_card(c.eList, "Volume at maximum", "Axis at its highest position"); c.vmaxCard = r;
    c.vmax = num_field_create(r, sVMax, 30, cb_vmax, nullptr); row_right(c.vmax);
    r = row_card(c.eList, "Delete function", "Remove this row"); c.delCard = r;
    c.delBtn = pill_button(r, LV_SYMBOL_TRASH "  Delete", 132, BAD); row_right(c.delBtn); lv_obj_add_event_cb(c.delBtn, del_click, LV_EVENT_CLICKED, nullptr);
}

void sf_refresh() {
    if (!c.open) return;
    char t[64], h[64];
    if (c.sel < 0) {
        int n = 0;
        for (int i = 0; i < LINK_MAX_SF; i++) {
            const WireSF& f = c.m->sf[i]; bool used = f.type != SF_NONE; if (used) n++;
            vis(c.row[i], used);
            if (used) { set_text_if_changed(c.rowT[i], sf_trigger_text(f, t, sizeof t)); snprintf(h, sizeof h, LV_SYMBOL_RIGHT "  %s", sf_function_text(f, t, sizeof t)); set_text_if_changed(c.rowH[i], h); }
        }
        vis(c.emptyCard, n == 0); vis(c.addCard, n < LINK_MAX_SF);
        snprintf(t, sizeof t, "%d / %d", n, LINK_MAX_SF); set_text_if_changed(c.count, t);
        return;
    }
    const WireSF& f = c.m->sf[c.sel];
    bool isLs = f.trig_type == SRC_LOGIC;
    bool isCh = f.trig_type == SRC_CHANNEL, isPin = f.trig_type == SRC_PBTN || isLs, isVirt = f.trig_type == SRC_VIRT || isPin, isBtn = f.trig_type == SRC_BUTTON || isVirt, isAx = f.trig_type == SRC_AXIS, vol = f.type == SF_VOLUME;
    uint32_t sig = (f.type) | (f.trig_type << 8) | (isCh << 12) | ((uint32_t)(f.type == SF_ADJUST_GV ? f.timer_idx + 1 : 0) << 16);
    if (sig != c.sig) {                                                  // a láthatóság csak szerkezet-változáskor számolódik újra
        c.sig = sig;
        vis(c.trigCard, (!isCh && !isVirt) || (vol && isVirt)); vis(c.chCard, isCh); vis(c.virtCard, isVirt && !isPin); vis(c.pinCard, isPin && !isLs); vis(c.lsCard, isLs);
        vis(c.fbCard, isBtn && !vol); vis(c.flCard, (isAx || isCh) && !vol); vis(c.lvlCard, (isAx || isCh) && !vol);
        vis(c.ovChCard, f.type == SF_OVERRIDE); vis(c.ovPctCard, f.type == SF_OVERRIDE);
        vis(c.gvCard, f.type == SF_ADJUST_GV); vis(c.gvmCard, f.type == SF_ADJUST_GV);
        vis(c.sndCard, f.type == SF_PLAY_SOUND);
        vis(c.sayCard, f.type == SF_SAY_VALUE); vis(c.repCard, f.type == SF_SAY_VALUE);
        vis(c.gvvCard, f.type == SF_ADJUST_GV && f.timer_idx != 1); vis(c.gvsCard, f.type == SF_ADJUST_GV && f.timer_idx == 1);
        vis(c.tiCard, f.type == SF_TIMER_SET || f.type == SF_TIMER_RUN || f.type == SF_TIMER_START || f.type == SF_TIMER_STOP || f.type == SF_TIMER_RESET);
        vis(c.tmCard, f.type == SF_TIMER_SET); vis(c.tsCard, f.type == SF_TIMER_SET);
        vis(c.vminCard, vol); vis(c.vmaxCard, vol);
    }
    if (!choice_field_busy(c.src)) choice_field_set(c.src, src_idx(f.trig_type));
    home_virt_opts();
    pio_opts(nullptr);
    logic_ls_opts();
    if (isLs && !choice_field_busy(c.lsF)) choice_field_set(c.lsF, f.trig_index < LS_MAX ? f.trig_index : 0);
    if (isPin && !isLs && !choice_field_busy(c.pinF)) choice_field_set(c.pinF, pio_src_pos(false, f.trig_index));
    if (isVirt && !isPin && !choice_field_busy(c.virtF)) choice_field_set(c.virtF, f.trig_index < LINK_MAX_VIRT ? f.trig_index : 0);
    if (isAx) snprintf(t, sizeof t, "Axis %d", f.trig_index + 1); else if (isBtn) snprintf(t, sizeof t, "Button %d", f.trig_index + 1); else snprintf(t, sizeof t, "Not set - tap Learn");
    if (vol && isBtn) snprintf(t, sizeof t, "%s  -  Volume needs an axis!", isVirt ? "Virtual" : "Button");
    set_text_if_changed(c.trigHint, t);
    lv_obj_set_style_text_color(c.trigHint, col(vol && isBtn ? BAD : MUTED), 0);
    if (!num_field_busy(c.chF)) num_field_set(c.chF, f.trig_index + 1);
    if (!choice_field_busy(c.fb)) choice_field_set(c.fb, f.fire_active ? 0 : 1);
    if (!choice_field_busy(c.fl)) choice_field_set(c.fl, fires_above(f) ? 0 : 1);
    if (!num_field_busy(c.lvl)) { int p = isCh ? f.trig_threshold : axis_pct(f.trig_threshold); num_field_set(c.lvl, p); }
    if (!choice_field_busy(c.fn)) choice_field_set(c.fn, pick_index(f.type));
    if (!num_field_busy(c.ovCh)) num_field_set(c.ovCh, f.override_ch + 1);
    if (!num_field_busy(c.ovPct)) num_field_set(c.ovPct, f.override_pct);
    if (f.type == SF_ADJUST_GV) {
        if (!choice_field_busy(c.gvF)) choice_field_set(c.gvF, f.override_ch < GVAR_MAX ? f.override_ch : 0);
        if (!choice_field_busy(c.gvmF)) choice_field_set(c.gvmF, f.timer_idx <= 2 ? f.timer_idx : 0);
        if (!num_field_busy(c.gvvF)) num_field_set(c.gvvF, (int16_t)f.sound_track);
        src_field_set(c.gvsF, f.vol_min, f.vol_max);
    }
    if (!sound_field_busy(c.snd)) sound_field_set(c.snd, f.sound_track);
    if (f.type == SF_SAY_VALUE) {
        if (!choice_field_busy(c.sayF)) choice_field_set(c.sayF, say_pos(f.override_ch));
        if (!num_field_busy(c.repF)) num_field_set(c.repF, f.timer_set_s);
    }
    if (!num_field_busy(c.ti)) num_field_set(c.ti, f.timer_idx + 1);
    if (!num_field_busy(c.tmin)) num_field_set(c.tmin, f.timer_set_s / 60);
    if (!num_field_busy(c.tsec)) num_field_set(c.tsec, f.timer_set_s % 60);
    if (!num_field_busy(c.vmin)) num_field_set(c.vmin, f.vol_min);
    if (!num_field_busy(c.vmax)) num_field_set(c.vmax, f.vol_max);
}

void sf_open() { c.open = true; vis(c.page, true); show_list(); }
void sf_close() { if (!c.open) return; c.open = false; c.sel = -1; vis(c.page, false); }
bool sf_is_open() { return c.open; }

lv_obj_t* sf_page() { return c.page; }
lv_obj_t* sf_dbg_back() { return c.back; }
lv_obj_t* sf_dbg_add() { return c.addBtn; }
lv_obj_t* sf_dbg_row(int slot) { return c.row[slot]; }
lv_obj_t* sf_dbg_learn() { return c.learnBtn; }
lv_obj_t* sf_dbg_delete() { return c.delBtn; }
bool      sf_dbg_in_edit() { return c.sel >= 0; }
int       sf_dbg_selected() { return c.sel; }

} // namespace ui
