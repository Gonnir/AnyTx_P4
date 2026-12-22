#pragma once
// A panel saját (nem az RP2040-ben tárolt) beállításai: háttérvilágítás és energiatakarékos halványítás.
#include <stdint.h>
#include "../audio/edgetx_ids.h"
#include "anytx_link.h"

struct PanelPrefs {
    uint8_t brightness     = 80;    // normál háttérvilágítás, %  (5..100)
    uint8_t dim_brightness = 15;    // energiatakarékos háttérvilágítás, %  (1..100, a normálnál nem lehet nagyobb)
    uint8_t dim_minutes    = 2;     // ennyi perc érintés nélkül halványít; 0 = soha
    uint8_t theme          = 1;     // megjelenési téma indexe (ui/theme.cpp); újraindítás után érvényes
    // akkufigyelő (csak ha a hw/board_pins.h-ban a PIN_VBAT_ADC be van állítva)
    uint8_t  bat_cells     = 1;     // cellák száma sorosan (1..4)
    uint16_t bat_warn_mv   = 3500;  // figyelmeztetés, cellánként mV
    uint16_t bat_crit_mv   = 3300;  // kritikus, cellánként mV
    uint16_t bat_snd_low   = ETX_TX_BAT_LOW;  // hangsáv alacsony akkunál (0 = nincs hang); alap: EdgeTX "transmitter battery low"
    uint16_t bat_snd_crit  = ETX_BAT_CRIT;    // hangsáv kritikus akkunál; alap: "critical low battery"; 30 mp-enként ismétlődik
    uint16_t bat_cal       = 1000;  // finomhangolás ezrelékben (900..1100): a mért feszültség szorzója
    uint8_t  menu_fx       = 0;     // menüváltási effektek (glitch scan): 1 = be, 0 = ki (azonnali váltás, ez az alap)
    uint8_t  snd_defaults  = 1;     // a hang-alapértékek verziója (1: EdgeTX hangcsomag); régebbi mentésnél egyszer frissítjük
    // csipogás (a kijelző hanggenerátora, src/audio/tone.h) - külön csipogó nélkül, a hangszórón
    uint8_t  beep_on       = 1;     // főkapcsoló
    uint8_t  beep_level    = 60;    // a csipogás hangereje a fő hangerőhöz képest, % (10..100)
    uint8_t  beep_trim     = 1;     // trim-csipogás (magasság a helyzet szerint, külön jelzés középen és a végeken)
    uint8_t  beep_countdown = 10;   // visszaszámlálás: ennyi mp-től csipog lejárás előtt (0 = ki, 5, 10, 20, 30)
    uint8_t  beep_fallback = 1;     // ha egy hangfájl hiányzik (vagy nincs SD-kártya): riasztó csipogás helyette
    // repülési napló SD-re (CSV, /anytx/logs): mikor ír, és milyen sűrűn
    uint8_t  log_mode      = 1;     // 0 = ki, 1 = amíg friss telemetria jön, 2 = amíg a log_ls logikai kapcsoló be van
    uint8_t  log_ls        = 0;     // 0..15 = L1..L16 (log_mode 2)
    uint8_t  log_period    = 10;    // 0,1 s egységben: 2, 5, 10, 20 vagy 50
};
// Megszólalhat-e egy motor felől jött csipogás (EV_BEEP) a beállítások szerint.
inline bool beep_allowed(const PanelPrefs& p, uint8_t kind, uint8_t param) {
    if (!p.beep_on) return false;
    switch (kind) {
    case BEEP_TRIM: case BEEP_TRIM_CENTER: case BEEP_TRIM_LIMIT: return p.beep_trim != 0;
    case BEEP_COUNTDOWN: return p.beep_countdown && param <= p.beep_countdown;
    default: return true;
    }
}
// Régi mentés (snd_defaults < 1): a ki nem választott (0) akku-hangok az EdgeTX csomag megfelelő fájljai lesznek.
inline void prefs_migrate(PanelPrefs& p) {
    if (p.snd_defaults < 1) {
        if (!p.bat_snd_low)  p.bat_snd_low  = ETX_TX_BAT_LOW;
        if (!p.bat_snd_crit) p.bat_snd_crit = ETX_BAT_CRIT;
        p.snd_defaults = 1;
    }
}

// Mezőnkénti összehasonlítás (a memcmp a struktúra kitöltő bájtjait is nézné, azok tartalma nem meghatározott).
inline bool prefs_equal(const PanelPrefs& a, const PanelPrefs& b) {
    return a.brightness == b.brightness && a.dim_brightness == b.dim_brightness && a.dim_minutes == b.dim_minutes && a.theme == b.theme &&
           a.bat_cells == b.bat_cells && a.bat_warn_mv == b.bat_warn_mv && a.bat_crit_mv == b.bat_crit_mv && a.bat_snd_low == b.bat_snd_low &&
           a.bat_snd_crit == b.bat_snd_crit && a.bat_cal == b.bat_cal && a.menu_fx == b.menu_fx && a.snd_defaults == b.snd_defaults &&
           a.beep_on == b.beep_on && a.beep_level == b.beep_level && a.beep_trim == b.beep_trim && a.beep_countdown == b.beep_countdown &&
           a.beep_fallback == b.beep_fallback && a.log_mode == b.log_mode && a.log_ls == b.log_ls && a.log_period == b.log_period;
}

inline uint8_t prefs_clamp(uint8_t v, uint8_t lo, uint8_t hi) { return v < lo ? lo : v > hi ? hi : v; }
inline void prefs_sanitize(PanelPrefs& p) {
    p.brightness = prefs_clamp(p.brightness, 5, 100);
    p.dim_brightness = prefs_clamp(p.dim_brightness, 1, 100);
    p.dim_minutes = prefs_clamp(p.dim_minutes, 0, 60);
    p.theme = prefs_clamp(p.theme, 0, 2);   // 0 = Midnight, 1 = Neon square, 2 = Blue light
    p.bat_cells = prefs_clamp(p.bat_cells, 1, 4);
    if (p.bat_warn_mv < 3000) p.bat_warn_mv = 3000; if (p.bat_warn_mv > 3900) p.bat_warn_mv = 3900;
    if (p.bat_crit_mv < 2800) p.bat_crit_mv = 2800; if (p.bat_crit_mv > 3700) p.bat_crit_mv = 3700;
    if (p.bat_crit_mv >= p.bat_warn_mv) p.bat_crit_mv = p.bat_warn_mv - 50;      // a kritikus mindig a figyelmeztetés alatt van
    if (p.bat_cal < 900) p.bat_cal = 900; if (p.bat_cal > 1100) p.bat_cal = 1100;
    if (p.menu_fx > 1) p.menu_fx = 1;
    if (p.beep_on > 1) p.beep_on = 1; if (p.beep_trim > 1) p.beep_trim = 1; if (p.beep_fallback > 1) p.beep_fallback = 1;
    p.beep_level = prefs_clamp(p.beep_level, 10, 100);
    if (p.log_mode > 2) p.log_mode = 1; if (p.log_ls > 15) p.log_ls = 0;
    { const uint8_t ok[] = { 2, 5, 10, 20, 50 }; uint8_t best = 10; for (uint8_t v : ok) if (v == p.log_period) best = v; p.log_period = best; }
    { const uint8_t ok[] = { 0, 5, 10, 20, 30 }; uint8_t best = 10; for (uint8_t v : ok) if (v == p.beep_countdown) best = v; p.beep_countdown = best; }
}

// A pillanatnyi háttérvilágítás (%): a normál érték, amíg az utolsó érintés óta nem telt el a beállított idő;
// utána az energiatakarékos érték (de sosem fényesebb a normálnál). Érintésre az idle nullázódik, így azonnal visszaáll.
inline uint8_t backlight_percent(const PanelPrefs& p, uint32_t idle_ms) {
    if (p.dim_minutes && idle_ms >= (uint32_t)p.dim_minutes * 60000UL) return p.dim_brightness < p.brightness ? p.dim_brightness : p.brightness;
    return p.brightness;
}

// Százalék -> 8 bites PWM kitöltés. Négyzetes (gamma 2) görbe: a szem logaritmikus, így a kis értékek is jól szabályozhatók.
inline uint8_t backlight_duty(uint8_t percent) {
    if (percent == 0) return 0;
    if (percent > 100) percent = 100;
    uint32_t d = ((uint32_t)percent * percent * 255u + 5000u) / 10000u;
    return (uint8_t)(d < 1 ? 1 : d);
}
