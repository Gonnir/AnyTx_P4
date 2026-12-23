#include "../src/audio/mp3.h"
#include "../src/audio/wav.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <vector>
static int fails = 0;
#define CHECK(c) do{ if(!(c)){ printf("FAIL line %d: %s\n",__LINE__,#c); fails++; } }while(0)
struct Mem : ByteSource { std::vector<uint8_t> d; size_t p = 0, chunk = 1 << 30;
    size_t read(uint8_t* dst, size_t n) override { if (n > chunk) n = chunk; size_t k = p + n > d.size() ? d.size() - p : n; if (!k) return 0; memcpy(dst, d.data() + p, k); p += k; return k; }
    bool seek(size_t q) override { if (q > d.size()) return false; p = q; return true; } };
static bool load(const char* f, Mem& m) { FILE* fp = fopen(f, "rb"); if (!fp) return false; uint8_t b[4096]; size_t k; while ((k = fread(b, 1, sizeof b, fp)) > 0) m.d.insert(m.d.end(), b, b + k); fclose(fp); return true; }
struct R { bool ok; size_t frames; int peak; int cross; double rms; int mid; };
static R play(Mem& m, uint8_t vol = 30) {
    static Mp3Player* p = new Mp3Player; R r{false, 0, 0, 0, 0, 0}; m.p = 0; r.ok = p->open(&m); if (!r.ok) return r;
    std::vector<int16_t> out(2 * 4096); int prev = 0, pm = 0; double e = 0;
    for (;;) { size_t n = p->render(out.data(), 4096, vol);
        for (size_t i = 0; i < n; i++) { int s = out[2 * i]; if (abs(s) > r.peak) r.peak = abs(s); if (prev != 0 && s != 0 && (prev < 0) != (s < 0)) r.cross++; if (s) prev = s; e += (double)s * s; }
        for (size_t i = 0; i < n; i++) { size_t fi = r.frames + i; int s = out[2 * i]; if (fi >= 8000 && fi < 32000) { if (pm != 0 && s != 0 && (pm < 0) != (s < 0)) r.mid++; if (s) pm = s; } }
        r.frames += n; if (n < 4096) break; }
    r.rms = r.frames ? sqrt(e / r.frames) : 0; return r;
}
int main() {
    struct T { const char* f; double hz; } t[] = { {"a_44k_st.mp3",440}, {"b_22k_mono.mp3",1000}, {"c_48k_st.mp3",500}, {"d_32k_mono.mp3",800}, {"e_16k_mono_mpeg2.mp3",300}, {"f_11k_mpeg25.mp3",440}, {"g_vbr_id3.mp3",440} };
    for (auto& x : t) {
        Mem m; CHECK(load(x.f, m)); R r = play(m);
        double dur = r.frames / 44100.0; double f = r.mid / 2.0 / (24000 / 44100.0);   // measured on the steady section (frames 8000..32000), without the encoder's delay
        printf("%-22s ok=%d frames=%zu (%.3fs) peak=%d rms=%.0f freq~%.1f (expect %.0f)\n", x.f, r.ok, r.frames, dur, r.peak, r.rms, f, x.hz);
        CHECK(r.ok); CHECK(dur > 0.98 && dur < 1.02 + 3000.0 / (r.frames ? 11025 : 1)); CHECK(fabs(f - x.hz) < x.hz * 0.02 + 2);
        CHECK(r.peak > 2000 && r.peak < 6000);   // the sine: RMS = peak/√2
        Mem m2; load(x.f, m2); m2.chunk = 100; R r2 = play(m2);       // the SD card may read in tiny pieces too
        CHECK(r2.ok && r2.frames == r.frames && r2.peak == r.peak);
    }
    { Mem a, b; load("a_44k_st.mp3", a); load("a_44k_st.mp3", b); R r30 = play(a, 30), r15 = play(b, 15), r0 = play(b, 0);
      printf("volume peaks 30=%d 15=%d 0=%d\n", r30.peak, r15.peak, r0.peak); CHECK(r15.peak > r30.peak * 0.22 && r15.peak < r30.peak * 0.28); CHECK(r0.peak == 0); }
    { Mem m; load("a_44k_st.mp3", m); m.d.resize(m.d.size() / 2); R r = play(m); printf("truncated: ok=%d frames=%zu\n", r.ok, r.frames); CHECK(r.ok); CHECK(r.frames > 18000 && r.frames < 30000); }   // half a file: ends cleanly
    { Mem m; load("a_44k_st.mp3", m); std::vector<uint8_t> g(3000); for (auto& v : g) v = (uint8_t)rand(); m.d.insert(m.d.begin(), g.begin(), g.end()); R r = play(m); printf("junk prefix: ok=%d frames=%zu\n", r.ok, r.frames); CHECK(r.ok); CHECK(r.frames > 40000); }
    { Mem m; load("a_44k_st.mp3", m); for (size_t i = 20000; i < 20400; i++) m.d[i] ^= 0x5A; R r = play(m); printf("corrupted middle: ok=%d frames=%zu\n", r.ok, r.frames); CHECK(r.ok); CHECK(r.frames > 40000); }
    { Mem m; m.d.resize(50000); for (auto& v : m.d) v = (uint8_t)rand(); R r = play(m); printf("random bytes: ok=%d\n", r.ok); CHECK(!r.ok); }
    { Mem m; R r = play(m); CHECK(!r.ok); }                                                  // empty
    { Mem m; load("a_44k_st.mp3", m); m.d.resize(300); R r = play(m); printf("tiny: ok=%d frames=%zu\n", r.ok, r.frames); }   // must not crash
    printf(fails ? "\n%d FAILED\n" : "\nALL OK\n", fails); return fails != 0;
}
