// Logic switches (EdgeTX "Logical switches"): conditions that can be used as switches, as the source of special
// functions, sound triggers and channels. Shared by the engine and the display (link, profile).
#pragma once
#include <stdint.h>
#include "telem.h"

#define LS_MAX 16

// Functions. Their order is a number in the saved profiles: only extend at the end.
enum LsFunc : uint8_t {
    LS_NONE = 0,
    LS_A_GT_X,      // a > x          (a: analog source, x: value in the source's unit)
    LS_A_LT_X,      // a < x
    LS_ABS_GT_X,    // |a| > x
    LS_ABS_LT_X,    // |a| < x
    LS_A_GT_B,      // a > b          (two analog sources, in their own units)
    LS_A_LT_B,      // a < b
    LS_AND,         // a AND b        (switch sources)
    LS_OR,          // a OR b
    LS_XOR,         // a XOR b
    LS_STICKY,      // a switches it on, b switches it off (and it stays)
    LS_TIMER,       // on for x, off for x2, repeating (0.1 s), while the AND condition holds
    LS_FUNC_COUNT
};

// Operand kinds: the same numbers as LinkSrc / SourceType, plus TELEM and TIMER used only here
enum LsOp : uint8_t {
    LSO_NONE = 0, LSO_AXIS = 1, LSO_BUTTON = 2, LSO_CHANNEL = 3, LSO_VIRT = 4, LSO_VAXIS = 5, LSO_PAXIS = 6, LSO_PBTN = 7,
    LSO_LOGIC = 8,      // another logic switch
    LSO_TELEM = 9,      // telemetry sensor (TS_*), its value is in the sensor's integer unit (105 = 10.5 V)
    LSO_TIMER = 10,     // timer (0..3), its value is in seconds
    LSO_MAX   = 11,     // fixed +100 % ("MAX"; only as an input or mix line source)
    LSO_INPUT = 12,     // input I1..I16 (%), with the trim
    LSO_TRIM  = 13,     // trim T1..T8 (%)
    LSO_GVAR  = 14,     // global variable GV1..GV9 (its own value)
};
#define GVAR_MAX 9

// bits of neg: negation of the switch operand
#define LS_NEG_A   0x01
#define LS_NEG_B   0x02
#define LS_NEG_AND 0x04

#pragma pack(push, 1)
struct WireLogic {                 // 16 bytes
    uint8_t func;                  // LsFunc
    uint8_t a_type, a_idx;         // LsOp + index
    uint8_t b_type, b_idx;
    uint8_t neg;                   // LS_NEG_*
    uint8_t and_type, and_idx;     // additional AND condition (switch source), 0 = none
    int32_t x;                     // value to compare with; LS_TIMER: on time, 0.1 s
    int16_t x2;                    // LS_TIMER: off time, 0.1 s
    uint8_t delay;                 // the condition has to hold this long before it switches on (0.1 s)
    uint8_t duration;              // after switching on it stays on this long, then off (0.1 s, 0 = while the condition holds)
};
#pragma pack(pop)
static_assert(sizeof(WireLogic) == 16, "WireLogic size");

static inline bool ls_op_analog(uint8_t t) {
    return t == LSO_AXIS || t == LSO_CHANNEL || t == LSO_VAXIS || t == LSO_PAXIS || t == LSO_TELEM || t == LSO_TIMER ||
           t == LSO_INPUT || t == LSO_TRIM || t == LSO_GVAR;
}
static inline bool ls_op_bool(uint8_t t) { return t == LSO_BUTTON || t == LSO_VIRT || t == LSO_PBTN || t == LSO_LOGIC; }
// How many indices an operand kind has
static inline int ls_op_count(uint8_t t) {
    switch (t) {
        case LSO_AXIS: return 16;   case LSO_BUTTON: return 32; case LSO_CHANNEL: return 16; case LSO_VIRT: return 16;
        case LSO_VAXIS: return 8;   case LSO_PAXIS: return 15;  case LSO_PBTN: return 21;    case LSO_LOGIC: return LS_MAX;
        case LSO_TELEM: return TS_COUNT; case LSO_TIMER: return 4;
        case LSO_MAX: return 1;     case LSO_INPUT: return 16;  case LSO_TRIM: return 8;     case LSO_GVAR: return GVAR_MAX;
        default: return 0;
    }
}
static inline bool ls_op_valid(uint8_t t, uint8_t i, bool analog) {
    if (analog ? !ls_op_analog(t) : !ls_op_bool(t)) return false;
    if (i >= ls_op_count(t)) return false;
    if (t == LSO_TELEM && (i == TS_NONE || !TELEM_SENSORS[i].numeric)) return false;
    return true;
}
static inline bool ls_func_cmp_x(uint8_t f) { return f >= LS_A_GT_X && f <= LS_ABS_LT_X; }   // a ? x
static inline bool ls_func_cmp_b(uint8_t f) { return f == LS_A_GT_B || f == LS_A_LT_B; }     // a ? b (analog)
static inline bool ls_func_bool2(uint8_t f) { return f >= LS_AND && f <= LS_STICKY; }        // two switches
// Range of x depending on the kind of operand A
static inline void ls_x_range(uint8_t a_type, uint8_t a_idx, int32_t* lo, int32_t* hi) {
    if (a_type == LSO_TELEM && a_idx < TS_COUNT) { *lo = TELEM_SENSORS[a_idx].lo; *hi = TELEM_SENSORS[a_idx].hi; }
    else if (a_type == LSO_TIMER) { *lo = -5999; *hi = 5999; }
    else if (a_type == LSO_GVAR) { *lo = -1024; *hi = 1024; }
    else { *lo = -100; *hi = 100; }
}
static inline bool ls_valid(const WireLogic& l) {
    if (l.func >= LS_FUNC_COUNT) return false;
    if (l.func == LS_NONE) return true;
    if (l.neg & ~(LS_NEG_A | LS_NEG_B | LS_NEG_AND)) return false;
    if (l.and_type != LSO_NONE && !ls_op_valid(l.and_type, l.and_idx, false)) return false;
    if (ls_func_cmp_x(l.func)) {
        if (!ls_op_valid(l.a_type, l.a_idx, true)) return false;
        int32_t lo, hi; ls_x_range(l.a_type, l.a_idx, &lo, &hi);
        if (l.func == LS_ABS_GT_X || l.func == LS_ABS_LT_X) lo = 0;
        return l.x >= lo && l.x <= hi;
    }
    if (ls_func_cmp_b(l.func)) return ls_op_valid(l.a_type, l.a_idx, true) && ls_op_valid(l.b_type, l.b_idx, true);
    if (ls_func_bool2(l.func)) return ls_op_valid(l.a_type, l.a_idx, false) && ls_op_valid(l.b_type, l.b_idx, false);
    if (l.func == LS_TIMER) return l.x >= 1 && l.x <= 2500 && l.x2 >= 1 && l.x2 <= 2500;
    return false;
}
static inline const char* ls_func_name(uint8_t f) {
    static const char* const N[LS_FUNC_COUNT] = { "None", "a > x", "a < x", "|a| > x", "|a| < x", "a > b", "a < b",
                                                  "AND", "OR", "XOR", "Sticky", "Timer" };
    return f < LS_FUNC_COUNT ? N[f] : "?";
}
