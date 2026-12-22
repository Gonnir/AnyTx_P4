#pragma once
// Arduino-alapfüggvények a motor hoston futó fordításához (szimulátor, tesztek).
// Az idő a szimulátor órája (sim_ms), így a tesztek determinisztikusak.
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include <algorithm>

extern uint32_t sim_ms;            // ezredmásodperc (a szimulátor lépteti)
extern uint32_t sim_us_extra;      // a micros() minden hívásra 1 µs-ot lép előre (a rövid várakozó ciklusok ne akadjanak meg)

inline uint32_t millis() { return sim_ms; }
inline uint32_t micros() { return sim_ms * 1000u + (++sim_us_extra % 1000u); }
inline void delay(uint32_t) {}
inline void delayMicroseconds(uint32_t) {}
inline void yield() {}

#ifndef IRAM_ATTR
#define IRAM_ATTR
#endif

template <typename T, typename A, typename B>
inline T constrain_impl(T x, A lo, B hi) { return x < (T)lo ? (T)lo : (x > (T)hi ? (T)hi : x); }
#define constrain(x, lo, hi) constrain_impl((x), (lo), (hi))

inline long map(long x, long in_min, long in_max, long out_min, long out_max) {
    return (x - in_min) * (out_max - out_min) / (in_max - in_min) + out_min;
}
using std::min;
using std::max;
