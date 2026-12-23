#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  Telemetry - the part shared by the engine (CRSF processing, alarms) and the display (widgets, telemetry page).
//
//  The ELRS module passes the CRSF telemetry of the receiver and the flight controller (FC) to the transmitter: battery (0x08),
//  GPS (0x02), vario (0x07), baro altitude (0x09), attitude (0x1E), FC mode (0x21), airspeed (0x0A).
//  The engine collects these into a WireTelem (MSG_TELEM, ~5 Hz); a group is "fresh" if it arrived within 3 s.
//  The sensors are integers with fixed decimals (TelemSensor: name, unit, decimals); telem_get() and
//  telem_format() read the same way in the engine (alarm) and on the display (widget), so the two cannot differ.
// ═══════════════════════════════════════════════════════════════════════════════
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum TelemGroup : uint8_t { TG_BAT = 1, TG_GPS = 2, TG_VARIO = 4, TG_BARO = 8, TG_ATT = 16, TG_FMODE = 32, TG_AIR = 64, TG_LINK = 128 };
#define TELEM_FRESH_MS 3000

#pragma pack(push, 1)
struct WireTelem {                   // MSG_TELEM: 55 bytes
    uint8_t  fresh;                  // TG_* bits: fresh groups (TG_LINK is the link statistics)
    uint8_t  seen;                   // TG_* bits: has it ever arrived (this tells the sensor list what exists)
    uint16_t volt_dv;                // battery voltage, 0.1 V
    uint16_t curr_da;                // current, 0.1 A
    uint32_t used_mah;               // consumption, mAh
    uint8_t  bat_pct;                // battery, %
    int32_t  lat, lon;               // GPS, 1e-7 degrees
    uint16_t gspd_dkmh;              // GPS speed, 0.1 km/h
    uint16_t hdg_cdeg;               // heading, 0.01 degrees
    int16_t  galt_m;                 // GPS altitude, m
    uint8_t  sats;                   // satellites
    int16_t  vspd_cms;               // climb rate, cm/s (vario or baro)
    int32_t  balt_dm;                // baro altitude, dm
    int16_t  pitch_dd, roll_dd, yaw_dd;   // attitude, tenths of a degree
    uint16_t aspd_dkmh;              // airspeed, 0.1 km/h
    uint8_t  lq;                     // link: uplink LQ, %
    int8_t   rssi, snr;              // link: RSSI (dBm), SNR (dB)
    char     fmode[12];              // FC mode (e.g. "ACRO", "!FS!"), zero-terminated
};
#pragma pack(pop)
static_assert(sizeof(WireTelem) == 55, "WireTelem");

// ── sensors ──
enum TelemSensorId : uint8_t {
    TS_NONE = 0, TS_VOLT, TS_CURR, TS_USED, TS_BATPCT, TS_ALT, TS_VSPD, TS_GSPD, TS_HDG, TS_SATS, TS_GALT,
    TS_PITCH, TS_ROLL, TS_YAW, TS_ASPD, TS_LQ, TS_RSSI, TS_SNR, TS_FMODE, TS_GPS, TS_COUNT
};
struct TelemSensor { const char* name; const char* unit; uint8_t dec; uint8_t group; bool numeric; int32_t lo, hi; };   // lo..hi: range of the alarm threshold (with fixed decimals)
static const TelemSensor TELEM_SENSORS[TS_COUNT] = {
    { "None",        "",     0, 0,        false, 0, 0 },
    { "Battery",     "V",    1, TG_BAT,   true,  0, 1000 },
    { "Current",     "A",    1, TG_BAT,   true,  0, 5000 },
    { "Used",        "mAh",  0, TG_BAT,   true,  0, 99999 },
    { "Battery %",   "%",    0, TG_BAT,   true,  0, 100 },
    { "Altitude",    "m",    1, TG_BARO | TG_GPS, true, -10000, 100000 },
    { "Vario",       "m/s",  1, TG_VARIO | TG_BARO, true, -500, 500 },
    { "GPS speed",   "km/h", 1, TG_GPS,   true,  0, 5000 },
    { "Heading",     "\xC2\xB0", 0, TG_GPS, true, 0, 359 },
    { "Satellites",  "",     0, TG_GPS,   true,  0, 50 },
    { "GPS altitude","m",    0, TG_GPS,   true,  -1000, 10000 },
    { "Pitch",       "\xC2\xB0", 1, TG_ATT, true, -1800, 1800 },
    { "Roll",        "\xC2\xB0", 1, TG_ATT, true, -1800, 1800 },
    { "Yaw",         "\xC2\xB0", 1, TG_ATT, true, -1800, 1800 },
    { "Air speed",   "km/h", 1, TG_AIR,   true,  0, 5000 },
    { "Link quality","%",    0, TG_LINK,  true,  0, 100 },
    { "RSSI",        "dBm",  0, TG_LINK,  true,  -130, 0 },
    { "SNR",         "dB",   0, TG_LINK,  true,  -30, 30 },
    { "Flight mode", "",     0, TG_FMODE, false, 0, 0 },
    { "GPS position","",     0, TG_GPS,   false, 0, 0 },
};

// Value of the sensor with fixed decimals (TELEM_SENSORS[s].dec). false: no fresh data, or not a number.
// The altitude comes from the baro if that is fresh, otherwise from GPS; the vario from the vario frame or the baro's.
static inline bool telem_get(const WireTelem& t, uint8_t s, int32_t* v) {
    if (s == TS_NONE || s >= TS_COUNT || !TELEM_SENSORS[s].numeric) return false;
    uint8_t f = t.fresh;
    switch (s) {
    case TS_VOLT:   if (!(f & TG_BAT)) return false; *v = t.volt_dv; return true;
    case TS_CURR:   if (!(f & TG_BAT)) return false; *v = t.curr_da; return true;
    case TS_USED:   if (!(f & TG_BAT)) return false; *v = (int32_t)t.used_mah; return true;
    case TS_BATPCT: if (!(f & TG_BAT)) return false; *v = t.bat_pct; return true;
    case TS_ALT:    if (f & TG_BARO) { *v = t.balt_dm; return true; } if (f & TG_GPS) { *v = (int32_t)t.galt_m * 10; return true; } return false;
    case TS_VSPD:   if (!(f & (TG_VARIO | TG_BARO))) return false; *v = t.vspd_cms / 10; return true;
    case TS_GSPD:   if (!(f & TG_GPS)) return false; *v = t.gspd_dkmh; return true;
    case TS_HDG:    if (!(f & TG_GPS)) return false; *v = t.hdg_cdeg / 100; return true;
    case TS_SATS:   if (!(f & TG_GPS)) return false; *v = t.sats; return true;
    case TS_GALT:   if (!(f & TG_GPS)) return false; *v = t.galt_m; return true;
    case TS_PITCH:  if (!(f & TG_ATT)) return false; *v = t.pitch_dd; return true;
    case TS_ROLL:   if (!(f & TG_ATT)) return false; *v = t.roll_dd; return true;
    case TS_YAW:    if (!(f & TG_ATT)) return false; *v = t.yaw_dd; return true;
    case TS_ASPD:   if (!(f & TG_AIR)) return false; *v = t.aspd_dkmh; return true;
    case TS_LQ:     if (!(f & TG_LINK)) return false; *v = t.lq; return true;
    case TS_RSSI:   if (!(f & TG_LINK)) return false; *v = t.rssi; return true;
    case TS_SNR:    if (!(f & TG_LINK)) return false; *v = t.snr; return true;
    default: return false;
    }
}
// Does the sensor's data exist (has it ever arrived).
static inline bool telem_seen(const WireTelem& t, uint8_t s) {
    if (s == TS_NONE || s >= TS_COUNT) return false;
    return (t.seen & TELEM_SENSORS[s].group) != 0;
}
// A fixed-decimal value as text (without a unit): 123 / dec 1 -> "12.3".
static inline void telem_fmt_num(int32_t v, uint8_t dec, char* b, size_t n) {
    if (!dec) { snprintf(b, n, "%ld", (long)v); return; }
    long d = 1; for (uint8_t i = 0; i < dec && i < 9; i++) d *= 10; long a = v < 0 ? -(long)v : (long)v;
    snprintf(b, n, "%s%ld.%0*ld", v < 0 ? "-" : "", a / d, (int)(dec > 9 ? 9 : dec), a % d);
}
// The sensor's value to display, with its unit; no fresh data: "--". unit = false: without a unit.
static inline void telem_format(const WireTelem& t, uint8_t s, char* b, size_t n, bool unit = true) {
    if (!n) return;
    if (s == TS_FMODE) { if (t.fresh & TG_FMODE) { snprintf(b, n, "%.*s", (int)sizeof t.fmode, t.fmode); } else snprintf(b, n, "--"); return; }
    if (s == TS_GPS) {
        if (!(t.fresh & TG_GPS)) { snprintf(b, n, "--"); return; }
        char la[24], lo[24]; telem_fmt_num(t.lat / 100, 5, la, sizeof la); telem_fmt_num(t.lon / 100, 5, lo, sizeof lo);
        snprintf(b, n, "%s, %s", la, lo); return;
    }
    int32_t v;
    if (!telem_get(t, s, &v)) { snprintf(b, n, "--"); return; }
    char x[24]; telem_fmt_num(v, TELEM_SENSORS[s].dec, x, sizeof x);
    const char* u = TELEM_SENSORS[s].unit;
    if (unit && u[0]) snprintf(b, n, "%s %s", x, u); else snprintf(b, n, "%s", x);
}

// ── alarms (per profile; evaluated by the engine) ──
#define TELEM_MAX_ALARMS 4
struct WireTAlarm {                  // CS_TALARM: 8 bytes
    uint8_t  sensor;                 // TS_*; 0 = none
    uint8_t  above;                  // 0: falls below, 1: rises above
    uint16_t track;                  // sound (track); 0 = alarm beep
    int32_t  value;                  // threshold, with the sensor's fixed decimals
};
static_assert(sizeof(WireTAlarm) == 8, "WireTAlarm");
static inline bool talarm_valid(const WireTAlarm& a) {
    if (a.sensor >= TS_COUNT || a.above > 1) return false;
    if (a.sensor == TS_NONE) return true;
    const TelemSensor& s = TELEM_SENSORS[a.sensor];
    return s.numeric && a.value >= s.lo && a.value <= s.hi;
}
