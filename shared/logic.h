// Logikai kapcsolók (EdgeTX "Logical switches"): feltételek, amelyek kapcsolóként használhatók a speciális
// funkciók, a hang-triggerek és a csatornák forrásaként. Közös a motor és a kijelző között (link, profil).
#pragma once
#include <stdint.h>
#include "telem.h"

#define LS_MAX 16

// Függvények. A sorrend a mentett profilokban szám: csak a végére szabad bővíteni.
enum LsFunc : uint8_t {
    LS_NONE = 0,
    LS_A_GT_X,      // a > x          (a: analóg forrás, x: érték a forrás egységében)
    LS_A_LT_X,      // a < x
    LS_ABS_GT_X,    // |a| > x
    LS_ABS_LT_X,    // |a| < x
    LS_A_GT_B,      // a > b          (két analóg forrás, a saját egységükben)
    LS_A_LT_B,      // a < b
    LS_AND,         // a ÉS b         (kapcsoló-források)
    LS_OR,          // a VAGY b
    LS_XOR,         // a XOR b
    LS_STICKY,      // a bekapcsolja, b kikapcsolja (és megmarad)
    LS_TIMER,       // x ideig be, x2 ideig ki, ismétlődve (0,1 s), amíg az ÉS-feltétel áll
    LS_FUNC_COUNT
};

// Operandus-fajták: ugyanazok a számok, mint a LinkSrc / SourceType, plusz a csak itt használt TELEM és TIMER
enum LsOp : uint8_t {
    LSO_NONE = 0, LSO_AXIS = 1, LSO_BUTTON = 2, LSO_CHANNEL = 3, LSO_VIRT = 4, LSO_VAXIS = 5, LSO_PAXIS = 6, LSO_PBTN = 7,
    LSO_LOGIC = 8,      // egy másik logikai kapcsoló
    LSO_TELEM = 9,      // telemetria-szenzor (TS_*), az értéke a szenzor egész egységében (105 = 10,5 V)
    LSO_TIMER = 10,     // időzítő (0..3), az értéke másodperc
    LSO_MAX   = 11,     // fix +100 % ("MAX"; csak bemenet- és keverősor-forrás)
    LSO_INPUT = 12,     // bemenet I1..I16 (%), a trimmel
    LSO_TRIM  = 13,     // trim T1..T8 (%)
    LSO_GVAR  = 14,     // globális változó GV1..GV9 (a saját értéke)
};
#define GVAR_MAX 9

// neg bitjei: a kapcsoló-operandus tagadása
#define LS_NEG_A   0x01
#define LS_NEG_B   0x02
#define LS_NEG_AND 0x04

#pragma pack(push, 1)
struct WireLogic {                 // 16 bájt
    uint8_t func;                  // LsFunc
    uint8_t a_type, a_idx;         // LsOp + index
    uint8_t b_type, b_idx;
    uint8_t neg;                   // LS_NEG_*
    uint8_t and_type, and_idx;     // kiegészítő ÉS-feltétel (kapcsoló-forrás), 0 = nincs
    int32_t x;                     // összehasonlító érték; LS_TIMER: bekapcsolt idő, 0,1 s
    int16_t x2;                    // LS_TIMER: kikapcsolt idő, 0,1 s
    uint8_t delay;                 // ennyi ideig kell állnia a feltételnek, mielőtt bekapcsol (0,1 s)
    uint8_t duration;              // bekapcsolás után ennyi ideig marad be, aztán ki (0,1 s, 0 = amíg a feltétel áll)
};
#pragma pack(pop)
static_assert(sizeof(WireLogic) == 16, "WireLogic size");

static inline bool ls_op_analog(uint8_t t) {
    return t == LSO_AXIS || t == LSO_CHANNEL || t == LSO_VAXIS || t == LSO_PAXIS || t == LSO_TELEM || t == LSO_TIMER ||
           t == LSO_INPUT || t == LSO_TRIM || t == LSO_GVAR;
}
static inline bool ls_op_bool(uint8_t t) { return t == LSO_BUTTON || t == LSO_VIRT || t == LSO_PBTN || t == LSO_LOGIC; }
// Hány index van egy operandus-fajtában
static inline int ls_op_count(uint8_t t) {
    switch (t) {
        case LSO_AXIS: return 16;   case LSO_BUTTON: return 32; case LSO_CHANNEL: return 16; case LSO_VIRT: return 16;
        case LSO_VAXIS: return 8;   case LSO_PAXIS: return 11;  case LSO_PBTN: return 7;     case LSO_LOGIC: return LS_MAX;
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
static inline bool ls_func_cmp_b(uint8_t f) { return f == LS_A_GT_B || f == LS_A_LT_B; }     // a ? b (analóg)
static inline bool ls_func_bool2(uint8_t f) { return f >= LS_AND && f <= LS_STICKY; }        // két kapcsoló
// Az x tartománya az A operandus fajtája szerint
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
