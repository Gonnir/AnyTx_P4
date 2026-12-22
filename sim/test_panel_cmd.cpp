// A panel saját beállításainak webes mentése / visszaállítása (app/panel_prefs_cmd.h): UGET / USET.
#include "../src/app/panel_prefs_cmd.h"
#include <stdio.h>
#include <string>
static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static std::string run(PanelPrefs& p, const char* l, PanelCmdResult* r = nullptr) {
    char out[600]; size_t n = 0; PanelCmdResult x = panel_prefs_cmd(p, l, out, sizeof out, &n); if (r) *r = x;
    CHECK(n == strlen(out)); return std::string(out, n);
}
int main() {
    PanelPrefs p; p.brightness = 70; p.dim_brightness = 10; p.dim_minutes = 3; p.theme = 2; p.bat_cells = 2; p.bat_warn_mv = 3600; p.bat_crit_mv = 3400;
    p.bat_cal = 1012; p.bat_snd_low = 77; p.bat_snd_crit = 78; p.menu_fx = 1;
    PanelCmdResult r;
    std::string g = run(p, "UGET", &r);
    CHECK(r.handled && !r.changed);
    CHECK(g == "u.bright=70\nu.dim=10,3\nu.theme=2\nu.bat=2,3600,3400,1012\nu.batsnd=77,78\nu.fx=1\nu.beep=1,60,1,10\nu.beepfb=1\nu.log=1,0,10\nOK\n");

    // visszaállítás egy másik (gyári) panelre: a mentés minden sora visszaírva ugyanazt adja
    PanelPrefs q; bool any = false;
    size_t at = 0;
    while (at < g.size()) { size_t e = g.find('\n', at); std::string l = g.substr(at, e - at); at = e + 1;
        if (l.compare(0, 2, "u.")) continue;
        std::string o = run(q, ("USET " + l).c_str(), &r); CHECK(r.handled); CHECK(o == "OK\n" || o == "OK restart\n"); any |= r.changed; }
    CHECK(any); CHECK(prefs_equal(p, q));
    CHECK(run(q, "UGET") == g);

    // téma: újraindítást kér; effekt: jelzi; ugyanaz az érték: nincs változás
    std::string o = run(q, "USET u.theme=0", &r); CHECK(o == "OK restart\n" && r.theme && r.changed && q.theme == 0);
    o = run(q, "USET u.fx=0", &r); CHECK(o == "OK\n" && r.fx && q.menu_fx == 0);
    o = run(q, "USET u.fx=0", &r); CHECK(!r.changed && !r.fx);

    // hibás bemenet: ERR, semmi nem változik
    PanelPrefs before = q;
    for (const char* bad : { "USET u.theme=3", "USET u.fx=2", "USET u.bright", "USET u.bright=abc", "USET u.dim=5", "USET u.nope=1", "USET u.bat=1,2,3", "USET u.batsnd=-1,5", "USET u.bright=5,6" }) {
        o = run(q, bad, &r); CHECK(r.handled && o == "ERR bad key or value\n");
    }
    CHECK(prefs_equal(before, q));

    // a tartományt a panel saját szabályai szerint igazítja (pl. fényerő 5..100, a kritikus a figyelmeztetés alatt)
    run(q, "USET u.bright=250"); CHECK(q.brightness == 100);
    run(q, "USET u.bat=9,3500,3600,2000"); CHECK(q.bat_cells == 4 && q.bat_crit_mv < q.bat_warn_mv && q.bat_cal == 1100);

    // nem panel-parancs: nem kezeli (a híd továbbadja a motornak)
    run(q, "GET", &r); CHECK(!r.handled); run(q, "UGETX", &r); CHECK(!r.handled);

    // kis kimeneti puffer: nem ír túl
    char small[20]; size_t n = 0; panel_prefs_cmd(p, "UGET", small, sizeof small, &n); CHECK(n < sizeof small && strlen(small) == n);

    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
