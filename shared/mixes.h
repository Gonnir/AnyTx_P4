// Szabad keverősorok: egy forrás súllyal és eltolással hozzáadva (vagy helyette) egy csatornához, opcionálisan
// egy kapcsoló feltételéhez kötve. A csatornák saját forrásai, görbéje, súlya és trimje után, a szervó-réteg
// (subtrim, végkitérés, lassítás) előtt futnak, sorrendben. Csatorna-forrásnál a csatorna saját (keverés előtti)
// értéke számít, így a sorok nem hivatkozhatnak körbe. Közös a motor és a kijelző között (link, profil).
#pragma once
#include <stdint.h>
#include "logic.h"

#define MIXL_MAX 16
#define MIXL_SRC_MAX 11            // a forrás: fix +100 % (kapcsolóval és eltolással hasznos)

#define MIXL_SW_INV   0x01         // a kapcsoló tagadva
#define MIXL_REPLACE  0x02         // a csatorna értékét lecseréli (különben hozzáad)

#pragma pack(push, 1)
struct WireMixLine {               // 8 bájt
    uint8_t dest;                  // cél-csatorna 0..15
    uint8_t src_type, src_idx;     // LsOp (AXIS, CHANNEL, VAXIS, PAXIS, BUTTON, VIRT, PBTN, LOGIC) vagy MIXL_SRC_MAX; 0 = üres sor
    int8_t  weight;                // -100..100 %
    int8_t  offset;                // -100..100 %, hozzáadva a súlyozott forráshoz
    uint8_t sw_type, sw_idx;       // feltétel (kapcsoló-forrás: BUTTON, VIRT, PBTN, LOGIC), 0 = mindig
    uint8_t flags;                 // MIXL_*
};
#pragma pack(pop)
static_assert(sizeof(WireMixLine) == 8, "WireMixLine size");

static inline bool mixl_src_ok(uint8_t t, uint8_t i) {
    if (t == MIXL_SRC_MAX) return i == 0;
    if (t == LSO_TELEM || t == LSO_TIMER) return false;
    return (ls_op_analog(t) || ls_op_bool(t)) && i < ls_op_count(t);
}
static inline bool mixl_valid(const WireMixLine& m) {
    if (m.src_type == LSO_NONE) return true;                    // üres sor (a többi mező mindegy)
    if (m.dest >= 16 || !mixl_src_ok(m.src_type, m.src_idx)) return false;
    if (m.weight < -100 || m.weight > 100 || m.offset < -100 || m.offset > 100) return false;
    if (m.sw_type != LSO_NONE && !ls_op_valid(m.sw_type, m.sw_idx, false)) return false;
    return (m.flags & ~(MIXL_SW_INV | MIXL_REPLACE)) == 0;
}
