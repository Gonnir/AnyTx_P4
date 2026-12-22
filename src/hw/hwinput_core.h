#pragma once
// Hardveres bemenetek hordozható magja (az Arduino-rétegtől független, hoston tesztelhető): gomb-szűrő és kvadratúra-dekóder.
#include <stdint.h>

// Gomb-szűrő: a nyers állapotnak DEBOUNCE_MS-ig stabilnak kell lennie. update() igaz, ha a szűrt állapot változott.
struct BtnFilter {
    static constexpr uint32_t DEBOUNCE_MS = 20;
    bool state = false, raw = false; uint32_t since = 0;
    bool update(bool rawPressed, uint32_t now) {
        if (rawPressed != raw) { raw = rawPressed; since = now; }
        if (raw != state && now - since >= DEBOUNCE_MS) { state = raw; return true; }
        return false;
    }
};

// Kvadratúra-dekóder: az A/B jel minden érvényes váltása negyed lépés (±1); a pattogás oda-vissza kioltja önmagát,
// a kihagyott (érvénytelen) váltás nem számít. Egy kattanás (detent) = `stepsPerDetent` negyedlépés (4: teljes, 2: fél).
// step() +1 / -1 értéket ad egy kattanás elérésekor, különben 0. ISR-ből is hívható (egy bájt + egy előjeles szám az állapot).
struct QuadDecoder {
    uint8_t stepsPerDetent = 4; uint8_t old = 0; int8_t acc = 0; bool primed = false;
    int step(bool a, bool b) {
        // régi(2 bit) << 2 | új(2 bit) -> ±1 / 0; a kód: 00 01 11 10 sorrend az egyik irány
        static const int8_t t[16] = { 0, +1, -1, 0,   -1, 0, 0, +1,   +1, 0, 0, -1,   0, -1, +1, 0 };
        uint8_t nw = (uint8_t)((a ? 1 : 0) | (b ? 2 : 0));
        if (!primed) { primed = true; old = nw; return 0; }
        int8_t d = t[(old << 2) | nw]; old = nw;
        if (!d) return 0;
        acc += d;
        if (acc >= (int8_t)stepsPerDetent)  { acc = 0; return +1; }
        if (acc <= -(int8_t)stepsPerDetent) { acc = 0; return -1; }
        return 0;
    }
};
