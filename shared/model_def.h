// A modell felépítése az EdgeTX-ét követi; közös a motor és a kijelző között (link, könyvtár):
//
//   Rádió     a betanított hardver (Controls: tengelyek, gombok, potok neve; a trimgombok T1..T8-hoz) és a
//             kalibráció. Csak elnevezés és gombkiosztás: a források tárolása a nyers forrás (típus + index).
//   Curves    CV1..CV16: 2..17 pontos görbe, "standard" (egyenletes x) vagy "custom" (állítható x), simítással.
//   Inputs    I1..I16, bemenetenként több sor (WireExpo): az első sor, amelynek a kapcsolója áll, adja az értéket:
//             forrás -> görbe (Diff / Expo / Func / CVn) -> súly -> eltolás, és a sor trimje (T1..T8 vagy ki).
//   Mixes     sorok (WireMixLine) a csatornákra, sorrendben: forrás -> görbe -> súly -> eltolás, kapcsolóval,
//             késleltetéssel és lassítással; Add / Multiply / Replace.
//   Outputs   CH1..CH16: görbe, subtrim, min / max (skáláz, mint az EdgeTX), irány, failsafe.
#pragma once
#include <stdint.h>
#include <string.h>
#include "logic.h"

#define NUM_INPUTS   16
#define NUM_OUTPUTS  16
#define EXPO_MAX     64          // bemenet-sorok (EdgeTX MAX_EXPOS)
#define MIXL_MAX     64          // keverősorok (EdgeTX MAX_MIXERS)
#define CURVE_MAX    16
#define CURVE_PTS    17
#define TRIM_MAX     8           // T1..T8
#define CTL_MAX      24
#define IO_NAME      8           // a bemenet / kimenet neve (lezáró nélkül is lehet 8 karakter)
#define CTL_NAME     10
#define CURVE_NAME   6

// Források a sorokban: LsOp (logic.h), köztük LSO_MAX, LSO_INPUT, LSO_TRIM, LSO_GVAR
#define MIXL_SRC_MAX LSO_MAX

// Súly és eltolás: szám, vagy globális változó: GV_REF + n = GVn, -(GV_REF + n) = -GVn (n = 1..9), mint az EdgeTX-ben
#define GV_REF 1000
static inline bool gv_ref(int v) { int a = v < 0 ? -v : v; return a > GV_REF && a <= GV_REF + GVAR_MAX; }
static inline bool wval_ok(int v, int lo, int hi) { return (v >= lo && v <= hi) || gv_ref(v); }

// Görbe-hivatkozás (EdgeTX CurveRef)
enum CurveKind : uint8_t { CURVE_DIFF = 0, CURVE_EXPO = 1, CURVE_FUNC = 2, CURVE_CUSTOM = 3 };
enum CurveFunc : uint8_t { FN_NONE = 0, FN_X_GT0, FN_X_LT0, FN_ABS_X, FN_F_GT0, FN_F_LT0, FN_ABS_F, FN_COUNT };   // x>0, x<0, |x|, f>0, f<0, |f|

// Jelzők
#define EXPO_SW_INV  0x01        // a kapcsoló tagadva
#define MIXL_SW_INV  0x01        // a kapcsoló tagadva
#define MIXL_NO_TRIM 0x02        // bemenet-forrásnál a trim nélkül (EdgeTX "Include trim" ki)
#define MIXL_STICKY  0x04        // kapcsoló-forrásnál: minden lenyomásra vált (be / ki) - AnyTx-bővítés
enum MixMltpx : uint8_t { MLTPX_ADD = 0, MLTPX_MUL = 1, MLTPX_REPL = 2 };
#define OUT_REVERSE  0x01

// Trimgomb-kódok (a rádió trimgombjai): 0..31 bemeneti gomb, 0x40.. virtuális, 0x50.. panelgomb
#ifndef TRIM_BTN_NONE
#define TRIM_BTN_NONE   0xFF
#define TRIM_BTN_VIRT0  0x40
#define TRIM_BTN_PANEL0 0x50
#endif

#pragma pack(push, 1)
struct WireCurveRef { uint8_t type; int8_t value; };    // DIFF / EXPO: -100..100, FUNC: FN_*, CUSTOM: ±1..16 (negatív: tükrözött bemenet, "!CV")
struct WireCurve {               // 41 bájt
    uint8_t type;                // 0 standard (egyenletes x), 1 custom (a belső pontok x-e állítható)
    uint8_t smooth;              // 1: sima (Hermite), 0: egyenes szakaszok
    uint8_t points;              // 2..17
    char    name[CURVE_NAME];
    int8_t  y[CURVE_PTS];        // -100..100
    int8_t  x[CURVE_PTS - 2];    // custom: a belső pontok x-e, szigorúan növekvő, -100 < x < 100
};
struct WireExpo {                // 13 bájt: egy bemenet-sor
    uint8_t      chn;            // a bemenet 0..15
    uint8_t      src_type, src_idx;   // 0 = üres sor
    int16_t      weight;         // -100..100 % vagy ±GVn
    int16_t      offset;         // -100..100 % vagy ±GVn
    WireCurveRef curve;
    uint8_t      sw_type, sw_idx;     // 0 = mindig
    uint8_t      flags;          // EXPO_*
    uint8_t      trim;           // 0 nincs, 1..8 = T1..T8
};
struct WireGVar {                // 14 bájt: globális változó
    char    name[CURVE_NAME];
    int16_t value;               // min..max
    int16_t min, max;            // -1024..1024
    uint8_t prec;                // 0: egész, 1: egy tizedes (a kijelzésben; 105 = 10,5)
    uint8_t popup;               // 1: változáskor a kijelző feldobja
};
struct WireMixLine {             // 17 bájt
    uint8_t      dest;           // a csatorna 0..15
    uint8_t      src_type, src_idx;   // LSO_INPUT, LsOp, LSO_TRIM vagy MIXL_SRC_MAX; 0 = üres sor
    int16_t      weight;         // -500..500 % vagy ±GVn
    int16_t      offset;         // -500..500 % vagy ±GVn
    WireCurveRef curve;
    uint8_t      sw_type, sw_idx;
    uint8_t      flags;          // MIXL_*
    uint8_t      mltpx;          // MixMltpx
    uint8_t      delay_up, delay_dn;  // 0,1 s: a kapcsoló be / ki után ennyit vár
    uint8_t      slow_up, slow_dn;    // 0,1 s a teljes útra (-100..100 %)
};
struct WireOutput {              // 16 bájt
    char     name[IO_NAME];
    uint8_t  flags;              // OUT_*
    int8_t   min, max;           // -100..0, 0..100 % (a kimenet ennyire skálázódik, mint az EdgeTX-ben)
    int16_t  subtrim;            // 0,1 %, -1000..1000
    int8_t   curve;              // 0 nincs, ±1..16 = (tükrözött) CVn
    uint8_t  fs_mode;            // 0 tartás, 1 érték
    int8_t   fs_value;           // -100..100 %
};
struct WireControl {             // 13 bájt
    char     name[CTL_NAME];
    uint8_t  type, idx;          // LSO_AXIS, LSO_BUTTON, LSO_PAXIS, LSO_PBTN; type 0 = üres
    uint8_t  trim;               // a tengely trimje: 0 nincs, 1..8 = T1..T8 (a gombjai a rádió WireTrimBtns-ében)
};
struct WireTrims {               // 9 bájt: a modell trimjei
    int8_t   v[TRIM_MAX];        // -100..100 %
    uint8_t  step;               // 1..25 % / lenyomás
};
struct WireTrimBtns {            // 16 bájt: a rádió trimgombjai
    uint8_t  up[TRIM_MAX], dn[TRIM_MAX];
};
struct WireName { char name[IO_NAME]; };
#pragma pack(pop)
static_assert(sizeof(WireCurve) == 41 && sizeof(WireExpo) == 13 && sizeof(WireGVar) == 14 && sizeof(WireMixLine) == 17 && sizeof(WireOutput) == 16 &&
              sizeof(WireControl) == 13 && sizeof(WireTrims) == 9 && sizeof(WireTrimBtns) == 16, "model_def sizes");

// ── érvényesség és alapértékek ──
static inline bool trim_code_ok(uint8_t b) { return b == TRIM_BTN_NONE || b < 32 || (b >= TRIM_BTN_VIRT0 && b < TRIM_BTN_VIRT0 + 16) || (b >= TRIM_BTN_PANEL0 && b < TRIM_BTN_PANEL0 + 21); }
static inline bool name_ok(const char* n, int len) { for (int i = 0; i < len && n[i]; i++) if ((unsigned char)n[i] < 32 || (unsigned char)n[i] > 126) return false; return true; }
static inline int  src_count(uint8_t t) { return ls_op_count(t); }
static inline bool src_is_switch(uint8_t t) { return ls_op_bool(t); }
// Bemenet-sor forrása: nyers vezérlő (analóg vagy kapcsoló), trim vagy MAX; nem csatorna / telemetria / időzítő / bemenet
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
// A modell képének fájlneve: üres, vagy látható ASCII, útvonal (/ \\ :) és rejtett fájl (.) nélkül
static inline bool img_name_ok(const char* n, size_t max) {
    if (!n[0]) return true;
    if (n[0] == '.') return false;
    for (size_t i = 0; i < max; i++) { char c = n[i]; if (!c) return true; if ((unsigned char)c < 32 || (unsigned char)c > 126 || c == '/' || c == '\\' || c == ':') return false; }
    return false;   // nincs lezáró
}
static inline bool expo_valid(const WireExpo& e) {
    if (e.src_type == LSO_NONE) return true;
    return e.chn < NUM_INPUTS && expo_src_ok(e.src_type, e.src_idx) && wval_ok(e.weight, -100, 100) && wval_ok(e.offset, -100, 100) &&
           curveref_valid(e.curve) && sw_ok(e.sw_type, e.sw_idx) && (e.flags & ~EXPO_SW_INV) == 0 && e.trim <= TRIM_MAX;
}
static inline bool mixl_valid(const WireMixLine& m) {
    if (m.src_type == LSO_NONE) return true;                    // üres sor (a többi mező mindegy)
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
// A súly / eltolás értéke: szám, vagy a globális változó (egy tizedesnél egészre kerekítve, a % egységében)
static inline int gv_resolve(int v, const WireGVar* gv) {
    if (!gv_ref(v)) return v;
    int n = (v < 0 ? -v : v) - GV_REF - 1; const WireGVar& g = gv[n];
    int x = g.prec ? (g.value + (g.value >= 0 ? 5 : -5)) / 10 : g.value;
    return v < 0 ? -x : x;
}
static inline WireOutput output_default() { WireOutput o{}; o.min = -100; o.max = 100; return o; }
static inline WireCurve curve_default() {           // 5 pontos egyenes
    WireCurve c{}; c.points = 5; const int8_t y[5] = { -100, -50, 0, 50, 100 }; memcpy(c.y, y, 5); return c;
}
static inline WireTrimBtns trimbtns_default() { WireTrimBtns b; memset(&b, TRIM_BTN_NONE, sizeof b); return b; }

// A név szövegként (lezáróval): a mezőben nincs feltétlenül 0 a végén
static inline const char* io_name(const char* n, int len, char* out, int outn) {
    int k = 0; for (; k < len && k < outn - 1 && n[k]; k++) out[k] = n[k]; out[k] = 0; return out;
}
static inline void io_set_name(char* n, int len, const char* s) { memset(n, 0, len); for (int k = 0; k < len && s[k]; k++) n[k] = s[k]; }

// ── EdgeTX-görbék (a motor és a kijelző görbe-előnézete is ezt használja) ──
// Az értékek -1024..1024 (EdgeTX RESX); a hívó skáláz.
#define CRV_RESX 1024
static inline int32_t crv_clamp(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }
// EdgeTX expo(): k > 0 a közepén lágyít (k·x³ + (1-k)·x), k < 0 a végeken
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
static inline int32_t crv_diff(int32_t x, int32_t d) {      // differenciál: az egyik oldal (100-|d|) %-ra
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
// A görbe pontjainak x-e -1024..1024-ben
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
    // Sima görbe: Hermite-szakaszok, a meredekség a szomszéd pontokon át (Catmull-Rom), mint az EdgeTX "smooth"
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
