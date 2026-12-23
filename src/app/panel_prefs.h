#pragma once
// The panel's own settings (not stored in the RP2040): backlight and power-saving dimming.
#include <stdint.h>
#include "../audio/edgetx_ids.h"
#include "anytx_link.h"

struct PanelPrefs {
    uint8_t brightness     = 80;    // normal backlight, %  (5..100)
    uint8_t dim_brightness = 15;    // power-saving backlight, %  (1..100, cannot be higher than the normal one)
    uint8_t dim_minutes    = 2;     // dims after this many minutes without a touch; 0 = never
    uint8_t theme          = 1;     // index of the display theme (ui/theme.cpp); takes effect after a restart
    // battery monitor (only if PIN_VBAT_ADC is set in hw/board_pins.h)
    uint8_t  bat_cells     = 1;     // number of cells in series (1..4)
    uint16_t bat_warn_mv   = 3500;  // warning, mV per cell
    uint16_t bat_crit_mv   = 3300;  // critical, mV per cell
    uint16_t bat_snd_low   = ETX_TX_BAT_LOW;  // sound track for a low battery (0 = no sound); default: EdgeTX "transmitter battery low"
    uint16_t bat_snd_crit  = ETX_BAT_CRIT;    // sound track for a critical battery; default: "critical low battery"; repeats every 30 s
    uint16_t bat_cal       = 1000;  // fine tuning in per mille (900..1100): multiplier of the measured voltage
    uint8_t  menu_fx       = 0;     // menu transition effects (glitch scan): 1 = on, 0 = off (immediate change, this is the default)
    uint8_t  snd_defaults  = 1;     // version of the sound defaults (1: EdgeTX sound pack); updated once for an older save
    // beeping (the display's tone generator, src/audio/tone.h) - on the speaker, without a separate buzzer
    uint8_t  beep_on       = 1;     // main switch
    uint8_t  beep_level    = 60;    // beep volume relative to the main volume, % (10..100)
    uint8_t  beep_trim     = 1;     // trim beep (pitch follows the position, separate signal at the centre and the ends)
    uint8_t  beep_countdown = 10;   // countdown: beeps from this many seconds before expiry (0 = off, 5, 10, 20, 30)
    uint8_t  beep_fallback = 1;     // if a sound file is missing (or there is no SD card): an alarm beep instead
    // flight log to SD (CSV, /anytx/logs): when it writes and how often
    uint8_t  log_mode      = 1;     // 0 = off, 1 = while fresh telemetry arrives, 2 = while logic switch log_ls is on
    uint8_t  log_ls        = 0;     // 0..15 = L1..L16 (log_mode 2)
    uint8_t  log_period    = 10;    // in units of 0.1 s: 2, 5, 10, 20 or 50
};
// Whether a beep coming from the engine (EV_BEEP) may sound according to the settings.
inline bool beep_allowed(const PanelPrefs& p, uint8_t kind, uint8_t param) {
    if (!p.beep_on) return false;
    switch (kind) {
    case BEEP_TRIM: case BEEP_TRIM_CENTER: case BEEP_TRIM_LIMIT: return p.beep_trim != 0;
    case BEEP_COUNTDOWN: return p.beep_countdown && param <= p.beep_countdown;
    default: return true;
    }
}
// Old save (snd_defaults < 1): battery sounds not chosen (0) become the matching files of the EdgeTX pack.
inline void prefs_migrate(PanelPrefs& p) {
    if (p.snd_defaults < 1) {
        if (!p.bat_snd_low)  p.bat_snd_low  = ETX_TX_BAT_LOW;
        if (!p.bat_snd_crit) p.bat_snd_crit = ETX_BAT_CRIT;
        p.snd_defaults = 1;
    }
}

// Field-by-field comparison (memcmp would look at the padding bytes of the structure too, whose contents are undefined).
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
    if (p.bat_crit_mv >= p.bat_warn_mv) p.bat_crit_mv = p.bat_warn_mv - 50;      // critical is always below the warning
    if (p.bat_cal < 900) p.bat_cal = 900; if (p.bat_cal > 1100) p.bat_cal = 1100;
    if (p.menu_fx > 1) p.menu_fx = 1;
    if (p.beep_on > 1) p.beep_on = 1; if (p.beep_trim > 1) p.beep_trim = 1; if (p.beep_fallback > 1) p.beep_fallback = 1;
    p.beep_level = prefs_clamp(p.beep_level, 10, 100);
    if (p.log_mode > 2) p.log_mode = 1; if (p.log_ls > 15) p.log_ls = 0;
    { const uint8_t ok[] = { 2, 5, 10, 20, 50 }; uint8_t best = 10; for (uint8_t v : ok) if (v == p.log_period) best = v; p.log_period = best; }
    { const uint8_t ok[] = { 0, 5, 10, 20, 30 }; uint8_t best = 10; for (uint8_t v : ok) if (v == p.beep_countdown) best = v; p.beep_countdown = best; }
}

// The current backlight (%): the normal value until the set time has passed since the last touch;
// then the power-saving value (but never brighter than normal). A touch resets idle, so it returns immediately.
inline uint8_t backlight_percent(const PanelPrefs& p, uint32_t idle_ms) {
    if (p.dim_minutes && idle_ms >= (uint32_t)p.dim_minutes * 60000UL) return p.dim_brightness < p.brightness ? p.dim_brightness : p.brightness;
    return p.brightness;
}

// Percent -> 8-bit PWM duty. Quadratic (gamma 2) curve: the eye is logarithmic, so small values can be adjusted well too.
inline uint8_t backlight_duty(uint8_t percent) {
    if (percent == 0) return 0;
    if (percent > 100) percent = 100;
    uint32_t d = ((uint32_t)percent * percent * 255u + 5000u) / 10000u;
    return (uint8_t)(d < 1 ? 1 : d);
}
