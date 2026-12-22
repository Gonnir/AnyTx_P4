#include "ui.h"
#include "theme.h"
#include "fx.h"
#include "widgets.h"
#include "curve.h"
#include "mixsrc.h"
#include "cal.h"
#include "wizard.h"
#include "timers.h"
#include "sf.h"
#include "sound.h"
#include "telem.h"
#include "logic.h"
#include "findmodel.h"
#include "mixes.h"
#include "gpslog.h"
#include "profiles.h"
#include "elrs.h"
#include "output.h"
#include "wireless.h"
#include "diag.h"
#include "learn.h"
#include "nav.h"
#include "home.h"
#include "pio.h"
#include "../app/battery.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <initializer_list>

namespace ui {

// ═══════════════════════════════════════════════════════════════════════════════
//  Elrendezés (480×800, álló – Guition JC4880P443):
//    állapotsor 56 | tartalom 668 | fülsáv 76 (Home · Channels · Model · System)
//  A magas kijelzőn nincs szükség lapozásra: a Home egyetlen képernyőn mutatja a botokat, az
//  időzítőt, a teljes link-statisztikát és a CH5-12 csatornákat; a Channels mind a 16 csatornát.
//  A régi egyetlen hosszú Settings-lista két fülre vált: Model (a modellhez/profilhoz tartozó
//  beállítások) és System (rádiókapcsolat, bemenet, biztonság, hang, kijelző, eszköz).
// ═══════════════════════════════════════════════════════════════════════════════
constexpr int SW = SCR_W, SH = SCR_H;

static const char* const MODE_OPTS[]  = { "USB controller", "SBUS input", "PPM input", "ELRS repeater", "Pot/Btn UART" };
static const char* const PORT_OPTS[]  = { "Port 1", "Port 2" };
static const char* const RAW_OPTS[]   = { "Auto", "Always raw" };
static const char* const LOSS_OPTS[]  = { "Hold channels", "Cut TX" };
static const char* const FS_OPTS[]    = { "Hold last", "Fixed value" };

struct Chans { lv_obj_t *page; lv_obj_t *row[16], *bar[16], *val[16], *name[16], *hint[16]; };
struct Edit  {
    lv_obj_t *page, *title, *bar, *val, *back, *list;
    lv_obj_t *tLearn[2], *tClear[2], *tVirt[2], *capBtn, *clrBtn;
    lv_obj_t *srcRow[3], *expoRow, *trimHint, *fsHint, *trimStepRow, *trimSndRow, *fsValRow, *trimOpen, *fsOpen;
    lv_obj_t *svHint, *svOpen, *svMin, *svMax, *svSub, *svUp, *svDn;                    // szervó: végkitérés, subtrim, lassítás
    lv_obj_t *rateHint, *rateOpen;                                                       // Rates almenü: súly, expo, görbe, dual rate
    lv_obj_t *base, *srcHint[3], *weight, *expo, *trim, *trimStep, *trimZero, *trimUpHint, *trimDnHint, *trimSnd, *fsMode, *fsVal, *curveBtn, *curveHint;
    lv_obj_t *drSw, *drHint, *drWRow, *drW, *drExpoRow, *drExpo, *drCurveRow, *drCurveBtn, *drCurveHint;   // dual rate (második rate-készlet)
    int ch = 0;
};
struct Sub { lv_obj_t *page = nullptr, *list = nullptr, *title = nullptr, *back = nullptr, *ret = nullptr; };   // almenü: saját oldal, vissza gombbal
struct Sett {
    lv_obj_t *themeSel, *fx, *wifiRow, *wifiBtn, *wifiHint, *dispOpen, *dispHint, *batOpen, *batHint, *batNow, *batCells, *batWarn, *batCrit, *batCal, *bright, *dimMin, *dimLvl, *dimLvlRow, *logOpen, *logHint, *logMode, *logLs, *logLsRow, *logPer, *logNow, *findBtn, *findHint;
    lv_obj_t *modelOpen, *modelSetHint, *sndHint;
    lv_obj_t *safetyRow, *usbRow, *safetyHint, *safetyOpen, *usbOpen, *deviceOpen, *thrChRow, *inactMinRow, *volRow, *storeHint, *modelHint;
    lv_obj_t *page, *pageModel, *pageSys, *homeBtn, *pioBtn, *pioUse, *profOut, *mode, *outBtn, *modelId, *padPort, *rawHid, *diagBtn, *stall, *restartBtn, *safeBtn, *resetBtn, *loss, *grace, *thr, *thrCh, *inact, *inactMin, *calBtn, *wizBtn, *capBtn, *tmBtn, *sfBtn, *lsBtn, *mxBtn, *telBtn, *sndBtn, *profBtn, *elrsBtn;
};
struct Shell {
    Model* m = nullptr; LinkClient* link = nullptr;
    lv_obj_t *scr, *content, *tabbar, *tabBtn[TAB_COUNT], *tabInd[TAB_COUNT], *tabIcon[TAB_COUNT], *tabTxt[TAB_COUNT];
    lv_obj_t *pill, *pillDot, *pillTxt, *prof, *lqBars[4], *lqTxt, *saveBtn, *overlay, *ovTxt, *ovSub, *ovSpin, *batLbl = nullptr;
    bool batHave = false; uint32_t batMv = 0; uint8_t batLevel = 0, batShownLevel = 255; uint32_t batToastMs = 0; int batShownPct = -1; bool lqHidden = false;
    int tab = TAB_HOME; bool inEdit = false, inCurve = false, inSrc = false, inCal = false, inTimers = false, inSf = false, inSound = false, inTelem = false, inLogic = false, inMixes = false, inFind = false, inProfiles = false, inElrs = false, inOutput = false, inDiag = false, inWireless = false, inWizard = false, inHomeCfg = false, inPio = false; uint32_t seenRev = 0xFFFFFFFF;
    int pillState = -1; bool saveShown = false;
    Chans chans; Edit edit; Sett sett;
    Sub subRate, subTrim, subFs, subServo, subModel, subSafety, subUsb, subDevice, subDisplay, subBattery, subLog; Sub* subOpen = nullptr;
    PanelPrefs* prefs = nullptr; void (*prefsChanged)() = nullptr;
    WifiCtl* wifi = nullptr; uint32_t wifiHintMs = 0; void (*restartFn)() = nullptr;
    char storage[64] = "";
} g;

// ─── segédek ──────────────────────────────────────────────────────────────────
static void fmt_pct(char* b, size_t n, int v) { snprintf(b, n, "%+d", v); }
static bool is_settings_tab(int t) { return t == TAB_MODEL || t == TAB_SYSTEM; }

// ═══ HOME ════════════════════════════════════════════════════════════════════
// Az oldalak és a widgetek: ui/home.cpp; a szerkesztő a Model > Home screen alatt (profilonként mentődik).
static void open_homecfg();

// ═══ CHANNELS ════════════════════════════════════════════════════════════════
static void row_click(lv_event_t* e) { open_channel((int)(intptr_t)lv_event_get_user_data(e)); }

static constexpr int CH_ROW_H = 74, CH_ROW_PITCH = 82;
static void build_channels(lv_obj_t* parent) {
    Chans& c = g.chans;
    c.page = make_plain(parent, 0, 0, SW, CONTENT_H);
    // mind a 16 csatorna egy képernyőn: 2 oszlop × 8 sor, nagy érintési felület
    for (int i = 0; i < 16; i++) {
        int col_ = i / 8, r = i % 8;
        lv_obj_t* row = make_card(c.page, 8 + col_ * 236, 6 + r * CH_ROW_PITCH, 228, CH_ROW_H, 14); c.row[i] = row;
        make_pressable(row, SEL);
        char n[8]; snprintf(n, sizeof n, "CH%d", i + 1);
        c.name[i] = make_label(row, n, F16, MUTED); lv_obj_align(c.name[i], LV_ALIGN_TOP_LEFT, 12, 6);
        c.val[i] = make_label(row, "+0", F20, TEXT); lv_obj_set_width(c.val[i], 70); lv_obj_set_style_text_align(c.val[i], LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_align(c.val[i], LV_ALIGN_TOP_RIGHT, -12, 5);
        c.hint[i] = make_label(row, "", F12, DIM); lv_obj_set_pos(c.hint[i], 12, 30); lv_obj_set_width(c.hint[i], 200); lv_label_set_long_mode(c.hint[i], LV_LABEL_LONG_DOT);
        c.bar[i] = make_bar(row, 204, 10, true, BAR2, BAR, -100, 100); lv_obj_align(c.bar[i], LV_ALIGN_BOTTOM_MID, 0, -8);
        lv_obj_remove_flag(c.bar[i], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(row, row_click, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    }
}
static void refresh_channels() {                    // a források összefoglalója (konfiguráció-változáskor)
    const Model& m = *g.m; char t[64];
    for (int i = 0; i < 16; i++) {
        const WireChannel& c = m.ch[i]; int n = 0; t[0] = 0;
        for (int k = 0; k < LINK_MAX_MIX_SRC; k++) if (c.src[k].type != SRC_NONE) {
            char s[24]; src_label(c.src[k], s, sizeof s); n += snprintf(t + n, sizeof t - n, "%s%s", n ? " + " : "", s);
            if (n >= (int)sizeof t - 1) break;
        }
        if (!t[0]) snprintf(t, sizeof t, "No source");
        if (c.dr_on) { size_t l = strlen(t); if (l > sizeof t - 8) l = sizeof t - 8; snprintf(t + l, sizeof t - l, "  -  DR"); }
        if (int nm = mixl_count_to(*g.m, i)) { size_t l = strlen(t); if (l > sizeof t - 10) l = sizeof t - 10; snprintf(t + l, sizeof t - l, "  -  +%d mix", nm); }
        set_text_if_changed(g.chans.hint[i], t);
    }
}
static void update_channels() {
    const Model& m = *g.m; char b[12];
    for (int i = 0; i < 16; i++) {
        int p = m.chPercent(i); bool ov = m.have_slow && (m.slow.override_mask >> i) & 1;
        bool r2 = m.have_fast && (m.fast.dr_active >> i) & 1;                   // dual rate: a második rate él
        lv_bar_set_value(g.chans.bar[i], p, LV_ANIM_OFF);
        fmt_pct(b, sizeof b, p); set_text_if_changed(g.chans.val[i], b);
        lv_obj_set_style_text_color(g.chans.val[i], col(ov ? VIO : TEXT), 0);
        lv_obj_set_style_text_color(g.chans.name[i], col(ov ? VIO : (r2 ? ACC : MUTED)), 0);
        char nm[12]; snprintf(nm, sizeof nm, r2 ? "CH%d  R2" : "CH%d", i + 1); set_text_if_changed(g.chans.name[i], nm);
    }
}

// ═══ CHANNEL EDIT ════════════════════════════════════════════════════════════
static const char* const BASE_OPTS[] = { "Low", "Middle", "High" };
static void open_curve(int rate = 0);
static void curve_back();
static void open_src(int slot);
static void src_back();
static void refresh_edit_fwd();
static void edit_set(void (*mut)(WireChannel&, int32_t), int32_t v) {
    WireChannel c = g.m->ch[g.edit.ch]; mut(c, v); g.link->setChannel((uint8_t)g.edit.ch, c);
}
static void cb_base(int i, void*)        { edit_set([](WireChannel& c, int32_t x) { c.base = (uint8_t)x; }, i); }
static void cb_weight(int32_t v, void*)  { edit_set([](WireChannel& c, int32_t x) { c.weight = (int8_t)x; }, v); }
static void cb_expo(int32_t v, void*)    { edit_set([](WireChannel& c, int32_t x) { c.expo = (int8_t)x; }, v); }
static void cb_trim(int32_t v, void*)    { edit_set([](WireChannel& c, int32_t x) { c.trim = (int8_t)x; }, v); }
static void cb_tstep(int32_t v, void*)   { edit_set([](WireChannel& c, int32_t x) { c.trim_step = (uint8_t)x; }, v); }
static void cb_fsmode(int i, void*)      { edit_set([](WireChannel& c, int32_t x) { c.fs_mode = (uint8_t)x; }, i); }
static void cb_fsval(int32_t v, void*)   { edit_set([](WireChannel& c, int32_t x) { c.fs_value = (int8_t)x; }, v); }
// szervó: végkitérés, subtrim (tized %), lassítás (tized mp)
static void cb_svmin(int32_t v, void*)   { edit_set([](WireChannel& c, int32_t x) { c.lim_min = (int8_t)x; }, v); }
static void cb_svmax(int32_t v, void*)   { edit_set([](WireChannel& c, int32_t x) { c.lim_max = (int8_t)x; }, v); }
static void cb_svsub(int32_t v, void*)   { edit_set([](WireChannel& c, int32_t x) { c.subtrim = (int16_t)x; }, v); }
static void cb_svup(int32_t v, void*)    { edit_set([](WireChannel& c, int32_t x) { c.slow_up = (uint8_t)x; }, v); }
static void cb_svdn(int32_t v, void*)    { edit_set([](WireChannel& c, int32_t x) { c.slow_dn = (uint8_t)x; }, v); }
// dual rate: a második rate-készlet (a Dual rate special function kapcsolja)
static void cb_dr_on(bool on, void*)     { edit_set([](WireChannel& c, int32_t x) { c.dr_on = (uint8_t)x; }, on ? 1 : 0); }
static void cb_dr_w(int32_t v, void*)    { edit_set([](WireChannel& c, int32_t x) { c.dr_weight = (int8_t)x; }, v); }
static void cb_dr_expo(int32_t v, void*) { edit_set([](WireChannel& c, int32_t x) { c.dr_expo = (int8_t)x; }, v); }

// trim-gombok hozzárendelése (Learn) és törlése
static void trim_learned(bool ok, const TeachResult& r, void* user) {
    if (!ok) return;
    if (user == nullptr) edit_set([](WireChannel& c, int32_t x) { c.trim_up = (uint8_t)x; }, r.index);
    else                 edit_set([](WireChannel& c, int32_t x) { c.trim_dn = (uint8_t)x; }, r.index);
}
static void trim_learn_click(lv_event_t* e) {
    bool dn = lv_event_get_user_data(e) != nullptr;
    char t[48]; snprintf(t, sizeof t, "Learn  -  CH%d trim %s button", g.edit.ch + 1, dn ? "down" : "up");
    learn_start(t, TEACH_BUTTON_ONLY, trim_learned, dn ? (void*)1 : nullptr);
}
// trim-gombnak a kijelző egyik virtuális gombja (Virt 1-8)
static void trim_virt_click(lv_event_t* e) {
    bool dn = lv_event_get_user_data(e) != nullptr; uint8_t cur = dn ? g.m->ch[g.edit.ch].trim_dn : g.m->ch[g.edit.ch].trim_up;
    // a lista: Virt 1-16, utána a panelre kötött gombok (IO28 ... IO52)
    static const char* opts[LINK_MAX_VIRT + LINK_PANEL_PINS]; static char pl[LINK_PANEL_PINS][24];
    const char* const* vo = home_virt_opts(); for (int i = 0; i < LINK_MAX_VIRT; i++) opts[i] = vo[i];
    for (int i = 0; i < LINK_PANEL_PINS; i++) { snprintf(pl[i], sizeof pl[i], "Panel %s", pio_pin_name(i)); opts[LINK_MAX_VIRT + i] = pl[i]; }
    int sel = (cur >= LINK_TRIM_VIRT0 && cur < LINK_TRIM_VIRT0 + LINK_MAX_VIRT) ? cur - LINK_TRIM_VIRT0
            : (cur >= LINK_TRIM_PANEL0 && cur < LINK_TRIM_PANEL0 + LINK_PANEL_PINS) ? LINK_MAX_VIRT + cur - LINK_TRIM_PANEL0 : 0;
    choice_sheet_open(dn ? "Trim down: screen / panel button" : "Trim up: screen / panel button", opts, LINK_MAX_VIRT + LINK_PANEL_PINS, sel, [](int i, void* u) {
        int code = i < LINK_MAX_VIRT ? LINK_TRIM_VIRT0 + i : LINK_TRIM_PANEL0 + (i - LINK_MAX_VIRT);
        if (u) edit_set([](WireChannel& c, int32_t x) { c.trim_dn = (uint8_t)x; }, code);
        else   edit_set([](WireChannel& c, int32_t x) { c.trim_up = (uint8_t)x; }, code);
    }, dn ? (void*)1 : nullptr);
}
static void trim_clear_click(lv_event_t* e) {
    if (lv_event_get_user_data(e) != nullptr) edit_set([](WireChannel& c, int32_t) { c.trim_dn = LINK_TRIM_BTN_NONE; }, 0);
    else                                      edit_set([](WireChannel& c, int32_t) { c.trim_up = LINK_TRIM_BTN_NONE; }, 0);
}
static void trim_sound_cb(bool on, void*) {
    WireProfileMeta pm = g.m->prof; uint16_t bit = (uint16_t)(1u << g.edit.ch);
    if (on) pm.trim_sound_off &= (uint16_t)~bit; else pm.trim_sound_off |= bit;
    g.link->setProfileMeta(pm);
}
// A jelenlegi kimenetet failsafe-értékként rögzíti (mint az eredeti captureFailsafe): fs_value = a kimenet %-ban, mód = Fixed value.
// A panel végzi, így a cache azonnal helyes, és nincs szükség külön RP-oldali parancsra.
static void capture_failsafe(int from, int to) {
    for (int i = from; i < to; i++) {
        int pct = ((int)g.m->fast.ch[i] - 172) * 200 / (1811 - 172) - 100; if (pct < -100) pct = -100; if (pct > 100) pct = 100;
        WireChannel c = g.m->ch[i]; c.fs_value = (int8_t)pct; c.fs_mode = 1; g.link->setChannel((uint8_t)i, c);
    }
}
static void capture_click(lv_event_t*) { capture_failsafe(g.edit.ch, g.edit.ch + 1); toast(LV_SYMBOL_OK "  Failsafe value captured", OK); }

static WireChannel default_channel() {
    WireChannel c{}; c.base = TGT_MID; c.weight = 100; c.curve[0] = -100; c.curve[1] = -50; c.curve[3] = 50; c.curve[4] = 100;
    c.dr_weight = 100; c.dr_curve[0] = -100; c.dr_curve[1] = -50; c.dr_curve[3] = 50; c.dr_curve[4] = 100;   // dual rate: ki, alapértékek
    c.lim_min = -100; c.lim_max = 100;                                     // szervó: teljes út, subtrim és lassítás nélkül
    c.trim_up = c.trim_dn = LINK_TRIM_BTN_NONE; c.trim_step = 1;
    for (int i = 0; i < LINK_MAX_MIX_SRC; i++) { c.src[i].weight = 100; c.src[i].target = TGT_HIGH; }
    return c;
}
static void clear_channel_done(bool ok, void*) {
    if (!ok) return; g.link->setChannel((uint8_t)g.edit.ch, default_channel());
    WireProfileMeta pm = g.m->prof; pm.trim_sound_off &= (uint16_t)~(1u << g.edit.ch); g.link->setProfileMeta(pm);
    toast("Channel cleared", WARN);
}
static void clear_channel_click(lv_event_t*) {
    char t[40], m[120]; snprintf(t, sizeof t, "Clear channel %d?", g.edit.ch + 1);
    snprintf(m, sizeof m, "Sources, curve, trim and failsafe of this channel return to their defaults.");
    dialog_confirm(t, m, "Hold to clear", BAD, true, clear_channel_done, nullptr);
}

static lv_obj_t* edit_front() { return g.subOpen && g.subOpen->ret == g.edit.page ? g.subOpen->page : g.edit.page; }   // a csatorna látható oldala
static void curve_back() {                       // görbeszerkesztő -> ahonnan nyílt (Rates almenü)
    g.inCurve = false; refresh_edit_fwd();
    lv_obj_t* p = edit_front(); lv_obj_remove_flag(p, LV_OBJ_FLAG_HIDDEN); fx_reveal(p, FX_BACK);
}
static void open_curve(int rate) {
    g.inCurve = true; lv_obj_add_flag(edit_front(), LV_OBJ_FLAG_HIDDEN);
    curve_open(g.edit.ch, rate);
}
static void src_back() {                         // forrás-szerkesztő -> csatornaszerkesztő
    g.inSrc = false; refresh_edit_fwd();
    lv_obj_remove_flag(g.edit.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.edit.page, FX_BACK);
}
static void open_src(int slot) {
    g.inSrc = true; lv_obj_add_flag(g.edit.page, LV_OBJ_FLAG_HIDDEN);
    mixsrc_open(g.edit.ch, slot);
}
static void back_click(lv_event_t*) { g.inEdit = false; lv_obj_add_flag(g.edit.page, LV_OBJ_FLAG_HIDDEN); lv_obj_remove_flag(g.chans.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.chans.page, FX_BACK); }

static void trim_btn_text(char* b, size_t n, uint8_t v) {
    if (v == LINK_TRIM_BTN_NONE) snprintf(b, n, "Not assigned");
    else if (v >= LINK_TRIM_VIRT0 && v < LINK_TRIM_VIRT0 + LINK_MAX_VIRT) virt_label(v - LINK_TRIM_VIRT0, b, n);
    else if (v >= LINK_TRIM_PANEL0 && v < LINK_TRIM_PANEL0 + LINK_PANEL_PINS) pio_src_label(v - LINK_TRIM_PANEL0, false, b, n);
    else snprintf(b, n, "Button %d", v + 1);
}

static void vis(lv_obj_t* o, bool show) { if (show) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }
static void refresh_edit() {
    Edit& e = g.edit; const WireChannel& c = g.m->ch[e.ch];
    char t[96]; snprintf(t, sizeof t, "Channel %d", e.ch + 1); set_title(e.title, t);
    snprintf(t, sizeof t, "Channel %d  -  Trim", e.ch + 1); set_title(g.subTrim.title, t);
    snprintf(t, sizeof t, "Channel %d  -  Failsafe", e.ch + 1); set_title(g.subFs.title, t);
    snprintf(t, sizeof t, "Channel %d  -  Servo", e.ch + 1); set_title(g.subServo.title, t);
    snprintf(t, sizeof t, "Channel %d  -  Rates", e.ch + 1); set_title(g.subRate.title, t);
    if (!choice_field_busy(e.base)) choice_field_set(e.base, c.base > 2 ? 1 : c.base);
    for (int i = 0; i < 3; i++) {
        src_summary(c.src[i], t, sizeof t); set_text_if_changed(e.srcHint[i], t);
        vis(e.srcRow[i], i == 0 || c.src[i].type != SRC_NONE || c.src[i - 1].type != SRC_NONE);        // csak a használt és a következő szabad forrás
    }
    if (!num_field_busy(e.weight))   num_field_set(e.weight, c.weight);
    if (!num_field_busy(e.expo))     num_field_set(e.expo, c.expo);
    vis(e.expoRow, !c.curve_on);                                                                         // saját görbénél az expo nem számít
    if (!num_field_busy(e.trim))     num_field_set(e.trim, c.trim);
    if (!num_field_busy(e.trimStep)) num_field_set(e.trimStep, c.trim_step);
    trim_btn_text(t, sizeof t, c.trim_up); set_text_if_changed(e.trimUpHint, t);
    trim_btn_text(t, sizeof t, c.trim_dn); set_text_if_changed(e.trimDnHint, t);
    bool anyTrimBtn = c.trim_up != LINK_TRIM_BTN_NONE || c.trim_dn != LINK_TRIM_BTN_NONE;
    vis(e.trimStepRow, anyTrimBtn); vis(e.trimSndRow, anyTrimBtn);                                       // gomb nélkül nincs lépésköz / hang
    switch_set(e.trimSnd, !((g.m->prof.trim_sound_off >> e.ch) & 1u));
    { char sg[40]; snprintf(sg, sizeof sg, "%+d%%", c.trim);
      snprintf(t, sizeof t, "Offset %s  -  %s", sg, anyTrimBtn ? (c.trim_up != LINK_TRIM_BTN_NONE && c.trim_dn != LINK_TRIM_BTN_NONE ? "up + down buttons" : c.trim_up != LINK_TRIM_BTN_NONE ? "up button only" : "down button only") : "no buttons");
      set_text_if_changed(e.trimHint, t); }
    if (!num_field_busy(e.fsVal))    num_field_set(e.fsVal, c.fs_value);
    if (!choice_field_busy(e.fsMode)) choice_field_set(e.fsMode, c.fs_mode > 1 ? 0 : c.fs_mode);
    vis(e.fsValRow, c.fs_mode == 1);                                                                      // az érték csak fix értéknél számít
    if (c.fs_mode == 1) snprintf(t, sizeof t, "Fixed value %+d%%", c.fs_value); else snprintf(t, sizeof t, "Hold last values");
    set_text_if_changed(e.fsHint, t);
    // szervó: összegzés a sorban, mezők az aloldalon
    if (!num_field_busy(e.svMin)) num_field_set(e.svMin, c.lim_min);
    if (!num_field_busy(e.svMax)) num_field_set(e.svMax, c.lim_max);
    if (!num_field_busy(e.svSub)) num_field_set(e.svSub, c.subtrim);
    if (!num_field_busy(e.svUp))  num_field_set(e.svUp, c.slow_up);
    if (!num_field_busy(e.svDn))  num_field_set(e.svDn, c.slow_dn);
    {   int k = snprintf(t, sizeof t, "%d / %+d%%", c.lim_min, c.lim_max);
        if (c.subtrim) k += snprintf(t + k, sizeof t - k, ", subtrim %+.1f", c.subtrim / 10.0);
        if (c.slow_up || c.slow_dn) k += snprintf(t + k, sizeof t - k, ", slow %.1f/%.1f s", c.slow_up / 10.0, c.slow_dn / 10.0);
        if (c.lim_min == -100 && c.lim_max == 100 && !c.subtrim && !c.slow_up && !c.slow_dn) snprintf(t, sizeof t, "Full travel, no subtrim");
        set_text_if_changed(e.svHint, t); }
    set_text_if_changed(e.curveHint, c.curve_on ? "Active: custom 5-point shape" : "Off: expo setting is used");
    // dual rate: a második rate sorai csak bekapcsolva látszanak
    switch_set(e.drSw, c.dr_on != 0);
    vis(e.drWRow, c.dr_on); vis(e.drExpoRow, c.dr_on && !c.dr_curve_on); vis(e.drCurveRow, c.dr_on);
    if (!num_field_busy(e.drW))    num_field_set(e.drW, c.dr_weight);
    if (!num_field_busy(e.drExpo)) num_field_set(e.drExpo, c.dr_expo);
    set_text_if_changed(e.drCurveHint, c.dr_curve_on ? "Active: custom 5-point shape" : "Off: rate 2 expo is used");
    bool sw = false;                                                    // kapcsolja-e valamelyik Dual rate függvény
    for (int i = 0; i < LINK_MAX_SF; i++) if (g.m->sf[i].type == SF_DUAL_RATE && (g.m->sf[i].override_ch == e.ch || g.m->sf[i].override_ch == LINK_DR_ALL)) sw = true;
    set_text_if_changed(e.drHint, !c.dr_on ? "Second weight / expo / curve on a switch" :
                                  sw ? "Switched by a Dual rate function" : "Add a Dual rate special function");
    lv_obj_set_style_text_color(e.drHint, col(c.dr_on && !sw ? WARN : MUTED), 0);
    {   int k = snprintf(t, sizeof t, "%d%%", c.weight);
        if (c.curve_on) k += snprintf(t + k, sizeof t - k, ", curve"); else if (c.expo) k += snprintf(t + k, sizeof t - k, ", expo %d%%", c.expo);
        if (c.dr_on) snprintf(t + k, sizeof t - k, "  -  dual rate %d%%%s", c.dr_weight, sw ? "" : " (no switch)");
        set_text_if_changed(e.rateHint, t);
        lv_obj_set_style_text_color(e.rateHint, col(c.dr_on && !sw ? WARN : MUTED), 0); }
}

static void refresh_edit_fwd() { refresh_edit(); }

static void src_click(lv_event_t* e) { open_src((int)(intptr_t)lv_event_get_user_data(e)); }

// ═══ ALMENÜK ═════════════════════════════════════════════════════════════════
static void refresh_edit();
static void refresh_settings();
static void sub_close_all() { if (g.subOpen) { lv_obj_add_flag(g.subOpen->page, LV_OBJ_FLAG_HIDDEN); g.subOpen = nullptr; } }
static void sub_back_click(lv_event_t* e) {
    Sub* sb = (Sub*)lv_event_get_user_data(e);
    lv_obj_add_flag(sb->page, LV_OBJ_FLAG_HIDDEN); g.subOpen = nullptr;
    if (sb->ret == g.edit.page) refresh_edit(); else refresh_settings();
    lv_obj_remove_flag(sb->ret, LV_OBJ_FLAG_HIDDEN); fx_reveal(sb->ret, FX_BACK);
}
static void sub_open(Sub& sb) {
    lv_obj_add_flag(sb.ret, LV_OBJ_FLAG_HIDDEN); lv_obj_remove_flag(sb.page, LV_OBJ_FLAG_HIDDEN); g.subOpen = &sb;
    lv_obj_scroll_to_y(sb.list, 0, LV_ANIM_OFF); fx_reveal(sb.page, FX_FWD);
}
static void sub_open_click(lv_event_t* e) { sub_open(*(Sub*)lv_event_get_user_data(e)); }
static void build_sub(Sub& sb, lv_obj_t* parent, const char* title, lv_obj_t* ret) {
    sb.ret = ret; sb.page = make_plain(parent, 0, 0, SW, CONTENT_H); lv_obj_add_flag(sb.page, LV_OBJ_FLAG_HIDDEN);
    sb.back = back_button(sb.page); lv_obj_add_event_cb(sb.back, sub_back_click, LV_EVENT_CLICKED, &sb);
    sb.title = make_title(sb.page, title, F20, TEXT); lv_obj_set_pos(sb.title, 128, 12);
    sb.list = make_list(sb.page, 50, CONTENT_H - 50);
}
// Almenübe vezető sor: cím, élő összegzés, nyíl
static lv_obj_t* sub_row(lv_obj_t* list, const char* title, const char* hint, Sub& target, lv_obj_t** hintOut, lv_obj_t** openBtn) {
    lv_obj_t* r = row_card(list, title, hint, hintOut); lv_obj_set_style_bg_color(r, col(SUBROW), 0);
    lv_obj_t* b = pill_button(r, "Open  " LV_SYMBOL_RIGHT, 112, ACC); row_right(b); make_pressable(r, SEL);
    lv_obj_add_event_cb(r, sub_open_click, LV_EVENT_CLICKED, &target); lv_obj_add_event_cb(b, sub_open_click, LV_EVENT_CLICKED, &target);
    if (openBtn) *openBtn = b;
    return r;
}

static void build_edit(lv_obj_t* parent) {
    Edit& e = g.edit;
    e.page = make_plain(parent, 0, 0, SW, CONTENT_H); lv_obj_add_flag(e.page, LV_OBJ_FLAG_HIDDEN);
    e.back = back_button(e.page);
    lv_obj_add_event_cb(e.back, back_click, LV_EVENT_CLICKED, nullptr);
    e.title = make_title(e.page, "Channel 1", F20, TEXT); lv_obj_set_pos(e.title, 128, 12);
    e.bar = make_bar(e.page, 130, 10, true, BAR2, BAR, -100, 100); lv_obj_set_pos(e.bar, 276, 19);
    e.val = make_label(e.page, "+0", F16, TEXT); lv_obj_set_width(e.val, 52); lv_obj_set_style_text_align(e.val, LV_TEXT_ALIGN_RIGHT, 0); lv_obj_set_pos(e.val, 414, 14);

    e.list = make_list(e.page, 50, CONTENT_H - 50);
    auto add = [&](const char* title, const char* hint) { return row_card(e.list, title, hint); };
    lv_obj_t* r;
    static const NumSpec sW   = { -125, 125, 1, 0, "%", "Weight" };
    static const NumSpec sE   = { -100, 100, 1, 0, "%", "Expo" };
    static const NumSpec sT   = { -100, 100, 1, 0, "%", "Trim" };
    static const NumSpec sTS  = { 1, 25, 1, 0, "", "Trim step" };
    static const NumSpec sFV  = { -100, 100, 1, 0, "%", "Failsafe value" };
    build_sub(g.subRate, parent, "Rates", e.page);
    build_sub(g.subTrim, parent, "Trim", e.page);
    build_sub(g.subFs, parent, "Failsafe", e.page);
    build_sub(g.subServo, parent, "Servo", e.page);

    // ── bemenetek (mix) ──
    r = add("Rest position", "Output with nothing active"); e.base = choice_field_create(r, "Rest position", BASE_OPTS, 3, 1, cb_base, nullptr); row_right(e.base);
    for (int i = 0; i < LINK_MAX_MIX_SRC; i++) {
        char t[16]; snprintf(t, sizeof t, "Source %d", i + 1);
        r = row_card(e.list, t, "", &e.srcHint[i]); lv_obj_set_width(e.srcHint[i], 290); e.srcRow[i] = r;
        lv_obj_t* b = pill_button(r, "Edit  " LV_SYMBOL_RIGHT, 112, ACC); row_right(b);
        make_pressable(r, SEL);
        lv_obj_add_event_cb(r, src_click, LV_EVENT_CLICKED, (void*)(intptr_t)i);
        lv_obj_add_event_cb(b, src_click, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    }
    // ── kimenet: súly, expo, görbe, dual rate a Rates almenüben ──
    sub_row(e.list, "Rates", "", g.subRate, &e.rateHint, &e.rateOpen);
    lv_obj_set_width(e.rateHint, 290); lv_label_set_long_mode(e.rateHint, LV_LABEL_LONG_DOT);
    lv_obj_t* const mainList = e.list; e.list = g.subRate.list;              // az add() / row_card(e.list) innentől az almenübe ír
    r = add("Weight", "Negative = reversed");  e.weight = num_field_create(r, sW, 100, cb_weight, nullptr);  row_right(e.weight);
    r = add("Expo", "Softens the centre of the stick"); e.expoRow = r; e.expo = num_field_create(r, sE, 0, cb_expo, nullptr); row_right(e.expo);
    r = row_card(e.list, "Response curve", "", &e.curveHint);
    e.curveBtn = pill_button(r, "Edit  " LV_SYMBOL_RIGHT, 112, ACC); row_right(e.curveBtn);
    lv_obj_add_event_cb(e.curveBtn, [](lv_event_t*) { open_curve(0); }, LV_EVENT_CLICKED, nullptr);
    // ── dual rate ──
    static const NumSpec sW2 = { -125, 125, 1, 0, "%", "Rate 2 weight" };
    static const NumSpec sE2 = { -100, 100, 1, 0, "%", "Rate 2 expo" };
    r = row_card(e.list, "Dual rate", "", &e.drHint); lv_obj_set_width(e.drHint, 330); lv_label_set_long_mode(e.drHint, LV_LABEL_LONG_DOT);
    e.drSw = switch_create(r, false, cb_dr_on, nullptr); row_right(e.drSw);
    r = add("Rate 2 weight", "Travel while rate 2 is on"); e.drWRow = r; e.drW = num_field_create(r, sW2, 100, cb_dr_w, nullptr); row_right(e.drW);
    r = add("Rate 2 expo", "Used while rate 2 is on"); e.drExpoRow = r; e.drExpo = num_field_create(r, sE2, 0, cb_dr_expo, nullptr); row_right(e.drExpo);
    r = row_card(e.list, "Rate 2 curve", "", &e.drCurveHint); e.drCurveRow = r;
    e.drCurveBtn = pill_button(r, "Edit  " LV_SYMBOL_RIGHT, 112, ACC); row_right(e.drCurveBtn);
    lv_obj_add_event_cb(e.drCurveBtn, [](lv_event_t*) { open_curve(1); }, LV_EVENT_CLICKED, nullptr);
    for (lv_obj_t* o : { e.drWRow, e.drExpoRow, e.drCurveRow }) lv_obj_set_style_bg_color(o, col(SUBROW), 0);   // a Dual rate sor alá tartoznak
    e.list = mainList;
    sub_row(e.list, "Trim", "", g.subTrim, &e.trimHint, &e.trimOpen);
    sub_row(e.list, "Failsafe", "", g.subFs, &e.fsHint, &e.fsOpen);
    sub_row(e.list, "Servo", "", g.subServo, &e.svHint, &e.svOpen);
    lv_obj_set_width(e.svHint, 290); lv_label_set_long_mode(e.svHint, LV_LABEL_LONG_DOT);
    r = add("Clear channel", "Reset sources, curve, trim and failsafe");
    { lv_obj_t* b = pill_button(r, LV_SYMBOL_TRASH "  Clear", 132, BAD); row_right(b); lv_obj_add_event_cb(b, clear_channel_click, LV_EVENT_CLICKED, nullptr); e.clrBtn = b; }

    // ── Trim almenü ──
    lv_obj_t* tl = g.subTrim.list;
    r = row_card(tl, "Trim", "Centre offset");  e.trim = num_field_create(r, sT, 0, cb_trim, nullptr); row_right(e.trim);
    r = row_card(tl, "Centre trim", "Set the trim back to 0");
    { lv_obj_t* b = pill_button(r, LV_SYMBOL_REFRESH "  Centre", 132, ACC); row_right(b); e.trimZero = b; lv_obj_add_event_cb(b, [](lv_event_t*) { cb_trim(0, nullptr); toast(LV_SYMBOL_OK "  Trim centred", OK); }, LV_EVENT_CLICKED, nullptr); }
    for (int k = 0; k < 2; k++) {                              // trim fel / le gomb
        r = row_card(tl, k ? "Trim down button" : "Trim up button", "", k ? &e.trimDnHint : &e.trimUpHint);
        { lv_obj_t* hh = k ? e.trimDnHint : e.trimUpHint; lv_obj_set_width(hh, 176); lv_label_set_long_mode(hh, LV_LABEL_LONG_DOT); }
        lv_obj_t* x = pill_button(r, LV_SYMBOL_CLOSE, 52, 0); row_right(x);
        lv_obj_t* l = pill_button(r, LV_SYMBOL_PLAY "  Learn", 112, ACC); lv_obj_align(l, LV_ALIGN_RIGHT_MID, -70, 0);
        lv_obj_t* v = pill_button(r, "More", 72, 0); lv_obj_align(v, LV_ALIGN_RIGHT_MID, -70 - 112 - 8, 0);
        lv_obj_add_event_cb(v, trim_virt_click, LV_EVENT_CLICKED, k ? (void*)1 : nullptr);
        e.tLearn[k] = l; e.tClear[k] = x; e.tVirt[k] = v;
        lv_obj_add_event_cb(l, trim_learn_click, LV_EVENT_CLICKED, k ? (void*)1 : nullptr);
        lv_obj_add_event_cb(x, trim_clear_click, LV_EVENT_CLICKED, k ? (void*)1 : nullptr);
    }
    r = row_card(tl, "Trim step", "Size of one trim button press"); e.trimStepRow = r; e.trimStep = num_field_create(r, sTS, 1, cb_tstep, nullptr); row_right(e.trimStep);
    r = row_card(tl, "Trim sound", "Beep at the limits and centre"); e.trimSndRow = r; e.trimSnd = switch_create(r, true, trim_sound_cb, nullptr); lv_obj_align(e.trimSnd, LV_ALIGN_RIGHT_MID, -14, 0);

    // ── Szervó almenü: végkitérés, subtrim, lassítás ──
    {   static const NumSpec sMin = { -100, 0, 1, 0, "%", "Lower limit" }, sMax = { 0, 100, 1, 0, "%", "Upper limit" },
                             sSub = { -500, 500, 1, 1, "%", "Subtrim" }, sSlow = { 0, 100, 1, 1, "s", "Slow" };
        lv_obj_t* sl = g.subServo.list;
        { lv_obj_t* nl = make_label(sl, "Applied last, after weight and trim: the servo never goes past the limits, whatever the mix does.", F14, MUTED);
          lv_obj_set_width(nl, 452); lv_label_set_long_mode(nl, LV_LABEL_LONG_WRAP); lv_obj_set_style_pad_left(nl, 6, 0); }
        r = row_card(sl, "Lower limit", "End of the travel, down"); e.svMin = num_field_create(r, sMin, -100, cb_svmin, nullptr); row_right(e.svMin);
        r = row_card(sl, "Upper limit", "End of the travel, up");   e.svMax = num_field_create(r, sMax, 100, cb_svmax, nullptr); row_right(e.svMax);
        r = row_card(sl, "Subtrim", "Fixed centre shift");          e.svSub = num_field_create(r, sSub, 0, cb_svsub, nullptr); row_right(e.svSub);
        r = row_card(sl, "Slow up", "Time for the full travel");    e.svUp = num_field_create(r, sSlow, 0, cb_svup, nullptr); row_right(e.svUp);
        r = row_card(sl, "Slow down", "0 = as fast as the input");  e.svDn = num_field_create(r, sSlow, 0, cb_svdn, nullptr); row_right(e.svDn);
        r = row_card(sl, "Reset servo", "Full travel, no subtrim or slow");
        lv_obj_t* b = pill_button(r, LV_SYMBOL_REFRESH "  Reset", 132, ACC); row_right(b);
        lv_obj_add_event_cb(b, [](lv_event_t*) {
            edit_set([](WireChannel& c, int32_t) { c.lim_min = -100; c.lim_max = 100; c.subtrim = 0; c.slow_up = 0; c.slow_dn = 0; }, 0);
            toast(LV_SYMBOL_OK "  Servo settings reset", OK);
        }, LV_EVENT_CLICKED, nullptr);
    }

    // ── Failsafe almenü ──
    lv_obj_t* fl = g.subFs.list;
    r = row_card(fl, "Failsafe", "Behaviour on link loss"); e.fsMode = choice_field_create(r, "Failsafe mode", FS_OPTS, 2, 0, cb_fsmode, nullptr); row_right(e.fsMode);
    r = row_card(fl, "Failsafe value", "Output while the link is lost"); e.fsValRow = r; e.fsVal = num_field_create(r, sFV, 0, cb_fsval, nullptr); row_right(e.fsVal);
    r = row_card(fl, "Capture failsafe", "Use the current output as the value");
    { lv_obj_t* b = pill_button(r, LV_SYMBOL_DOWNLOAD "  Capture", 132, ACC); row_right(b); lv_obj_add_event_cb(b, capture_click, LV_EVENT_CLICKED, nullptr); e.capBtn = b; }
}

static void update_edit() {
    Edit& e = g.edit; const Model& m = *g.m; int p = m.chPercent(e.ch); char b[12];
    lv_bar_set_value(e.bar, p, LV_ANIM_OFF); fmt_pct(b, sizeof b, p); set_text_if_changed(e.val, b);
}

// ═══ SETTINGS ════════════════════════════════════════════════════════════════
template <typename F> static void mut_global(F f) { WireGlobal v = g.m->global; f(v); g.link->setGlobal(v); }
template <typename F> static void mut_sound(F f)  { WireSound v = g.m->sound;  f(v); g.link->setSound(v); }

static void refresh_settings();
static void open_cal();
static void cal_back(); static void open_wizard();
static void open_timers();
static void timers_back();
// A profil kimenete: ha a futótól eltérő kimenetet jelent, megerősítés után újraindul (a motor ment és újraindít).
static int g_pendingProfOut = 0;
static void profile_out_done(bool ok, void*) {
    if (!ok) { choice_field_set(g.sett.profOut, g.m->prof.out_sel <= 4 ? g.m->prof.out_sel : 0); return; }
    WireProfileMeta pm = g.m->prof; pm.out_sel = (uint8_t)g_pendingProfOut; g.link->setProfileMeta(pm);
    toast(LV_SYMBOL_REFRESH "  Restarting AnyTx", WARN);
}
static void profile_out_pick(int i) {
    if (i == g.m->prof.out_sel) return;
    int eff = profile_effective_out((uint8_t)i, g.m->global.out_mode);
    if (eff == g.m->slow.out_mode) { WireProfileMeta pm = g.m->prof; pm.out_sel = (uint8_t)i; g.link->setProfileMeta(pm); return; }
    g_pendingProfOut = i;
    static char msg[120]; snprintf(msg, sizeof msg, "This profile will use %s. AnyTx saves and restarts to switch the output.", out_name(eff));
    dialog_confirm("Change output?", msg, "Save and restart", WARN, false, profile_out_done, nullptr);
}
static void open_profiles();
static void open_elrs();
static void open_output();
static void open_wireless();
static void open_diag();
static void open_sound();
static void open_telem();
static void open_logic();
static void open_mixes();
static void open_find();
static void open_sf();
static void sf_back();
static void open_pio();
static int g_pendingMode = 0;
static void mode_confirmed(bool ok, void*) {
    if (ok) mut_global([&](WireGlobal& v) { v.mode = (uint8_t)g_pendingMode; });
    else refresh_settings();                                     // a választó visszaáll a tényleges értékre
}
static void mode_changed(int i, void*) {
    if (i == g.m->global.mode) return;
    g_pendingMode = i;
    dialog_confirm("Switch input device?", "Channels are reset and AnyTx restarts to re-plumb the receiver.", "Switch", WARN, false, mode_confirmed, nullptr);
}
static void capture_all_done(bool ok, void*) {
    if (!ok) return; capture_failsafe(0, LINK_NUM_CHANNELS); toast(LV_SYMBOL_OK "  Failsafe captured on all channels", OK);
}

static void build_settings(lv_obj_t* parent) {
    Sett& s = g.sett;
    // két fül, két külön oldal: Model és System
    s.pageModel = make_plain(parent, 0, 0, SW, CONTENT_H); lv_obj_add_flag(s.pageModel, LV_OBJ_FLAG_HIDDEN);
    s.pageSys   = make_plain(parent, 0, 0, SW, CONTENT_H); lv_obj_add_flag(s.pageSys, LV_OBJ_FLAG_HIDDEN);
    s.page = s.pageModel;
    build_sub(g.subModel, parent, "Model settings", s.pageModel);
    build_sub(g.subSafety, parent, "Safety", s.pageSys);
    build_sub(g.subUsb, parent, "USB controller options", s.pageSys);
    build_sub(g.subDevice, parent, "Device", s.pageSys);
    build_sub(g.subDisplay, parent, "Display", s.pageSys);
    build_sub(g.subBattery, parent, "Battery", s.pageSys);
    build_sub(g.subLog, parent, "Flight log", s.pageSys);
    lv_obj_t* listM = make_list(s.pageModel, 0, CONTENT_H);
    lv_obj_t* listS = make_list(s.pageSys, 0, CONTENT_H);
    lv_obj_t* list = listM;
    auto add = [&](const char* title, const char* hint) { return row_card(list, title, hint); };
    auto right = [](lv_obj_t* f) { row_right(f); };
    lv_obj_t* r;
    auto sec = [&](const char* t) { lv_obj_t* l = make_title(list, t, F14, ACC); lv_obj_set_style_pad_top(l, 10, 0); lv_obj_set_style_pad_left(l, 6, 0); };
    auto open_row = [&](const char* title, const char* hint, lv_obj_t** btn, void (*fn)(), const char* label = "Open  " LV_SYMBOL_RIGHT) {
        lv_obj_t* rr = add(title, hint); *btn = pill_button(rr, label, 112, ACC); right(*btn);
        lv_obj_add_event_cb(*btn, [](lv_event_t* e) { ((void (*)())lv_event_get_user_data(e))(); }, LV_EVENT_CLICKED, (void*)fn);
        make_pressable(rr, SEL); lv_obj_add_event_cb(rr, [](lv_event_t* e) { ((void (*)())lv_event_get_user_data(e))(); }, LV_EVENT_CLICKED, (void*)fn);
        return rr;
    };
    static const NumSpec sGrace = { 0, 5000, 100, 0, "ms", "Link loss grace" };
    static const NumSpec sThrCh = { 1, 16, 1, 0, "", "Throttle channel" };
    static const NumSpec sMid   = { 0, 255, 1, 0, "", "Model ID" };
    static const NumSpec sInact = { 1, 60, 1, 0, "min", "Inactivity time" };

    // ════ MODEL fül: minden, ami a modellel / profillal együtt mentődik ════
    sec("Active model");
    r = open_row("Profiles", "Load, save, rename", &s.profBtn, open_profiles);
    s.modelHint = lv_obj_get_child(r, 1);                                         // a sor alcíme: az aktív profil neve
    open_row("Setup wizard", "Guided channels, mixes, trim", &s.wizBtn, open_wizard, "Start  " LV_SYMBOL_RIGHT);
    sub_row(list, "Model settings", "", g.subModel, &s.modelSetHint, &s.modelOpen);       // kimenet, Model ID, panel I/O
    lv_obj_set_width(s.modelSetHint, 290); lv_label_set_long_mode(s.modelSetHint, LV_LABEL_LONG_DOT);
    sec("Controls");
    open_row("Calibration", "Range, centre, deadband", &s.calBtn, open_cal);
    open_row("Logic switches", "Conditions to use as switches", &s.lsBtn, open_logic);
    open_row("Mixes", "Extra mixing between channels", &s.mxBtn, open_mixes);
    open_row("Special functions", "Switch-driven actions", &s.sfBtn, open_sf);
    open_row("Timers", "Countdown / count-up", &s.tmBtn, open_timers);
    sec("Telemetry and screen");
    open_row("Telemetry", "Sensors and alarms", &s.telBtn, open_telem);
    r = open_row("Find model", "", &s.findBtn, open_find);                       // az utolsó GPS-pozíció QR-kóddal
    s.findHint = lv_obj_get_child(r, 1); lv_obj_set_width(s.findHint, 290); lv_label_set_long_mode(s.findHint, LV_LABEL_LONG_DOT);
    open_row("Home screen", "Pages, widgets, virtual controls", &s.homeBtn, open_homecfg);       // profilonként mentődik

    // ── Model settings almenü (a profillal mentődik) ──
    list = g.subModel.list;
    r = add("Output", "For this profile; another output restarts");
    {   static const char* const PO[] = { "Device default", "CRSF (ELRS)", "PPM trainer", "USB joystick" };
        s.profOut = choice_field_create(r, "Profile output", PO, 4, 0, [](int i, void*) { profile_out_pick(i); }, nullptr); right(s.profOut); }
    r = add("Model ID", "ELRS model match, 0 = off");
    s.modelId = num_field_create(r, sMid, 0, [](int32_t x, void*) { WireProfileMeta pm = g.m->prof; pm.model_id = (uint8_t)x; g.link->setProfileMeta(pm); }, nullptr); right(s.modelId);
    r = add("Panel buttons and pots", "Use the JP1 pins in this model");       // profilonként (System > Panel I/O)
    s.pioUse = switch_create(r, false, [](bool on, void*) { WireProfileMeta pm = g.m->prof; pm.panel_io = on ? 1 : 0; g.link->setProfileMeta(pm); }, nullptr);
    lv_obj_align(s.pioUse, LV_ALIGN_RIGHT_MID, -14, 0);

    // ════ SYSTEM fül ════
    list = listS;
    sec("Radio link");
    open_row("ELRS Setup", "Rate, power, bind", &s.elrsBtn, open_elrs);
    open_row("Output setup", "Signal, wiring, PPM", &s.outBtn, open_output);
    if (g.wifi) {
        s.wifiRow = row_card(list, "Wireless", "", &s.wifiHint);                  // Wi-Fi az AnyTxCompanion webalkalmazáshoz
        s.wifiBtn = pill_button(s.wifiRow, "Open  " LV_SYMBOL_RIGHT, 112, ACC); right(s.wifiBtn);
        lv_obj_add_event_cb(s.wifiBtn, [](lv_event_t*) { open_wireless(); }, LV_EVENT_CLICKED, nullptr);
    }
    sec("Input");
    r = add("Input device", "Source of the stick data");
    s.mode = choice_field_create(r, "Input device", MODE_OPTS, 5, 0, mode_changed, nullptr); right(s.mode);
    s.usbRow = sub_row(list, "USB options", "Pad port, raw HID, stall recovery", g.subUsb, nullptr, &s.usbOpen);          // csak USB-kontrollernél
    open_row("Panel I/O", "Buttons and pots wired to JP1", &s.pioBtn, open_pio);
    sec("Sound and alerts");
    r = open_row("Sound setup", "", &s.sndBtn, open_sound);                     // a hang a készüléké (nem profilonként)
    s.sndHint = lv_obj_get_child(r, 1); lv_obj_set_width(s.sndHint, 290); lv_label_set_long_mode(s.sndHint, LV_LABEL_LONG_DOT);
    s.safetyRow = sub_row(list, "Safety", "", g.subSafety, &s.safetyHint, &s.safetyOpen);
    sec("Display and power");
    sub_row(list, "Display", "", g.subDisplay, &s.dispHint, &s.dispOpen);
    sub_row(list, "Battery", "", g.subBattery, &s.batHint, &s.batOpen);
    sec("System");
    sub_row(list, "Flight log", "", g.subLog, &s.logHint, &s.logOpen);             // CSV az SD-kártyára (globális)
    lv_obj_set_width(s.logHint, 290); lv_label_set_long_mode(s.logHint, LV_LABEL_LONG_DOT);
    open_row("Input info", "USB, raw, axes, link", &s.diagBtn, open_diag);
    sub_row(list, "Device", "Storage, restart, safe mode, factory reset", g.subDevice, nullptr, &s.deviceOpen);

    // ── USB-opciók almenü ──
    lv_obj_t* ul = g.subUsb.list;
    r = row_card(ul, "Pad port", "USB port of the pad");
    s.padPort = choice_field_create(r, "Pad port", PORT_OPTS, 2, 0, [](int i, void*) { mut_global([&](WireGlobal& v) { v.hid_port = (uint8_t)i; }); }, nullptr); right(s.padPort);
    r = row_card(ul, "Raw HID", "Bypass the descriptor parser");
    s.rawHid = choice_field_create(r, "Raw HID", RAW_OPTS, 2, 0, [](int i, void*) { mut_global([&](WireGlobal& v) { v.force_raw_hid = (uint8_t)i; }); }, nullptr); right(s.rawHid);
    r = row_card(ul, "Stall recovery", "Restart stuck HID");
    s.stall = switch_create(r, false, [](bool on, void*) { mut_global([&](WireGlobal& v) { v.stall_recovery = on; }); }, nullptr); lv_obj_align(s.stall, LV_ALIGN_RIGHT_MID, -14, 0);

    // ── Safety almenü ──
    lv_obj_t* sl = g.subSafety.list;
    r = row_card(sl, "On link loss", "Action if input disappears");
    s.loss = choice_field_create(r, "On link loss", LOSS_OPTS, 2, 0, [](int i, void*) { mut_global([&](WireGlobal& v) { v.loss_action = (uint8_t)i; }); }, nullptr); right(s.loss);
    r = row_card(sl, "Loss grace", "Delay before it triggers");
    s.grace = num_field_create(r, sGrace, 1000, [](int32_t x, void*) { mut_global([&](WireGlobal& v) { v.loss_grace_ms = (uint16_t)x; }); }, nullptr); right(s.grace);
    r = row_card(sl, "Throttle check", "Warn if throttle is high");
    s.thr = switch_create(r, false, [](bool on, void*) { mut_global([&](WireGlobal& v) { v.thr_check = on; }); }, nullptr); lv_obj_align(s.thr, LV_ALIGN_RIGHT_MID, -14, 0);
    r = row_card(sl, "Throttle channel", nullptr); s.thrChRow = r;
    s.thrCh = num_field_create(r, sThrCh, 3, [](int32_t x, void*) { mut_global([&](WireGlobal& v) { v.thr_ch = (uint8_t)(x - 1); }); }, nullptr); right(s.thrCh);
    r = row_card(sl, "Inactivity alert", "Beep when sticks idle");
    s.inact = switch_create(r, false, [](bool on, void*) { mut_global([&](WireGlobal& v) { v.inact_enabled = on; }); }, nullptr); lv_obj_align(s.inact, LV_ALIGN_RIGHT_MID, -14, 0);
    r = row_card(sl, "Inactivity time", nullptr); s.inactMinRow = r;
    s.inactMin = num_field_create(r, sInact, 5, [](int32_t x, void*) { mut_global([&](WireGlobal& v) { v.inact_minutes = (uint8_t)x; }); }, nullptr); right(s.inactMin);
    r = row_card(sl, "Capture failsafe", "Store outputs as failsafe");
    s.capBtn = pill_button(r, LV_SYMBOL_DOWNLOAD "  Capture", 132, ACC); right(s.capBtn);
    lv_obj_add_event_cb(s.capBtn, [](lv_event_t*) {
        dialog_confirm("Capture failsafe?", "Every channel's current output becomes its failsafe value and the mode is set to Fixed value.", "Hold to capture", ACC, true, capture_all_done, nullptr);
    }, LV_EVENT_CLICKED, nullptr);

    // ── Display almenü ──
    static const NumSpec sBr  = { 5, 100, 5, 0, "%", "Brightness" };
    static const NumSpec sDm  = { 0, 60, 1, 0, "min", "Power save after" };
    static const NumSpec sDl  = { 1, 100, 1, 0, "%", "Power save brightness" };
    lv_obj_t* yl = g.subDisplay.list;
    r = row_card(yl, "Theme", "Applied after a restart");
    {   static const char* names[8]; int n = theme_count(); for (int i = 0; i < n && i < 8; i++) names[i] = theme_name(i);
        s.themeSel = choice_field_create(r, "Theme", names, n < 8 ? n : 8, g.prefs ? g.prefs->theme : 1, [](int i, void*) {
            if (!g.prefs || i == g.prefs->theme) return;
            g.prefs->theme = (uint8_t)i; prefs_sanitize(*g.prefs); if (g.prefsChanged) g.prefsChanged();
            dialog_confirm("Restart to apply?", "The panel restarts now to load the new theme. Your settings are kept.", "Restart", ACC, false,
                [](bool ok, void*) { if (ok && g.restartFn) g.restartFn(); }, nullptr);
        }, nullptr); right(s.themeSel); }
    r = row_card(yl, "Menu animations", "Glitch scan between screens");
    s.fx = switch_create(r, !g.prefs || g.prefs->menu_fx, [](bool on, void*) {
        if (!g.prefs) return; g.prefs->menu_fx = on ? 1 : 0; fx_enable(on); if (g.prefsChanged) g.prefsChanged();
    }, nullptr); lv_obj_align(s.fx, LV_ALIGN_RIGHT_MID, -14, 0);
    r = row_card(yl, "Brightness", "Backlight while in use");
    s.bright = num_field_create(r, sBr, 80, [](int32_t x, void*) { if (!g.prefs) return; g.prefs->brightness = (uint8_t)x; prefs_sanitize(*g.prefs); if (g.prefsChanged) g.prefsChanged(); refresh_settings(); }, nullptr); right(s.bright);
    r = row_card(yl, "Power save after", "Minutes without touch, 0 = never");
    s.dimMin = num_field_create(r, sDm, 2, [](int32_t x, void*) { if (!g.prefs) return; g.prefs->dim_minutes = (uint8_t)x; prefs_sanitize(*g.prefs); if (g.prefsChanged) g.prefsChanged(); refresh_settings(); }, nullptr); right(s.dimMin);
    r = row_card(yl, "Power save brightness", "Dimmed backlight, touch wakes it"); s.dimLvlRow = r;
    s.dimLvl = num_field_create(r, sDl, 15, [](int32_t x, void*) { if (!g.prefs) return; g.prefs->dim_brightness = (uint8_t)x; prefs_sanitize(*g.prefs); if (g.prefsChanged) g.prefsChanged(); refresh_settings(); }, nullptr); right(s.dimLvl);

    // ── Battery almenü ──
    {   static const NumSpec sBc = { 1, 4, 1, 0, nullptr, "Battery cells" };
        static const NumSpec sBw = { 300, 390, 5, 2, "V", "Warning level per cell" };
        static const NumSpec sBk = { 280, 370, 5, 2, "V", "Critical level per cell" };
        static const NumSpec sBa = { 900, 1100, 1, 1, "%", "Voltage calibration" };
        lv_obj_t* bl = g.subBattery.list;
        r = row_card(bl, "Pack voltage", "", &s.batNow);
        r = row_card(bl, "Cells in series", "2 = 2S Li-ion (8.4 V full)");
        s.batCells = num_field_create(r, sBc, 2, [](int32_t x, void*) { if (!g.prefs) return; g.prefs->bat_cells = (uint8_t)x; prefs_sanitize(*g.prefs); if (g.prefsChanged) g.prefsChanged(); refresh_settings(); }, nullptr); right(s.batCells);
        r = row_card(bl, "Low battery warning", "Per cell, amber alert");
        s.batWarn = num_field_create(r, sBw, 350, [](int32_t x, void*) { if (!g.prefs) return; g.prefs->bat_warn_mv = (uint16_t)(x * 10); prefs_sanitize(*g.prefs); if (g.prefsChanged) g.prefsChanged(); refresh_settings(); }, nullptr); right(s.batWarn);
        r = row_card(bl, "Critical level", "Per cell, red alert");
        s.batCrit = num_field_create(r, sBk, 330, [](int32_t x, void*) { if (!g.prefs) return; g.prefs->bat_crit_mv = (uint16_t)(x * 10); prefs_sanitize(*g.prefs); if (g.prefsChanged) g.prefsChanged(); refresh_settings(); }, nullptr); right(s.batCrit);
        r = row_card(bl, "Calibration", "Adjust until it matches a multimeter");
        s.batCal = num_field_create(r, sBa, 1000, [](int32_t x, void*) { if (!g.prefs) return; g.prefs->bat_cal = (uint16_t)x; prefs_sanitize(*g.prefs); if (g.prefsChanged) g.prefsChanged(); refresh_settings(); }, nullptr); right(s.batCal);
    }

    // ── Flight log almenü ──
    {   static const char* const LM[] = { "Off", "While telemetry", "While a logic switch" };
        static const char* const LP[] = { "0.2 s", "0.5 s", "1 s", "2 s", "5 s" };
        static const uint8_t LPV[] = { 2, 5, 10, 20, 50 };
        lv_obj_t* ll = g.subLog.list;
        r = row_card(ll, "Recording", "", &s.logNow); lv_obj_set_width(s.logNow, 440); lv_label_set_long_mode(s.logNow, LV_LABEL_LONG_DOT);
        r = row_card(ll, "Record", "When to write the log");
        s.logMode = choice_field_create(r, "Log mode", LM, 3, 1, [](int i, void*) { if (!g.prefs) return; g.prefs->log_mode = (uint8_t)i; prefs_sanitize(*g.prefs); if (g.prefsChanged) g.prefsChanged(); refresh_settings(); }, nullptr); right(s.logMode);
        r = row_card(ll, "Logic switch", "Logs while it is on"); s.logLsRow = r;
        s.logLs = choice_field_create(r, "Log logic switch", logic_ls_opts(), LS_MAX, 0, [](int i, void*) { if (!g.prefs) return; g.prefs->log_ls = (uint8_t)i; if (g.prefsChanged) g.prefsChanged(); refresh_settings(); }, nullptr); right(s.logLs);
        r = row_card(ll, "Interval", "One row every");
        s.logPer = choice_field_create(r, "Log interval", LP, 5, 2, [](int i, void*) { if (!g.prefs) return; g.prefs->log_period = LPV[i < 5 ? i : 2]; prefs_sanitize(*g.prefs); if (g.prefsChanged) g.prefsChanged(); refresh_settings(); }, nullptr); right(s.logPer);
        lv_obj_t* n = make_label(ll, "Logs go to the SD card as CSV files (anytx/logs/<model>-001.csv): GPS, battery, altitude, attitude, "
                                     "link quality, flight mode and all 16 channels. Open them in a spreadsheet or a log viewer.", F14, MUTED);
        lv_obj_set_width(n, 452); lv_label_set_long_mode(n, LV_LABEL_LONG_WRAP); lv_obj_set_style_pad_left(n, 6, 0);
    }

    // ── Device almenü ──
    
    lv_obj_t* dl = g.subDevice.list;
    r = row_card(dl, "Storage", "", &s.storeHint);                    // hol vannak a beállítások és a modellek (SD vagy belső flash)
    lv_obj_set_width(s.storeHint, 440);
    r = row_card(dl, "Restart AnyTx", "Saves settings, then reboots");
    s.restartBtn = pill_button(r, LV_SYMBOL_REFRESH "  Restart", 132, WARN); right(s.restartBtn);
    lv_obj_add_event_cb(s.restartBtn, [](lv_event_t*) {
        dialog_confirm("Restart AnyTx?", "Settings are saved first. The link reconnects by itself.", "Restart", WARN, false, [](bool ok, void*) { if (ok) g.link->command(CMD_REBOOT, 0); }, nullptr);
    }, LV_EVENT_CLICKED, nullptr);
    r = row_card(dl, "Safe mode", "No USB host");
    s.safeBtn = pill_button(r, LV_SYMBOL_WARNING "  Safe", 132, WARN); right(s.safeBtn);
    lv_obj_add_event_cb(s.safeBtn, [](lv_event_t*) {
        dialog_confirm("Restart in safe mode?", "AnyTx starts without the USB host so settings stay reachable if a controller blocks it.", "Restart", WARN, false, [](bool ok, void*) { if (ok) g.link->command(CMD_REBOOT_SAFE, 0); }, nullptr);
    }, LV_EVENT_CLICKED, nullptr);
    r = row_card(dl, "Factory reset", "Erase settings, profiles");
    s.resetBtn = pill_button(r, LV_SYMBOL_TRASH "  Reset", 132, BAD); right(s.resetBtn);
    lv_obj_add_event_cb(s.resetBtn, [](lv_event_t*) {
        dialog_confirm("Factory reset?", "Every setting and saved profile is erased and AnyTx restarts. This can't be undone.", "Hold to erase", BAD, true, [](bool ok, void*) { if (ok) g.link->command(CMD_FACTORY_RESET, 0xA5); }, nullptr);
    }, LV_EVENT_CLICKED, nullptr);
}
static void refresh_settings() {
    Sett& s = g.sett; const WireGlobal& gl = g.m->global; const WireSound& so = g.m->sound;
    if (!choice_field_busy(s.mode)) choice_field_set(s.mode, gl.mode < 5 ? gl.mode : 0);
    vis(s.usbRow, gl.mode == 0);                                                    // pad port / raw HID / stall csak USB-kontrollernél
    if (!num_field_busy(s.modelId)) num_field_set(s.modelId, g.m->prof.model_id);
    switch_set(s.pioUse, g.m->prof.panel_io != 0);
    if (!choice_field_busy(s.profOut)) choice_field_set(s.profOut, g.m->prof.out_sel <= 4 ? g.m->prof.out_sel : 0);
    if (!choice_field_busy(s.padPort)) choice_field_set(s.padPort, gl.hid_port ? 1 : 0);
    if (!choice_field_busy(s.rawHid)) choice_field_set(s.rawHid, gl.force_raw_hid ? 1 : 0);
    switch_set(s.stall, gl.stall_recovery);
    if (!choice_field_busy(s.loss)) choice_field_set(s.loss, gl.loss_action < 2 ? gl.loss_action : 0);
    if (!num_field_busy(s.grace))   num_field_set(s.grace, gl.loss_grace_ms);
    switch_set(s.thr, gl.thr_check); if (!num_field_busy(s.thrCh)) num_field_set(s.thrCh, gl.thr_ch + 1);
    vis(s.thrChRow, gl.thr_check);                                                  // gázcsatorna csak bekapcsolt ellenőrzésnél
    {   char t[80];                                                                 // összegzések az almenükbe vezető sorokon
        int k = so.enabled ? snprintf(t, sizeof t, "Voice on, volume %d", so.volume) : snprintf(t, sizeof t, "Voice off");
        if (g.prefs) snprintf(t + k, sizeof t - k, "  -  beeps %s", g.prefs->beep_on ? "on" : "off");
        set_text_if_changed(s.sndHint, t);
        static const char* const PO[] = { "Device default output", "CRSF (ELRS)", "PPM trainer", "USB joystick" };
        k = snprintf(t, sizeof t, "%s", PO[g.m->prof.out_sel <= 3 ? g.m->prof.out_sel : 0]);
        if (g.m->prof.model_id) k += snprintf(t + k, sizeof t - k, ", ID %u", g.m->prof.model_id);
        if (g.m->prof.panel_io) snprintf(t + k, sizeof t - k, ", panel I/O");
        set_text_if_changed(s.modelSetHint, t); }
    switch_set(s.inact, gl.inact_enabled); if (!num_field_busy(s.inactMin)) num_field_set(s.inactMin, gl.inact_minutes);
    vis(s.inactMinRow, gl.inact_enabled);                                           // idő csak bekapcsolt riasztásnál
    if (g.prefs) {
        const PanelPrefs& pp = *g.prefs; char d[64];
        if (!num_field_busy(s.bright)) num_field_set(s.bright, pp.brightness);
        if (!choice_field_busy(s.themeSel)) choice_field_set(s.themeSel, pp.theme);
        switch_set(s.fx, pp.menu_fx != 0);
        if (!num_field_busy(s.dimMin)) num_field_set(s.dimMin, pp.dim_minutes);
        if (!num_field_busy(s.dimLvl)) num_field_set(s.dimLvl, pp.dim_brightness);
        {   static const char* const LMS[] = { "Off", "While telemetry", "While L" };
            static const uint8_t LPV[] = { 2, 5, 10, 20, 50 }; int lp = 2; for (int k = 0; k < 5; k++) if (LPV[k] == pp.log_period) lp = k;
            if (!choice_field_busy(s.logMode)) choice_field_set(s.logMode, pp.log_mode);
            logic_ls_opts(); if (!choice_field_busy(s.logLs)) choice_field_set(s.logLs, pp.log_ls);
            if (!choice_field_busy(s.logPer)) choice_field_set(s.logPer, lp);
            vis(s.logLsRow, pp.log_mode == 2);
            char lt[48]; if (pp.log_mode == 2) snprintf(lt, sizeof lt, "While L%u, every %u.%u s", pp.log_ls + 1, pp.log_period / 10, pp.log_period % 10);
            else if (pp.log_mode == 1) snprintf(lt, sizeof lt, "%s, every %u.%u s", LMS[1], pp.log_period / 10, pp.log_period % 10); else snprintf(lt, sizeof lt, "Off");
            set_text_if_changed(s.logHint, lt); }
        vis(s.dimLvlRow, pp.dim_minutes > 0);                                        // halvány szint csak bekapcsolt energiatakarékosságnál
        if (pp.dim_minutes) snprintf(d, sizeof d, "Brightness %d%%  -  dims to %d%% after %d min", pp.brightness, pp.dim_brightness < pp.brightness ? pp.dim_brightness : pp.brightness, pp.dim_minutes);
        else snprintf(d, sizeof d, "Brightness %d%%  -  power save off", pp.brightness);
        set_text_if_changed(s.dispHint, d);
    }
    if (g.prefs) {
        const PanelPrefs& pp = *g.prefs; char d[96];
        if (!num_field_busy(s.batCells)) num_field_set(s.batCells, pp.bat_cells);
        if (!num_field_busy(s.batWarn))  num_field_set(s.batWarn, pp.bat_warn_mv / 10);
        if (!num_field_busy(s.batCrit))  num_field_set(s.batCrit, pp.bat_crit_mv / 10);
        if (!num_field_busy(s.batCal))   num_field_set(s.batCal, pp.bat_cal);
        BatCfg bc; bc.cells = pp.bat_cells;
        if (g.batHave) {
            int pct = bat_percent(g.batMv / (bc.cells ? bc.cells : 1));
            snprintf(d, sizeof d, "%lu.%02lu V  -  about %d%%%s", (unsigned long)(g.batMv / 1000), (unsigned long)(g.batMv % 1000) / 10, pct, g.batLevel == BAT_CRIT ? "  -  CRITICAL" : g.batLevel == BAT_LOW ? "  -  LOW" : "");
        } else snprintf(d, sizeof d, "Not wired (set PIN_VBAT_ADC)");
        set_text_if_changed(s.batNow, d); set_text_if_changed(s.batHint, d);
    }
    char t[96]; int n = snprintf(t, sizeof t, "%s on loss", gl.loss_action ? "Cut TX" : "Hold");
    if (gl.thr_check) n += snprintf(t + n, sizeof t - n, "  -  throttle CH%d", gl.thr_ch + 1);
    if (gl.inact_enabled) snprintf(t + n, sizeof t - n, "  -  idle %d min", gl.inact_minutes);
    set_text_if_changed(s.safetyHint, t);
    set_text_if_changed(s.storeHint, g.storage[0] ? g.storage : "Restart, safe mode, factory reset");
    if (s.modelHint) {
        const Model& m = *g.m;
        if (m.have_slow && m.slow.prof_name[0]) snprintf(t, sizeof t, "Active: %s", m.slow.prof_name); else snprintf(t, sizeof t, "No profile loaded  -  load, save, rename");
        set_text_if_changed(s.modelHint, t);
    }
}

static void cal_back() { g.inCal = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void timers_back() { g.inTimers = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void open_timers() { g.inTimers = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); timers_open(); }
static void sf_back() { g.inSf = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void open_sf() { g.inSf = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); sf_open(); }
static void sound_back() { g.inSound = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void open_sound() { g.inSound = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); sound_open(); }
static void telem_back() { g.inTelem = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void open_telem() { g.inTelem = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); telem_open(); }
static void logic_back() { g.inLogic = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void open_logic() { g.inLogic = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); logic_open(); }
static void mixes_back() { g.inMixes = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void open_mixes() { g.inMixes = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); mixes_open(); }
static void find_back() { g.inFind = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void open_find() { if (g.tab != TAB_MODEL) goto_tab(TAB_MODEL); g.inFind = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); findmodel_open(); }
static void profiles_back() { g.inProfiles = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void open_profiles() { g.inProfiles = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); profiles_open(); }
static void elrs_back() { g.inElrs = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void open_elrs() { g.inElrs = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); elrs_open(); }
static void output_back() { g.inOutput = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void open_output() { g.inOutput = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); output_open(); }
static void wireless_back() { g.inWireless = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void open_wireless() { g.inWireless = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); wireless_open(); }
static void diag_back() { g.inDiag = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void open_diag() { g.inDiag = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); diag_open(); }
static void wizard_back() { g.inWizard = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void open_wizard() { g.inWizard = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); wizard_open(); }
static void homecfg_back() { g.inHomeCfg = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void open_homecfg() {
    if (g.tab != TAB_MODEL) goto_tab(TAB_MODEL);
    g.inHomeCfg = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); homecfg_open();
}
static void pio_back() { g.inPio = false; refresh_settings(); lv_obj_remove_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); fx_reveal(g.sett.page, FX_BACK); }
static void open_pio() { g.inPio = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); pio_open(); }
static void open_cal() { g.inCal = true; lv_obj_add_flag(g.sett.page, LV_OBJ_FLAG_HIDDEN); cal_open(); }

// ═══ ÁLLAPOTSOR, FÜLSÁV, KERET ═══════════════════════════════════════════════
static void save_click(lv_event_t*) { g.link->commit(false); }

static void pulse_exec(void* o, int32_t v) { lv_obj_set_style_opa((lv_obj_t*)o, (lv_opa_t)v, 0); }
static void pulse(lv_obj_t* o, bool on) {
    lv_anim_delete(o, pulse_exec); lv_obj_set_style_opa(o, LV_OPA_COVER, 0);
    if (!on) return;
    lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, o); lv_anim_set_exec_cb(&a, pulse_exec);
    lv_anim_set_values(&a, 255, 70); lv_anim_set_duration(&a, 650); lv_anim_set_playback_duration(&a, 650);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE); lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out); lv_anim_start(&a);
}

static void build_statusbar(lv_obj_t* scr) {
    lv_obj_t* bar = make_plain(scr, 0, 0, SW, BAR_H);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(bar, col(g_flat ? BG0 : BG1), 0);
    lv_obj_set_style_border_width(bar, 1, 0); lv_obj_set_style_border_side(bar, LV_BORDER_SIDE_BOTTOM, 0); lv_obj_set_style_border_color(bar, col(LINE), 0);
    lv_obj_t* a = make_label(bar, "ANY", F24, LOGO); lv_obj_set_pos(a, 14, 4);
    lv_obj_t* t = make_label(bar, "TX", F24, TEXT); lv_obj_align_to(t, a, LV_ALIGN_OUT_RIGHT_MID, 2, 0);
    // az aktív profil neve a logó alatt; koppintásra a profilok
    g.prof = make_label(bar, "", F12, MUTED); lv_obj_set_width(g.prof, 120); lv_label_set_long_mode(g.prof, LV_LABEL_LONG_DOT); lv_obj_set_pos(g.prof, 14, 34);
    lv_obj_add_flag(g.prof, LV_OBJ_FLAG_CLICKABLE); lv_obj_set_ext_click_area(g.prof, 10);
    lv_obj_add_event_cb(g.prof, [](lv_event_t*) { goto_tab(TAB_MODEL); open_profiles(); }, LV_EVENT_CLICKED, nullptr);

    g.pill = make_plain(bar, 0, 13, 150, 30); lv_obj_set_style_radius(g.pill, R(15), 0);
    lv_obj_set_style_bg_opa(g.pill, theme_light() ? LV_OPA_10 : LV_OPA_20, 0); lv_obj_set_style_border_width(g.pill, 1, 0);
    g.pillDot = make_plain(g.pill, 12, 10, 9, 9); lv_obj_set_style_radius(g.pillDot, R(LV_RADIUS_CIRCLE), 0); lv_obj_set_style_bg_opa(g.pillDot, LV_OPA_COVER, 0);
    g.pillTxt = make_label(g.pill, "", F14, TEXT); lv_obj_set_pos(g.pillTxt, 28, 5);

    for (int i = 0; i < 4; i++) {
        g.lqBars[i] = make_plain(bar, 404 + i * 8, 0, 6, 7 + i * 5);
        lv_obj_set_style_radius(g.lqBars[i], R(2), 0); lv_obj_set_style_bg_opa(g.lqBars[i], LV_OPA_COVER, 0); lv_obj_set_style_bg_color(g.lqBars[i], col(DIM), 0);
        lv_obj_set_y(g.lqBars[i], 38 - (7 + i * 5));
    }
    g.lqTxt = make_label(bar, "", F16, MUTED); lv_obj_set_pos(g.lqTxt, 440, 17);

    g.batLbl = make_label(bar, "", F16, TEXT); lv_obj_set_width(g.batLbl, 90); lv_obj_set_style_text_align(g.batLbl, LV_TEXT_ALIGN_RIGHT, 0); lv_obj_set_pos(g.batLbl, 380, 17); lv_obj_add_flag(g.batLbl, LV_OBJ_FLAG_HIDDEN);
    g.saveBtn = make_card(bar, 318, 11, 74, 34, 17); make_pressable(g.saveBtn, KOK);
    lv_obj_set_style_bg_color(g.saveBtn, col(0x13A57A), 0); lv_obj_set_style_bg_grad_color(g.saveBtn, col(0x0B7A5C), 0);
    lv_obj_set_style_border_color(g.saveBtn, col(OK), 0); lv_obj_set_style_border_opa(g.saveBtn, LV_OPA_COVER, 0);
    lv_obj_t* sl = make_label(g.saveBtn, LV_SYMBOL_SAVE " Save", F14, TEXT); lv_obj_center(sl);
    lv_obj_add_event_cb(g.saveBtn, save_click, LV_EVENT_CLICKED, nullptr); lv_obj_add_flag(g.saveBtn, LV_OBJ_FLAG_HIDDEN);
}

// Az állapot-pirula középen, de sosem takarja a logót / profilnevet, és ha a Save gomb látszik, elé kerül.
static void place_pill() {
    int w = lv_obj_get_width(g.pill), right = g.saveShown ? 312 : 396;
    int x = (SW - w) / 2; if (x + w > right) x = right - w; if (x < 138) x = 138;
    lv_obj_set_x(g.pill, x);
}
enum PillState { P_NOLINK, P_PROTO, P_LOADING, P_FAILSAFE, P_TXCUT, P_THR, P_NOMOD, P_BATLOW, P_BATCRIT, P_OK, P_COUNT };
static void update_statusbar() {
    const Model& m = *g.m; int st; const char* txt; uint32_t c;
    if (m.proto_mismatch)        { st = P_PROTO;    txt = "PROTOCOL MISMATCH"; c = BAD; }
    else if (!m.linked)          { st = P_NOLINK;   txt = "ENGINE STARTING";  c = BAD; }
    else if (!m.synced)          { st = P_LOADING;  txt = "LOADING CONFIG";    c = WARN; }
    else if (m.flag(LF_FAILSAFE)){ st = P_FAILSAFE; txt = "FAILSAFE";          c = BAD; }
    else if (m.flag(LF_TX_CUT))  { st = P_TXCUT;    txt = "TX CUT";            c = BAD; }
    else if (m.flag(LF_THR_WARN)){ st = P_THR;      txt = "THROTTLE HIGH";     c = WARN; }
    else if (!m.flag(LF_MODULE)) { st = P_NOMOD;    txt = m.slow.out_mode == 2 ? "NO PC (USB)" : m.slow.out_mode == 1 ? "PPM OUT" : "NO ELRS MODULE";
                                   c = m.slow.out_mode == 1 ? OK : WARN; }
    else if (g.batHave && g.batLevel == BAT_CRIT) { st = P_BATCRIT; txt = "BATTERY CRITICAL"; c = BAD; }
    else if (g.batHave && g.batLevel == BAT_LOW)  { st = P_BATLOW;  txt = "LOW BATTERY";      c = WARN; }
    else                         { st = P_OK;       txt = "READY";             c = OK; }
    if (st != g.pillState || strcmp(lv_label_get_text(g.pillTxt), txt)) {   // azonos állapotban is változhat a szöveg
        g.pillState = st;
        set_text_if_changed(g.pillTxt, txt);
        lv_obj_set_style_text_color(g.pillTxt, col(c), 0);
        lv_obj_set_style_bg_color(g.pill, col(c), 0); lv_obj_set_style_border_color(g.pill, col(c), 0); lv_obj_set_style_border_opa(g.pill, theme_light() ? LV_OPA_COVER : LV_OPA_40, 0);
        lv_obj_set_style_bg_color(g.pillDot, col(c), 0);
        lv_obj_set_style_shadow_width(g.pillDot, 10, 0); lv_obj_set_style_shadow_color(g.pillDot, col(c), 0); lv_obj_set_style_shadow_opa(g.pillDot, LV_OPA_60, 0);
        lv_obj_update_layout(g.pillTxt);
        int w = 28 + lv_obj_get_width(g.pillTxt) + 16; lv_obj_set_width(g.pill, w);
        place_pill();
        pulse(g.pillDot, st != P_OK);
    }
    // Ha van akkumérés, az akku foglalja el az LQ helyét (sávok + szám); a linkminőség a Home/Diagnostics képernyőn marad
    if (g.batHave != g.lqHidden) {
        g.lqHidden = g.batHave;
        for (int i = 0; i < 4; i++) { if (g.lqHidden) lv_obj_add_flag(g.lqBars[i], LV_OBJ_FLAG_HIDDEN); else lv_obj_remove_flag(g.lqBars[i], LV_OBJ_FLAG_HIDDEN); }
        if (g.lqHidden) lv_obj_add_flag(g.lqTxt, LV_OBJ_FLAG_HIDDEN); else lv_obj_remove_flag(g.lqTxt, LV_OBJ_FLAG_HIDDEN);
    }
    // profilnév, LQ
    char b[24];
    set_text_if_changed(g.prof, m.have_slow && m.slow.prof_name[0] ? m.slow.prof_name : "no profile");
    int lq = m.have_slow && m.flag(LF_LINK_OK) ? m.slow.link.lq : 0;
    int n = lq >= 90 ? 4 : lq >= 70 ? 3 : lq >= 40 ? 2 : lq > 0 ? 1 : 0;
    uint32_t lc = lq >= 80 ? OK : (lq >= 50 ? WARN : (lq > 0 ? BAD : DIM));
    for (int i = 0; i < 4; i++) lv_obj_set_style_bg_color(g.lqBars[i], col(i < n ? lc : LINE), 0);
    if (lq) snprintf(b, sizeof b, "%d", lq); else snprintf(b, sizeof b, "--");
    set_text_if_changed(g.lqTxt, b); lv_obj_set_style_text_color(g.lqTxt, col(lq ? TEXT : DIM), 0);
    if (g.batLbl) {
        if (!g.batHave) { if (g.batShownPct != -2) { g.batShownPct = -2; lv_obj_add_flag(g.batLbl, LV_OBJ_FLAG_HIDDEN); } }
        else {
            BatCfg bc; if (g.prefs) bc.cells = g.prefs->bat_cells;
            int pct = bat_percent(g.batMv / (bc.cells ? bc.cells : 1));
            char bb[32]; snprintf(bb, sizeof bb, "%s %lu.%02luV", pct >= 85 ? LV_SYMBOL_BATTERY_FULL : pct >= 60 ? LV_SYMBOL_BATTERY_3 : pct >= 35 ? LV_SYMBOL_BATTERY_2 : pct >= 12 ? LV_SYMBOL_BATTERY_1 : LV_SYMBOL_BATTERY_EMPTY, (unsigned long)(g.batMv / 1000), (unsigned long)(g.batMv % 1000) / 10);
            set_text_if_changed(g.batLbl, bb); lv_obj_remove_flag(g.batLbl, LV_OBJ_FLAG_HIDDEN);
            if (g.batLevel != g.batShownLevel) {
                lv_obj_set_style_text_color(g.batLbl, col(g.batLevel == BAT_CRIT ? BAD : g.batLevel == BAT_LOW ? WARN : TEXT), 0);
                pulse(g.batLbl, g.batLevel == BAT_CRIT);
                if (g.batShownLevel != 255 && g.batLevel > g.batShownLevel) { toast(g.batLevel == BAT_CRIT ? "Battery critical - land / stop now" : "Low battery", g.batLevel == BAT_CRIT ? BAD : WARN); g.batToastMs = lv_tick_get(); sound_play_battery(g.batLevel); }
                g.batShownLevel = g.batLevel; g.batShownPct = -1;
            } else if (g.batLevel == BAT_CRIT && lv_tick_get() - g.batToastMs > 30000) { toast("Battery critical - land / stop now", BAD); g.batToastMs = lv_tick_get(); sound_play_battery(BAT_CRIT); }   // kritikusnál 30 mp-enként újra
        }
    }
    bool dirty = m.flag(LF_DIRTY);
    if (dirty != g.saveShown) { g.saveShown = dirty; if (dirty) lv_obj_remove_flag(g.saveBtn, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(g.saveBtn, LV_OBJ_FLAG_HIDDEN); place_pill(); }
}

static void show_page(lv_obj_t* page, FxKind k) { lv_obj_remove_flag(page, LV_OBJ_FLAG_HIDDEN); fx_reveal(page, k); }
void goto_tab(int tab) {
    if (tab < 0 || tab >= TAB_COUNT) return;
    const int prevTab = g.tab;
    const bool deep = g.inEdit || g.inCurve || g.inSrc || g.subOpen || g.inCal || g.inTimers || g.inSf || g.inSound || g.inTelem || g.inLogic || g.inMixes || g.inFind || g.inProfiles || g.inElrs || g.inOutput ||
                      g.inDiag || g.inWireless || g.inWizard || g.inHomeCfg || g.inPio;   // almenüből a saját fülére: "vissza" irány
    g.tab = tab; g.inEdit = false; g.inCurve = false; g.inSrc = false; g.inCal = false; g.inTimers = false; g.inSf = false; g.inSound = false; g.inTelem = false; g.inLogic = false; g.inMixes = false; g.inFind = false; g.inProfiles = false; g.inElrs = false; g.inOutput = false; g.inDiag = false; g.inWireless = false; g.inWizard = false; g.inHomeCfg = false; g.inPio = false; sub_close_all(); homecfg_close(); pio_close(); wizard_close(); wireless_close(); curve_close(); mixsrc_close(); cal_close(); timers_close(); sf_close(); sound_close(); telem_close(); logic_close(); mixes_close(); findmodel_close(); profiles_close(); elrs_close(); output_close(); diag_close();
    lv_obj_add_flag(home_root(), LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(g.chans.page, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(g.edit.page, LV_OBJ_FLAG_HIDDEN);  lv_obj_add_flag(g.sett.pageModel, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(g.sett.pageSys, LV_OBJ_FLAG_HIDDEN);
    if (tab == TAB_MODEL) g.sett.page = g.sett.pageModel; else if (tab == TAB_SYSTEM) g.sett.page = g.sett.pageSys;   // ide térnek vissza a részképernyők
    show_page(tab == TAB_HOME ? home_root() : tab == TAB_CHANNELS ? g.chans.page : g.sett.page, (tab == prevTab && deep) ? FX_BACK : FX_TAB);
    for (int i = 0; i < TAB_COUNT; i++) {
        bool a = i == tab;
        if (a && i != prevTab) fx_flicker(g.tabIcon[i], ACC); else lv_obj_set_style_text_color(g.tabIcon[i], col(a ? ACC : DIM), 0);
        lv_obj_set_style_text_color(g.tabTxt[i], col(a ? TEXT : DIM), 0);
        lv_obj_set_style_bg_opa(g.tabInd[i], a ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_set_style_bg_opa(g.tabBtn[i], (a && !g_flat) ? LV_OPA_10 : LV_OPA_TRANSP, 0);
        if (g_flat) lv_obj_invalidate(g.tabIcon[i]);
    }
    if (prevTab != tab && prevTab >= 0 && prevTab < TAB_COUNT)                   // a jelző átcsúszik a régi fül helyéről
        fx_slide_indicator(g.tabInd[tab], (int)lv_obj_get_x(g.tabBtn[prevTab]) - (int)lv_obj_get_x(g.tabBtn[tab]));
    if (tab == TAB_CHANNELS) refresh_channels();
    if (is_settings_tab(tab)) refresh_settings();
}
void open_channel(int ch) {
    g.edit.ch = ch; g.inEdit = true; g.tab = TAB_CHANNELS;
    lv_obj_add_flag(g.chans.page, LV_OBJ_FLAG_HIDDEN); refresh_edit(); show_page(g.edit.page, FX_FWD);
    lv_obj_scroll_to_y(g.edit.list, 0, LV_ANIM_OFF);
}
static void tab_click(lv_event_t* e) { goto_tab((int)(intptr_t)lv_event_get_user_data(e)); }

// Vonalas fül-ikonok (nem kell hozzájuk betűkészlet): a szín a text_color stílusból jön.
static void tab_icon_draw(lv_event_t* e) {
    lv_layer_t* layer = lv_event_get_layer(e); lv_obj_t* o = lv_event_get_target_obj(e);
    int kind = (int)(intptr_t)lv_event_get_user_data(e);
    lv_area_t a; lv_obj_get_coords(o, &a); int x0 = a.x1, y0 = a.y1;
    lv_color_t c = lv_obj_get_style_text_color(o, LV_PART_MAIN);
    auto line = [&](int x1, int y1, int x2, int y2) {
        lv_draw_line_dsc_t d; lv_draw_line_dsc_init(&d); d.color = c; d.width = 2; d.round_start = 1; d.round_end = 1;
        d.p1.x = x0 + x1; d.p1.y = y0 + y1; d.p2.x = x0 + x2; d.p2.y = y0 + y2; lv_draw_line(layer, &d);
    };
    auto arc = [&](int cx, int cy, int r, int s0, int e0) {
        lv_draw_arc_dsc_t d; lv_draw_arc_dsc_init(&d); d.color = c; d.width = 2; d.center.x = x0 + cx; d.center.y = y0 + cy; d.radius = r;
        d.start_angle = s0; d.end_angle = e0; d.rounded = 1; lv_draw_arc(layer, &d);
    };
    if (kind == TAB_HOME) { line(3, 13, 14, 4); line(14, 4, 25, 13); line(6, 12, 6, 24); line(6, 24, 22, 24); line(22, 24, 22, 12); }
    else if (kind == TAB_CHANNELS) { line(5, 24, 5, 14); line(11, 24, 11, 6); line(17, 24, 17, 10); line(23, 24, 23, 17); }   // oszlopok
    else if (kind == TAB_MODEL) { line(4, 8, 24, 8); line(4, 20, 24, 20); arc(10, 8, 3, 0, 359); arc(18, 20, 3, 0, 359); }     // csúszkák
    else { arc(14, 14, 4, 0, 359); for (int i = 0; i < 6; i++) arc(14, 14, 10, i * 60 + 6, i * 60 + 46); }                   // fogaskerék
}
static void build_tabbar(lv_obj_t* scr) {
    g.tabbar = make_plain(scr, 0, SH - TAB_H, SW, TAB_H);
    lv_obj_set_style_bg_opa(g.tabbar, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(g.tabbar, col(g_flat ? CARD : 0x0A101A), 0);
    lv_obj_set_style_border_width(g.tabbar, 1, 0); lv_obj_set_style_border_side(g.tabbar, LV_BORDER_SIDE_TOP, 0); lv_obj_set_style_border_color(g.tabbar, col(LINE), 0);
    static const char* icons[] = { LV_SYMBOL_HOME, LV_SYMBOL_LIST, LV_SYMBOL_EDIT, LV_SYMBOL_SETTINGS };
    static const char* names[] = { "Home", "Channels", "Model", "System" };
    int w = SW / TAB_COUNT;
    for (int i = 0; i < TAB_COUNT; i++) {
        lv_obj_t* t = make_plain(g.tabbar, i * w, 0, w, TAB_H); g.tabBtn[i] = t;
        lv_obj_add_flag(t, LV_OBJ_FLAG_OVERFLOW_VISIBLE);   // a jelző csúszás közben átér a szomszéd fülre
        lv_obj_set_style_bg_color(t, col(ACC), 0); lv_obj_set_style_bg_grad_color(t, col(ACC), 0);
        if (g_flat) { lv_obj_set_style_bg_opa(t, LV_OPA_TRANSP, 0); }
        lv_obj_add_flag(t, LV_OBJ_FLAG_CLICKABLE);
        g.tabInd[i] = g_flat ? make_plain(t, 0, 0, w, 4) : make_plain(t, w / 2 - 26, 0, 52, 4);
        lv_obj_set_style_radius(g.tabInd[i], R(2), 0);
        lv_obj_set_style_bg_color(g.tabInd[i], col(ACC), 0); lv_obj_set_style_bg_grad_color(g.tabInd[i], col(g_solidBtn ? ACC : ACC2), 0); lv_obj_set_style_bg_grad_dir(g.tabInd[i], g_flat ? LV_GRAD_DIR_NONE : LV_GRAD_DIR_HOR, 0);
        if (!g_flat) { lv_obj_set_style_shadow_width(g.tabInd[i], 12, 0); lv_obj_set_style_shadow_color(g.tabInd[i], col(ACC), 0); lv_obj_set_style_shadow_opa(g.tabInd[i], LV_OPA_60, 0); }
        if (g_flat) {
            g.tabIcon[i] = make_plain(t, w / 2 - 14, 12, 28, 28); lv_obj_remove_flag(g.tabIcon[i], LV_OBJ_FLAG_CLICKABLE);
            lv_obj_set_style_text_color(g.tabIcon[i], col(DIM), 0); lv_obj_add_event_cb(g.tabIcon[i], tab_icon_draw, LV_EVENT_DRAW_POST, (void*)(intptr_t)i);
        } else { g.tabIcon[i] = make_label(t, icons[i], F24, DIM); lv_obj_align(g.tabIcon[i], LV_ALIGN_TOP_MID, 0, 12); }
        g.tabTxt[i]  = make_title(t, names[i], F14, DIM); lv_obj_align(g.tabTxt[i], LV_ALIGN_BOTTOM_MID, 0, -9);
        lv_obj_add_event_cb(t, tab_click, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    }
}

static void build_overlay(lv_obj_t* parent) {
    g.overlay = make_plain(parent, 0, 0, SW, CONTENT_H);
    lv_obj_set_style_bg_opa(g.overlay, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(g.overlay, col(BG0), 0);
    lv_obj_add_flag(g.overlay, LV_OBJ_FLAG_CLICKABLE);               // blokkolja az érintést, amíg nincs adat
    g.ovSpin = lv_arc_create(g.overlay);
    lv_obj_set_size(g.ovSpin, 64, 64); lv_obj_align(g.ovSpin, LV_ALIGN_CENTER, 0, -60);
    lv_obj_remove_style(g.ovSpin, nullptr, LV_PART_KNOB); lv_obj_remove_flag(g.ovSpin, LV_OBJ_FLAG_CLICKABLE);
    lv_arc_set_bg_angles(g.ovSpin, 0, 360); lv_arc_set_angles(g.ovSpin, 0, 100);
    lv_obj_set_style_arc_width(g.ovSpin, 7, LV_PART_MAIN); lv_obj_set_style_arc_width(g.ovSpin, 7, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(g.ovSpin, col(CARD2), LV_PART_MAIN); lv_obj_set_style_arc_color(g.ovSpin, col(ACC), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(g.ovSpin, true, LV_PART_INDICATOR);
    g.ovTxt = make_label(g.overlay, "", F24, TEXT); lv_obj_align(g.ovTxt, LV_ALIGN_CENTER, 0, 10);
    g.ovSub = make_label(g.overlay, "", F16, MUTED); lv_obj_set_width(g.ovSub, 400); lv_obj_set_style_text_align(g.ovSub, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(g.ovSub, LV_ALIGN_CENTER, 0, 56);
}
static bool g_thrDismiss = false;
static lv_obj_t *g_thr, *g_thrBar, *g_thrTxt, *g_thrBtn, *g_thrHint;
static void build_thr_warn(lv_obj_t* parent) {
    g_thr = make_plain(parent, 0, 0, SW, CONTENT_H);
    lv_obj_set_style_bg_opa(g_thr, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(g_thr, col(BG0), 0);
    lv_obj_add_flag(g_thr, LV_OBJ_FLAG_CLICKABLE); lv_obj_add_flag(g_thr, LV_OBJ_FLAG_HIDDEN);
    lv_obj_t* c = make_card(g_thr, 24, 150, SW - 48, 300, 22);
    lv_obj_set_style_border_color(c, col(WARN), 0); lv_obj_set_style_border_opa(c, LV_OPA_COVER, 0);
    lv_obj_t* t = make_label(c, LV_SYMBOL_WARNING "  THROTTLE HIGH", F28, WARN); lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 22);
    g_thrTxt = make_label(c, "", F20, TEXT); lv_obj_set_width(g_thrTxt, 390); lv_obj_set_style_text_align(g_thrTxt, LV_TEXT_ALIGN_CENTER, 0); lv_obj_align(g_thrTxt, LV_ALIGN_TOP_MID, 0, 74);
    g_thrBar = make_bar(c, 370, 22, false, WARN, ACC, 0, 100); lv_obj_align(g_thrBar, LV_ALIGN_TOP_MID, 0, 128);
    g_thrHint = make_label(c, "Output starts when it is lowered.", F16, MUTED); lv_obj_align(g_thrHint, LV_ALIGN_TOP_MID, 0, 164);
    lv_obj_t* b = pill_button(c, "Go to menu", 190, ACC, 52); lv_obj_align(b, LV_ALIGN_BOTTOM_MID, 0, -20); g_thrBtn = b;
    lv_obj_add_event_cb(b, [](lv_event_t*) { g_thrDismiss = true; lv_obj_add_flag(g_thr, LV_OBJ_FLAG_HIDDEN); }, LV_EVENT_CLICKED, nullptr);
}
static void update_thr_warn() {
    const Model& m = *g.m;
    bool want = m.linked && m.synced && m.flag(LF_THR_WARN) && !g_thrDismiss && g.tab == TAB_HOME;
    if (!m.flag(LF_THR_WARN)) g_thrDismiss = false;
    bool shown = !lv_obj_has_flag(g_thr, LV_OBJ_FLAG_HIDDEN);
    if (want && !shown) lv_obj_remove_flag(g_thr, LV_OBJ_FLAG_HIDDEN);
    else if (!want && shown) lv_obj_add_flag(g_thr, LV_OBJ_FLAG_HIDDEN);
    if (!want) return;
    int ch = m.global.thr_ch < LINK_NUM_CHANNELS ? m.global.thr_ch : 2;
    // nyugalmi állás: a csatorna failsafe-értéke (autó / hajó: semleges), különben a minimum (a motor ugyanígy dönt)
    const WireChannel& tc = m.ch[ch]; bool neutral = tc.fs_mode == 1 && tc.fs_value > -90;
    char b[64];
    if (neutral && tc.fs_value >= -2 && tc.fs_value <= 2) snprintf(b, sizeof b, "Move CH%d to neutral (centre) to enable output.", ch + 1);
    else if (neutral) snprintf(b, sizeof b, "Move CH%d to its rest position (%+d%%) to enable output.", ch + 1, tc.fs_value);
    else snprintf(b, sizeof b, "Move CH%d to minimum to enable output.", ch + 1);
    set_text_if_changed(g_thrTxt, b);
    set_text_if_changed(g_thrHint, neutral ? "Output starts when it is back at neutral." : "Output starts when it is lowered.");
    int p = (m.fast.ch[ch] - 172) * 100 / 1639; if (p < 0) p = 0; if (p > 100) p = 100;
    lv_bar_set_value(g_thrBar, p, LV_ANIM_OFF);
}
static void update_overlay() {
    const Model& m = *g.m; bool show = !m.linked || !m.synced; static int last = -1;
    int st = !show ? 0 : (m.proto_mismatch ? 3 : (!m.linked ? 1 : 2));
    if (st == last) return; last = st;
    if (!show) { lv_obj_add_flag(g.overlay, LV_OBJ_FLAG_HIDDEN); return; }
    lv_obj_remove_flag(g.overlay, LV_OBJ_FLAG_HIDDEN);
    if (st == 3)      { set_text_if_changed(g.ovTxt, "Firmware mismatch"); set_text_if_changed(g.ovSub, "The engine and the user interface come from different builds. Flash one complete firmware."); }
    else if (st == 1) { set_text_if_changed(g.ovTxt, "Starting AnyTx"); set_text_if_changed(g.ovSub, "The control engine is starting. If this screen stays, restart the device."); }
    else              { set_text_if_changed(g.ovTxt, "Loading configuration"); set_text_if_changed(g.ovSub, "Reading channels, timers and settings..."); }
    lv_obj_set_style_text_color(g.ovTxt, col(st == 3 ? BAD : TEXT), 0);
}

void set_storage_info(const char* text) { snprintf(g.storage, sizeof g.storage, "%s", text ? text : ""); }
void set_battery(bool present, uint32_t pack_mv, uint8_t level) {
    if (present != g.batHave) g.batShownPct = -1;
    g.batHave = present; g.batMv = pack_mv; g.batLevel = level;
    if (present) { static uint32_t last = 0; if (lv_tick_get() - last > 1000) { last = lv_tick_get(); if (is_settings_tab(g.tab)) refresh_settings(); } }
}
void set_prefs(PanelPrefs* p, void (*changed)()) { g.prefs = p; g.prefsChanged = changed; sound_set_prefs(p, changed); fx_enable(p ? p->menu_fx != 0 : true); }
void set_wifi(WifiCtl* w) { g.wifi = w; }
void set_restart(void (*fn)()) { g.restartFn = fn; }
void init(Model* m, LinkClient* link) {
    g.m = m; g.link = link;
    g.scr = lv_screen_active();
    lv_obj_remove_style_all(g.scr);
    lv_obj_set_style_bg_opa(g.scr, LV_OPA_COVER, 0);
    if (g_flat) { lv_obj_set_style_bg_color(g.scr, col(BG0), 0); lv_obj_set_style_bg_grad_dir(g.scr, LV_GRAD_DIR_NONE, 0); }
    else { lv_obj_set_style_bg_color(g.scr, col(BG1), 0); lv_obj_set_style_bg_grad_color(g.scr, col(BG0), 0); lv_obj_set_style_bg_grad_dir(g.scr, LV_GRAD_DIR_VER, 0); }
    lv_obj_remove_flag(g.scr, LV_OBJ_FLAG_SCROLLABLE);
    g.content = make_plain(g.scr, 0, BAR_H, SW, CONTENT_H);
    home_build(g.content, m, link, open_homecfg); home_set_find_cb(open_find); build_channels(g.content); build_edit(g.content);
    curve_build(g.content, m, link, curve_back);
    mixsrc_build(g.content, m, link, src_back);
    build_settings(g.content);
    cal_build(g.content, m, link, cal_back);
    wizard_build(g.content, m, link, wizard_back);
    timers_build(g.content, m, link, timers_back);
    sf_build(g.content, m, link, sf_back);
    sound_build(g.content, m, link, sound_back);
    telem_build(g.content, m, link, telem_back);
    logic_build(g.content, m, link, logic_back);
    findmodel_build(g.content, m, find_back);
    mixes_build(g.content, m, link, mixes_back);
    profiles_build(g.content, m, link, profiles_back);
    elrs_build(g.content, m, link, elrs_back);
    output_build(g.content, m, link, output_back);
    if (g.wifi) wireless_build(g.content, g.wifi, wireless_back);
    diag_build(g.content, m, link, diag_back);
    homecfg_build(g.content, homecfg_back);
    pio_build(g.content, m, link, pio_back);
    learn_init(m);
    build_thr_warn(g.content); build_overlay(g.content);
    build_statusbar(g.scr);
    build_tabbar(g.scr);
    nav_init([]() { return g.overlay && !lv_obj_has_flag(g.overlay, LV_OBJ_FLAG_HIDDEN); }, []() { if (g.tab != TAB_HOME) goto_tab(TAB_HOME); });
    goto_tab(TAB_HOME);
}

void update() {
    if (g.ovSpin && !lv_obj_has_flag(g.overlay, LV_OBJ_FLAG_HIDDEN)) lv_arc_set_rotation(g.ovSpin, (int)((lv_tick_get() % 1000) * 360 / 1000));   // 1 fordulat/mp, óra szerint
    update_statusbar(); update_overlay(); update_thr_warn();
    nav_update();
    if (g.m->rev != g.seenRev) {                                   // a konfiguráció változott: a mezők frissítése
        g.seenRev = g.m->rev;
        if (g.inCurve) curve_refresh(); else if (g.inSrc) { mixsrc_refresh(); } else if (g.inEdit) refresh_edit();
        else if (g.inCal) cal_refresh(); else if (g.inTimers) timers_refresh(); else if (g.inSf) sf_refresh(); else if (g.inSound) sound_refresh(); else if (g.inTelem) telem_refresh(); else if (g.inLogic) logic_refresh(); else if (g.inMixes) mixes_refresh(); else if (g.inProfiles) profiles_refresh(); else if (g.inElrs) elrs_refresh(); else if (g.inOutput) output_refresh(); else if (g.inWireless) wireless_refresh(); else if (g.inDiag) diag_refresh();
        else if (g.inPio) { pio_refresh(); refresh_settings(); }
        else if (is_settings_tab(g.tab)) refresh_settings(); else if (g.tab == TAB_CHANNELS) refresh_channels();
    }
    { static uint32_t outT = 0;                                   // Output: a kapcsolat állapota (SLOW) nem lépteti a rev-et
      if (g.inOutput && lv_tick_elaps(outT) > 250) { outT = lv_tick_get(); output_refresh(); } }
    learn_update();
    home_tick(); homecfg_update(); pio_update();
    if (g.inWireless) wireless_update();
    else if (g.wifi && g.tab == TAB_SYSTEM && !g.subOpen && lv_tick_get() - g.wifiHintMs > 600) {          // a System-sor összefoglalója követi az állapotot
        g.wifiHintMs = lv_tick_get(); char b[48]; wireless_summary(b, sizeof b); if (g.sett.wifiHint) set_text_if_changed(g.sett.wifiHint, b);
    }
    if (g.inElrs) elrs_update();
    if (g.inTelem) telem_update();
    if (g.inLogic) logic_update();
    if (g.inFind) findmodel_update();
    gpslog_tick(*g.m, lv_tick_get());
    {   static uint32_t fh = 0; uint32_t now = lv_tick_get();             // a Find model sor és a Flight log állapota 1 Hz-en
        if (g.tab == TAB_MODEL && now - fh >= 1000) { fh = now; char t[64]; const LastPos& p = gpslog_last(); char a[32]; gps_age_text(p, now, a, sizeof a);
            if (p.valid) { char la[24], lo[24]; snprintf(t, sizeof t, "%s  -  %s, %s", a, gps_coord_text(p.lat, true, la, sizeof la), gps_coord_text(p.lon, false, lo, sizeof lo)); }
            else snprintf(t, sizeof t, "No GPS position yet");
            set_text_if_changed(g.sett.findHint, t); lv_obj_set_style_text_color(g.sett.findHint, col(p.live ? OK : MUTED), 0); }
        if (g.tab == TAB_SYSTEM && now - fh >= 1000) { fh = now; char t[80];
            if (gpslog_logging()) snprintf(t, sizeof t, "Writing logs/%s, %lu rows", gpslog_file(), (unsigned long)gpslog_lines()); else snprintf(t, sizeof t, "Not recording now");
            set_text_if_changed(g.sett.logNow, t); } }
    if (g.inCurve) curve_update();
    else if (g.inSrc) mixsrc_update();
    else if (g.inEdit) update_edit();
    else if (g.inCal) cal_update();
    else if (g.inWizard) wizard_update();
    else if (g.tab == TAB_HOME) home_update();
    else if (g.tab == TAB_CHANNELS) update_channels();
}

void onEvent(uint8_t ev, uint16_t arg) {
    if (ev != EV_TOAST) return;
    switch (arg) {
        case TOAST_SAVED:           toast(LV_SYMBOL_OK "  Settings saved", OK); break;
        case TOAST_PROFILE_SAVED:   toast(LV_SYMBOL_OK "  Profile saved", OK); break;
        case TOAST_PROFILE_LOADED:  toast(LV_SYMBOL_OK "  Profile loaded", ACC); break;
        case TOAST_PROFILE_DELETED: toast("Profile deleted", WARN); break;
        case TOAST_NO_PROFILE:      toast(LV_SYMBOL_WARNING "  No profile for this device", WARN); break;
        case TOAST_FLASH_ERROR:     toast(LV_SYMBOL_WARNING "  Storage write failed", BAD); break;
    }
}

lv_obj_t* dbg_trim_zero() { return g.edit.trimZero; }
lv_obj_t* dbg_sub_btn(int id) { switch (id) { case 0: return g.edit.trimOpen; case 1: return g.edit.fsOpen; case 7: return g.edit.svOpen; case 8: return g.edit.rateOpen; case 9: return g.sett.modelOpen; case 10: return g.sett.logOpen; case 2: return g.sett.safetyOpen; case 3: return g.sett.usbOpen; case 5: return g.sett.dispOpen; case 6: return g.sett.batOpen; default: return g.sett.deviceOpen; } }
lv_obj_t* dbg_sub_back() { return g.subOpen ? g.subOpen->back : nullptr; }
lv_obj_t* dbg_switch(int id) { switch (id) { case 0: return g.sett.thr; case 1: return g.sett.inact; default: return sound_dbg_voice(); } }
bool dbg_sub_open() { return g.subOpen != nullptr; }
bool dbg_visible(lv_obj_t* o) { return o && !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN) && !lv_obj_has_flag(lv_obj_get_parent(o), LV_OBJ_FLAG_HIDDEN); }
lv_obj_t* dbg_row_of(lv_obj_t* f) { return f ? lv_obj_get_parent(f) : nullptr; }
bool dbg_thr_warn_visible() { return g_thr && !lv_obj_has_flag(g_thr, LV_OBJ_FLAG_HIDDEN); }
lv_obj_t* dbg_thr_card() { return g_thrBtn; }
lv_obj_t* dbg_tab(int i) { return g.tabBtn[i]; }
lv_obj_t* dbg_channel_row(int i) { return g.chans.row[i]; }
lv_obj_t* dbg_back_button() { return g.edit.back; }
lv_obj_t* dbg_save_button() { return g.saveBtn; }
lv_obj_t* dbg_edit_list() { return g.edit.list; }
lv_obj_t* dbg_curve_button() { return g.edit.curveBtn; }
lv_obj_t* dbg_dr_switch() { return g.edit.drSw; }
lv_obj_t* dbg_rate_hint() { return g.edit.rateHint; }
lv_obj_t* dbg_model_set_hint() { return g.sett.modelSetHint; }
lv_obj_t* dbg_dr_curve_button() { return g.edit.drCurveBtn; }
bool      dbg_dr_rows_visible() { return !lv_obj_has_flag(g.edit.drWRow, LV_OBJ_FLAG_HIDDEN); }
lv_obj_t* dbg_settings_list(int tab) { return lv_obj_get_child(tab == TAB_SYSTEM ? g.sett.pageSys : g.sett.pageModel, 0); }
int dbg_tab_of(lv_obj_t* o) {                                 // melyik fül oldalán van egy beállítás-elem
    for (lv_obj_t* p = o; p; p = lv_obj_get_parent(p)) { if (p == g.sett.pageModel) return TAB_MODEL; if (p == g.sett.pageSys) return TAB_SYSTEM; if (p == g.chans.page) return TAB_CHANNELS; }
    return TAB_HOME;
}
lv_obj_t* dbg_edit_btn(int id) {
    switch (id) { case 0: return g.edit.tLearn[0]; case 1: return g.edit.tLearn[1]; case 2: return g.edit.tClear[0]; case 3: return g.edit.tClear[1];
                  case 4: return g.edit.capBtn; case 5: return g.edit.clrBtn; case 7: return g.edit.tVirt[0]; case 8: return g.edit.tVirt[1]; default: return g.edit.trimSnd; }
}
lv_obj_t* dbg_home_arrow(int) { return home_dbg_timer_btn(); }
int dbg_home_timer() { return home_dbg_timer(); }
bool dbg_home_arc_visible() { return home_dbg_arc_visible(); }
bool dbg_home_big_visible() { return home_dbg_big_visible(); }
lv_obj_t* dbg_home_cfg_button() { return g.sett.homeBtn; }
lv_obj_t* dbg_pio_button() { return g.sett.pioBtn; }
lv_obj_t* dbg_pio_use() { return g.sett.pioUse; }
lv_obj_t* dbg_src_card(int i) { return lv_obj_get_parent(g.edit.srcHint[i]); }
lv_obj_t* dbg_cal_button() { return g.sett.calBtn; }
lv_obj_t* dbg_wizard_button() { return g.sett.wizBtn; }
lv_obj_t* dbg_timers_button() { return g.sett.tmBtn; }
lv_obj_t* dbg_sf_button() { return g.sett.sfBtn; }
lv_obj_t* dbg_sound_button() { return g.sett.sndBtn; }
lv_obj_t* dbg_telem_button() { return g.sett.telBtn; }
lv_obj_t* dbg_logic_button() { return g.sett.lsBtn; }
lv_obj_t* dbg_find_button() { return g.sett.findBtn; }
lv_obj_t* dbg_mixes_button() { return g.sett.mxBtn; }
lv_obj_t* dbg_profiles_button() { return g.sett.profBtn; }
lv_obj_t* dbg_profile_label() { return g.prof; }
lv_obj_t* dbg_elrs_button() { return g.sett.elrsBtn; }
lv_obj_t* dbg_output_button() { return g.sett.outBtn; }
lv_obj_t* dbg_status_pill() { return g.pillTxt; }
lv_obj_t* dbg_wifi_button() { return g.sett.wifiBtn; }
lv_obj_t* dbg_wifi_hint() { return g.sett.wifiHint; }
lv_obj_t* dbg_diag_button() { return g.sett.diagBtn; }
lv_obj_t* dbg_restart_button() { return g.sett.restartBtn; }
lv_obj_t* dbg_safe_button() { return g.sett.safeBtn; }
lv_obj_t* dbg_reset_button() { return g.sett.resetBtn; }
lv_obj_t* dbg_capture_all_button() { return g.sett.capBtn; }
lv_obj_t* dbg_channel_hint(int i) { return g.chans.hint[i]; }
lv_obj_t* dbg_home_stat(int i) { return home_dbg_stat(i); }
int dbg_current_tab() { return g.tab; }

} // namespace ui
