// Fájlból betöltött bool-ok: a 0/1-től eltérő bájt (pl. 245 egy régi mentésben) 0 lesz, és nem szivárog tovább.
// -O2-vel fordítandó: a hiba (a fordító a bool-t 0/1-nek feltételezi) csak optimalizált kódban jön elő.
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <unistd.h>
#include <sys/stat.h>
static std::string g_root;
const char* hal_fs_root() { return g_root.c_str(); }
bool hal_fs_mount() { return true; }
#include "../src/engine/config.h"
#include "../src/engine/profiles.h"
static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
static unsigned raw(const bool& b) { unsigned char r; memcpy(&r, &b, 1); return r; }
static void poke(bool& b, unsigned char v) { memcpy(&b, &v, 1); }
__attribute__((noinline)) static int as_int(const bool* b) { return *b ? 1 : 0; }   // ahogy a companion kiírja

int main() {
    char tmpl[] = "/tmp/anytx_bool_XXXXXX"; g_root = mkdtemp(tmpl);
    // 1) AppConfig: minden bool-ba szemét
    AppConfig c;
    poke(c.panel_io_on, 245); poke(c.crsf_invert, 47); poke(c.channels[3].curve_on, 200); poke(c.sf[2].fire_active, 9);
    poke(c.timers[1].enabled, 128); poke(c.pio[4].invert, 77); poke(c.ads[1].invert, 3); poke(c.sound.triggers[5].rising, 2);
    poke(c.timer_minute_call[2], 99); poke(c.thr_check, 254);
    int k = normConfigBools(c);
    CHECK(k == 10);
    CHECK(raw(c.panel_io_on) == 0 && raw(c.crsf_invert) == 0 && raw(c.channels[3].curve_on) == 0 && raw(c.sf[2].fire_active) == 0);
    CHECK(raw(c.timers[1].enabled) == 0 && raw(c.pio[4].invert) == 0 && raw(c.ads[1].invert) == 0 && raw(c.sound.triggers[5].rising) == 0);
    CHECK(raw(c.timer_minute_call[2]) == 0 && raw(c.thr_check) == 0);
    CHECK(as_int(&c.panel_io_on) == 0);
    AppConfig d; CHECK(normConfigBools(d) == 0);                       // ép beállításon nem változtat
    CHECK(d.crsf_half_duplex && d.sound.enabled && d.timer_minute_call[0]);

    // 2) profilfájl szemét bool-okkal (mint a "CAR" profil pio=245-tel)
    { char d[96]; snprintf(d, sizeof d, "%s/p", g_root.c_str()); mkdir(d, 0775); }
    ProfileStore ps; CHECK(ps.begin());
    ChannelConfig ch[CRSF_NUM_CHANNELS] = {}; AxisCal cal[MAX_INPUT_AXES] = {};
    CHECK(ps.save(0xFFF0, 0, "CAR", ch, cal, 0, nullptr, nullptr, nullptr, 0, true, 0));
    char path[96]; snprintf(path, sizeof path, "%s/p/FFF00000", g_root.c_str());
    FILE* f = fopen(path, "r+b"); CHECK(f != nullptr);
    if (f) { DeviceProfile p{}; size_t n = fread(&p, 1, sizeof p, f);
             poke(p.panel_io_on, 245); poke(p.channels[0].curve_on, 47); poke(p.timer_minute_call[0], 200);
             fseek(f, 0, SEEK_SET); fwrite(&p, 1, n, f); fclose(f); }
    AppConfig e; bool pio = true;
    CHECK(ps.load(0xFFF0, 0, e.channels, e.cal, &e.model_id, nullptr, 0, e.sf, e.timers, e.timer_minute_call, &e.trim_sound_off, &pio, &e.profile_out));
    CHECK(raw(pio) == 0 && as_int(&pio) == 0);
    CHECK(raw(e.channels[0].curve_on) == 0 && raw(e.timer_minute_call[0]) == 0);
    // érvényes 1-es érték megmarad
    CHECK(ps.save(0xFFF0, 1, "ON", ch, cal, 0, nullptr, nullptr, nullptr, 0, true, 0));
    pio = false; CHECK(ps.load(0xFFF0, 1, e.channels, e.cal, &e.model_id, nullptr, 0, e.sf, e.timers, e.timer_minute_call, &e.trim_sound_off, &pio, &e.profile_out));
    CHECK(raw(pio) == 1);

    if (system((std::string("rm -rf ") + g_root).c_str())) {}
    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
