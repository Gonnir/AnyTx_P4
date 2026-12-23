// PPM output -> PPM input in a loop (PPMOut's frame into ppm_isr), and the SBUS receiver: noise, reception starting mid-frame, end markers.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/engine/config.h"
#include "../src/engine/input.cpp"
#include "../src/engine/hid_parser.cpp"
#include "../src/engine/hal.h"
#include "../src/engine/usb_diag.h"
#include "../src/engine/ppm_out.h"
uint32_t sim_ms = 1000, sim_us_extra = 0;
UsbDiag g_diag;
struct NullAux : AuxPort { int available() override { return 0; } int read() override { return -1; } void begin(uint32_t, AuxFormat) override {} void end() override {} };
AuxPort& hal_aux_port() { static NullAux a; return a; }
AuxPort& hal_iox_port() { return hal_aux_port(); }
void hal_crit_enter() {} void hal_crit_exit() {} void hal_crit_enter_isr() {} void hal_crit_exit_isr() {}
uint8_t crsfCRC8(const uint8_t*, uint8_t) { return 0; }
static int (*g_cb)(void*, uint32_t*); static void* g_arg; static uint64_t g_t, g_last;
void hal_ppm_out_begin(int, bool, int (*cb)(void*, uint32_t*), void* a) { g_cb = cb; g_arg = a; } void hal_ppm_out_end() {}
static void edge() { ppm_isr((uint32_t)(g_t - g_last)); g_last = g_t; }
// plays one frame; with an inverted signal the rising edge is the end of the pulse. glitch >= 0: a disturbing edge in the middle of that section.
static int play(bool inv, int glitch = -1) { uint32_t us[PPM_FRAME_SEGS]; int n = g_cb(g_arg, us); for (int i = 0; i < n; i++) { if ((i & 1) == (inv ? 1 : 0)) edge(); if (i == glitch) { g_t += us[i] / 2; edge(); g_t += us[i] - us[i] / 2; } else g_t += us[i]; } return n; }
static int fails = 0;
#define CHECK(c) do { if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static void ppm(int nch, bool inv, int frame) {
    PPMConfig c; c.channels = nch; c.invert = inv; c.frame_us = frame; c.pulse_us = 300;
    PPMOut o; g_t = 5000000; o.begin(1, c);
    uint16_t ch[CRSF_NUM_CHANNELS]; for (int i = 0; i < CRSF_NUM_CHANNELS; i++) ch[i] = (uint16_t)(CRSF_CHANNEL_MIN + i * 100);
    o.setChannels(ch);
    uint64_t f0 = 0, f1 = 0; g_ppm_count = 0;
    for (int k = 0; k < 10; k++) { f0 = f1; f1 = g_t; CHECK(play(inv) == 2 * (nch + 1)); }
    o.setEnabled(false); CHECK(play(inv) == 0); o.setEnabled(true);
    int bad = 0; for (int i = 0; i < nch; i++) { int us = 1000 + i * 100 * 1000 / (CRSF_CHANNEL_MAX - CRSF_CHANNEL_MIN); if (abs((int)g_ppm_raw[i] - us) > 2) bad++; }
    printf("ppm %d ch inv %d: received %d, wrong %d, frame %u us\n", nch, inv, g_ppm_count, bad, (unsigned)(f1 - f0));
    CHECK(g_ppm_count == nch && !bad && (int)(f1 - f0) == frame);
    o.end();
}
int main() {
    ppm(8, false, 22500); ppm(8, true, 22500); ppm(4, false, 20000); ppm(6, false, 22500); ppm(16, false, 40000);
    // a disturbing spike in the middle of a channel: the frame is skipped, the channels do not slip
    { PPMConfig c; PPMOut o; g_t = 9000000; o.begin(1, c); uint16_t ch[16]; for (int i = 0; i < 16; i++) ch[i] = (uint16_t)(CRSF_CHANNEL_MIN + i * 100); o.setChannels(ch);
      int frames = 0, wrong = 0; play(false); g_ppm_updated = false;
      for (int k = 0; k < 40; k++) { play(false, k % 5 == 2 ? 3 : -1); if (g_ppm_updated) { g_ppm_updated = false; if (k) { frames++; if (g_ppm_count != 8 || abs((int)g_ppm_raw[0] - 1000) > 2) wrong++; } } }
      printf("ppm with glitches: %d frames, %d wrong\n", frames, wrong); CHECK(frames > 25 && !wrong); o.end(); }
    // SBUS
    auto enc = [](const uint16_t* ch, uint8_t fl, uint8_t end, uint8_t* f) { memset(f, 0, 25); f[0] = 0x0F; for (int i = 0; i < 176; i++) if (ch[i / 11] >> (i % 11) & 1) f[1 + i / 8] |= (uint8_t)(1 << (i % 8)); f[23] = fl; f[24] = end; };
    uint16_t ch[16], got[16]; uint8_t f[25], fl = 0;
    for (int i = 0; i < 16; i++) ch[i] = (uint16_t)(172 + i * 109);
    for (uint8_t end : { 0x00, 0x04, 0x14, 0x24, 0x34 }) { SbusParser p; enc(ch, 0x08, end, f); int n = 0; for (uint8_t b : f) n += p.push(b, got, fl); CHECK(n == 1 && !memcmp(ch, got, sizeof ch) && fl == 0x08); }
    // sticks at rest, 0F in the data: reception may start at any byte, and it recovers even without a silence signal
    { for (int i = 0; i < 16; i++) ch[i] = 992; ch[0] = 0x00F; enc(ch, 0, 0, f); int worst = 0;
      for (int start = 0; start < 25; start++) { SbusParser p; int first = -1, wrong = 0; for (int k = 0; k < 25 * 20; k++) if (p.push(f[(start + k) % 25], got, fl)) { if (first < 0) first = k; if (memcmp(ch, got, sizeof ch)) wrong++; }
          if (first > worst) worst = first; CHECK(first >= 0 && !wrong); }
      printf("sbus: started mid-frame, first good frame within %d bytes\n", worst); CHECK(worst <= 75); }
    { SbusParser p; int n = 0; for (int k = 0; k < 11; k++) p.push(f[k], got, fl); p.gap(); for (uint8_t b : f) n += p.push(b, got, fl); CHECK(n == 1 && p.bad == 1); }
    printf(fails ? "FAIL %d\n" : "PPM / SBUS OK\n", fails); return fails != 0;
}
