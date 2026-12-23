// RP2040 I/O expander: frame, noise, resynchronisation, dropout. g++ -std=c++17 -Isrc -Isrc/engine -Ishared -Isim/host sim/test_iox.cpp
#include "engine/iox_link.h"
#include <stdio.h>
#include <deque>
#include <random>
static int f = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); f++; } } while (0)
struct Fake : AuxPort {
    std::deque<uint8_t> q; AuxFormat fmt = AuxFormat::NONE; uint32_t baud = 0;
    void begin(uint32_t b, AuxFormat x) override { baud = b; fmt = x; }
    void end() override {} int available() override { return (int)q.size(); }
    int read() override { if (q.empty()) return -1; int b = q.front(); q.pop_front(); return b; }
};
int main() {
    IoxState a; a.seq = 7; a.fw = 1; a.buttons = 0x2A55; a.adc[0] = 0; a.adc[1] = 0x5AA5; a.adc[2] = 32760; a.adc[3] = 12345;
    uint8_t w[IOX_FRAME_LEN]; CHECK(iox_encode(a, w) == 18);
    { IoxParser p; IoxState r; int n = 0; for (uint8_t b : w) n += p.push(b, r);
      CHECK(n == 1 && r.seq == 7 && r.buttons == 0x2A55 && r.adc[1] == 0x5AA5 && r.adc[2] == 32760 && r.adc[3] == 12345); }
    // any single bad byte: that frame is lost, the next one arrives
    for (int k = 0; k < IOX_FRAME_LEN; k++) for (int bit = 0; bit < 8; bit++) {
        IoxParser p; IoxState r; int n = 0; uint8_t bad[IOX_FRAME_LEN]; memcpy(bad, w, sizeof bad); bad[k] ^= (uint8_t)(1 << bit);
        for (uint8_t b : bad) n += p.push(b, r);
        CHECK(n == 0);
        for (int j = 0; j < 2; j++) for (uint8_t b : w) n += p.push(b, r);
        CHECK(n >= 1 && r.buttons == 0x2A55);
    }
    // noise (with many sync bytes in it) between frames: no false frame, at least half of the frames arrive
    { std::mt19937 g(1); IoxParser p; IoxState r; int n = 0; bool wrong = false;
      for (int i = 0; i < 20000; i++) {
          int z = g() % 20; for (int j = 0; j < z; j++) { uint32_t v = g(); uint8_t b = v % 4 == 0 ? IOX_SYNC1 : v % 4 == 1 ? IOX_SYNC2 : (uint8_t)(v >> 8); if (p.push(b, r)) wrong = true; }
          for (uint8_t b : w) if (p.push(b, r)) { n++; if (r.adc[3] != 12345 || r.buttons != 0x2A55) wrong = true; }
      }
      printf("noise: %d / 20000 frames\n", n); CHECK(!wrong && n > 10000); }
    // connection: searching, alive, holds for 250 ms, then everything released
    { Fake q; IoxLink l; l.begin(nullptr); CHECK(l.status() == IOX_OFF && l.adc(0) < 0); l.poll(1);
      l.begin(&q); CHECK(q.fmt == AuxFormat::IOX_8N1 && q.baud == 115200 && l.status() == IOX_SEARCHING && l.adc(2) == -1);
      q.q.insert(q.q.end(), w, w + sizeof w); l.poll(1000); CHECK(l.ok() && l.adc(2) == 32760 && l.adc(4) == -1 && l.buttons() == 0x2A55);
      l.poll(1250); CHECK(l.ok()); l.poll(1251); CHECK(l.status() == IOX_SEARCHING && l.buttons() == 0 && l.adc(2) == -1); }
    printf(f ? "FAIL %d\n" : "IOX OK\n", f); return f != 0;
}
