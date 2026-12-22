// Dual rate: a második rate-készlet tárolása (profilfájl, régi rövidebb fájl, hibás bool-bájtok).
// A keverő és a Dual rate special function a teljes rendszer-szimulációban van tesztelve (ui_sim [29]).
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
static void poke(bool& b, unsigned char v) { memcpy(&b, &v, 1); }
static unsigned raw(const bool& b) { unsigned char r; memcpy(&r, &b, 1); return r; }

int main() {
    char tmpl[] = "/tmp/anytx_dr_XXXXXX"; g_root = mkdtemp(tmpl);
    { char d[96]; snprintf(d, sizeof d, "%s/p", g_root.c_str()); mkdir(d, 0775); }

    // alapértékek: ki, 100%, lineáris
    ChannelRate2 def;
    CHECK(!def.on && def.weight == 100 && def.expo == 0 && !def.curve_on && def.curve[0] == -100 && def.curve[4] == 100);
    AppConfig c; CHECK(!c.rate2[5].on && c.rate2[5].weight == 100);
    CHECK(SFType::DUAL_RATE == (SFType)9 && (int)SFType::_COUNT == 11 && SFType::SAY_VALUE == (SFType)10 && SF_DR_ALL == CRSF_NUM_CHANNELS);
    CHECK(!strcmp(sfTypeName(SFType::DUAL_RATE), "Dual rate"));
    // a rate2 a fájl végén: a korábbi mezők helye nem mozdult
    CHECK(offsetof(AppConfig, rate2) > offsetof(AppConfig, profile_out));
    CHECK(offsetof(DeviceProfile, rate2) > offsetof(DeviceProfile, out_sel));

    // profil mentése / betöltése a második rate-tel
    ProfileStore ps; CHECK(ps.begin());
    ChannelConfig ch[CRSF_NUM_CHANNELS] = {}; AxisCal cal[MAX_INPUT_AXES] = {};
    ChannelRate2 r2[CRSF_NUM_CHANNELS];
    r2[0].on = true; r2[0].weight = 60; r2[0].expo = 25;
    r2[3].on = true; r2[3].curve_on = true; r2[3].curve[1] = -20; r2[3].curve[3] = 20;
    CHECK(ps.save(0xFFF0, 1, "DR", ch, cal, 0, nullptr, nullptr, nullptr, 0, false, 0, r2));
    ChannelRate2 back[CRSF_NUM_CHANNELS]; back[7].on = true;            // a betöltés mindet felülírja
    CHECK(ps.load(0xFFF0, 1, ch, cal, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, back));
    CHECK(back[0].on && back[0].weight == 60 && back[0].expo == 25 && !back[0].curve_on);
    CHECK(back[3].on && back[3].curve_on && back[3].curve[1] == -20 && back[3].curve[3] == 20);
    CHECK(!back[7].on && back[7].weight == 100);

    // régebbi (rövidebb, rate2 nélküli) profilfájl: a dual rate mindenhol kikapcsol (nem a korábbi profilé marad)
    char path[128]; snprintf(path, sizeof path, "%s/p/FFF00001", g_root.c_str());
    CHECK(truncate(path, (off_t)offsetof(DeviceProfile, rate2)) == 0);
    for (auto& r : back) { r.on = true; r.weight = 7; }
    CHECK(ps.load(0xFFF0, 1, ch, cal, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, back));
    CHECK(!back[0].on && back[0].weight == 100 && !back[15].on);

    // a fájlból jött hibás bool-bájtok 0-ra
    r2[2].on = true; poke(r2[2].on, 201); poke(r2[4].curve_on, 77);
    CHECK(ps.save(0xFFF0, 2, "BAD", ch, cal, 0, nullptr, nullptr, nullptr, 0, false, 0, r2));
    CHECK(ps.load(0xFFF0, 2, ch, cal, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, back));
    CHECK(raw(back[2].on) == 0 && raw(back[4].curve_on) == 0 && back[0].on);
    AppConfig bad; poke(bad.rate2[9].on, 99); poke(bad.rate2[9].curve_on, 3);
    CHECK(normConfigBools(bad) == 2 && raw(bad.rate2[9].on) == 0);

    // szervó-végkitérés és telemetria-riasztás a profilban (a rate2 után, a fájl végén)
    CHECK(offsetof(DeviceProfile, chout) > offsetof(DeviceProfile, rate2) && offsetof(DeviceProfile, talarm) > offsetof(DeviceProfile, chout));
    CHECK(offsetof(AppConfig, chout) > offsetof(AppConfig, rate2) && offsetof(AppConfig, talarm) > offsetof(AppConfig, chout));
    {
        ChannelOut co[CRSF_NUM_CHANNELS]; co[1].min = -60; co[1].max = 70; co[1].subtrim = -33; co[1].slow_up = 12; co[1].slow_dn = 4;
        WireTAlarm ta[TELEM_MAX_ALARMS] = {}; ta[0] = WireTAlarm{TS_VOLT, 0, 7, 105}; ta[3] = WireTAlarm{TS_RSSI, 0, 0, -98};
        CHECK(ps.save(0xFFF0, 3, "SV", ch, cal, 0, nullptr, nullptr, nullptr, 0, false, 0, r2, co, ta));
        ChannelOut cb[CRSF_NUM_CHANNELS]; cb[5].min = -10; WireTAlarm tb[TELEM_MAX_ALARMS]; tb[2] = WireTAlarm{TS_SATS, 0, 0, 4};
        CHECK(ps.load(0xFFF0, 3, ch, cal, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, back, cb, tb));
        CHECK(cb[1].min == -60 && cb[1].max == 70 && cb[1].subtrim == -33 && cb[1].slow_up == 12 && cb[1].slow_dn == 4 && cb[5].min == -100);
        CHECK(tb[0].sensor == TS_VOLT && tb[0].value == 105 && tb[0].track == 7 && tb[3].value == -98 && tb[2].sensor == TS_NONE);
        // régi profil (szervó és riasztás nélkül): alapértékek, nem az előző profilé
        snprintf(path, sizeof path, "%s/p/FFF00003", g_root.c_str());
        CHECK(truncate(path, (off_t)offsetof(DeviceProfile, chout)) == 0);
        CHECK(ps.load(0xFFF0, 3, ch, cal, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, back, cb, tb));
        CHECK(cb[1].min == -100 && cb[1].max == 100 && cb[1].subtrim == 0 && cb[1].slow_up == 0 && tb[0].sensor == TS_NONE && tb[3].sensor == TS_NONE);
        // hibás riasztás a fájlban: törölve
        ta[1] = WireTAlarm{TS_FMODE, 0, 0, 3};
        CHECK(ps.save(0xFFF0, 4, "BADTA", ch, cal, 0, nullptr, nullptr, nullptr, 0, false, 0, r2, co, ta));
        CHECK(ps.load(0xFFF0, 4, ch, cal, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, back, cb, tb));
        CHECK(tb[1].sensor == TS_NONE && tb[0].sensor == TS_VOLT);
        // logikai kapcsolók: mentés / betöltés, régi profil (nincs ls) -> üres, hibás -> törölve
        WireLogic ls[LS_MAX] = {}; ls[0].func = LS_A_LT_X; ls[0].a_type = LSO_TELEM; ls[0].a_idx = TS_VOLT; ls[0].x = 105; ls[0].delay = 20;
        ls[5].func = LS_AND; ls[5].a_type = LSO_BUTTON; ls[5].a_idx = 1; ls[5].b_type = LSO_LOGIC; ls[5].b_idx = 0; ls[5].neg = LS_NEG_B;
        ls[7].func = LS_A_GT_X; ls[7].a_type = LSO_AXIS; ls[7].x = 500;          // hibás: x > 100 %
        CHECK(ps.save(0xFFF0, 5, "LS", ch, cal, 0, nullptr, nullptr, nullptr, 0, false, 0, r2, co, ta, ls));
        WireLogic lb[LS_MAX]; for (auto& l : lb) { l = WireLogic{}; l.func = LS_TIMER; l.x = l.x2 = 3; }
        CHECK(ps.load(0xFFF0, 5, ch, cal, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, back, cb, tb, lb));
        CHECK(lb[0].func == LS_A_LT_X && lb[0].x == 105 && lb[0].delay == 20 && lb[5].neg == LS_NEG_B && lb[5].b_type == LSO_LOGIC);
        CHECK(lb[7].func == LS_NONE && lb[3].func == LS_NONE);
        snprintf(path, sizeof path, "%s/p/FFF00005", g_root.c_str());
        CHECK(truncate(path, (off_t)offsetof(DeviceProfile, ls)) == 0);
        lb[0].func = LS_TIMER;
        CHECK(ps.load(0xFFF0, 5, ch, cal, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, back, cb, tb, lb));
        CHECK(lb[0].func == LS_NONE && tb[0].sensor == TS_VOLT);
        // keverősorok
        WireMixLine mx[MIXL_MAX] = {}; mx[0] = WireMixLine{ 7, LSO_CHANNEL, 0, 50, -10, LSO_LOGIC, 2, MIXL_SW_INV };
        mx[3] = WireMixLine{ 20, LSO_AXIS, 0, 50, 0, 0, 0, 0 };                  // hibás cél
        CHECK(ps.save(0xFFF0, 6, "MX", ch, cal, 0, nullptr, nullptr, nullptr, 0, false, 0, r2, co, ta, ls, mx));
        WireMixLine mb[MIXL_MAX]; for (auto& m : mb) m = WireMixLine{ 1, MIXL_SRC_MAX, 0, 10, 0, 0, 0, 0 };
        CHECK(ps.load(0xFFF0, 6, ch, cal, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, back, cb, tb, lb, mb));
        CHECK(mb[0].dest == 7 && mb[0].src_type == LSO_CHANNEL && mb[0].weight == 50 && mb[0].offset == -10 && mb[0].sw_type == LSO_LOGIC && mb[0].flags == MIXL_SW_INV);
        CHECK(mb[3].src_type == LSO_NONE && mb[5].src_type == LSO_NONE);
        snprintf(path, sizeof path, "%s/p/FFF00006", g_root.c_str());
        CHECK(truncate(path, (off_t)offsetof(DeviceProfile, mixl)) == 0);
        mb[0].src_type = MIXL_SRC_MAX;
        CHECK(ps.load(0xFFF0, 6, ch, cal, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, back, cb, tb, lb, mb));
        CHECK(mb[0].src_type == LSO_NONE);
        CHECK(!mixl_valid(WireMixLine{ 0, LSO_TELEM, 1, 50, 0, 0, 0, 0 }) && !mixl_valid(WireMixLine{ 0, LSO_AXIS, 0, 50, 0, LSO_AXIS, 0, 0 }) && mixl_valid(WireMixLine{ 0, MIXL_SRC_MAX, 0, -100, 100, LSO_VIRT, 15, 3 }));
    }

    char cmd[160]; snprintf(cmd, sizeof cmd, "rm -rf %s", g_root.c_str()); if (system(cmd)) {}
    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
