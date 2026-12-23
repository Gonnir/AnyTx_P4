// Reading out a telemetry value from the files of the EdgeTX sound pack (src/audio/edgetx_ids.h, edgetx_en.h):
// number (0-99 = tracks 1-100, 100-900 = 1101-1109, "thousand" 1110, "minus" 1112), decimal ("point N" 1174+N),
// unit (singular / plural). E.g. 11.8 V -> "11" "point eight" "volts"; 1234 mAh -> "1" "thousand" "200" "34" "milliamp-hours".
#pragma once
#include <stdint.h>
#include "telem.h"

#define SAY_MAX 10

// Track of the sensor's unit: singular (plural = false) or plural; 0 = no unit that can be spoken
static inline uint16_t say_unit(uint8_t s, bool plural) {
    switch (s) {
        case TS_VOLT:   return plural ? 1115 : 1114;
        case TS_CURR:   return plural ? 1117 : 1116;
        case TS_USED:   return plural ? 1141 : 1140;
        case TS_BATPCT: case TS_LQ: return plural ? 1139 : 1138;
        case TS_ALT: case TS_GALT: return plural ? 1131 : 1130;
        case TS_VSPD:   return plural ? 1123 : 1122;
        case TS_GSPD: case TS_ASPD: return plural ? 1127 : 1126;
        case TS_HDG: case TS_PITCH: case TS_ROLL: case TS_YAW: return plural ? 1153 : 1152;
        case TS_RSSI:   return plural ? 1453 : 1452;
        case TS_SNR:    return plural ? 1147 : 1146;
        default:        return 0;   // satellites: a bare number
    }
}

// Tracks of an integer (0..99999); returns how many items it wrote
static inline int say_int(int32_t n, uint16_t* out, int max) {
    int k = 0;
    auto put = [&](uint16_t t) { if (k < max) out[k++] = t; };
    if (n > 99999) n = 99999;
    if (n >= 1000) { int32_t th = n / 1000; n %= 1000;
        if (th >= 100) { put((uint16_t)(1100 + th / 100)); th %= 100; if (th) put((uint16_t)(th + 1)); }
        else put((uint16_t)(th + 1));
        put(1110); }
    if (n >= 100) { put((uint16_t)(1100 + n / 100)); n %= 100; if (n) put((uint16_t)(n + 1)); }
    else if (n > 0 || k == 0) put((uint16_t)(n + 1));
    return k;
}

// Speaking the sensor's value (the value is in the sensor's integer unit, e.g. 118 = 11.8 V). 0: cannot be spoken (GPS, FC mode).
static inline int say_value(uint8_t s, int32_t v, uint16_t* out, int max) {
    if (s == TS_NONE || s >= TS_COUNT || !TELEM_SENSORS[s].numeric) return 0;
    int k = 0;
    if (v < 0) { if (k < max) out[k++] = 1112; v = -v; }
    uint8_t dec = TELEM_SENSORS[s].dec;
    int32_t ip = v, fp = 0;
    if (dec == 1) { ip = v / 10; fp = v % 10; }
    k += say_int(ip, out + k, max - k);
    if (dec == 1 && fp && k < max) out[k++] = (uint16_t)(1174 + fp);
    uint16_t u = say_unit(s, !(dec == 0 ? ip == 1 : (ip == 1 && fp == 0)));
    if (u && k < max) out[k++] = u;
    return k;
}
