#pragma once
// Portable core of the battery monitor (testable on the host): ADC -> pack voltage, charge %, level state machine with filtering.
#include <stdint.h>

enum BatLevel : uint8_t { BAT_OK = 0, BAT_LOW = 1, BAT_CRIT = 2 };

struct BatCfg {
    uint8_t  cells   = 2;      // number of Li-ion/LiPo cells in series
    uint16_t warn_mv = 3500;   // warning per cell
    uint16_t crit_mv = 3300;   // critical per cell
};

// Pack voltage from the voltage measured on the ADC (after the resistor divider). cal_permille: fine tuning (1000 = 1.000).
inline uint32_t bat_pack_mv(uint32_t adc_mv, uint32_t r_top, uint32_t r_bot, uint32_t cal_permille) {
    if (!r_bot) return 0;
    return (uint32_t)(((uint64_t)adc_mv * (r_top + r_bot) / r_bot) * cal_permille / 1000);
}

// Charge % from the cell voltage (unloaded Li-ion curve, an approximation: the voltage drops lower under load).
inline int bat_percent(uint32_t cell_mv) {
    static const uint16_t mv[]  = { 3300, 3500, 3600, 3700, 3750, 3800, 3850, 3900, 3950, 4020, 4100, 4200 };
    static const uint8_t  pct[] = {    0,    5,   10,   20,   30,   40,   50,   60,   70,   80,   90,  100 };
    if (cell_mv <= mv[0]) return 0;
    if (cell_mv >= mv[11]) return 100;
    for (int i = 1; i < 12; i++) if (cell_mv <= mv[i]) return pct[i - 1] + (int)((cell_mv - mv[i - 1]) * (pct[i] - pct[i - 1]) / (mv[i] - mv[i - 1]));
    return 100;
}

// Filter + level: the voltage is an exponential average (about 1.5 s), the level changes only if the new level holds for 3 seconds
// (a short load drop should not alarm), and going back needs 80 mV/cell of hysteresis (so it does not flicker around the threshold).
struct BatMonitor {
    static constexpr uint32_t HOLD_MS = 3000, HYST_MV = 80;
    bool have = false; uint32_t mv = 0; BatLevel level = BAT_OK;
    BatLevel pending = BAT_OK; uint32_t pendingSince = 0;

    static BatLevel target(uint32_t cell, const BatCfg& c, BatLevel cur) {
        uint32_t crit = c.crit_mv, warn = c.warn_mv;
        if (cur >= BAT_CRIT) crit += HYST_MV;          // already critical: steps up only above the threshold + hysteresis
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
