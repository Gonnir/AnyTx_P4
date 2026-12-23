#include "wizard.h"
#include "fx.h"
#include "theme.h"
#include "widgets.h"
#include "learn.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

namespace ui {

namespace {

enum Fn { F_ROLL, F_PITCH, F_YAW, F_THR, F_N };
const char* const FN_NAME[F_N] = { "Roll", "Pitch", "Yaw", "Throttle" };

// ── vehicle ──
// Aircraft: the old layouts (L_*). Car / boat ("surface" vehicles): G_* layouts, steering + motor.
// For surface vehicles the functions are: F_ROLL = steering, F_THR = throttle, F_PITCH = sail (sailboat only).
enum Vehicle { V_AIR, V_CAR, V_BOAT, V_N };
const char* const VEHICLE_OPTS[V_N] = { "Aircraft", "Car / truck", "Boat" };
enum Ground { G_CAR, G_TANK, G_BOAT, G_BOAT_TWIN, G_SAIL, G_N };
const char* const G_NAME[G_N] = { "Car / truck", "Tank / skid steer", "Boat, rudder + motor", "Boat, twin motor", "Sailboat" };
const char* const G_INFO[G_N] = {
    "Steering servo and one motor (ESC). Works for cars, trucks, buggies, crawlers and drift cars.",
    "Tank, excavator or skid-steer: two motors, one per side. Throttle drives both, steering turns by running them at different speeds.",
    "One rudder servo and one motor (ESC).",
    "Two motors: steering also speeds up one motor and slows the other for tighter turns. The rudder still works on its own channel.",
    "Rudder servo and a sail winch. The sail follows the throttle stick: down = sails in, up = sails out.",
};
const uint8_t CAR_TYPES[]  = { G_CAR, G_TANK };
const uint8_t BOAT_TYPES[] = { G_BOAT, G_BOAT_TWIN, G_SAIL };
// Driving style: defaults for the steering and the throttle (all can be changed in the following steps).
struct Style { const char* name; const char* info; int8_t steerExpo, steerRate, thrExpo, fwd, rev; };
const Style CAR_STYLES[] = {
    { "All-round / basher", "Off-road all-rounder: full power both ways, a little expo on steering and throttle.", 20, 100, 15, 100, 100 },
    { "On-road / touring", "On-road: smooth steering, softer brakes.", 30, 90, 10, 100, 60 },
    { "Drift", "Drift: quick steering, soft throttle. A steering gyro usually gets its gain from an extra channel (a pot).", 10, 100, 30, 100, 50 },
    { "Crawler / scale", "Crawler / scale: very fine low-speed throttle and full reverse. Common extras: 2-speed gearbox, diff locks, winch, lights.", 0, 100, 45, 100, 100 },
    { "Beginner / kids", "Beginner: top speed limited to 40% and reverse to 30%; steering travel reduced.", 25, 80, 20, 40, 30 },
};
const Style BOAT_STYLES[] = {
    { "Fast / racing", "Fast electric: soft steering at speed, gentle throttle start.", 30, 90, 20, 100, 50 },
    { "Scale / cruising", "Scale boats and tugs: smooth throttle and full reverse for harbour manoeuvres.", 15, 100, 30, 100, 100 },
    { "Beginner / kids", "Beginner: top speed limited to 40% and reverse to 40%.", 25, 80, 20, 40, 40 },
};
constexpr int N_CAR_STYLES = sizeof CAR_STYLES / sizeof CAR_STYLES[0], N_BOAT_STYLES = sizeof BOAT_STYLES / sizeof BOAT_STYLES[0];
enum Esc { ESC_CENTRE, ESC_BOTTOM };
enum Layout { L_QUAD, L_PLANE, L_VTAIL, L_WING, L_TWIN, L_N };
const char* const LAYOUT_OPTS[L_N] = { "Quad / multirotor", "Airplane", "Airplane, V-tail", "Flying wing", "Twin motor, diff." };
const char* const LAYOUT_INFO[L_N] = {
    "Multirotor: roll, pitch, throttle and yaw go straight to four channels.",
    "Airplane: ailerons, elevator, throttle and rudder, one channel each.",
    "V-tail: the two tail surfaces move together for pitch and in opposition for yaw.",
    "Flying wing: two elevons. Pitch moves both the same way, roll moves them in opposition.",
    "Twin motor: yaw sends more power to one motor (differential thrust). Ailerons and elevator stay normal.",
};
enum Slot { SL_A, SL_E, SL_T, SL_R };
const char* const SLOT_NAME[L_N][4] = {
    { "Roll", "Pitch", "Throttle", "Yaw" },
    { "Aileron", "Elevator", "Throttle", "Rudder" },
    { "Aileron", "Left ruddervator", "Throttle", "Right ruddervator" },
    { "Left elevon", "Right elevon", "Throttle", "Rudder" },
    { "Aileron", "Elevator", "Left motor", "Right motor" },
};
enum Step { S_MODEL, S_STICKS, S_DIR, S_MIX, S_MOTOR, S_FEEL, S_AUX, S_TRIM, S_REVIEW, S_N };
const char* const STEP_NAME[S_N] = { "Model type", "Your sticks", "Stick direction", "Mixer", "Motor and ESC", "Feel and safety", "Switches", "Trim buttons", "Review" };
const int8_t FEEL_EXPO[4] = { 0, 30, 50, -30 };

struct FnCfg { bool set = false; uint8_t axis = 0; bool rev = false; };
struct Aux { uint8_t type = SRC_NONE, index = 0; };
struct State {
    int vehicle = V_AIR, ground = G_CAR, style = 0;
    int esc = ESC_CENTRE; bool spring = true; int fwd = 100, rev = 100, thrExpo = 0, steerExpo = 0, steerRate = 100;
    int layout = L_PLANE, order = 0;
    FnCfg fn[F_N];
    int mixA = 50, mixB = 50; bool swap = false;
    int feel = 0; bool thrFs = true;
    int auxN = 0; bool auxToggle = false; Aux aux[4];
    bool trimOn = false; int trimStep = 2, mixedTrim = 0;
    uint8_t tUp[3], tDn[3];
} S;

void reset_trim_btns() { for (int i = 0; i < 3; i++) S.tUp[i] = S.tDn[i] = LINK_TRIM_BTN_NONE; }
void set_layout(int l) {
    S.layout = l; S.mixA = 50; S.mixB = (l == L_TWIN) ? 20 : 50; S.swap = false; S.mixedTrim = 0; reset_trim_btns();
}
void apply_style() {
    const Style* st = S.vehicle == V_BOAT ? &BOAT_STYLES[S.style < N_BOAT_STYLES ? S.style : 0] : &CAR_STYLES[S.style < N_CAR_STYLES ? S.style : 0];
    S.steerExpo = st->steerExpo; S.steerRate = st->steerRate; S.thrExpo = st->thrExpo; S.fwd = st->fwd; S.rev = st->rev;
}
void set_ground(int g) {
    S.ground = g; S.mixA = 100; S.mixB = (g == G_TANK) ? 60 : (g == G_BOAT_TWIN ? 30 : 50); S.swap = false; reset_trim_btns(); S.mixedTrim = 0;
}
void set_vehicle(int v) {
    S.vehicle = v; S.style = 0; S.order = 0;
    if (v == V_AIR) { set_layout(L_PLANE); return; }
    set_ground(v == V_CAR ? G_CAR : G_BOAT); apply_style();
}
void reset_state() { S = State{}; set_layout(L_PLANE); }
bool ground() { return S.vehicle != V_AIR; }
bool has_motor() { return !ground() || S.ground != G_SAIL; }
bool has_style() { return ground() && S.ground != G_SAIL; }
// Which function (stick) this model needs, and what it is called.
bool fn_used(int f) {
    if (!ground()) return true;
    if (f == F_ROLL) return true;
    if (f == F_THR) return S.ground != G_SAIL;
    if (f == F_PITCH) return S.ground == G_SAIL;
    return false;
}
const char* fn_name(int f) {
    if (!ground()) return FN_NAME[f];
    switch (f) { case F_ROLL: return S.vehicle == V_BOAT ? "Rudder" : "Steering"; case F_PITCH: return "Sail"; case F_THR: return "Throttle"; default: return "-"; }
}

// ── the planned channels ───────────────────────────────────────────────────
struct Item { int8_t fn, pct; };
// The planned channel (the old single-channel description): the wizard makes the EdgeTX model from it (inputs, mixers, outputs)
struct Plan { int8_t weight = 100, expo = 0; uint8_t curve_on = 0; int8_t curve[5] = { -100, -50, 0, 50, 100 }; uint8_t fs_mode = 0; int8_t fs_value = 0;
              uint8_t trim_up = LINK_TRIM_BTN_NONE, trim_dn = LINK_TRIM_BTN_NONE, trim_step = 1; };
struct Out { Plan cfg; Item it[3]; int nit = 0; };
struct Grp { char name[28]; int fn; int slots[2]; int n; };

// Number, name and place (channel number, from 0) of the planned channels (slots).
int nslots() {
    if (!ground()) return 4;
    return S.ground == G_BOAT_TWIN ? 3 : 2;
}
const char* slot_name(int s) {
    if (!ground()) return SLOT_NAME[S.layout][s];
    switch (S.ground) {
    case G_TANK:      return s == 0 ? "Left motor" : "Right motor";
    case G_BOAT_TWIN: return s == 0 ? "Rudder" : (s == 1 ? "Left motor" : "Right motor");
    case G_SAIL:      return s == 0 ? "Rudder" : "Sail winch";
    case G_BOAT:      return s == 0 ? "Rudder" : "Throttle (ESC)";
    default:          return s == 0 ? "Steering" : "Throttle (ESC)";
    }
}
bool has_order() { return !ground() || S.ground == G_CAR || S.ground == G_BOAT; }
int pos_of(int slot) {                       // slot → channel number (from 0)
    static const int AETR[4] = { 0, 1, 2, 3 }, TAER[4] = { 1, 2, 0, 3 };
    if (ground()) return (has_order() && S.order == 1 && slot < 2) ? 1 - slot : slot;   // CH1 steering, CH2 throttle (or the other way round)
    return S.order == 0 ? AETR[slot] : TAER[slot];
}
bool slot_is_motor(int s) {
    if (!ground()) return s == SL_T || (S.layout == L_TWIN && s == SL_R);
    switch (S.ground) { case G_TANK: return true; case G_BOAT_TWIN: return s >= 1; case G_SAIL: return false; default: return s == 1; }
}
int aux_base() { return ground() ? nslots() : 4; }   // the first switch channel (from 0)
// The throttle channel (idle / neutral of the motor), for the start-up throttle check; -1: no motor.
int thr_channel() { for (int s = 0; s < nslots(); s++) if (slot_is_motor(s)) return pos_of(s); return -1; }
Plan default_ch() { return Plan{}; }
void add_src(Out& o, int fn, int pct) {
    if (!S.fn[fn].set || pct == 0 || o.nit >= 3) return;
    int p = S.fn[fn].rev ? -pct : pct; if (p > 100) p = 100; if (p < -100) p = -100;
    o.it[o.nit].fn = (int8_t)fn; o.it[o.nit].pct = (int8_t)p; o.nit++;
}
int make_groups(Grp g[3]) {
    int n = 0;
    auto add = [&](const char* nm, int fn, int s0, int s1 = -1) { Grp& x = g[n++]; snprintf(x.name, sizeof x.name, "%s", nm); x.fn = fn; x.slots[0] = s0; x.slots[1] = s1; x.n = s1 < 0 ? 1 : 2; };
    if (ground()) {
        const char* st = fn_name(F_ROLL);
        switch (S.ground) {
        case G_TANK:      add(st, F_ROLL, 0, 1); add("Throttle neutral", F_THR, 0, 1); break;
        case G_BOAT_TWIN: add(st, F_ROLL, 0); add("Throttle neutral", F_THR, 1, 2); break;
        case G_SAIL:      add(st, F_ROLL, 0); add("Sail", F_PITCH, 1); break;
        default:          add(st, F_ROLL, 0); add("Throttle neutral", F_THR, 1); break;
        }
        return n;
    }
    switch (S.layout) {
    case L_VTAIL: add("Roll", F_ROLL, SL_A); if (S.mixedTrim == 0) add("Pitch (tails)", F_PITCH, SL_E, SL_R); else add("Yaw (tails)", F_YAW, SL_E, SL_R); break;
    case L_WING:  if (S.mixedTrim == 0) add("Pitch (elevons)", F_PITCH, SL_A, SL_E); else add("Roll (elevons)", F_ROLL, SL_A, SL_E); add("Yaw", F_YAW, SL_R); break;
    case L_TWIN:  add("Roll", F_ROLL, SL_A); add("Pitch", F_PITCH, SL_E); break;
    default:      add("Roll", F_ROLL, SL_A); add("Pitch", F_PITCH, SL_E); add("Yaw", F_YAW, SL_R); break;
    }
    return n;
}
// Curve of the motor channel (5 points, at -100, -50, 0, 50, 100% of the stick): kind of ESC, stick (sprung / staying),
// forward and reverse/brake limit, throttle expo. The expo is the same formula as in the engine (mix of linear + cubic).
float expo_f(float x, int e) { float k = e / 100.0f; return x * (1.0f - k) + x * x * x * k; }
int8_t clamp_pct(float v) { int i = (int)(v < 0 ? v - 0.5f : v + 0.5f); return (int8_t)(i < -100 ? -100 : (i > 100 ? 100 : i)); }
void motor_curve(int8_t pts[5]) {
    static const float X[5] = { -1.0f, -0.5f, 0.0f, 0.5f, 1.0f };
    for (int i = 0; i < 5; i++) {
        float x = X[i], y;
        if (S.esc == ESC_CENTRE) y = x >= 0 ? S.fwd * expo_f(x, S.thrExpo) : S.rev * expo_f(x, S.thrExpo);   // neutral in the middle
        else if (S.spring)       y = -100.0f + 2.0f * S.fwd * (x > 0 ? expo_f(x, S.thrExpo) : 0.0f);       // sprung stick: only its upper half
        else                     y = -100.0f + 2.0f * S.fwd * expo_f((x + 1.0f) / 2.0f, S.thrExpo);        // staying stick: neutral at the bottom
        pts[i] = clamp_pct(y);
    }
}
int8_t motor_neutral() { return S.esc == ESC_CENTRE ? 0 : -100; }
void make_ground_plan(Out out[4]) {
    int sg = S.swap ? -1 : 1;
    switch (S.ground) {
    case G_TANK:
        add_src(out[0], F_THR, S.mixA); add_src(out[0], F_ROLL,  sg * S.mixB);
        add_src(out[1], F_THR, S.mixA); add_src(out[1], F_ROLL, -sg * S.mixB); break;
    case G_BOAT_TWIN:
        add_src(out[0], F_ROLL, 100);
        add_src(out[1], F_THR, S.mixA); add_src(out[1], F_ROLL,  sg * S.mixB);
        add_src(out[2], F_THR, S.mixA); add_src(out[2], F_ROLL, -sg * S.mixB); break;
    case G_SAIL:
        add_src(out[0], F_ROLL, 100); add_src(out[1], F_PITCH, 100); break;
    default:
        add_src(out[0], F_ROLL, 100); add_src(out[1], F_THR, 100); break;
    }
    for (int s = 0; s < nslots(); s++) {
        Plan& c = out[s].cfg;
        if (slot_is_motor(s)) {
            c.curve_on = 1; motor_curve(c.curve); c.expo = 0;
            if (S.thrFs) { c.fs_mode = 1; c.fs_value = motor_neutral(); }
        } else if (S.ground == G_SAIL && s == 1) {
            // sail winch: linear, stays where it was in failsafe
        } else {                                                    // steering / rudder
            c.expo = (int8_t)S.steerExpo; c.weight = (int8_t)S.steerRate;
            if (S.thrFs) { c.fs_mode = 1; c.fs_value = 0; }
        }
    }
}
void add_trims(Out out[4]);
void make_plan(Out out[4]) {
    int sg = S.swap ? -1 : 1;
    for (int s = 0; s < 4; s++) { out[s] = Out{}; out[s].cfg = default_ch(); }
    if (ground()) { make_ground_plan(out); add_trims(out); return; }
    switch (S.layout) {
    case L_VTAIL:
        add_src(out[SL_A], F_ROLL, 100);
        add_src(out[SL_E], F_PITCH, S.mixA); add_src(out[SL_E], F_YAW,  sg * S.mixB);
        add_src(out[SL_T], F_THR, 100);
        add_src(out[SL_R], F_PITCH, S.mixA); add_src(out[SL_R], F_YAW, -sg * S.mixB); break;
    case L_WING:
        add_src(out[SL_A], F_PITCH, S.mixA); add_src(out[SL_A], F_ROLL,  sg * S.mixB);
        add_src(out[SL_E], F_PITCH, S.mixA); add_src(out[SL_E], F_ROLL, -sg * S.mixB);
        add_src(out[SL_T], F_THR, 100); add_src(out[SL_R], F_YAW, 100); break;
    case L_TWIN:
        add_src(out[SL_A], F_ROLL, 100); add_src(out[SL_E], F_PITCH, 100);
        add_src(out[SL_T], F_THR, 100 - S.mixB); add_src(out[SL_T], F_YAW,  sg * S.mixB);
        add_src(out[SL_R], F_THR, 100 - S.mixB); add_src(out[SL_R], F_YAW, -sg * S.mixB); break;
    default:
        add_src(out[SL_A], F_ROLL, 100); add_src(out[SL_E], F_PITCH, 100);
        add_src(out[SL_T], F_THR, 100);  add_src(out[SL_R], F_YAW, 100); break;
    }
    for (int s = 0; s < 4; s++) {
        bool motor = s == SL_T || (S.layout == L_TWIN && s == SL_R);
        if (motor) { if (S.thrFs) { out[s].cfg.fs_mode = 1; out[s].cfg.fs_value = -100; } }
        else out[s].cfg.expo = FEEL_EXPO[S.feel];
    }
    add_trims(out);
}
void add_trims(Out out[4]) {
    if (S.trimOn) {                                   // trim buttons: the direction of the button follows the sign of the function on the given channel
        Grp g[3]; int n = make_groups(g);
        for (int gi = 0; gi < n; gi++) {
            if (S.tUp[gi] == LINK_TRIM_BTN_NONE && S.tDn[gi] == LINK_TRIM_BTN_NONE) continue;
            for (int k = 0; k < g[gi].n; k++) {
                Out& o = out[g[gi].slots[k]]; int sgn = 0;
                for (int i = 0; i < o.nit; i++) if (o.it[i].fn == g[gi].fn) sgn = o.it[i].pct < 0 ? -1 : 1;
                if (!sgn) continue;
                o.cfg.trim_up = sgn > 0 ? S.tUp[gi] : S.tDn[gi]; o.cfg.trim_dn = sgn > 0 ? S.tDn[gi] : S.tUp[gi]; o.cfg.trim_step = (uint8_t)S.trimStep;
            }
        }
    }
}

// ── user interface ─────────────────────────────────────────────────────────────────
struct Ctx {
    Model* m = nullptr; LinkClient* link = nullptr; void (*onBack)() = nullptr;
    lv_obj_t *page = nullptr, *title = nullptr, *count = nullptr, *list = nullptr, *bar = nullptr, *back = nullptr, *next = nullptr, *skip = nullptr;
    bool open = false, rebuild = false; int step = S_MODEL;
    lv_obj_t *btn[8] = {}, *none[8] = {}, *sw[4] = {}, *liveHint[4] = {}, *desc = nullptr, *auxRow[4] = {}, *auxHint[4] = {}, *trimRow[6] = {}, *trimHint[6] = {}, *trimOpt[2] = {}, *grpTitle[3] = {};
    int nbtn = 0, nsw = 0;
} c;

void vis(lv_obj_t* o, bool show) { if (!o) return; if (show) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }
void set_btn_text(lv_obj_t* b, const char* t) { set_title(lv_obj_get_child(b, 0), t); }
bool step_active(int s) {
    if (s == S_MIX)   return ground() ? (S.ground == G_TANK || S.ground == G_BOAT_TWIN) : !(S.layout == L_QUAD || S.layout == L_PLANE);
    if (s == S_MOTOR) return ground() && has_motor();
    return true;
}
int vis_index(int s) { int n = 0; for (int i = 0; i < s; i++) if (step_active(i)) n++; return n; }
int vis_total() { int n = 0; for (int i = 0; i < S_N; i++) if (step_active(i)) n++; return n; }
int step_move(int s, int d) { do { s += d; } while (s >= 0 && s < S_N && !step_active(s)); return s; }

lv_obj_t* add_btn(lv_obj_t* b) { if (c.nbtn < 8) c.btn[c.nbtn++] = b; return b; }
lv_obj_t* add_sw(lv_obj_t* b) { if (c.nsw < 4) c.sw[c.nsw++] = b; return b; }
lv_obj_t* info_card(const char* text, uint32_t color) {
    lv_obj_t* card = make_card(c.list, 0, 0, 464, SY(64), SY(16));
    lv_obj_set_height(card, LV_SIZE_CONTENT); lv_obj_set_style_pad_all(card, 12, 0);
    lv_obj_t* l = make_label(card, text, F14, color); lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP); lv_obj_set_width(l, 438);
    lv_obj_remove_flag(card, LV_OBJ_FLAG_CLICKABLE);
    c.desc = l; return card;
}
// Learn + "None" next to it: skipping the given item (no such servo / trim / switch)
lv_obj_t* learn_btn(lv_obj_t* row, lv_event_cb_t cb, void* user, lv_event_cb_t noneCb = nullptr) {
    lv_obj_t* b = pill_button(row, LV_SYMBOL_PLAY "  Learn", 124, ACC); row_right(b);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user);
    if (noneCb) {
        lv_obj_t* n = pill_button(row, "None", 80, 0); row_right(n, -142); lv_obj_add_event_cb(n, noneCb, LV_EVENT_CLICKED, user);
        if (c.nbtn < 8) c.none[c.nbtn] = n;
    }
    return add_btn(b);
}
void axis_text(const FnCfg& f, char* b, size_t n) { if (f.set) snprintf(b, n, "Axis %d", f.axis + 1); else snprintf(b, n, "Not assigned"); }
void btn_text(uint8_t v, char* b, size_t n) { if (v == LINK_TRIM_BTN_NONE) snprintf(b, n, "Not assigned"); else snprintf(b, n, "Button %d", v + 1); }
void aux_text(const Aux& a, char* b, size_t n) {
    if (a.type == SRC_AXIS) snprintf(b, n, "Axis %d", a.index + 1); else if (a.type == SRC_BUTTON) snprintf(b, n, "Button %d", a.index + 1); else snprintf(b, n, "Not assigned");
}

// ── 0. model ──
void cb_layout(int i, void*) { set_layout(i); if (c.desc) set_text_if_changed(c.desc, LAYOUT_INFO[i]); }
void cb_order(int i, void*) { S.order = i; }
void cb_vehicle(int i, void*) { if (i == S.vehicle) return; set_vehicle(i); c.rebuild = true; }   // other fields are needed: rebuild
void cb_gtype(int i, void*) {
    const uint8_t* t = S.vehicle == V_CAR ? CAR_TYPES : BOAT_TYPES; int g = t[i];
    if (g == S.ground) return; set_ground(g); c.rebuild = true;
}
void cb_style(int i, void*) { S.style = i; apply_style(); c.rebuild = true; }
const char* g_typeOpts[3];
const char* g_styleOpts[8];
void build_model() {
    static const char* const ORD[2] = { "AETR", "TAER" };
    static const char* const ORD_G[2] = { "CH1 steering, CH2 throttle", "CH1 throttle, CH2 steering" };
    static const char* const ORD_B[2] = { "CH1 rudder, CH2 throttle", "CH1 throttle, CH2 rudder" };
    lv_obj_t* r = row_card(c.list, "Vehicle", "What is it?");
    row_right(choice_field_create(r, "Vehicle", VEHICLE_OPTS, V_N, S.vehicle, cb_vehicle, nullptr));
    if (!ground()) {
        r = row_card(c.list, "Model type", "What are you flying?");
        lv_obj_t* f = choice_field_create(r, "Model type", LAYOUT_OPTS, L_N, S.layout, cb_layout, nullptr); row_right(f);
        info_card(LAYOUT_INFO[S.layout], MUTED);
        r = row_card(c.list, "Channel order", "CH1-4: A=roll E=pitch T=thr R=yaw");
        f = choice_field_create(r, "Channel order", ORD, 2, S.order, cb_order, nullptr); row_right(f);
        return;
    }
    const uint8_t* t = S.vehicle == V_CAR ? CAR_TYPES : BOAT_TYPES; int nt = S.vehicle == V_CAR ? 2 : 3, cur = 0;
    for (int i = 0; i < nt; i++) { g_typeOpts[i] = G_NAME[t[i]]; if (t[i] == S.ground) cur = i; }
    r = row_card(c.list, "Type", S.vehicle == V_CAR ? "How does it steer?" : "Rudder, motors, sails");
    row_right(choice_field_create(r, "Type", g_typeOpts, nt, cur, cb_gtype, nullptr));
    info_card(G_INFO[S.ground], MUTED);
    if (has_style()) {
        const Style* st = S.vehicle == V_BOAT ? BOAT_STYLES : CAR_STYLES; int ns = S.vehicle == V_BOAT ? N_BOAT_STYLES : N_CAR_STYLES;
        for (int i = 0; i < ns; i++) g_styleOpts[i] = st[i].name;
        r = row_card(c.list, "Driving style", "Sets expo, rates and limits");
        row_right(choice_field_create(r, "Driving style", g_styleOpts, ns, S.style, cb_style, nullptr));
        info_card(st[S.style].info, MUTED);
    }
    if (has_order()) {
        r = row_card(c.list, "Channel order", "Most surface receivers: CH1, CH2");
        row_right(choice_field_create(r, "Channel order", S.vehicle == V_BOAT ? ORD_B : ORD_G, 2, S.order, cb_order, nullptr));
    }
}

// ── 1. sticks ──
void learned_axis(bool ok, const TeachResult& r, void* u) {
    if (!ok || !c.open) return;
    int f = (int)(intptr_t)u;
    for (int i = 0; i < F_N; i++) if (i != f && S.fn[i].set && S.fn[i].axis == r.index) { toast(LV_SYMBOL_WARNING "  That axis is already used", WARN); break; }
    S.fn[f].set = true; S.fn[f].axis = r.index;
}
void learn_fn_click(lv_event_t* e) {
    int f = (int)(intptr_t)lv_event_get_user_data(e); char t[48]; snprintf(t, sizeof t, "Learn  -  %s", fn_name(f));
    learn_start(t, TEACH_AXIS_ONLY, learned_axis, (void*)(intptr_t)f);
}
void none_fn_click(lv_event_t* e) {
    int f = (int)(intptr_t)lv_event_get_user_data(e); S.fn[f].set = false; S.fn[f].rev = false;
    if (c.liveHint[f]) set_text_if_changed(c.liveHint[f], "Not assigned");
}
void build_sticks() {
    static const char* const SUB[F_N] = { "Move it left and right", "Move it forward and back", "Move it left and right", "Move it up and down" };
    static const char* const WHICH[F_N] = { "Roll stick", "Pitch stick", "Yaw stick", "Throttle stick" };
    if (ground()) info_card(S.ground == G_SAIL ? "Pick the stick for the rudder and the one for the sail winch (usually the throttle stick)."
                                               : "Pick the steering control and the throttle. A wheel and trigger, or two sticks, both work.", MUTED);
    for (int f = 0; f < F_N; f++) {
        if (!fn_used(f)) continue;
        char ti[32]; if (ground()) snprintf(ti, sizeof ti, "%s control", fn_name(f)); else snprintf(ti, sizeof ti, "%s", WHICH[f]);
        lv_obj_t* r = row_card(c.list, ti, ground() ? (f == F_ROLL ? "Move it left and right" : "Move it up and down") : SUB[f], &c.liveHint[f]); learn_btn(r, learn_fn_click, (void*)(intptr_t)f, none_fn_click);
        char b[32]; axis_text(S.fn[f], b, sizeof b); set_text_if_changed(c.liveHint[f], b);
    }
}

// ── 2. direction ──
void cb_rev(bool on, void* u) { S.fn[(int)(intptr_t)u].rev = on; }
void build_dir() {
    info_card(ground() ? "Move each control and watch the value: steering right and throttle forward should read positive. "
                         "Test with the wheels off the ground / the boat out of the water."
                       : "Move each stick and watch the value. Flip Reverse so that right, back and up read positive. Test the surfaces with props off.", MUTED);
    for (int f = 0; f < F_N; f++) {
        if (!fn_used(f)) continue;
        char t[24]; snprintf(t, sizeof t, "Reverse %s", fn_name(f));
        lv_obj_t* r = row_card(c.list, t, "", &c.liveHint[f]);
        add_sw(switch_create(r, S.fn[f].rev, cb_rev, (void*)(intptr_t)f)); row_right(c.sw[c.nsw - 1]);
    }
}

// ── 3. mix ──
void cb_mixA(int32_t v, void*) { S.mixA = v; }
void cb_mixB(int32_t v, void*) { S.mixB = v; }
void cb_swap(bool on, void*) { S.swap = on; }
void build_mix() {
    static const NumSpec sPitch = { 0, 100, 1, 0, "%", "Pitch share" }, sYaw = { 0, 100, 1, 0, "%", "Yaw share" },
                         sRoll = { 0, 100, 1, 0, "%", "Roll share" }, sDiff = { 0, 50, 1, 0, "%", "Yaw differential" };
    lv_obj_t* r;
    if (ground()) {
        static const NumSpec sThr = { 20, 100, 1, 0, "%", "Throttle share" }, sSteer = { 0, 100, 1, 0, "%", "Steering share" };
        info_card(S.ground == G_TANK ? "Each side gets throttle plus or minus steering. Lower shares leave headroom; with full steering at a standstill the model turns on the spot."
                                     : "Steering speeds up the outer motor and slows the inner one. Small values (20-40%) are usual; the rudder still steers too.", MUTED);
        r = row_card(c.list, "Throttle share", "How much throttle each motor gets");
        row_right(num_field_create(r, sThr, S.mixA, cb_mixA, nullptr));
        r = row_card(c.list, "Steering share", S.ground == G_TANK ? "Speed difference when turning" : "Differential thrust");
        row_right(num_field_create(r, sSteer, S.mixB, cb_mixB, nullptr));
        r = row_card(c.list, "Swap left / right", "Flip if it turns the wrong way");
        add_sw(switch_create(r, S.swap, cb_swap, nullptr)); row_right(c.sw[c.nsw - 1]);
        return;
    }
    if (S.layout == L_TWIN) {
        info_card("The mixer cannot scale yaw by throttle, so yaw also moves the motors at idle. Test with props off.", WARN);
        r = row_card(c.list, "Yaw differential", "Power shifted between motors");
        row_right(num_field_create(r, sDiff, S.mixB, cb_mixB, nullptr));
    } else {
        info_card("Smaller shares leave headroom so the two surfaces do not run out of travel when both inputs are used.", MUTED);
        r = row_card(c.list, "Pitch share", "How much pitch each surface gets");
        row_right(num_field_create(r, sPitch, S.mixA, cb_mixA, nullptr));
        const bool vt = S.layout == L_VTAIL;
        r = row_card(c.list, vt ? "Yaw share" : "Roll share", vt ? "Rudder part of each tail" : "Aileron part of each elevon");
        row_right(num_field_create(r, vt ? sYaw : sRoll, S.mixB, cb_mixB, nullptr));
    }
    r = row_card(c.list, "Swap left / right", "Flip if yaw or roll is mirrored");
    add_sw(switch_create(r, S.swap, cb_swap, nullptr)); row_right(c.sw[c.nsw - 1]);
}

// ── motor and ESC (car, boat) ──
void cb_esc(int i, void*) { S.esc = i; c.rebuild = true; }
void cb_spring(int i, void*) { S.spring = i == 0; c.rebuild = true; }
void cb_fwd(int32_t v, void*) { S.fwd = v; }
void cb_rev2(int32_t v, void*) { S.rev = v; }
void cb_thrExpo(int32_t v, void*) { S.thrExpo = v; }
void build_motor() {
    static const char* const ESC[2] = { "Neutral in the middle", "Neutral at the bottom" };
    static const char* const SPR[2] = { "Springs to centre", "Stays where left" };
    static const NumSpec sFwd = { 10, 100, 5, 0, "%", "Forward limit" }, sRev = { 0, 100, 5, 0, "%", "Brake / reverse limit" },
                         sExp = { 0, 60, 5, 0, "%", "Throttle expo" };
    lv_obj_t* r = row_card(c.list, "ESC type", S.esc == ESC_CENTRE ? "Forward / brake / reverse" : "Forward only (airplane-type ESC)");
    row_right(choice_field_create(r, "ESC type", ESC, 2, S.esc, cb_esc, nullptr));
    r = row_card(c.list, "Throttle control", "A trigger or car stick springs back");
    row_right(choice_field_create(r, "Throttle control", SPR, 2, S.spring ? 0 : 1, cb_spring, nullptr));
    const char* info;
    if (S.esc == ESC_CENTRE) info = S.spring ? "Centre = stop, forward = drive, back = brake, then reverse (car ESCs) or reverse straight away (most boat ESCs)."
                                             : "Centre = stop. The throttle stick does not spring back: park it in the middle before switching on. The start-up check waits for that.";
    else info = S.spring ? "Only the forward half of the control is used: centre and below = stop."
                         : "Bottom = stop, top = full power. Usual for fast electric boats with an airplane ESC.";
    info_card(info, S.esc == ESC_CENTRE && !S.spring ? WARN : MUTED);
    r = row_card(c.list, "Forward limit", "Top speed (power)");
    row_right(num_field_create(r, sFwd, S.fwd, cb_fwd, nullptr));
    if (S.esc == ESC_CENTRE) {
        r = row_card(c.list, "Brake / reverse", S.vehicle == V_BOAT ? "Reverse power" : "Brake and reverse travel");
        row_right(num_field_create(r, sRev, S.rev, cb_rev2, nullptr));
    }
    r = row_card(c.list, "Throttle expo", "Finer control at low speed");
    row_right(num_field_create(r, sExp, S.thrExpo, cb_thrExpo, nullptr));
}

// ── 4. feel, safety ──
void cb_feel(int i, void*) { S.feel = i; }
void cb_thrfs(bool on, void*) { S.thrFs = on; }
void cb_steerExpo(int32_t v, void*) { S.steerExpo = v; }
void cb_steerRate(int32_t v, void*) { S.steerRate = v; }
void build_feel() {
    static const char* const OPTS[4] = { "Linear", "Soft centre", "Softer centre", "Sharp centre" };
    if (ground()) {
        static const NumSpec sExp = { 0, 60, 5, 0, "%", "Steering expo" }, sRate = { 30, 100, 5, 0, "%", "Steering travel" };
        const char* nm = fn_name(F_ROLL);
        char t[32];
        if (S.ground != G_TANK) {
            snprintf(t, sizeof t, "%s expo", nm);
            lv_obj_t* r = row_card(c.list, t, "Softer around the centre");
            row_right(num_field_create(r, sExp, S.steerExpo, cb_steerExpo, nullptr));
            snprintf(t, sizeof t, "%s travel", nm);
            r = row_card(c.list, t, "Less = gentler (dual rate)");
            row_right(num_field_create(r, sRate, S.steerRate, cb_steerRate, nullptr));
            info_card("Set the servo end points on the model first: steering travel below 100% only makes the turns gentler, it does not protect a binding servo.", MUTED);
        }
        lv_obj_t* r = row_card(c.list, "Failsafe", S.ground == G_SAIL ? "Rudder centred if the link is lost" : "Motor stops, steering centred");
        add_sw(switch_create(r, S.thrFs, cb_thrfs, nullptr)); row_right(c.sw[c.nsw - 1]);
        if (has_motor()) info_card("The start-up throttle check is moved to the throttle channel: no power until the throttle is at neutral.", MUTED);
        return;
    }
    lv_obj_t* r = row_card(c.list, "Stick feel", "Expo on roll, pitch and yaw");
    row_right(choice_field_create(r, "Stick feel", OPTS, 4, S.feel, cb_feel, nullptr));
    r = row_card(c.list, "Throttle safety", "Motor low if the link is lost");
    add_sw(switch_create(r, S.thrFs, cb_thrfs, nullptr)); row_right(c.sw[c.nsw - 1]);
}

// ── 5. switches ──
void learned_aux(bool ok, const TeachResult& r, void* u) {
    if (!ok || !c.open) return;
    int i = (int)(intptr_t)u; S.aux[i].type = r.type; S.aux[i].index = r.index;
    char b[24]; aux_text(S.aux[i], b, sizeof b); if (c.auxHint[i]) set_text_if_changed(c.auxHint[i], b);
}
void learn_aux_click(lv_event_t* e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e); char t[48]; snprintf(t, sizeof t, "Learn  -  CH%d switch", aux_base() + 1 + i);
    learn_start(t, TEACH_ANY, learned_aux, (void*)(intptr_t)i);
}
void none_aux_click(lv_event_t* e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e); S.aux[i] = Aux{}; if (c.auxHint[i]) set_text_if_changed(c.auxHint[i], "Not assigned");
}
void cb_auxn(int i, void*) { S.auxN = i; for (int k = 0; k < 4; k++) vis(c.auxRow[k], k < i); }
void cb_auxmode(int i, void*) { S.auxToggle = i == 1; }
void build_aux() {
    static char nb[4][16]; static const char* N[5];
    const int b = aux_base() + 1; N[0] = "None";
    for (int i = 1; i <= 4; i++) { if (i == 1) snprintf(nb[0], sizeof nb[0], "1  (CH%d)", b); else snprintf(nb[i - 1], sizeof nb[i - 1], "%d  (CH%d-%d)", i, b, b + i - 1); N[i] = nb[i - 1]; }
    static const char* const M[2] = { "Hold", "Toggle" };
    if (ground()) {
        const char* tip = S.vehicle == V_CAR
            ? (S.ground == G_TANK ? "Typical extras: turret, gun / recoil, lights, sound unit." :
               "Typical extras: lights, 2-speed gearbox, diff locks, winch, a steering gyro's gain (use a pot), sound unit.")
            : (S.ground == G_SAIL ? "Typical extras: jib winch, lights." : "Typical extras: lights, bilge pump, horn, smoke, water cannon.");
        info_card(tip, MUTED);
    }
    lv_obj_t* r = row_card(c.list, "Extra channels", ground() ? "Lights, gearbox, winch..." : "Arm, mode and other switches");
    row_right(choice_field_create(r, "Extra channels", N, 5, S.auxN, cb_auxn, nullptr));
    r = row_card(c.list, "Buttons act as", "Hold = on while pressed");
    row_right(choice_field_create(r, "Buttons act as", M, 2, S.auxToggle ? 1 : 0, cb_auxmode, nullptr));
    for (int k = 0; k < 4; k++) {
        char t[24]; snprintf(t, sizeof t, "CH%d  switch", b + k);
        r = row_card(c.list, t, "", &c.auxHint[k]); c.auxRow[k] = r; learn_btn(r, learn_aux_click, (void*)(intptr_t)k, none_aux_click);
        char b[24]; aux_text(S.aux[k], b, sizeof b); set_text_if_changed(c.auxHint[k], b); vis(r, k < S.auxN);
    }
}

// ── 6. trim ──
void learned_trim(bool ok, const TeachResult& r, void* u) {
    if (!ok || !c.open || r.type != SRC_BUTTON) return;
    int k = (int)(intptr_t)u, gi = k / 2; if (k & 1) S.tDn[gi] = r.index; else S.tUp[gi] = r.index;
    char b[24]; btn_text(r.index, b, sizeof b); if (c.trimHint[k]) set_text_if_changed(c.trimHint[k], b);
}
void learn_trim_click(lv_event_t* e) {
    int k = (int)(intptr_t)lv_event_get_user_data(e); Grp g[3]; make_groups(g); char t[56]; snprintf(t, sizeof t, "Learn  -  %s trim %s", g[k / 2].name, (k & 1) ? "-" : "+");
    learn_start(t, TEACH_BUTTON_ONLY, learned_trim, (void*)(intptr_t)k);
}
void none_trim_click(lv_event_t* e) {
    int k = (int)(intptr_t)lv_event_get_user_data(e), gi = k / 2; if (k & 1) S.tDn[gi] = LINK_TRIM_BTN_NONE; else S.tUp[gi] = LINK_TRIM_BTN_NONE;
    if (c.trimHint[k]) set_text_if_changed(c.trimHint[k], "Not assigned");
}
void show_trim_rows() {
    Grp g[3]; int n = make_groups(g);
    for (int k = 0; k < 6; k++) vis(c.trimRow[k], S.trimOn && (k / 2) < n);
    vis(c.trimOpt[0], S.trimOn); vis(c.trimOpt[1], S.trimOn && !ground() && (S.layout == L_VTAIL || S.layout == L_WING));
}
void retitle_groups() {
    Grp g[3]; int n = make_groups(g);
    for (int gi = 0; gi < n; gi++) for (int d = 0; d < 2; d++) {
        char t[48]; snprintf(t, sizeof t, "%s trim %s", g[gi].name, d ? "-" : "+");
        if (c.trimRow[gi * 2 + d]) set_title(lv_obj_get_child(c.trimRow[gi * 2 + d], 0), t);
    }
}
void cb_trimon(bool on, void*) { S.trimOn = on; show_trim_rows(); }
void cb_tstep(int32_t v, void*) { S.trimStep = v; }
void cb_mixedtrim(int i, void*) { S.mixedTrim = i; retitle_groups(); }
void build_trim() {
    static const NumSpec sStep = { 1, 25, 1, 0, "%", "Trim step" };
    static const char* const VT[2] = { "Pitch", "Yaw" }; static const char* const WG[2] = { "Pitch", "Roll" };
    lv_obj_t* r = row_card(c.list, "Trim buttons", "Nudge the centre with buttons");
    add_sw(switch_create(r, S.trimOn, cb_trimon, nullptr)); row_right(c.sw[c.nsw - 1]);
    r = row_card(c.list, "Trim step", "Percent per press"); c.trimOpt[0] = r;
    row_right(num_field_create(r, sStep, S.trimStep, cb_tstep, nullptr));
    r = row_card(c.list, "Mixed surfaces", "Both surfaces share one trim"); c.trimOpt[1] = r;
    row_right(choice_field_create(r, "Mixed surfaces", S.layout == L_VTAIL ? VT : WG, 2, S.mixedTrim, cb_mixedtrim, nullptr));
    Grp g[3]; int n = make_groups(g);
    for (int k = 0; k < 6; k++) {
        char t[48]; if ((k / 2) < n) snprintf(t, sizeof t, "%s trim %s", g[k / 2].name, (k & 1) ? "-" : "+"); else snprintf(t, sizeof t, "-");
        r = row_card(c.list, t, "", &c.trimHint[k]); c.trimRow[k] = r; learn_btn(r, learn_trim_click, (void*)(intptr_t)k, none_trim_click);
        char b[24]; btn_text((k & 1) ? S.tDn[k / 2] : S.tUp[k / 2], b, sizeof b); set_text_if_changed(c.trimHint[k], b);
    }
    show_trim_rows();
}

// ── 7. summary ──
void sum_text(const Out& o, char* b, size_t n) {
    int k = 0; b[0] = 0;
    if (o.nit == 0) { snprintf(b, n, "Skipped - channel left unchanged"); return; }
    for (int i = 0; i < o.nit; i++) k += snprintf(b + k, n - k, "%s%s %+d%%", i ? ", " : "", fn_name(o.it[i].fn), o.it[i].pct);
    if (o.cfg.curve_on && k < (int)n - 40) k += snprintf(b + k, n - k, "  -  curve %d/%d/%d/%d/%d", o.cfg.curve[0], o.cfg.curve[1], o.cfg.curve[2], o.cfg.curve[3], o.cfg.curve[4]);
    else if (o.cfg.expo && k < (int)n - 16) k += snprintf(b + k, n - k, "  -  expo %d", o.cfg.expo);
    if (o.cfg.weight != 100 && k < (int)n - 16) k += snprintf(b + k, n - k, "  -  %d%%", o.cfg.weight);
    if (o.cfg.trim_up != LINK_TRIM_BTN_NONE || o.cfg.trim_dn != LINK_TRIM_BTN_NONE) snprintf(b + k, n - k, "  -  trim buttons");
}
lv_obj_t* sum_card(const char* ttl, const char* txt) {
    lv_obj_t* card = make_card(c.list, 0, 0, 464, SY(54), SY(16)); lv_obj_remove_flag(card, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t* t = make_title(card, ttl, F16, TEXT); lv_obj_align(t, LV_ALIGN_LEFT_MID, 18, -SY(10));
    lv_obj_t* h = make_label(card, txt, F12, MUTED); lv_label_set_long_mode(h, LV_LABEL_LONG_DOT); lv_obj_set_size(h, 430, LH(16)); lv_obj_align(h, LV_ALIGN_LEFT_MID, 18, SY(11));
    return card;
}
void build_review() {
    char w[260]; int k = 0; w[0] = 0;
    char miss[64]; int mk = 0; miss[0] = 0;
    for (int f = 0; f < F_N; f++) if (fn_used(f) && !S.fn[f].set) mk += snprintf(miss + mk, sizeof miss - mk, "%s%s", mk ? ", " : "", fn_name(f));
    if (mk) k += snprintf(w + k, sizeof w - k, "Skipped (not assigned): %s. ", miss);
    for (int a = 0; a < F_N; a++) for (int b = a + 1; b < F_N; b++)
        if (fn_used(a) && fn_used(b) && S.fn[a].set && S.fn[b].set && S.fn[a].axis == S.fn[b].axis && k < 200) k += snprintf(w + k, sizeof w - k, "%s and %s share one axis. ", fn_name(a), fn_name(b));
    if (!ground() && S.layout == L_TWIN && k < 200) k += snprintf(w + k, sizeof w - k, "Yaw moves the motors at idle: props off for tests. ");
    if (ground() && (S.ground == G_TANK || S.ground == G_BOAT_TWIN) && k < 200) k += snprintf(w + k, sizeof w - k, "Steering moves the motors even at a standstill: test with the model lifted. ");
    if (ground() && has_motor() && S.esc == ESC_CENTRE && k < 200) k += snprintf(w + k, sizeof w - k, "Calibrate the ESC's neutral and end points with this setup. ");
    if (!k) snprintf(w, sizeof w, "Looks complete. Applying creates the inputs and mixes of the model; limits and subtrims stay. Press Save afterwards to keep it.");
    bool warn = mk || (k && strstr(w, "share one axis"));
    info_card(w, warn ? WARN : (k ? MUTED : OK));
    Out out[4]; make_plan(out);
    const int ns = nslots();
    for (int pos = 0; pos < ns; pos++) {
        int s = 0; for (int q = 0; q < ns; q++) if (pos_of(q) == pos) s = q;
        char t[48], b[120]; snprintf(t, sizeof t, "CH%d  %s", pos + 1, slot_name(s)); sum_text(out[s], b, sizeof b); sum_card(t, b);
    }
    int tc = thr_channel();
    if (tc >= 0 && c.m->global.thr_check) {
        char b[80]; snprintf(b, sizeof b, "Watches CH%d: no power until it is at %s", tc + 1, (ground() && S.esc == ESC_CENTRE) ? "neutral (centre)" : "idle");
        sum_card("Start-up throttle check", b);
    }
    for (int i = 0; i < S.auxN; i++) {
        char t[24], b[48]; snprintf(t, sizeof t, "CH%d  switch", aux_base() + 1 + i);
        if (S.aux[i].type == SRC_NONE) snprintf(b, sizeof b, "Not assigned - channel left unchanged");
        else { aux_text(S.aux[i], b, sizeof b); size_t l = strlen(b); snprintf(b + l, sizeof b - l, "%s", S.aux[i].type == SRC_BUTTON ? (S.auxToggle ? "  -  toggle" : "  -  hold") : ""); }
        sum_card(t, b);
    }
}

// ── changing step ──
void show_step() {
    c.rebuild = false;
    lv_obj_clean(c.list); c.nbtn = c.nsw = 0; c.desc = nullptr; for (int i = 0; i < 8; i++) c.none[i] = nullptr;
    for (int i = 0; i < 4; i++) { c.liveHint[i] = nullptr; c.auxRow[i] = c.auxHint[i] = nullptr; }
    for (int i = 0; i < 6; i++) c.trimRow[i] = c.trimHint[i] = nullptr;
    c.trimOpt[0] = c.trimOpt[1] = nullptr;
    switch (c.step) {
    case S_MODEL: build_model(); break; case S_STICKS: build_sticks(); break; case S_DIR: build_dir(); break; case S_MIX: build_mix(); break;
    case S_MOTOR: build_motor(); break;
    case S_FEEL: build_feel(); break; case S_AUX: build_aux(); break; case S_TRIM: build_trim(); break; default: build_review(); break;
    }
    lv_obj_scroll_to_y(c.list, 0, LV_ANIM_OFF);
    char b[40]; set_title(c.title, STEP_NAME[c.step]);
    snprintf(b, sizeof b, "Step %d of %d", vis_index(c.step) + 1, vis_total()); set_text_if_changed(c.count, b);
    lv_bar_set_value(c.bar, (vis_index(c.step) + 1) * 100 / vis_total(), LV_ANIM_ON);
    vis(c.skip, c.step != S_REVIEW);
    set_btn_text(c.back, c.step == S_MODEL ? "Exit" : LV_SYMBOL_LEFT "  Back");
    set_btn_text(c.next, c.step == S_REVIEW ? LV_SYMBOL_OK "  Apply" : "Next  " LV_SYMBOL_RIGHT);
}
// The input and trim belonging to the functions (EdgeTX default: I1 Ail / T1, I2 Ele / T2, I3 Thr / T3, I4 Rud / T4)
int fn_input(int f) { return f == F_ROLL ? 0 : f == F_PITCH ? 1 : f == F_THR ? 2 : 3; }
void apply_done(bool ok, void*) {
    if (!ok || !c.open) return;
    Out out[4]; make_plan(out);
    Model& m = *c.m; LinkClient& L = *c.link;
    // the model's inputs and mixers are new (as with a new EdgeTX model); the end points and subtrim of the outputs are kept
    for (int k = 0; k < EXPO_MAX; k++) if (m.expo[k].src_type) L.setExpo((uint8_t)k, WireExpo{});
    for (int k = 0; k < MIXL_MAX; k++) if (m.mixl[k].src_type) L.setMixLine((uint8_t)k, WireMixLine{});
    static const char* const IN_AIR[4] = { "Ail", "Ele", "Thr", "Rud" };
    int ne = 0, nm = 0;
    // 1. inputs: the assigned sticks with their own trims; the feel of the steering / sticks (expo, travel) is here
    for (int f = 0; f < F_N; f++) {
        if (!fn_used(f) || !S.fn[f].set) continue;
        int in = fn_input(f);
        WireName nmw{}; const char* nn = ground() ? (f == F_ROLL ? (S.vehicle == V_BOAT ? "Rud" : "Str") : f == F_PITCH ? "Sail" : "Thr") : IN_AIR[in];
        io_set_name(nmw.name, IO_NAME, nn); L.setInputName((uint8_t)in, nmw);
        WireExpo e{}; e.chn = (uint8_t)in; e.src_type = LSO_AXIS; e.src_idx = S.fn[f].axis; e.weight = 100; e.curve = { CURVE_EXPO, 0 }; e.trim = (uint8_t)(in + 1);
        if (ground() && f == F_ROLL) { e.curve.value = (int8_t)S.steerExpo; e.weight = (int16_t)S.steerRate; }
        else if (!ground() && f != F_THR) e.curve.value = FEEL_EXPO[S.feel];
        L.setExpo((uint8_t)ne++, e);
    }
    // 2. mixers: the items of the planned channels (the reversal is in the sign of the weight)
    bool usedCurve = false;
    for (int s = 0; s < nslots(); s++) {
        int pos = pos_of(s);
        for (int k = 0; k < out[s].nit; k++) {
            WireMixLine l{}; l.dest = (uint8_t)pos; l.src_type = LSO_INPUT; l.src_idx = (uint8_t)fn_input(out[s].it[k].fn);
            l.weight = out[s].it[k].pct; l.curve = { CURVE_DIFF, 0 };
            if (nm < MIXL_MAX) L.setMixLine((uint8_t)nm++, l);
        }
        if (!out[s].nit) continue;
        // 3. output: name, failsafe, and the motor's curve (the EdgeTX output curve, CV1)
        WireOutput o = m.out[pos];
        char sn[IO_NAME + 1]; snprintf(sn, sizeof sn, "%.8s", slot_name(s)); io_set_name(o.name, IO_NAME, sn);
        o.fs_mode = out[s].cfg.fs_mode; o.fs_value = out[s].cfg.fs_value;
        o.curve = 0;
        if (out[s].cfg.curve_on) {
            WireCurve cv = curve_default(); memcpy(cv.y, out[s].cfg.curve, 5); io_set_name(cv.name, CURVE_NAME, "Motor");
            L.setCurve(0, cv); o.curve = 1; usedCurve = true;
        }
        L.setOutput((uint8_t)pos, o);
    }
    (void)usedCurve;
    // switch channels
    for (int i = 0; i < S.auxN; i++) {
        const Aux& a = S.aux[i]; if (a.type == SRC_NONE) continue;
        WireMixLine l{}; l.dest = (uint8_t)(aux_base() + i); l.src_type = a.type; l.src_idx = a.index; l.weight = 100; l.curve = { CURVE_DIFF, 0 };
        if (a.type == SRC_BUTTON && S.auxToggle) l.flags |= MIXL_STICKY;
        if (nm < MIXL_MAX) L.setMixLine((uint8_t)nm++, l);
    }
    // trim buttons: the radio's buttons T1..T4 according to the functions, the step belongs to the model
    if (S.trimOn) {
        Grp g[3]; int n = make_groups(g);
        WireTrimBtns tb = m.tbtn;
        for (int gi = 0; gi < n; gi++) {
            if (S.tUp[gi] == LINK_TRIM_BTN_NONE && S.tDn[gi] == LINK_TRIM_BTN_NONE) continue;
            int t = fn_input(g[gi].fn); tb.up[t] = S.tUp[gi]; tb.dn[t] = S.tDn[gi];
        }
        L.setTrimBtns(tb);
        WireTrims tr = m.trims; tr.step = (uint8_t)S.trimStep; L.setTrims(tr);
    }
    // the start-up throttle check should watch the real throttle channel (the rest position is its failsafe value)
    int tc = thr_channel();
    if (tc >= 0 && c.m->global.thr_ch != tc) { WireGlobal gl = c.m->global; gl.thr_ch = (uint8_t)tc; c.link->setGlobal(gl); }
    toast(LV_SYMBOL_OK "  Setup applied - press Save to keep it", OK);
    wizard_close(); if (c.onBack) c.onBack();
}
void next_click(lv_event_t*) {
    if (c.step == S_REVIEW) {
        static char msg[160]; snprintf(msg, sizeof msg, "The model's inputs and mixes are replaced; CH1-%d get new names, failsafe and output curves. Limits and subtrims stay.", nslots());
        dialog_confirm("Apply this setup?", msg, "Apply", ACC, false, apply_done, nullptr); return;
    }
    c.step = step_move(c.step, 1); show_step();
}
void skip_click(lv_event_t*) {
    if (c.step == S_AUX) S.auxN = 0;           // skipped step = this function is switched off
    if (c.step == S_TRIM) S.trimOn = false;
    c.step = step_move(c.step, 1); show_step();
}
void back_click(lv_event_t*) {
    if (c.step == S_MODEL) { wizard_close(); if (c.onBack) c.onBack(); return; }
    c.step = step_move(c.step, -1); show_step();
}
} // namespace

void wizard_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)()) {
    c.m = m; c.link = link; c.onBack = onBack;
    if (!parent) return;                            // only the references: the page is built when first opened (ui.cpp, need())
    c.page = make_plain(parent, 0, 0, SCR_W, CONTENT_H); lv_obj_add_flag(c.page, LV_OBJ_FLAG_HIDDEN);
    c.back = pill_button(c.page, "Exit", 92, 0, SY(38)); lv_obj_set_pos(c.back, 6, 3); lv_obj_add_event_cb(c.back, back_click, LV_EVENT_CLICKED, nullptr); lv_obj_add_flag(c.back, LV_OBJ_FLAG_USER_2);
    c.title = make_title(c.page, "Model type", F16, TEXT); lv_obj_set_pos(c.title, 106, HEAD_H < 45 ? 0 : 4);
    c.count = make_label(c.page, "", F12, MUTED); lv_obj_set_pos(c.count, 106, HEAD_H < 45 ? 15 : 26);
    c.skip = pill_button(c.page, "Skip", 84, 0, SY(38)); lv_obj_set_pos(c.skip, 276, 3); lv_obj_add_event_cb(c.skip, skip_click, LV_EVENT_CLICKED, nullptr);
    c.next = pill_button(c.page, "Next", 108, ACC, SY(38)); lv_obj_set_pos(c.next, 366, 3); lv_obj_add_event_cb(c.next, next_click, LV_EVENT_CLICKED, nullptr);
    c.bar = make_bar(c.page, 468, SY(4), false, ACC2, ACC, 0, 100); lv_obj_set_pos(c.bar, 6, SY(43));
    c.list = make_list(c.page, HEAD_H, CONTENT_H - HEAD_H);
}
void wizard_open() {
    reset_state(); c.open = true; c.step = S_MODEL;
    lv_obj_remove_flag(c.page, LV_OBJ_FLAG_HIDDEN); show_step(); fx_reveal(c.page, FX_FWD);
}
void wizard_close() { if (!c.open) return; c.open = false; lv_obj_add_flag(c.page, LV_OBJ_FLAG_HIDDEN); }
bool wizard_is_open() { return c.open; }
void wizard_refresh() {}
void wizard_update() {
    if (c.open && c.rebuild) { int y = lv_obj_get_scroll_y(c.list); show_step(); lv_obj_update_layout(c.list); lv_obj_scroll_to_y(c.list, y, LV_ANIM_OFF); }
    if (!c.open || (c.step != S_STICKS && c.step != S_DIR)) return;
    const WireFast& f = c.m->fast;
    for (int i = 0; i < F_N; i++) {
        if (!c.liveHint[i]) continue;
        char b[40], a[24]; axis_text(S.fn[i], a, sizeof a);
        if (S.fn[i].set && S.fn[i].axis < f.num_axes) { int v = f.axes[S.fn[i].axis] * 100 / 32768; if (S.fn[i].rev) v = -v; snprintf(b, sizeof b, "%s  -  %+d%%", a, v); }
        else snprintf(b, sizeof b, "%s", a);
        set_text_if_changed(c.liveHint[i], b);
    }
}
int wizard_dbg_step() { return vis_index(c.step); }
const char* wizard_dbg_step_name() { return STEP_NAME[c.step]; }
void wizard_dbg_assign(int fn, int axis) { if (fn >= 0 && fn < F_N) { S.fn[fn].set = axis >= 0; S.fn[fn].axis = (uint8_t)(axis < 0 ? 0 : axis); } }
void wizard_dbg_aux(int i, int type, int index) { if (i >= 0 && i < 4) { S.aux[i].type = (uint8_t)type; S.aux[i].index = (uint8_t)index; } }
lv_obj_t* wizard_dbg_next() { return c.next; }
lv_obj_t* wizard_dbg_back() { return c.back; }
lv_obj_t* wizard_dbg_skip() { return c.skip; }
lv_obj_t* wizard_dbg_none(int i) { return (i >= 0 && i < 8) ? c.none[i] : nullptr; }
lv_obj_t* wizard_dbg_btn(int i) { return (i >= 0 && i < c.nbtn) ? c.btn[i] : nullptr; }
lv_obj_t* wizard_dbg_switch(int i) { return (i >= 0 && i < c.nsw) ? c.sw[i] : nullptr; }

} // namespace ui
