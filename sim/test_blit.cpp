// Hoston futó teszt a fekvő -> natív elforgatáshoz: minden pixel a (319-y, x) helyre kerül, a terület körül semmi sem változik.
#include <cstdio>
#include <vector>
#include <cstdlib>
#include "../src/hw/s3/blit.h"
int main() {
    int fails = 0; srand(7);
    for (int iter = 0; iter < 400; iter++) {
        std::vector<uint16_t> frame(BLIT_NATIVE_W * BLIT_NATIVE_H, 0xFFFF);
        int x1 = rand() % 480, y1 = rand() % 320; int x2 = x1 + rand() % (480 - x1), y2 = y1 + rand() % (320 - y1);
        if (iter == 0) { x1 = 0; y1 = 0; x2 = 479; y2 = 319; }
        if (iter == 1) { x1 = 0; y1 = 0; x2 = 0; y2 = 0; }
        if (iter == 2) { x1 = 479; y1 = 319; x2 = 479; y2 = 319; }
        int w = x2 - x1 + 1, h = y2 - y1 + 1;
        std::vector<uint16_t> src(w * h);
        for (int i = 0; i < w * h; i++) src[i] = (uint16_t)(i * 7 + 1) % 0xFFFE;
        const bool swap = iter & 1;                                 // a kijelző felcserélt bájtokkal kéri
        if (swap) blit_region_rotated<true>(frame.data(), src.data(), x1, y1, x2, y2);
        else blit_region_rotated(frame.data(), src.data(), x1, y1, x2, y2);
        for (int ny = 0; ny < BLIT_NATIVE_H; ny++) for (int nx = 0; nx < BLIT_NATIVE_W; nx++) {
            int lx = ny, ly = BLIT_NATIVE_W - 1 - nx;             // inverz leképezés
            bool in = lx >= x1 && lx <= x2 && ly >= y1 && ly <= y2;
            uint16_t exp = in ? src[(ly - y1) * w + (lx - x1)] : 0xFFFF;
            if (in && swap) exp = (uint16_t)((exp << 8) | (exp >> 8));
            if (frame[ny * BLIT_NATIVE_W + nx] != exp) { if (fails < 5) printf("FAIL iter %d at native (%d,%d)\n", iter, nx, ny); fails++; }
        }
    }
    printf(fails ? "FAILED (%d)\n" : "ALL OK\n", fails); return fails != 0;
}
