// The structure of the model follows EdgeTX; shared by the engine and the display (link, library):
//
//   Radio     the taught hardware (Controls: names of axes, buttons and pots; the trim buttons for T1..T8) and the
//             calibration. Only naming and button layout: sources are stored as the raw source (type + index).
//   Curves    CV1..CV16: curve of 2..17 points, "standard" (even x) or "custom" (adjustable x), with smoothing.
//   Inputs    I1..I16, several lines per input (WireExpo): the first line whose switch is on gives the value:
//             source -> curve (Diff / Expo / Func / CVn) -> weight -> offset, and the line's trim (T1..T8 or off).
//   Mixes     lines (WireMixLine) for the channels, in order: source -> curve -> weight -> offset, with a switch,
//             delay and slow; Add / Multiply / Replace.
//   Outputs   CH1..CH16: curve, subtrim, min / max (scales, like EdgeTX), direction, failsafe.
#pragma once
#include <stdint.h>
#include <string.h>
#include "logic.h"

#define NUM_INPUTS   16
#define NUM_OUTPUTS  16
#define EXPO_MAX     64          // input lines (EdgeTX MAX_EXPOS)
#define MIXL_MAX     64          // mix lines (EdgeTX MAX_MIXERS)
#define CURVE_MAX    16
#define CURVE_PTS    17
#define TRIM_MAX     8           // T1..T8
#define CTL_MAX      24
#define IO_NAME      8           // name of the input / output (may be 8 characters without a terminator)
#define CTL_NAME     10
#define CURVE_NAME   6

// Sources in the lines: LsOp (logic.h), including LSO_MAX, LSO_INPUT, LSO_TRIM, LSO_GVAR
#define MIXL_SRC_MAX LSO_MAX

// Weight and offset: a number or a global variable: GV_REF + n = GVn, -(GV_REF + n) = -GVn (n = 1..9), as in EdgeTX
#define GV_REF 1000
static inline bool gv_ref(int v) { int a = v < 0 ? -v : v; return a > GV_REF && a <= GV_REF + GVAR_MAX; }
static inline bool wval_ok(int v, int lo, int hi) { return (v >= lo && v <= hi) || gv_ref(v); }

// Curve reference (EdgeTX CurveRef)
enum CurveKind : uint8_t { CURVE_DIFF = 0, CURVE_EXPO = 1, CURVE_FUNC = 2, CURVE_CUSTOM = 3 };
enum CurveFunc : uint8_t { FN_NONE = 0, FN_X_GT0, FN_X_LT0, FN_ABS_X, FN_F_GT0, FN_F_LT0, FN_ABS_F, FN_COUNT };   // x>0, x<0, |x|, f>0, f<0, |f|

// Flags
#define EXPO_SW_INV  0x01        // the switch is negated
#define MIXL_SW_INV  0x01        // the switch is negated
#define MIXL_NO_TRIM 0x02        // for an input source: without the trim (EdgeTX "Include trim" off)
#define MIXL_STICKY  0x04        // for a switch source: toggles on every press (on / off) - AnyTx extension
enum MixMltpx : uint8_t { MLTPX_ADD = 0, MLTPX_MUL = 1, MLTPX_REPL = 2 };
#define OUT_REVERSE  0x01

// Trim button codes (the radio's trim buttons): 0..31 input button, 0x40.. virtual, 0x50.. panel button
#ifndef TRIM_BTN_NONE
#define TRIM_BTN_NONE   0xFF
#define TRIM_BTN_VIRT0  0x40
#define TRIM_BTN_PANEL0 0x50
#endif

#pragma pack(push, 1)
struct WireCurveRef { uint8_t type; int8_t value; };    // DIFF / EXPO: -100..100, FUNC: FN_*, CUSTOM: ±1..16 (negative: mirrored input, "!CV")
struct WireCurve {               // 41 bytes
    uint8_t type;                // 0 standard (even x), 1 custom (the x of the inner points is adjustable)
    uint8_t smooth;              // 1: smooth (Hermite), 0: straight segments
    uint8_t points;              // 2..17
    char    name[CURVE_NAME];
    int8_t  y[CURVE_PTS];        // -100..100
    int8_t  x[CURVE_PTS - 2];    // custom: x of the inner points, strictly increasing, -100 < x < 100
};
struct WireExpo {                // 13 bytes: one input line
    uint8_t      chn;            // the input 0..15
    uint8_t      src_type, src_idx;   // 0 = empty line
    int16_t      weight;         // -100..100 % or ±GVn
    int16_t      offset;         // -100..100 % or ±GVn
    WireCurveRef curve;
    uint8_t      sw_type, sw_idx;     // 0 = always
    uint8_t      flags;          // EXPO_*
    uint8_t      trim;           // 0 none, 1..8 = T1..T8
};
struct WireGVar {                // 14 bytes: global variable
    char    name[CURVE_NAME];
    int16_t value;               // min..max
    int16_t min, max;            // -1024..1024
    uint8_t prec;                // 0: integer, 1: one decimal (when displayed; 105 = 10.5)
    uint8_t popup;               // 1: the display pops it up on a change
};
struct WireMixLine {             // 17 bytes
    uint8_t      dest;           // the channel 0..15
    uint8_t      src_type, src_idx;   // LSO_INPUT, LsOp, LSO_TRIM or MIXL_SRC_MAX; 0 = empty line
    int16_t      weight;         // -500..500 % or ±GVn
    int16_t      offset;         // -500..500 % or ±GVn
    WireCurveRef curve;
    uint8_t      sw_type, sw_idx;
    uint8_t      flags;          // MIXL_*
    uint8_t      mltpx;          // MixMltpx
    uint8_t      delay_up, delay_dn;  // 0.1 s: waits this long after the switch goes on / off
    uint8_t      slow_up, slow_dn;    // 0.1 s for the full travel (-100..100 %)
};
struct WireOutput {              // 16 bytes
    char     name[IO_NAME];
    uint8_t  flags;              // OUT_*
    int8_t   min, max;           // -100..0, 0..100 % (the output is scaled to this, as in EdgeTX)
    int16_t  subtrim;            // 0,1 %, -1000..1000
    int8_t   curve;              // 0 none, ±1..16 = (mirrored) CVn
    uint8_t  fs_mode;            // 0 hold, 1 value
    int8_t   fs_value;           // -100..100 %
};
struct WireControl {             // 13 bytes
    char     name[CTL_NAME];
    uint8_t  type, idx;          // LSO_AXIS, LSO_BUTTON, LSO_PAXIS, LSO_PBTN; type 0 = empty
    uint8_t  trim;               // trim of the axis: 0 none, 1..8 = T1..T8 (its buttons are in the radio's WireTrimBtns)
};
struct WireTrims {               // 9 bytes: the model's trims
    int8_t   v[TRIM_MAX];        // -100..100 %
    uint8_t  step;               // 1..25 % / press
};
struct WireTrimBtns {            // 16 bytes: the radio's trim buttons
    uint8_t  up[TRIM_MAX], dn[TRIM_MAX];
};
struct WireName { char name[IO_NAME]; };
#pragma pack(pop)
static_assert(sizeof(WireCurve) == 41 && sizeof(WireExpo) == 13 && sizeof(WireGVar) == 14 && sizeof(WireMixLine) == 17 && sizeof(WireOutput) == 16 &&
              sizeof(WireControl) == 13 && sizeof(WireTrims) == 9 && sizeof(WireTrimBtns) == 16, "model_def sizes");

// ── validity and defaults ──
static inline bool trim_code_ok(uint8_t b) { return b == TRIM_BTN_NONE || b < 32 || (b >= TRIM_BTN_VIRT0 && b < TRIM_BTN_VIRT0 + 16) || (b >= TRIM_BTN_PANEL0 && b < TRIM_BTN_PANEL0 + 21); }
static inline bool name_ok(const char* n, int len) { for (int i = 0; i < len && n[i]; i++) if ((unsigned char)n[i] < 32 || (unsigned char)n[i] > 126) return false; return true; }
static inline int  src_count(uint8_t t) { return ls_op_count(t); }
static inline bool src_is_switch(uint8_t t) { return ls_op_bool(t); }
// Source of an input line: raw control (analog or switch), trim or MAX; not a channel / telemetry / timer / input
static inline bool expo_src_ok(uint8_t t, uint8_t i) {
    if (t == LSO_MAX) return i == 0;
    if (t == LSO_CHANNEL || t == LSO_TELEM || t == LSO_TIMER || t == LSO_INPUT) return false;
    return (ls_op_analog(t) || ls_op_bool(t)) && i < ls_op_count(t);
}
static inline bool mixl_src_ok(uint8_t t, uint8_t i) {
    if (t == LSO_MAX) return i == 0;
    if (t == LSO_TELEM || t == LSO_TIMER) return false;
    return (ls_op_analog(t) || ls_op_bool(t)) && i < ls_op_count(t);
}
static inline bool curveref_valid(const WireCurveRef& c) {
    switch (c.type) {
        case CURVE_DIFF: case CURVE_EXPO: return c.value >= -100 && c.value <= 100;
        case CURVE_FUNC:   return c.value >= 0 && c.value < FN_COUNT;
        case CURVE_CUSTOM: return c.value != 0 && c.value >= -CURVE_MAX && c.value <= CURVE_MAX;
        default: return false;
    }
}
static inline bool sw_ok(uint8_t t, uint8_t i) { return t == LSO_NONE || ls_op_valid(t, i, false); }
#define MODEL_IMG_NAME 48   // = LINK_IMG_NAME = HOME_IMG_NAME
// File name of the model's picture: empty, or visible ASCII without a path (/ \\ :) and not a hidden file (.)
static inline bool img_name_ok(const char* n, size_t max) {
    if (!n[0]) return true;
    if (n[0] == '.') return false;
    for (size_t i = 0; i < max; i++) { char c = n[i]; if (!c) return true; if ((unsigned char)c < 32 || (unsigned char)c > 126 || c == '/' || c == '\\' || c == ':') return false; }
    return false;   // no terminator
}
static inline bool expo_valid(const WireExpo& e) {
    if (e.src_type == LSO_NONE) return true;
    return e.chn < NUM_INPUTS && expo_src_ok(e.src_type, e.src_idx) && wval_ok(e.weight, -100, 100) && wval_ok(e.offset, -100, 100) &&
           curveref_valid(e.curve) && sw_ok(e.sw_type, e.sw_idx) && (e.flags & ~EXPO_SW_INV) == 0 && e.trim <= TRIM_MAX;
}
static inline bool mixl_valid(const WireMixLine& m) {
    if (m.src_type == LSO_NONE) return true;                    // empty line (the other fields do not matter)
    return m.dest < NUM_OUTPUTS && mixl_src_ok(m.src_type, m.src_idx) && wval_ok(m.weight, -500, 500) && wval_ok(m.offset, -500, 500) &&
           curveref_valid(m.curve) && sw_ok(m.sw_type, m.sw_idx) && (m.flags & ~(MIXL_SW_INV | MIXL_NO_TRIM | MIXL_STICKY)) == 0 && m.mltpx <= MLTPX_REPL;
}
static inline bool output_valid(const WireOutput& o) {
    return name_ok(o.name, IO_NAME) && (o.flags & ~OUT_REVERSE) == 0 && o.min >= -100 && o.min <= 0 && o.max >= 0 && o.max <= 100 &&
           o.subtrim >= -1000 && o.subtrim <= 1000 && o.curve >= -CURVE_MAX && o.curve <= CURVE_MAX && o.fs_mode <= 1 && o.fs_value >= -100 && o.fs_value <= 100;
}
static inline bool curve_valid(const WireCurve& c) {
    if (c.type > 1 || c.smooth > 1 || c.points < 2 || c.points > CURVE_PTS || !name_ok(c.name, CURVE_NAME)) return false;
    for (int i = 0; i < c.points; i++) if (c.y[i] < -100 || c.y[i] > 100) return false;
    if (c.type == 1) { int prev = -100; for (int i = 0; i < c.points - 2; i++) { if (c.x[i] <= prev || c.x[i] >= 100) return false; prev = c.x[i]; } }
    return true;
}
static inline bool control_valid(const WireControl& c) {
    if (c.type == LSO_NONE) return true;
    if (!(c.type == LSO_AXIS || c.type == LSO_BUTTON || c.type == LSO_PAXIS || c.type == LSO_PBTN)) return false;
    return c.idx < ls_op_count(c.type) && name_ok(c.name, CTL_NAME) && c.trim <= TRIM_MAX;
}
static inline bool trims_valid(const WireTrims& t) {
    for (int i = 0; i < TRIM_MAX; i++) if (t.v[i] < -100 || t.v[i] > 100) return false;
    return t.step >= 1 && t.step <= 25;
}
static inline bool trimbtns_valid(const WireTrimBtns& b) {
    for (int i = 0; i < TRIM_MAX; i++) if (!trim_code_ok(b.up[i]) || !trim_code_ok(b.dn[i])) return false;
    return true;
}
static inline bool gvar_valid(const WireGVar& g) {
    return name_ok(g.name, CURVE_NAME) && g.min >= -1024 && g.max <= 1024 && g.min <= g.max && g.value >= g.min && g.value <= g.max && g.prec <= 1 && g.popup <= 1;
}
static inline WireGVar gvar_default() { WireGVar g{}; g.min = -1024; g.max = 1024; return g; }
// Value of the weight / offset: a number or the global variable (rounded to an integer with one decimal, in units of %)
static inline int gv_resolve(int v, const WireGVar* gv) {
    if (!gv_ref(v)) return v;
    int n = (v < 0 ? -v : v) - GV_REF - 1; const WireGVar& g = gv[n];
    int x = g.prec ? (g.value + (g.value >= 0 ? 5 : -5)) / 10 : g.value;
    return v < 0 ? -x : x;
}
static inline WireOutput output_default() { WireOutput o{}; o.min = -100; o.max = 100; return o; }
static inline WireCurve curve_default() {           // a 5-point straight line
    WireCurve c{}; c.points = 5; const int8_t y[5] = { -100, -50, 0, 50, 100 }; memcpy(c.y, y, 5); return c;
}
static inline WireTrimBtns trimbtns_default() { WireTrimBtns b; memset(&b, TRIM_BTN_NONE, sizeof b); return b; }

// The name as text (with terminator): the field does not necessarily end with 0
static inline const char* io_name(const char* n, int len, char* out, int outn) {
    int k = 0; for (; k < len && k < outn - 1 && n[k]; k++) out[k] = n[k]; out[k] = 0; return out;
}
static inline void io_set_name(char* n, int len, const char* s) { memset(n, 0, len); for (int k = 0; k < len && s[k]; k++) n[k] = s[k]; }

// ── EdgeTX curves (used by the engine and the display's curve preview alike) ──
// Values are -1024..1024 (EdgeTX RESX); the caller scales.
#define CRV_RESX 1024
static inline int32_t crv_clamp(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }
// EdgeTX expo(): k > 0 softens around the centre (k·x³ + (1-k)·x), k < 0 at the ends
static inline int32_t crv_expou(int32_t x, int32_t k) {     // x 0..1024, k 0..100
    int64_t v = ((int64_t)x * x * x) / ((int64_t)CRV_RESX * CRV_RESX);
    return (int32_t)((v * k + (int64_t)x * (100 - k) + 50) / 100);
}
static inline int32_t crv_expo(int32_t x, int32_t k) {
    if (k == 0) return x;
    bool neg = x < 0; if (neg) x = -x;
    if (x > CRV_RESX) x = CRV_RESX;
    int32_t y = k < 0 ? CRV_RESX - crv_expou(CRV_RESX - x, -k) : crv_expou(x, k);
    return neg ? -y : y;
}
static inline int32_t crv_diff(int32_t x, int32_t d) {      // differential: one side reduced to (100-|d|) %
    if (d > 0 && x > 0) return (int32_t)((int64_t)x * (100 - d) / 100);
    if (d < 0 && x < 0) return (int32_t)((int64_t)x * (100 + d) / 100);
    return x;
}
static inline int32_t crv_func(int32_t x, uint8_t f) {
    switch (f) {
        case FN_X_GT0: return x > 0 ? x : 0;
        case FN_X_LT0: return x < 0 ? x : 0;
        case FN_ABS_X: return x < 0 ? -x : x;
        case FN_F_GT0: return x > 0 ? CRV_RESX : 0;
        case FN_F_LT0: return x < 0 ? -CRV_RESX : 0;
        case FN_ABS_F: return x > 0 ? CRV_RESX : -CRV_RESX;
        default:       return x;
    }
}
// x of the curve's points in -1024..1024
static inline int32_t crv_pt_x(const WireCurve& c, int i) {
    if (i <= 0) return -CRV_RESX;
    if (i >= c.points - 1) return CRV_RESX;
    if (c.type == 1) return (int32_t)c.x[i - 1] * CRV_RESX / 100;
    return -CRV_RESX + (int32_t)(2 * CRV_RESX) * i / (c.points - 1);
}
static inline int32_t crv_custom(int32_t x, const WireCurve& c) {
    if (c.points < 2) return x;
    x = crv_clamp(x, -CRV_RESX, CRV_RESX);
    int n = c.points, i = 0;
    while (i < n - 2 && x > crv_pt_x(c, i + 1)) i++;
    int32_t x0 = crv_pt_x(c, i), x1 = crv_pt_x(c, i + 1);
    int32_t y0 = c.y[i] * CRV_RESX / 100, y1 = c.y[i + 1] * CRV_RESX / 100;
    if (x1 <= x0) return y0;
    if (!c.smooth || n < 3) return y0 + (int32_t)((int64_t)(y1 - y0) * (x - x0) / (x1 - x0));
    // Smooth curve: Hermite segments, the slope runs through the neighbouring points (Catmull-Rom), like EdgeTX "smooth"
    auto py = [&](int k) { return (int64_t)c.y[k] * CRV_RESX / 100; };
    auto slope = [&](int k) -> double {
        if (k <= 0)     return (double)(py(1) - py(0)) / (crv_pt_x(c, 1) - crv_pt_x(c, 0));
        if (k >= n - 1) return (double)(py(n - 1) - py(n - 2)) / (crv_pt_x(c, n - 1) - crv_pt_x(c, n - 2));
        return (double)(py(k + 1) - py(k - 1)) / (crv_pt_x(c, k + 1) - crv_pt_x(c, k - 1));
    };
    double h = x1 - x0, t = (double)(x - x0) / h, t2 = t * t, t3 = t2 * t;
    double y = (2 * t3 - 3 * t2 + 1) * y0 + (t3 - 2 * t2 + t) * h * slope(i) + (-2 * t3 + 3 * t2) * y1 + (t3 - t2) * h * slope(i + 1);
    return crv_clamp((int32_t)(y + (y >= 0 ? 0.5 : -0.5)), -CRV_RESX, CRV_RESX);
}
static inline int32_t crv_apply(int32_t x, const WireCurveRef& r, const WireCurve* curves) {
    switch (r.type) {
        case CURVE_DIFF: return r.value ? crv_diff(x, r.value) : x;
        case CURVE_EXPO: return r.value ? crv_expo(x, r.value) : x;
        case CURVE_FUNC: return r.value ? crv_func(x, (uint8_t)r.value) : x;
        case CURVE_CUSTOM: {
            int k = r.value < 0 ? -r.value : r.value;
            if (!curves || k < 1 || k > CURVE_MAX) return x;
            return crv_custom(r.value < 0 ? -x : x, curves[k - 1]);
        }
    }
    return x;
}
