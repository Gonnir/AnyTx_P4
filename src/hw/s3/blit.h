#pragma once
// Fekvő (480x320) logikai terület beírása a panel natív, álló (320x480) képkockájába.
// Leképezés (megegyezik az Arduino_GFX setRotation(1)-gyel és az érintés térképével):
//   logikai (x, y)  ->  natív (NATIVE_W - 1 - y, x)
// Az LVGL a logikai területet részleges módban egy kis belső RAM-pufferbe rajzolja; itt a terület
// először a belső RAM-ban elfordul (gyors, oszlopos írás), majd soronként kerül a PSRAM-képkockába.
#include <stdint.h>
#include <string.h>

#define BLIT_NATIVE_W 320
#define BLIT_NATIVE_H 480

// src: w*h pixel, soronként w. tmp: legalább w*h pixel. frame: BLIT_NATIVE_W*BLIT_NATIVE_H pixel.
inline void blit_region_rotated(uint16_t* frame, const uint16_t* src, uint16_t* tmp, int x1, int y1, int x2, int y2) {
    const int w = x2 - x1 + 1, h = y2 - y1 + 1;
    // tmp: h széles, w magas; a (x, y) forráspixel a tmp (h-1-(y), x) helyére kerül (y a terület tetejétől számítva)
    for (int y = 0; y < h; y++) {
        const uint16_t* s = src + (size_t)y * w;
        uint16_t* d = tmp + (h - 1 - y);
        for (int x = 0; x < w; x++, d += h) *d = s[x];
    }
    // natív bal oszlop: NATIVE_W-1-y2, natív felső sor: x1
    const int nx = BLIT_NATIVE_W - 1 - y2;
    for (int r = 0; r < w; r++)
        memcpy(frame + (size_t)(x1 + r) * BLIT_NATIVE_W + nx, tmp + (size_t)r * h, (size_t)h * sizeof(uint16_t));
}
