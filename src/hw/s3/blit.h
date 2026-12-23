#pragma once
// Fekvő (480x320) logikai terület beírása a panel natív, álló (320x480) képkockájába.
// Leképezés (megegyezik az Arduino_GFX setRotation(1)-gyel és az érintés térképével):
//   logikai (x, y)  ->  natív (NATIVE_W - 1 - y, x)
// Az LVGL a logikai területet részleges módban egy kis belső RAM-pufferbe rajzolja. Abból oszloponként olvasunk (a belső RAM-ban ez
// ugyanolyan gyors, mint soronként), a PSRAM-ba viszont folytonosan, 32 bitenként írunk: így nem kell munkapuffer.
#include <stdint.h>
#include <stddef.h>

#define BLIT_NATIVE_W 320
#define BLIT_NATIVE_H 480

// SWAP: a pixelek felcserélt bájtokkal kerülnek a képkockába (a panel a felső bájtot várja elöl), így az változtatás nélkül küldhető.
// src: w*h pixel, soronként w. frame: BLIT_NATIVE_W*BLIT_NATIVE_H pixel, 4 bájtra igazítva.
template <bool SWAP = false>
inline void blit_region_rotated(uint16_t* frame, const uint16_t* src, int x1, int y1, int x2, int y2) {
    const int w = x2 - x1 + 1, h = y2 - y1 + 1;
    const int nx = BLIT_NATIVE_W - 1 - y2;      // natív bal oszlop; a natív felső sor: x1
    const auto px = [](uint32_t v) -> uint32_t { return SWAP ? ((v << 8) & 0xFF00u) | (v >> 8) : v; };
    for (int c = 0; c < w; c++) {
        const uint16_t* s = src + (size_t)(h - 1) * w + c;               // alulról felfelé: a natív sorban balról jobbra
        uint16_t* d = frame + (size_t)(x1 + c) * BLIT_NATIVE_W + nx;
        int n = h;
        if (nx & 1) { *d++ = (uint16_t)px(*s); s -= w; n--; }
        typedef uint32_t __attribute__((may_alias)) u32a;
        u32a* q = (u32a*)d;
        for (; n >= 2; n -= 2) { const uint32_t a = *s, b = *(s - w); s -= 2 * w; *q++ = px(a) | (px(b) << 16); }
        if (n) *(uint16_t*)q = (uint16_t)px(*s);
    }
}
