#pragma once
// Akkufigyelő hordozható magja (hoston tesztelhető): ADC -> pack-feszültség, töltöttség %, szint-állapotgép szűréssel.
#include <stdint.h>

enum BatLevel : uint8_t { BAT_OK = 0, BAT_LOW = 1, BAT_CRIT = 2 };

struct BatCfg {
    uint8_t  cells   = 2;      // sorba kötött Li-ion/LiPo cellák száma
    uint16_t warn_mv = 3500;   // figyelmeztetés cellánként
    uint16_t crit_mv = 3300;   // kritikus cellánként
};

// Az ADC-n mért (az ellenállásosztó után lévő) feszültségből a pack feszültsége. cal_permille: finomhangolás (1000 = 1,000).
inline uint32_t bat_pack_mv(uint32_t adc_mv, uint32_t r_top, uint32_t r_bot, uint32_t cal_permille) {
    if (!r_bot) return 0;
    return (uint32_t)(((uint64_t)adc_mv * (r_top + r_bot) / r_bot) * cal_permille / 1000);
}

// Töltöttség % cellafeszültségből (terheletlen Li-ion görbe, közelítés: terhelés alatt a feszültség lejjebb esik).
inline int bat_percent(uint32_t cell_mv) {
    static const uint16_t mv[]  = { 3300, 3500, 3600, 3700, 3750, 3800, 3850, 3900, 3950, 4020, 4100, 4200 };
    static const uint8_t  pct[] = {    0,    5,   10,   20,   30,   40,   50,   60,   70,   80,   90,  100 };
    if (cell_mv <= mv[0]) return 0;
    if (cell_mv >= mv[11]) return 100;
    for (int i = 1; i < 12; i++) if (cell_mv <= mv[i]) return pct[i - 1] + (int)((cell_mv - mv[i - 1]) * (pct[i] - pct[i - 1]) / (mv[i] - mv[i - 1]));
    return 100;
}

// Szűrő + szint: a feszültség exponenciális átlag (kb. 1,5 s), a szintváltás csak akkor, ha az új szint 3 másodpercig tartósan fennáll
// (rövid terhelés-esés ne riasszon), és visszalépéskor 80 mV/cella hiszterézis kell (ne villogjon a küszöb körül).
struct BatMonitor {
    static constexpr uint32_t HOLD_MS = 3000, HYST_MV = 80;
    bool have = false; uint32_t mv = 0; BatLevel level = BAT_OK;
    BatLevel pending = BAT_OK; uint32_t pendingSince = 0;

    static BatLevel target(uint32_t cell, const BatCfg& c, BatLevel cur) {
        uint32_t crit = c.crit_mv, warn = c.warn_mv;
        if (cur >= BAT_CRIT) crit += HYST_MV;          // már kritikus: csak a küszöb + hiszterézis fölött lép feljebb
        if (cur >= BAT_LOW)  warn += HYST_MV;
        if (cell < crit) return BAT_CRIT;
        if (cell < warn) return BAT_LOW;
        return BAT_OK;
    }
    void feed(uint32_t pack_mv, uint32_t now, const BatCfg& c) {
        if (!have) { have = true; mv = pack_mv; pending = level; pendingSince = now; }
        else mv = (mv * 7 + pack_mv) / 8;
        uint32_t cells = c.cells ? c.cells : 1;
        BatLevel t = target(mv / cells, c, level);
        if (t == level) { pending = level; pendingSince = now; return; }
        if (t != pending) { pending = t; pendingSince = now; return; }
        if (now - pendingSince >= HOLD_MS) { level = t; pendingSince = now; }
    }
    int percent(const BatCfg& c) const { return have ? bat_percent(mv / (c.cells ? c.cells : 1)) : 0; }
};
