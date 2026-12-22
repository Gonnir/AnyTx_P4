// Hanggenerátor (src/audio/tone.h) és a csipogás-beállítások (panel_prefs.h): frekvencia, hossz, burkoló,
// keverés telítéssel, hangerő; a szűrés; a panel-parancs. A végén egy meghallgatható WAV-minta
// (argv[1], ha megadták): trim fel a közepéig és tovább, visszaszámlálás, tartalék riasztás.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
#include "../src/audio/tone.h"
#include "../src/app/panel_prefs.h"
#include "../src/app/panel_prefs_cmd.h"
static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static std::vector<int16_t> render(ToneGen& g, int frames, int32_t amp, int16_t base = 0) {
    std::vector<int16_t> b((size_t)frames * 2, base);
    for (int i = 0; i < frames; i += 256) g.mix(b.data() + 2 * i, (size_t)(frames - i < 256 ? frames - i : 256), amp);
    return b;
}
static int crossings(const std::vector<int16_t>& b, int from, int to) {           // pozitív irányú nullátmenetek (bal csatorna)
    int n = 0; for (int i = from + 1; i < to; i++) if (b[2 * (i - 1)] < 0 && b[2 * i] >= 0) n++; return n;
}
static int last_nonzero(const std::vector<int16_t>& b) { int l = -1; for (size_t i = 0; i < b.size() / 2; i++) if (b[2 * i]) l = (int)i; return l; }

static void wav_write(const char* path, const std::vector<int16_t>& pcm) {
    FILE* f = fopen(path, "wb"); if (!f) return;
    uint32_t data = (uint32_t)pcm.size() * 2, rate = ToneGen::RATE, br = rate * 4;
    uint16_t fmt = 1, ch = 2, ba = 4, bits = 16; uint32_t sz = 36 + data, fl = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&sz, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&fl, 4, 1, f);
    fwrite(&fmt, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&rate, 4, 1, f); fwrite(&br, 4, 1, f); fwrite(&ba, 2, 1, f); fwrite(&bits, 2, 1, f);
    fwrite("data", 1, 4, f); fwrite(&data, 4, 1, f); fwrite(pcm.data(), 2, pcm.size(), f); fclose(f);
}

int main(int argc, char** argv) {
    const int32_t A = 10000;
    // 1) frekvencia és hossz: 1000 Hz, 200 ms -> ~200 periódus, 8820 minta, utána csend
    { ToneGen g; g.pattern(BEEP_TEST, 0); CHECK(g.active());
      auto b = render(g, 44100 / 2, A);
      int cr = crossings(b, 0, 8820), last = last_nonzero(b);
      printf("test beep: %d periods in 200 ms, last sample %d\n", cr, last);
      CHECK(cr >= 198 && cr <= 201); CHECK(last > 8700 && last < 8820); CHECK(!g.active());
      // burkoló: az első minta kicsi, a csúcs a középen ~A, nincs kattanás a végén
      int peak = 0; for (int i = 2000; i < 6000; i++) peak = abs(b[2 * i]) > peak ? abs(b[2 * i]) : peak;
      CHECK(abs(b[2]) < 300 && peak > A * 95 / 100 && peak <= A); CHECK(abs(b[2 * last]) < 300);
      CHECK(b[2 * 4000] == b[2 * 4000 + 1]); }                                    // sztereó: mindkét csatorna
    // 2) trim: a magasság a helyzetet követi (-100 -> 600 Hz, +100 -> 1600 Hz), 25 ms
    { ToneGen lo, hi; lo.pattern(BEEP_TRIM, 0); hi.pattern(BEEP_TRIM, 200);
      auto bl = render(lo, 4410, A), bh = render(hi, 4410, A);
      int cl = crossings(bl, 0, 1102), ch = crossings(bh, 0, 1102);
      printf("trim beeps: %d / %d periods in 25 ms (600 / 1600 Hz)\n", cl, ch);
      CHECK(cl >= 14 && cl <= 16 && ch >= 39 && ch <= 41);
      CHECK(last_nonzero(bl) < 1103); }
    // 3) középjelzés: két hang szünettel (40 + 40 + 40 ms)
    { ToneGen g; g.pattern(BEEP_TRIM_CENTER, 0); auto b = render(g, 44100 / 5, A);
      int mid = 0; for (int i = 1800; i < 3500; i++) if (b[2 * i]) mid++;
      CHECK(mid == 0 && last_nonzero(b) > 5200 && last_nonzero(b) < 5292); }
    // 4) keverés: a meglévő hanghoz adódik, telítéssel (nincs túlcsordulás)
    { ToneGen g; g.pattern(BEEP_TEST, 0); auto b = render(g, 4410, 32767, 30000);
      int mx = -40000; for (auto v : b) if (v > mx) mx = v;
      int mn = 40000; for (auto v : b) if (v < mn) mn = v;
      CHECK(mx == 32767); CHECK(mn >= 30000 - 32767); }                         // telít, nem fordul át (a pozitív csúcs nem lesz negatív)
    // 5) gyors trim-ismétlésnél nem torlódik fel a sor
    { ToneGen g; for (int i = 0; i < 40; i++) g.pattern(BEEP_TRIM, 100); auto b = render(g, 44100, A); CHECK(last_nonzero(b) < 44100 * 150 / 1000); }
    // 6) hangerő: néma 0-nál, négyzetes, a szint arányos
    CHECK(ToneGen::amplitude(0, 100) == 0 && ToneGen::amplitude(30, 100) == 14000 && ToneGen::amplitude(30, 50) == 7000);
    CHECK(ToneGen::amplitude(15, 100) == 3500);
    // 7) szűrés a beállítások szerint
    { PanelPrefs p; CHECK(beep_allowed(p, BEEP_TRIM, 150) && beep_allowed(p, BEEP_COUNTDOWN, 10) && !beep_allowed(p, BEEP_COUNTDOWN, 11));
      p.beep_trim = 0; CHECK(!beep_allowed(p, BEEP_TRIM_CENTER, 0) && beep_allowed(p, BEEP_ALERT, 0));
      p.beep_countdown = 0; CHECK(!beep_allowed(p, BEEP_COUNTDOWN, 1));
      p.beep_on = 0; CHECK(!beep_allowed(p, BEEP_TEST, 0) && !beep_allowed(p, BEEP_ALERT, 0));
      PanelPrefs q; q.beep_countdown = 7; q.beep_level = 0; q.beep_on = 9; prefs_sanitize(q);
      CHECK(q.beep_countdown == 10 && q.beep_level == 10 && q.beep_on == 1); }
    // 8) panel-parancs: lekérdezés és beállítás (a panelmentés is ezt viszi)
    { PanelPrefs p; char out[512]; size_t n = 0;
      panel_prefs_cmd(p, "UGET", out, sizeof out, &n);
      CHECK(strstr(out, "u.beep=1,60,1,10\n") && strstr(out, "u.beepfb=1\n"));
      PanelCmdResult r = panel_prefs_cmd(p, "USET u.beep=1,40,0,30", out, sizeof out, &n);
      CHECK(r.changed && p.beep_level == 40 && p.beep_trim == 0 && p.beep_countdown == 30);
      panel_prefs_cmd(p, "USET u.beepfb=0", out, sizeof out, &n); CHECK(p.beep_fallback == 0);
      panel_prefs_cmd(p, "USET u.beep=1,40,0,31", out, sizeof out, &n); CHECK(!strncmp(out, "ERR", 3) && p.beep_countdown == 30); }

    // meghallgatható minta
    if (argc > 1) {
        std::vector<int16_t> pcm; auto add = [&](ToneGen& g, int ms) { auto b = render(g, 44100 * ms / 1000, 9000); pcm.insert(pcm.end(), b.begin(), b.end()); };
        ToneGen g;
        for (int t = -10; t <= 10; t++) {                       // trim -10..+10 (100 ms-onként), középen a külön jelzés
            if (t == 0) g.pattern(BEEP_TRIM_CENTER, 0); else g.pattern(BEEP_TRIM, (uint8_t)(t * 10 + 100));
            add(g, t == 0 ? 900 : 100);                         // középen a 800 ms-os megállás
        }
        g.pattern(BEEP_TRIM_LIMIT, 1); add(g, 600); g.pattern(BEEP_TRIM_LIMIT, 0); add(g, 800);
        for (int s = 10; s >= 1; s--) { g.pattern(BEEP_COUNTDOWN, (uint8_t)s); add(g, 1000); }
        g.pattern(BEEP_ALERT, 0); add(g, 1000);
        wav_write(argv[1], pcm);
        printf("wrote %s (%.1f s)\n", argv[1], pcm.size() / 2.0 / 44100.0);
    }
    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
