// Assignment of the EdgeTX sound pack: g++ -std=c++17 -Isrc sim/test_edgetx.cpp && ./a.out [/path/SOUNDS/en]
// With an argument it runs with the file names of the real (unpacked) pack, without it with those of the built-in table.
#include "audio/sound_catalog.h"
#include "audio/edgetx_ids.h"
#include "engine/config.h"
#include <dirent.h>
#include <sys/stat.h>
#include <stdio.h>
#include <string>
#include <vector>
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
static bool is_dir(const std::string& p) { struct stat s; return stat(p.c_str(), &s) == 0 && S_ISDIR(s.st_mode); }
static void list(const std::string& d, std::vector<std::string>& out) {
    DIR* h = opendir(d.c_str()); if (!h) return;
    while (dirent* e = readdir(h)) if (e->d_name[0] != '.' && !is_dir(d + "/" + e->d_name)) out.push_back(e->d_name);
    closedir(h);
}
int main(int argc, char** argv) {
    std::vector<std::string> sys, root;
    if (argc > 1) { list(std::string(argv[1]) + "/SYSTEM", sys); list(argv[1], root); printf("pack: %zu SYSTEM + %zu files\n", sys.size(), root.size()); }
    else for (int i = 0; i < EDGETX_EN_COUNT; i++) { std::string f = EDGETX_EN[i].file; if (!f.compare(0, 7, "SYSTEM/")) sys.push_back(f.substr(7)); else root.push_back(f); }
    std::vector<const char*> a, b; for (auto& x : sys) a.push_back(x.c_str()); for (auto& x : root) b.push_back(x.c_str());
    static SoundIndex idx;
    int n = sound_catalog::buildEdgeTx(idx, a.data(), (int)a.size(), b.data(), (int)b.size());
    printf("known %d of %d, catalog %d\n", n, EDGETX_EN_COUNT, idx.count());
    CHECK(n == EDGETX_EN_COUNT && idx.count() == EDGETX_EN_COUNT);
    // default values of the events
    const char* EXP[SOUND_EVENT_COUNT] = { "SYSTEM/hello.wav", "SYSTEM/telemok.wav", "SYSTEM/telemko.wav", "SYSTEM/thralert.wav", "SYSTEM/rssi_org.wav",
        "SYSTEM/rssi_red.wav", "SYSTEM/maxtrim.wav", "SYSTEM/mintrim.wav", "SYSTEM/midtrim.wav", "SYSTEM/inactiv.wav", "SYSTEM/minute0.wav",
        "SYSTEM/minute1.wav", "SYSTEM/timovr1.wav" };
    for (int i = 0; i < SOUND_EVENT_COUNT; i++) { const char* f = idx.find(SOUND_EVENT_DEFAULT[i]); printf("  %-10s %4u -> %-22s %s\n", SOUND_EVENT_LABEL[i], SOUND_EVENT_DEFAULT[i], f ? f : "-", idx.text(SOUND_EVENT_DEFAULT[i]) ? idx.text(SOUND_EVENT_DEFAULT[i]) : ""); CHECK(f && !strcmp(f, EXP[i])); }
    // spoken numbers 0..99
    for (int k = 0; k < 100; k++) { char e[24]; snprintf(e, sizeof e, "SYSTEM/%04d.wav", k); const char* f = idx.find(SPOKEN_NUMBER_BASE + k); CHECK(f && !strcmp(f, e)); }
    CHECK(!strcmp(idx.text(SPOKEN_NUMBER_BASE + 42), "42"));
    struct { uint16_t id; const char* f; } K[] = { { ETX_TIMER2_OVER, "SYSTEM/timovr2.wav" }, { ETX_TIMER3_OVER, "SYSTEM/timovr3.wav" }, { ETX_TIMER1_RESET, "timrs1.wav" },
        { ETX_TX_BAT_LOW, "SYSTEM/lowbatt.wav" }, { ETX_BAT_CRIT, "clobat.wav" }, { ETX_TELEM_CONN, "SYSTEM/telemco.wav" }, { ETX_WARNING, "warnng.wav" } };
    for (auto& k : K) { const char* f = idx.find(k.id); printf("  %4u -> %s (%s)\n", k.id, f ? f : "-", idx.text(k.id) ? idx.text(k.id) : ""); CHECK(f && !strcmp(f, k.f)); }
    // unique ids, all < 2000
    for (int i = 0; i < idx.count(); i++) { CHECK(idx.idAt(i) < 2000); for (int j = i + 1; j < idx.count(); j++) CHECK(idx.idAt(i) != idx.idAt(j)); }
    // upper-case file names (FAT), own files: stable 2000..2999, free of collisions
    { const char* s2[] = { "HELLO.WAV", "0005.wav" }; const char* r2[] = { "Armed.wav", "zz_mine.wav", "aa_mine.mp3", "notes.txt" };
      SoundIndex x; sound_catalog::buildEdgeTx(x, s2, 2, r2, 4);
      CHECK(x.find(ETX_HELLO) && x.find(SPOKEN_NUMBER_BASE + 5) && x.count() == 5);
      uint16_t mine = 0, aa = 0; for (int i = 0; i < x.count(); i++) { if (!strcmp(x.nameAt(i), "zz_mine.wav")) mine = x.idAt(i); if (!strcmp(x.nameAt(i), "aa_mine.mp3")) aa = x.idAt(i); }
      CHECK(mine >= 2000 && mine < 3000 && aa >= 2000 && aa < 3000 && mine != aa);
      SoundIndex y; const char* r3[] = { "aa_mine.mp3", "zz_mine.wav" }; sound_catalog::buildEdgeTx(y, s2, 2, r3, 2);
      uint16_t mine2 = 0; for (int i = 0; i < y.count(); i++) if (!strcmp(y.nameAt(i), "zz_mine.wav")) mine2 = y.idAt(i);
      CHECK(mine2 == mine); }
    // the old, numbered layout unchanged
    { SoundIndex l; CHECK(l.add("0114_hello.wav")); CHECK(!l.add("intro.wav")); CHECK(!strcmp(l.find(114), "0114_hello.wav")); CHECK(!l.edgetx); }
    printf(fails ? "%d FAILURES\n" : "ALL OK\n", fails);
    return fails != 0;
}
