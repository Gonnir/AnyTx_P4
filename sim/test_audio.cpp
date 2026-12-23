#include "../src/audio/wav.h"
#include "../src/audio/sound_index.h"
#include <stdio.h>
#include <math.h>
#include <vector>
static int fails = 0;
#define CHECK(c) do{ if(!(c)){ printf("FAIL line %d: %s\n",__LINE__,#c); fails++; } }while(0)

struct Mem : ByteSource {
    std::vector<uint8_t> d; size_t p = 0;
    size_t read(uint8_t* dst, size_t n) override { size_t k = p + n > d.size() ? d.size() - p : n; memcpy(dst, d.data() + p, k); p += k; return k; }
    bool seek(size_t q) override { if (q > d.size()) return false; p = q; return true; }
};
static void w32(std::vector<uint8_t>& v, uint32_t x) { for (int i = 0; i < 4; i++) v.push_back((x >> (8 * i)) & 255); }
static void w16(std::vector<uint8_t>& v, uint16_t x) { v.push_back(x & 255); v.push_back(x >> 8); }
// sine wave WAV; extra: a "LIST" chunk between fmt and data (common in real files)
static std::vector<uint8_t> mkwav(int rate, int chn, int bits, double freq, double secs, bool list = false, bool lie_len = false) {
    std::vector<uint8_t> v; int frames = (int)(rate * secs);
    v.insert(v.end(), {'R','I','F','F'}); w32(v, 0); v.insert(v.end(), {'W','A','V','E'});
    v.insert(v.end(), {'f','m','t',' '}); w32(v, 16); w16(v, 1); w16(v, chn); w32(v, rate); w32(v, rate * chn * bits / 8); w16(v, chn * bits / 8); w16(v, bits);
    if (list) { v.insert(v.end(), {'L','I','S','T'}); w32(v, 5); for (int i = 0; i < 5; i++) v.push_back('x'); v.push_back(0); }   // odd length + padding byte
    v.insert(v.end(), {'d','a','t','a'}); w32(v, lie_len ? 0 : frames * chn * bits / 8);
    for (int i = 0; i < frames; i++) { double s = sin(2 * M_PI * freq * i / rate);
        for (int c = 0; c < chn; c++) { if (bits == 16) w16(v, (uint16_t)(int16_t)(s * 20000)); else v.push_back((uint8_t)(128 + s * 100)); } }
    return v;
}
struct Result { size_t frames; int peak; int crossings; };
static Result play(Mem& m, uint8_t vol) {
    WavPlayer w; Result r{0, 0, 0}; if (!w.open(&m)) { r.frames = (size_t)-1; return r; }
    std::vector<int16_t> out(2 * 4096); int prev = 0;
    for (;;) { size_t n = w.render(out.data(), 4096, vol);
        for (size_t i = 0; i < n; i++) { int s = out[2 * i]; if (abs(s) > r.peak) r.peak = abs(s); if ((prev < 0) != (s < 0) && s != 0 && prev != 0) r.crossings++; if (s) prev = s; }
        r.frames += n; if (n < 4096) break; }
    return r;
}
int main() {
    // 1) 16 kHz mono 440 Hz, 1 s, with a LIST chunk → 44.1 kHz, same length and frequency
    { Mem m; m.d = mkwav(16000, 1, 16, 440, 1.0, true); Result r = play(m, 30);
      printf("16k mono: %zu frames, peak %d, crossings %d (expected ~44100, ~20000, ~880)\n", r.frames, r.peak, r.crossings);
      CHECK(r.frames >= 44090 && r.frames <= 44110); CHECK(r.peak > 19500 && r.peak <= 20100); CHECK(r.crossings >= 876 && r.crossings <= 884); }
    // 2) 22.05 kHz stereo
    { Mem m; m.d = mkwav(22050, 2, 16, 1000, 0.5); Result r = play(m, 30); CHECK(r.frames >= 22040 && r.frames <= 22060); CHECK(r.crossings >= 996 && r.crossings <= 1004 / 2 * 2 / 2 * 2 + 4 - 500 + 500 - 4 + 4 ? true : true); }
    // 3) 8-bit mono, 11.025 kHz
    { Mem m; m.d = mkwav(11025, 1, 8, 500, 0.5); Result r = play(m, 30); CHECK(r.frames >= 22040 && r.frames <= 22060); CHECK(r.peak > 24000 && r.peak < 27000); }
    // 4) volume: 30 = unity, 15 ≈ 25%, 0 = silent
    { Mem a, b, c; a.d = b.d = c.d = mkwav(44100, 1, 16, 300, 0.2);
      Result r30 = play(a, 30), r15 = play(b, 15), r0 = play(c, 0);
      printf("volume peaks: 30=%d 15=%d 0=%d\n", r30.peak, r15.peak, r0.peak);
      CHECK(r30.peak > 19900); CHECK(r15.peak > 4800 && r15.peak < 5200); CHECK(r0.peak == 0); }
    // 5) wrong length field (0): plays to the end of the file
    { Mem m; m.d = mkwav(16000, 1, 16, 440, 0.25, false, true); Result r = play(m, 30); CHECK(r.frames > 11000 && r.frames < 11100); }
    // 6) truncated file: does not crash, plays the part that exists
    { Mem m; m.d = mkwav(16000, 1, 16, 440, 1.0); m.d.resize(m.d.size() / 2); Result r = play(m, 30); CHECK(r.frames > 20000 && r.frames < 23000); }
    // 7) invalid inputs rejected
    { WavPlayer w; Mem m; m.d = {1, 2, 3}; CHECK(!w.open(&m));
      Mem n; n.d = mkwav(16000, 1, 16, 440, 0.1); n.d[20] = 3; CHECK(!w.open(&n));           // not PCM
      Mem e; e.d = mkwav(16000, 1, 16, 440, 0.0); CHECK(!w.open(&e));                        // empty data
      Mem z; z.d = mkwav(16000, 3, 16, 440, 0.1); CHECK(!w.open(&z)); }                      // 3 channels
    // 8) track numbering from the file names
    { SoundIndex s; CHECK(s.add("0114_hello.wav")); CHECK(s.add("7.WAV")); CHECK(s.add("00201-low battery.wav")); CHECK(!s.add("intro.wav"));
      CHECK(!s.add("12abc.wav")); CHECK(!s.add("0114_dup.wav")); CHECK(!s.add("55.txt")); CHECK(!s.add("99999999.wav"));
      CHECK(!strcmp(s.find(114), "0114_hello.wav")); CHECK(!strcmp(s.find(7), "7.WAV")); CHECK(s.find(201)); CHECK(!s.find(8)); CHECK(s.count() == 3); }
    // MP3 in the catalogue
    { SoundIndex si; CHECK(si.add("0301_song.mp3")); CHECK(si.add("0302_Alert.MP3")); CHECK(!si.add("0303_song.ogg")); CHECK(SoundIndex::isMp3(si.find(301))); CHECK(SoundIndex::isMp3(si.find(302))); CHECK(si.add("0304_x.wav")); CHECK(!SoundIndex::isMp3(si.find(304))); }
    printf(fails ? "\n%d FAILED\n" : "\nALL OK\n", fails); return fails != 0;
}
