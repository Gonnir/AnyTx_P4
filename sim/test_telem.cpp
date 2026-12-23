// telem.h: formatting, sensor value, alarm check; and that the web TELEM table matches (--web <file>)
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include "telem.h"
#include "../src/engine/say.h"
#include <vector>
static int fails = 0, checks = 0;
#define CHECK(x) do { checks++; if (!(x)) { fails++; printf("FAIL %d: %s\n", __LINE__, #x); } } while (0)
static std::string F(const WireTelem& t, uint8_t s) { char b[48]; telem_format(t, s, b, sizeof b); return b; }
int main(int argc, char** argv) {
    WireTelem t{};
    for (uint8_t s = 0; s < TS_COUNT; s++) CHECK(F(t, s) == "--");          // nothing is fresh
    t.seen = t.fresh = TG_BAT | TG_GPS | TG_BARO | TG_VARIO | TG_ATT | TG_FMODE | TG_LINK;
    t.volt_dv = 118; t.curr_da = 5; t.used_mah = 0; t.bat_pct = 100;
    t.lat = -337654321; t.lon = 1512345678; t.sats = 7; t.hdg_cdeg = 35999; t.gspd_dkmh = 0; t.galt_m = -12;
    t.balt_dm = -35; t.vspd_cms = -5; t.pitch_dd = -1; t.roll_dd = 1800;
    memcpy(t.fmode, "ANGLEMODE123", 12);                                       // 12 bytes, without a terminator
    t.lq = 100; t.rssi = -105; t.snr = -3;
    CHECK(F(t, TS_VOLT) == "11.8 V"); CHECK(F(t, TS_CURR) == "0.5 A"); CHECK(F(t, TS_USED) == "0 mAh"); CHECK(F(t, TS_BATPCT) == "100 %");
    CHECK(F(t, TS_GPS) == "-33.76543, 151.23456");
    CHECK(F(t, TS_HDG) == "359 \xC2\xB0"); CHECK(F(t, TS_GALT) == "-12 m"); CHECK(F(t, TS_ALT) == "-3.5 m"); CHECK(F(t, TS_VSPD) == "0.0 m/s");
    CHECK(F(t, TS_PITCH) == "-0.1 \xC2\xB0"); CHECK(F(t, TS_ROLL) == "180.0 \xC2\xB0"); CHECK(F(t, TS_FMODE) == "ANGLEMODE123");
    CHECK(F(t, TS_RSSI) == "-105 dBm"); CHECK(F(t, TS_SNR) == "-3 dB");
    { char b[6]; telem_format(t, TS_USED, b, sizeof b); CHECK(strlen(b) == 5); }   // short buffer: truncates, does not write past it
    int32_t v; CHECK(telem_get(t, TS_VOLT, &v) && v == 118); CHECK(!telem_get(t, TS_FMODE, &v)); CHECK(!telem_get(t, TS_GPS, &v)); CHECK(!telem_get(t, 200, &v));
    t.fresh &= ~TG_BAT; CHECK(F(t, TS_VOLT) == "--" && telem_seen(t, TS_VOLT));
    // alarm check
    CHECK(talarm_valid(WireTAlarm{}));
    CHECK(talarm_valid(WireTAlarm{TS_VOLT, 0, 0, 105})); CHECK(talarm_valid(WireTAlarm{TS_RSSI, 0, 12, -100}));
    CHECK(!talarm_valid(WireTAlarm{TS_VOLT, 2, 0, 105})); CHECK(!talarm_valid(WireTAlarm{TS_COUNT, 0, 0, 0}));
    CHECK(!talarm_valid(WireTAlarm{TS_FMODE, 0, 0, 0})); CHECK(!talarm_valid(WireTAlarm{TS_BATPCT, 0, 0, 101})); CHECK(!talarm_valid(WireTAlarm{TS_RSSI, 1, 0, 5}));
    // reading out: EdgeTX tracks
    auto S = [](uint8_t sn, int32_t v) { uint16_t o[SAY_MAX]; int n = say_value(sn, v, o, SAY_MAX); return std::vector<uint16_t>(o, o + n); };
    CHECK((S(TS_VOLT, 118) == std::vector<uint16_t>{ 12, 1182, 1115 }));           // eleven point eight volts
    CHECK((S(TS_VOLT, 10) == std::vector<uint16_t>{ 2, 1114 }));                   // one volt
    CHECK((S(TS_USED, 1234) == std::vector<uint16_t>{ 2, 1110, 1102, 35, 1141 })); // one thousand two hundred thirty-four mAh
    CHECK((S(TS_VSPD, -15) == std::vector<uint16_t>{ 1112, 2, 1179, 1123 }));      // minus one point five m/s
    CHECK((S(TS_BATPCT, 100) == std::vector<uint16_t>{ 1101, 1139 }));             // one hundred percent
    CHECK((S(TS_SATS, 0) == std::vector<uint16_t>{ 1 }));                          // zero (no unit)
    CHECK((S(TS_GALT, 15000) == std::vector<uint16_t>{ 16, 1110, 1131 }));         // fifteen thousand meters
    CHECK((S(TS_ALT, 1205) == std::vector<uint16_t>{ 1101, 21, 1179, 1131 }));     // 120.5 m
    CHECK((S(TS_RSSI, -98) == std::vector<uint16_t>{ 1112, 99, 1453 }));
    CHECK(S(TS_FMODE, 0).empty() && S(TS_GPS, 0).empty() && S(TS_NONE, 5).empty());
    { uint16_t o[3]; CHECK(say_value(TS_USED, 1234, o, 3) == 3); }                // does not write past a short buffer
    // is the web table the same (name, unit, decimals, number, range)
    if (argc > 2 && !strcmp(argv[1], "--web")) {
        FILE* f = fopen(argv[2], "rb"); CHECK(f);
        if (f) {
            std::string s; char buf[4096]; size_t n; while ((n = fread(buf, 1, sizeof buf, f))) s.append(buf, n); fclose(f);
            size_t p = s.find("const TELEM = ["); CHECK(p != std::string::npos);
            for (uint8_t i = 0; i < TS_COUNT && p != std::string::npos; i++) {
                const TelemSensor& d = TELEM_SENSORS[i];
                char want[200]; snprintf(want, sizeof want, "{ name: '%s', unit: '%s', dec: %d, num: %s, lo: %ld, hi: %ld }", d.name, d.unit, d.dec, d.numeric ? "true" : "false", (long)d.lo, (long)d.hi);
                size_t q = s.find(want, p);
                if (q == std::string::npos || q > s.find("];", p)) { fails++; printf("FAIL web TELEM[%d]: %s\n", i, want); }
                else p = q + strlen(want);
                checks++;
            }
        }
    }
    printf("test_telem: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
