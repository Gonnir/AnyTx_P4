#pragma once
// Writing a landscape (480x320) logical area into the panel's native, portrait (320x480) frame.
// Mapping (the same as setRotation(1) of Arduino_GFX and the touch mapping):
//   logical (x, y)  ->  native (NATIVE_W - 1 - y, x)
// LVGL draws the logical area in partial mode into a small internal RAM buffer. We read from that by columns (in internal RAM this is
// just as fast as by rows), but write to PSRAM contiguously, 32 bits at a time: so no working buffer is needed.
#include <stdint.h>
#include <stddef.h>

#define BLIT_NATIVE_W 320
#define BLIT_NATIVE_H 480

// SWAP: the pixels go into the frame with swapped bytes (the panel expects the high byte first), so it can be sent without a change.
// src: w*h pixels, w per row. frame: BLIT_NATIVE_W*BLIT_NATIVE_H pixels, aligned to 4 bytes.
template <bool SWAP = false>
inline void blit_region_rotated(uint16_t* frame, const uint16_t* src, int x1, int y1, int x2, int y2) {
    const int w = x2 - x1 + 1, h = y2 - y1 + 1;
    const int nx = BLIT_NATIVE_W - 1 - y2;      // native left column; the native top row: x1
    const auto px = [](uint32_t v) -> uint32_t { return SWAP ? ((v << 8) & 0xFF00u) | (v >> 8) : v; };
    for (int c = 0; c < w; c++) {
        const uint16_t* s = src + (size_t)(h - 1) * w + c;               // from bottom to top: left to right in the native row
        uint16_t* d = frame + (size_t)(x1 + c) * BLIT_NATIVE_W + nx;
        int n = h;
        if (nx & 1) { *d++ = (uint16_t)px(*s); s -= w; n--; }
        typedef uint32_t __attribute__((may_alias)) u32a;
        u32a* q = (u32a*)d;
        for (; n >= 2; n -= 2) { const uint32_t a = *s, b = *(s - w); s -= 2 * w; *q++ = px(a) | (px(b) << 16); }
        if (n) *(uint16_t*)q = (uint16_t)px(*s);
    }
}
