#include "logic.h"
#include "fx.h"
#include "theme.h"
#include "widgets.h"
#include "home.h"
#include "pio.h"
#include <stdio.h>
#include <string.h>

namespace ui {

namespace {
// ── operandus-fajták a választókhoz ──
const uint8_t     AN_KINDS[] = { LSO_INPUT, LSO_AXIS, LSO_CHANNEL, LSO_VAXIS, LSO_PAXIS, LSO_TRIM, LSO_GVAR, LSO_TELEM, LSO_TIMER };
const char* const AN_NAMES[] = { "Input (I1..)", "Stick / axis", "Channel output", "Virtual axis", "Panel pot", "Trim", "Global variable", "Telemetry", "Timer" };
const int         N_AN = 9;
const uint8_t     BO_KINDS[] = { LSO_NONE, LSO_BUTTON, LSO_VIRT, LSO_PBTN, LSO_LOGIC };    // a 0. (None) csak az ÉS-nél
const char* const BO_NAMES[] = { "None", "Input button", "Virtual button", "Panel button", "Logic switch" };
const uint8_t     FN_ORDER[] = { LS_NONE, LS_A_GT_X, LS_A_LT_X, LS_ABS_GT_X, LS_ABS_LT_X, LS_A_GT_B, LS_A_LT_B, LS_AND, LS_OR, LS_XOR, LS_STICKY, LS_TIMER };
const char* const FN_NAMES[] = { "None", "a > x", "a < x", "|a| > x", "|a| < x", "a > b", "a < b", "a AND b", "a OR b", "a XOR b", "Sticky (a on, b off)", "Timer (on / off)" };

char        g_axisN[16][24], g_btnN[32][24], g_chN[16][20], g_tmN[4][10], g_lsN[LS_MAX][48], g_inN[16][16], g_trN[8][6], g_gvN[GVAR_MAX][16], g_paxN[LINK_PANEL_SLOTS][32], g_pbtN[LINK_PANEL_BTNS][32];
const char* g_axisO[16]; const char* g_btnO[32]; const char* g_chO[16]; const char* g_tmO[4]; const char* g_lsO[LS_MAX];
const char* g_inO[16]; const char* g_trO[8]; const char* g_gvO[GVAR_MAX]; const char* g_paxO[LINK_PANEL_SLOTS]; const char* g_pbtO[LINK_PANEL_BTNS];
const char* const g_maxO[1] = { "MAX (100%)" };
uint8_t     g_telS[TS_COUNT]; const char* g_telO[TS_COUNT]; int g_telN = 0;      // számszerű szenzorok

const NumSpec S_PCT   = { -100, 100, 1, 0, "%", "Logic value" };
const NumSpec S_APCT  = { 0, 100, 1, 0, "%", "Logic value" };
const NumSpec S_TIMER = { -5999, 5999, 1, 0, "s", "Logic value" };
const NumSpec S_DLY   = { 0, 250, 1, 1, "s", "Logic delay" };
const NumSpec S_DUR   = { 0, 250, 1, 1, "s", "Logic duration" };
const NumSpec S_ON    = { 1, 2500, 1, 1, "s", "Logic on time" };
const NumSpec S_OFF   = { 1, 2500, 1, 1, "s", "Logic off time" };
NumSpec g_xSpec;

struct Ctx {
    Model* m = nullptr; LinkClient* link = nullptr; void (*onBack)() = nullptr;
    lv_obj_t *page = nullptr, *back = nullptr, *title = nullptr;
    lv_obj_t *list = nullptr, *row[LS_MAX] = {}, *hint[LS_MAX] = {}, *dot[LS_MAX] = {};
    lv_obj_t *edit = nullptr, *stateLbl = nullptr;
    // a szerkesztő mezői (újraépülnek, ha a szerkezet változik)
    lv_obj_t *fn = nullptr, *aK = nullptr, *aI = nullptr, *bK = nullptr, *bI = nullptr, *aNot = nullptr, *bNot = nullptr,
             *x = nullptr, *on = nullptr, *off = nullptr, *andK = nullptr, *andI = nullptr, *andNot = nullptr, *dly = nullptr, *dur = nullptr;
    int sel = -1; bool open = false; uint32_t sig = 0xFFFFFFFF; uint16_t lastState = 0xFFFF;
    char dbg[64] = "";
} c;

void vis(lv_obj_t* o, bool show) { if (show) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }

// Egy fajta elemei a választóhoz (a nevek frissen: a vezérlők, bemenetek, GV-k neve változhat)
template <size_t L> void fill_names(uint8_t t, char (*buf)[L], const char** o, int cnt) { for (int i = 0; i < cnt; i++) { logic_op_label(t, (uint8_t)i, buf[i], L); o[i] = buf[i]; } }
// a panel-források közül csak azok, amelyek ezen a lapon léteznek
template <size_t L> int fill_panel(uint8_t t, char (*buf)[L], const char** o) {
    int k = 0; for (int i; (i = pio_src_at(t == LSO_PAXIS, k)) >= 0; k++) { logic_op_label(t, (uint8_t)i, buf[k], L); o[k] = buf[k]; } return k;
}
const char* const* items_of(uint8_t t, int* n) {
    *n = ls_op_count(t);
    switch (t) {
        case LSO_AXIS:    fill_names(t, g_axisN, g_axisO, 16); return g_axisO;
        case LSO_BUTTON:  fill_names(t, g_btnN, g_btnO, 32); return g_btnO;
        case LSO_CHANNEL: fill_names(t, g_chN, g_chO, 16); return g_chO;
        case LSO_VIRT: return home_virt_opts();                           case LSO_VAXIS: return home_vax_opts();
        case LSO_PAXIS:   *n = fill_panel(t, g_paxN, g_paxO); return g_paxO;
        case LSO_PBTN:    *n = fill_panel(t, g_pbtN, g_pbtO); return g_pbtO;
        case LSO_LOGIC: return logic_ls_opts();                           case LSO_TIMER: return g_tmO;
        case LSO_TELEM: *n = g_telN; return g_telO;
        case LSO_INPUT:   fill_names(t, g_inN, g_inO, 16); return g_inO;
        case LSO_TRIM:    fill_names(t, g_trN, g_trO, 8); return g_trO;
        case LSO_GVAR:    fill_names(t, g_gvN, g_gvO, GVAR_MAX); return g_gvO;
        case LSO_MAX:     *n = 1; return g_maxO;
        default: *n = 0; return nullptr;
    }
}
int item_pos(uint8_t t, uint8_t idx) { if (t == LSO_PAXIS || t == LSO_PBTN) return pio_src_pos(t == LSO_PAXIS, idx); if (t != LSO_TELEM) return idx; for (int i = 0; i < g_telN; i++) if (g_telS[i] == idx) return i; return 0; }
uint8_t item_idx(uint8_t t, int pos) { if (t == LSO_PAXIS || t == LSO_PBTN) { int i = pio_src_at(t == LSO_PAXIS, pos); return (uint8_t)(i < 0 ? 0 : i); } return t == LSO_TELEM ? g_telS[pos < g_telN ? pos : 0] : (uint8_t)pos; }

// Az x értéke szövegként, a forrás egységében
void x_text(uint8_t at, uint8_t ai, int32_t x, char* b, size_t n) {
    if (at == LSO_TELEM && ai < TS_COUNT) {
        const TelemSensor& s = TELEM_SENSORS[ai]; char v[20]; telem_fmt_num(x, s.dec, v, sizeof v);
        snprintf(b, n, "%s%s%s", v, s.unit[0] ? " " : "", s.unit);
    } else if (at == LSO_GVAR) snprintf(b, n, "%ld", (long)x);
    else if (at == LSO_TIMER) snprintf(b, n, "%s%ld:%02ld", x < 0 ? "-" : "", (long)(x < 0 ? -x : x) / 60, (long)(x < 0 ? -x : x) % 60);
    else snprintf(b, n, "%ld%%", (long)x);
}

// A kapcsoló érvényessé tétele szerkesztés után (függvényváltáskor ésszerű alapértékek)
void fixup(WireLogic& l) {
    if (l.func == LS_NONE) { l = WireLogic{}; return; }
    if (ls_func_cmp_x(l.func) || ls_func_cmp_b(l.func)) {
        if (!ls_op_valid(l.a_type, l.a_idx, true)) { l.a_type = LSO_AXIS; l.a_idx = 0; }
        if (ls_func_cmp_b(l.func)) { if (!ls_op_valid(l.b_type, l.b_idx, true)) { l.b_type = LSO_AXIS; l.b_idx = 1; } }
        else { l.b_type = LSO_NONE; l.b_idx = 0; }
        int32_t lo, hi; ls_x_range(l.a_type, l.a_idx, &lo, &hi);
        if (l.func == LS_ABS_GT_X || l.func == LS_ABS_LT_X) lo = 0;
        if (l.x < lo) l.x = lo; if (l.x > hi) l.x = hi;
        l.x2 = 0; l.neg &= LS_NEG_AND;
    } else if (ls_func_bool2(l.func)) {
        if (!ls_op_valid(l.a_type, l.a_idx, false)) { l.a_type = LSO_BUTTON; l.a_idx = 0; }
        if (!ls_op_valid(l.b_type, l.b_idx, false)) { l.b_type = LSO_BUTTON; l.b_idx = 1; }
        l.x = 0; l.x2 = 0;
    } else if (l.func == LS_TIMER) {
        l.a_type = l.a_idx = l.b_type = l.b_idx = 0; l.neg &= LS_NEG_AND;
        if (l.x < 1 || l.x > 2500) l.x = 5; if (l.x2 < 1 || l.x2 > 2500) l.x2 = 5;
        l.delay = l.duration = 0;
    }
    if (l.and_type != LSO_NONE && !ls_op_valid(l.and_type, l.and_idx, false)) { l.and_type = LSO_NONE; l.and_idx = 0; }
    if (l.and_type == LSO_NONE) { l.and_idx = 0; l.neg &= ~LS_NEG_AND; }
}
template <typename F> void mut(F f) {
    if (c.sel < 0) return;
    WireLogic l = c.m->ls[c.sel]; f(l); fixup(l);
    if (ls_valid(l)) c.link->setLogic((uint8_t)c.sel, l);
}

void build_edit();
void set_view(bool edit) {
    vis(c.list, !edit); vis(c.edit, edit);
    char t[40]; if (edit) snprintf(t, sizeof t, "Logic switch L%d", c.sel + 1); else snprintf(t, sizeof t, "Logic switches");
    set_title(c.title, t);
    if (edit) { c.sig = 0xFFFFFFFF; build_edit(); lv_obj_scroll_to_y(c.edit, 0, LV_ANIM_OFF); fx_reveal(c.edit, FX_FWD); }
    else fx_reveal(c.list, FX_BACK);
    logic_refresh();
}
void back_click(lv_event_t*) {
    if (c.sel >= 0) { c.sel = -1; set_view(false); return; }
    logic_close(); if (c.onBack) c.onBack();
}
void row_click(lv_event_t* e) { c.sel = (int)(intptr_t)lv_event_get_user_data(e); set_view(true); }

int kind_pos(const uint8_t* kinds, int n, uint8_t t) { for (int i = 0; i < n; i++) if (kinds[i] == t) return i; return 0; }

// Fajta + elem mezőpár egy sorban-sorban. which: 0 = a, 1 = b, 2 = ÉS
void op_rows(int which, bool analog, const WireLogic& l) {
    static const char* const KT[3] = { "Logic A source", "Logic B source", "Logic AND source" };
    static const char* const IT[3] = { "Logic A", "Logic B", "Logic AND" };
    static const char* const RT[3] = { "a  -  source", "b  -  source", "AND  -  also needs" };
    static const char* const RH[3] = { "What to compare", "Second operand", "Optional extra switch" };
    uint8_t t = which == 0 ? l.a_type : which == 1 ? l.b_type : l.and_type, idx = which == 0 ? l.a_idx : which == 1 ? l.b_idx : l.and_idx;
    const uint8_t* kinds = analog ? AN_KINDS : (which == 2 ? BO_KINDS : BO_KINDS + 1);
    const char* const* names = analog ? AN_NAMES : (which == 2 ? BO_NAMES : BO_NAMES + 1);
    int nk = analog ? N_AN : (which == 2 ? 5 : 4);
    lv_obj_t* r = row_card(c.edit, RT[which], RH[which]);
    lv_obj_t* k = choice_field_create(r, KT[which], names, nk, kind_pos(kinds, nk, t), [](int i, void* u) {
        int w = (int)(intptr_t)u; mut([&](WireLogic& x) {
            bool an = ls_func_cmp_x(x.func) || ls_func_cmp_b(x.func);
            uint8_t nt = an ? AN_KINDS[i] : (w == 2 ? BO_KINDS[i] : BO_KINDS[i + 1]);
            uint8_t ni = nt == LSO_TELEM ? (uint8_t)TS_VOLT : (nt == LSO_PAXIS || nt == LSO_PBTN) ? item_idx(nt, 0) : 0;
            if (w == 0) { if (x.a_type != nt) { x.a_type = nt; x.a_idx = ni; if (nt == LSO_TELEM) x.x = 105; } }
            else if (w == 1) { if (x.b_type != nt) { x.b_type = nt; x.b_idx = ni; } }
            else { if (x.and_type != nt) { x.and_type = nt; x.and_idx = ni; } }
        }); }, (void*)(intptr_t)which);
    row_right(k);
    if (which == 0) c.aK = k; else if (which == 1) c.bK = k; else c.andK = k;
    if (t == LSO_NONE) return;
    int n; const char* const* opts = items_of(t, &n);
    char ht[32]; snprintf(ht, sizeof ht, "%s", names[kind_pos(kinds, nk, t)]);
    r = row_card(c.edit, which == 0 ? "a" : which == 1 ? "b" : "AND switch", ht);
    lv_obj_set_style_bg_color(r, col(SUBROW), 0);
    lv_obj_t* f = choice_field_create(r, IT[which], opts, n, item_pos(t, idx), [](int i, void* u) {
        int w = (int)(intptr_t)u; mut([&](WireLogic& x) {
            uint8_t tt = w == 0 ? x.a_type : w == 1 ? x.b_type : x.and_type, ni = item_idx(tt, i);
            if (w == 0) { if (x.a_idx != ni && tt == LSO_TELEM) { x.a_idx = ni; int32_t lo, hi; ls_x_range(tt, ni, &lo, &hi); x.x = lo > 0 ? lo : (hi < 0 ? hi : 0); } x.a_idx = ni; }
            else if (w == 1) x.b_idx = ni; else x.and_idx = ni;
        }); }, (void*)(intptr_t)which);
    row_right(f);
    if (which == 0) c.aI = f; else if (which == 1) c.bI = f; else c.andI = f;
    if (!analog) {                                                               // tagadás: "nem"
        lv_obj_t* nr = row_card(c.edit, which == 0 ? "Invert a" : which == 1 ? "Invert b" : "Invert AND switch", "On = when it is NOT active");
        lv_obj_set_style_bg_color(nr, col(SUBROW), 0);
        uint8_t bit = which == 0 ? LS_NEG_A : which == 1 ? LS_NEG_B : LS_NEG_AND;
        lv_obj_t* sw = switch_create(nr, (l.neg & bit) != 0, [](bool on, void* u) {
            uint8_t bt = (uint8_t)(intptr_t)u; mut([&](WireLogic& x) { if (on) x.neg |= bt; else x.neg &= (uint8_t)~bt; }); }, (void*)(intptr_t)bit);
        lv_obj_align(sw, LV_ALIGN_RIGHT_MID, -14, 0);
        if (which == 0) c.aNot = sw; else if (which == 1) c.bNot = sw; else c.andNot = sw;
    }
}

uint32_t struct_sig(const WireLogic& l) {
    return (uint32_t)l.func | ((uint32_t)l.a_type << 4) | ((uint32_t)l.b_type << 8) | ((uint32_t)l.and_type << 12) |
           ((uint32_t)(l.a_type == LSO_TELEM ? l.a_idx : 0) << 16) | ((uint32_t)(l.a_type == LSO_TIMER) << 24);
}

void build_edit() {
    const WireLogic& l = c.m->ls[c.sel];
    c.sig = struct_sig(l);
    lv_obj_clean(c.edit);
    c.fn = c.aK = c.aI = c.bK = c.bI = c.aNot = c.bNot = c.x = c.on = c.off = c.andK = c.andI = c.andNot = c.dly = c.dur = nullptr;
    lv_obj_t* r = row_card(c.edit, "Function", "", &c.stateLbl);
    int fp = 0; for (int i = 0; i < (int)sizeof FN_ORDER; i++) if (FN_ORDER[i] == l.func) fp = i;
    c.fn = choice_field_create(r, "Logic function", FN_NAMES, (int)sizeof FN_ORDER, fp, [](int i, void*) {
        mut([&](WireLogic& x) { if (x.func != FN_ORDER[i]) { uint8_t was = x.func; x.func = FN_ORDER[i];
            if (was == LS_NONE && ls_func_cmp_x(x.func)) { x.a_type = LSO_AXIS; x.a_idx = 0; x.x = 0; } } }); }, nullptr);
    row_right(c.fn);
    if (l.func == LS_NONE) {
        lv_obj_t* n = make_label(c.edit, "Pick a function. A logic switch is a condition, for example \"Battery < 10.5 V\" or "
                                        "\"Button 2 AND throttle > 20%\". Use it as a trigger in Special functions or as a channel source.", F14, MUTED);
        lv_obj_set_width(n, 452); lv_label_set_long_mode(n, LV_LABEL_LONG_WRAP); lv_obj_set_style_pad_left(n, 6, 0);
        return;
    }
    bool an = ls_func_cmp_x(l.func) || ls_func_cmp_b(l.func);
    if (l.func != LS_TIMER) op_rows(0, an, l);
    if (ls_func_cmp_b(l.func) || ls_func_bool2(l.func)) op_rows(1, an, l);
    if (ls_func_cmp_x(l.func)) {
        bool ab = l.func == LS_ABS_GT_X || l.func == LS_ABS_LT_X;
        if (l.a_type == LSO_TELEM && l.a_idx < TS_COUNT) { const TelemSensor& s = TELEM_SENSORS[l.a_idx]; g_xSpec = NumSpec{ ab ? 0 : s.lo, s.hi, 1, s.dec, s.unit, "Logic value" }; }
        else if (l.a_type == LSO_GVAR) g_xSpec = NumSpec{ ab ? 0 : -1024, 1024, 1, 0, "", "Logic value" };
        else g_xSpec = l.a_type == LSO_TIMER ? S_TIMER : (ab ? S_APCT : S_PCT);
        r = row_card(c.edit, "x  -  value", l.a_type == LSO_TIMER ? "Timer value, seconds" : l.a_type == LSO_TELEM ? "In the sensor's unit" : "Percent of full travel");
        c.x = num_field_create(r, g_xSpec, l.x, [](int32_t v, void*) { mut([&](WireLogic& x) { x.x = v; }); }, nullptr); row_right(c.x);
    }
    if (l.func == LS_TIMER) {
        r = row_card(c.edit, "On time", "Seconds on in each cycle");
        c.on = num_field_create(r, S_ON, l.x, [](int32_t v, void*) { mut([&](WireLogic& x) { x.x = v; }); }, nullptr); row_right(c.on);
        r = row_card(c.edit, "Off time", "Seconds off in each cycle");
        c.off = num_field_create(r, S_OFF, l.x2, [](int32_t v, void*) { mut([&](WireLogic& x) { x.x2 = (int16_t)v; }); }, nullptr); row_right(c.off);
    }
    op_rows(2, false, l);
    if (l.func != LS_TIMER) {
        r = row_card(c.edit, "Delay", "Must hold this long to switch on");
        c.dly = num_field_create(r, S_DLY, l.delay, [](int32_t v, void*) { mut([&](WireLogic& x) { x.delay = (uint8_t)v; }); }, nullptr); row_right(c.dly);
        r = row_card(c.edit, "Duration", "0 = while it holds; else a pulse");
        c.dur = num_field_create(r, S_DUR, l.duration, [](int32_t v, void*) { mut([&](WireLogic& x) { x.duration = (uint8_t)v; }); }, nullptr); row_right(c.dur);
    }
    r = row_card(c.edit, "Clear", "Turn this logic switch off");
    lv_obj_t* b = pill_button(r, LV_SYMBOL_TRASH "  Clear", 132, BAD); row_right(b);
    lv_obj_add_event_cb(b, [](lv_event_t*) { if (c.sel >= 0) { c.link->setLogic((uint8_t)c.sel, WireLogic{}); toast("Logic switch cleared", WARN); } }, LV_EVENT_CLICKED, nullptr);
}
} // namespace

// ── szövegek ──
const char* logic_op_label(uint8_t t, uint8_t i, char* b, size_t n) {
    // a betanított vezérlő neve (a rádióé), ha van
    if (c.m && (t == LSO_AXIS || t == LSO_BUTTON || t == LSO_PAXIS || t == LSO_PBTN))
        for (const auto& k : c.m->ctl) if (k.type == t && k.idx == i && k.name[0]) { char nm[CTL_NAME + 1]; snprintf(b, n, "%s", io_name(k.name, CTL_NAME, nm, sizeof nm)); return b; }
    switch (t) {
        case LSO_AXIS:    snprintf(b, n, "Axis %u", i + 1); break;
        case LSO_BUTTON:  snprintf(b, n, "Button %u", i + 1); break;
        case LSO_CHANNEL: { char on[IO_NAME + 1] = ""; if (c.m && i < NUM_OUTPUTS) io_name(c.m->out[i].name, IO_NAME, on, sizeof on);
                            if (on[0]) snprintf(b, n, "CH%u %s", i + 1, on); else snprintf(b, n, "CH%u", i + 1); break; }
        case LSO_INPUT:   { char in[IO_NAME + 1] = ""; if (c.m && i < NUM_INPUTS) io_name(c.m->in_name[i].name, IO_NAME, in, sizeof in);
                            if (in[0]) snprintf(b, n, "I%u %s", i + 1, in); else snprintf(b, n, "I%u", i + 1); break; }
        case LSO_TRIM:    snprintf(b, n, "T%u", i + 1); break;
        case LSO_GVAR:    { char gn[CURVE_NAME + 1] = ""; if (c.m && i < GVAR_MAX) io_name(c.m->gv[i].name, CURVE_NAME, gn, sizeof gn);
                            if (gn[0]) snprintf(b, n, "GV%u %s", i + 1, gn); else snprintf(b, n, "GV%u", i + 1); break; }
        case LSO_MAX:     snprintf(b, n, "MAX"); break;
        case LSO_VIRT:    virt_label(i, b, n); break;
        case LSO_VAXIS:   vax_label(i, b, n); break;
        case LSO_PAXIS:   pio_src_label(i, true, b, n); break;
        case LSO_PBTN:    pio_src_label(i, false, b, n); break;
        case LSO_LOGIC:   snprintf(b, n, "L%u", i + 1); break;
        case LSO_TELEM:   snprintf(b, n, "%s", i < TS_COUNT ? TELEM_SENSORS[i].name : "?"); break;
        case LSO_TIMER:   snprintf(b, n, "Timer %u", i + 1); break;
        default:          snprintf(b, n, "-"); break;
    }
    return b;
}
const char* logic_text(const WireLogic& l, char* b, size_t n) {
    char A[32], B[32], X[24];
    logic_op_label(l.a_type, l.a_idx, A, sizeof A); logic_op_label(l.b_type, l.b_idx, B, sizeof B);
    int k = 0;
    switch (l.func) {
        case LS_NONE: snprintf(b, n, "Not set"); return b;
        case LS_A_GT_X: case LS_A_LT_X: x_text(l.a_type, l.a_idx, l.x, X, sizeof X); k = snprintf(b, n, "%s %s %s", A, l.func == LS_A_GT_X ? ">" : "<", X); break;
        case LS_ABS_GT_X: case LS_ABS_LT_X: x_text(l.a_type, l.a_idx, l.x, X, sizeof X); k = snprintf(b, n, "|%s| %s %s", A, l.func == LS_ABS_GT_X ? ">" : "<", X); break;
        case LS_A_GT_B: case LS_A_LT_B: k = snprintf(b, n, "%s %s %s", A, l.func == LS_A_GT_B ? ">" : "<", B); break;
        case LS_AND: case LS_OR: case LS_XOR:
            k = snprintf(b, n, "%s%s %s %s%s", (l.neg & LS_NEG_A) ? "!" : "", A, l.func == LS_AND ? "AND" : l.func == LS_OR ? "OR" : "XOR", (l.neg & LS_NEG_B) ? "!" : "", B); break;
        case LS_STICKY: k = snprintf(b, n, "Sticky: on %s%s, off %s%s", (l.neg & LS_NEG_A) ? "!" : "", A, (l.neg & LS_NEG_B) ? "!" : "", B); break;
        case LS_TIMER: k = snprintf(b, n, "Timer %ld.%ld s on / %d.%d s off", (long)l.x / 10, (long)l.x % 10, l.x2 / 10, l.x2 % 10); break;
        default: snprintf(b, n, "?"); return b;
    }
    if (l.and_type != LSO_NONE && k > 0 && k < (int)n) { char C[32]; logic_op_label(l.and_type, l.and_idx, C, sizeof C); k += snprintf(b + k, n - k, "  &  %s%s", (l.neg & LS_NEG_AND) ? "!" : "", C); }
    if ((l.delay || l.duration) && k > 0 && k < (int)n) {
        if (l.delay) k += snprintf(b + k, n - k, ", delay %d.%d s", l.delay / 10, l.delay % 10);
        if (l.duration && k < (int)n) snprintf(b + k, n - k, ", pulse %d.%d s", l.duration / 10, l.duration % 10);
    }
    return b;
}
const char* const* logic_items(uint8_t t, int* n) { return items_of(t, n); }
const char* const* logic_ls_opts() {
    for (int i = 0; i < LS_MAX; i++) {
        char t[40]; const WireLogic* l = c.m ? &c.m->ls[i] : nullptr;
        if (l && l->func != LS_NONE) snprintf(g_lsN[i], sizeof g_lsN[i], "L%d  (%s)", i + 1, logic_text(*l, t, sizeof t));
        else snprintf(g_lsN[i], sizeof g_lsN[i], "L%d", i + 1);
        g_lsO[i] = g_lsN[i];
    }
    return g_lsO;
}

void logic_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)()) {
    c.m = m; c.link = link; c.onBack = onBack;
    { int n; items_of(LSO_AXIS, &n); items_of(LSO_CHANNEL, &n); items_of(LSO_BUTTON, &n); }
    for (int i = 0; i < 4; i++)  { snprintf(g_tmN[i], sizeof g_tmN[i], "Timer %d", i + 1); g_tmO[i] = g_tmN[i]; }
    g_telN = 0; for (int s = 1; s < TS_COUNT; s++) if (TELEM_SENSORS[s].numeric) { g_telS[g_telN] = (uint8_t)s; g_telO[g_telN] = TELEM_SENSORS[s].name; g_telN++; }
    logic_ls_opts();

    if (!parent) return;                            // csak a hivatkozások: az oldal az első megnyitáskor épül fel (ui.cpp, need())
    c.page = make_plain(parent, 0, 0, SCR_W, CONTENT_H); lv_obj_add_flag(c.page, LV_OBJ_FLAG_HIDDEN);
    c.back = back_button(c.page); lv_obj_add_event_cb(c.back, back_click, LV_EVENT_CLICKED, nullptr);
    c.title = make_title(c.page, "Logic switches", F20, TEXT); lv_obj_set_pos(c.title, 128, SY(12));
    c.list = make_list(c.page, HEAD_H, CONTENT_H - HEAD_H);
    for (int i = 0; i < LS_MAX; i++) {
        char t[8]; snprintf(t, sizeof t, "L%d", i + 1);
        lv_obj_t* r = row_card(c.list, t, "", &c.hint[i]); c.row[i] = r;
        lv_obj_set_width(c.hint[i], 330); lv_label_set_long_mode(c.hint[i], LV_LABEL_LONG_DOT);
        c.dot[i] = make_plain(r, 0, 0, SY(18), SY(18)); lv_obj_set_style_radius(c.dot[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(c.dot[i], LV_OPA_COVER, 0); lv_obj_set_style_bg_color(c.dot[i], col(LINE), 0);
        lv_obj_align(c.dot[i], LV_ALIGN_RIGHT_MID, -48, 0);
        lv_obj_t* ch = make_label(r, LV_SYMBOL_RIGHT, F16, DIM); lv_obj_align(ch, LV_ALIGN_RIGHT_MID, -16, 0);
        make_pressable(r, SEL); lv_obj_add_event_cb(r, row_click, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    }
    { lv_obj_t* n = make_label(c.list, "A logic switch is on (green dot) while its condition holds. Use it as a trigger in Special "
                                       "functions, in a sound trigger, or as a channel source. Saved with the model.", F14, MUTED);
      lv_obj_set_width(n, 452); lv_label_set_long_mode(n, LV_LABEL_LONG_WRAP); lv_obj_set_style_pad_left(n, 6, 0); }
    c.edit = make_list(c.page, HEAD_H, CONTENT_H - HEAD_H); vis(c.edit, false);
}

void logic_refresh() {
    if (!c.open) return;
    char t[80];
    if (c.sel < 0) {
        for (int i = 0; i < LS_MAX; i++) {
            set_text_if_changed(c.hint[i], logic_text(c.m->ls[i], t, sizeof t));
            lv_obj_set_style_text_color(c.hint[i], col(c.m->ls[i].func ? MUTED : DIM), 0);
        }
        c.lastState = 0xFFFF; logic_update();
        return;
    }
    const WireLogic& l = c.m->ls[c.sel];
    if (struct_sig(l) != c.sig) { build_edit(); }                     // a szerkezet változott: újraépül
    else {
        int fp = 0; for (int i = 0; i < (int)sizeof FN_ORDER; i++) if (FN_ORDER[i] == l.func) fp = i;
        if (c.fn && !choice_field_busy(c.fn)) choice_field_set(c.fn, fp);
        if (c.aI && !choice_field_busy(c.aI)) choice_field_set(c.aI, item_pos(l.a_type, l.a_idx));
        if (c.bI && !choice_field_busy(c.bI)) choice_field_set(c.bI, item_pos(l.b_type, l.b_idx));
        if (c.andI && !choice_field_busy(c.andI)) choice_field_set(c.andI, item_pos(l.and_type, l.and_idx));
        if (c.aNot) switch_set(c.aNot, l.neg & LS_NEG_A);
        if (c.bNot) switch_set(c.bNot, l.neg & LS_NEG_B);
        if (c.andNot) switch_set(c.andNot, l.neg & LS_NEG_AND);
        if (c.x && !num_field_busy(c.x)) num_field_set(c.x, l.x);
        if (c.on && !num_field_busy(c.on)) num_field_set(c.on, l.x);
        if (c.off && !num_field_busy(c.off)) num_field_set(c.off, l.x2);
        if (c.dly && !num_field_busy(c.dly)) num_field_set(c.dly, l.delay);
        if (c.dur && !num_field_busy(c.dur)) num_field_set(c.dur, l.duration);
    }
    c.lastState = 0xFFFF; logic_update();
}

void logic_update() {
    if (!c.open) return;
    uint16_t st = c.m->fast.ls_state;
    if (st == c.lastState) return;
    c.lastState = st;
    if (c.sel < 0) {
        for (int i = 0; i < LS_MAX; i++) lv_obj_set_style_bg_color(c.dot[i], col(((st >> i) & 1u) ? OK : LINE), 0);
    } else if (c.stateLbl) {
        bool on = (st >> c.sel) & 1u;
        set_text_if_changed(c.stateLbl, c.m->ls[c.sel].func == LS_NONE ? "Not set" : (on ? "Now: ON" : "Now: off"));
        lv_obj_set_style_text_color(c.stateLbl, col(on ? OK : MUTED), 0);
    }
}

void logic_open() { c.open = true; c.sel = -1; vis(c.page, true); set_view(false); }
void logic_close() { if (!c.open) return; c.open = false; c.sel = -1; vis(c.page, false); }
bool logic_is_open() { return c.open; }

lv_obj_t*   logic_dbg_back() { return c.back; }
lv_obj_t*   logic_dbg_row(int i) { return i >= 0 && i < LS_MAX ? c.row[i] : nullptr; }
const char* logic_dbg_hint(int i) { return i >= 0 && i < LS_MAX ? lv_label_get_text(c.hint[i]) : ""; }
bool        logic_dbg_on(int i) { return i >= 0 && i < LS_MAX && ((c.m->fast.ls_state >> i) & 1u); }
bool        logic_dbg_in_edit() { return c.sel >= 0; }

} // namespace ui
