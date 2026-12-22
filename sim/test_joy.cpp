// USB joystick leképezés: g++ -std=c++17 -Isrc -Ishared -Isim/host sim/test_joy.cpp
#include "engine/config.h"
#include <stdio.h>
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
int main() {
    uint16_t ch[16]; for (int i = 0; i < 16; i++) ch[i] = 992;
    JoyReport r; joyFromChannels(ch, r);
    for (int i = 0; i < 8; i++) CHECK(r.axis[i] == 0); CHECK(r.buttons == 0);
    ch[0] = 1811; ch[1] = 172; ch[2] = 1401; ch[7] = 2000;          // +100%, -100%, ~+50%, túlvezérelt
    ch[8] = 1811; ch[9] = 172; ch[10] = 1300; ch[11] = 1500; ch[15] = 600;
    joyFromChannels(ch, r);
    printf("axes %d %d %d %d, buttons %08X\n", r.axis[0], r.axis[1], r.axis[2], r.axis[7], r.buttons);
    CHECK(r.axis[0] == 32767 && r.axis[1] == -32767 && r.axis[2] > 16000 && r.axis[2] < 16500 && r.axis[7] == 32767);
    CHECK(r.buttons == ((1u << 0) | (1u << (8 + 1)) | (1u << 3)));   // CH9 fent, CH10 lent, CH12 fent (+62%); CH16 -48%: még nem gomb
    printf(fails ? "%d FAILURES\n" : "ALL OK\n", fails); return fails != 0;
}
