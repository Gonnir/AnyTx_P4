#pragma once
// Portable core of the hardware inputs (independent of the Arduino layer, testable on the host): button filter and quadrature decoder.
#include <stdint.h>

// Button filter: the raw state has to be stable for DEBOUNCE_MS. update() is true if the filtered state changed.
struct BtnFilter {
    static constexpr uint32_t DEBOUNCE_MS = 20;
    bool state = false, raw = false; uint32_t since = 0;
    bool update(bool rawPressed, uint32_t now) {
        if (rawPressed != raw) { raw = rawPressed; since = now; }
        if (raw != state && now - since >= DEBOUNCE_MS) { state = raw; return true; }
        return false;
    }
};

// Quadrature decoder: every valid transition of the A/B signal is a quarter step (±1); bouncing back and forth cancels itself out,
// a skipped (invalid) transition does not count. One detent = `stepsPerDetent` quarter steps (4: full, 2: half).
// step() returns +1 / -1 when a detent is reached, otherwise 0. Can be called from an ISR too (the state is one byte + one signed number).
struct QuadDecoder {
    uint8_t stepsPerDetent = 4; uint8_t old = 0; int8_t acc = 0; bool primed = false;
    int step(bool a, bool b) {
        // old(2 bits) << 2 | new(2 bits) -> ±1 / 0; the code: the order 00 01 11 10 is one direction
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
