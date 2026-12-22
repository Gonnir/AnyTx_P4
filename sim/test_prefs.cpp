#include <cstdio>
#include "../src/app/panel_prefs.h"
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
int main() {
    PanelPrefs p; p.brightness = 80; p.dim_brightness = 15; p.dim_minutes = 2;
    CHECK(backlight_percent(p, 0) == 80); CHECK(backlight_percent(p, 119999) == 80);          // még nem telt le
    CHECK(backlight_percent(p, 120000) == 15); CHECK(backlight_percent(p, 3600000) == 15);   // letelt: halvány
    CHECK(backlight_percent(p, 0) == 80);                                                     // érintés: idle = 0 -> azonnal vissza
    p.dim_minutes = 0; CHECK(backlight_percent(p, 0xFFFFFFF0u) == 80);                        // 0 = soha
    p.dim_minutes = 1; p.brightness = 10; p.dim_brightness = 30; CHECK(backlight_percent(p, 60000) == 10);   // nem lehet fényesebb a normálnál
    p.dim_minutes = 60; CHECK(backlight_percent(p, 59u * 60000u) == 10); CHECK(backlight_percent(p, 60u * 60000u) == 10);
    PanelPrefs q; q.brightness = 0; q.dim_brightness = 0; q.dim_minutes = 200; prefs_sanitize(q);
    CHECK(q.brightness == 5 && q.dim_brightness == 1 && q.dim_minutes == 60);
    q.brightness = 250; q.dim_brightness = 250; prefs_sanitize(q); CHECK(q.brightness == 100 && q.dim_brightness == 100);
    CHECK(backlight_duty(0) == 0); CHECK(backlight_duty(1) == 1); CHECK(backlight_duty(100) == 255); CHECK(backlight_duty(50) >= 62 && backlight_duty(50) <= 65);
    for (int a = 1; a < 100; a++) CHECK(backlight_duty((uint8_t)a) <= backlight_duty((uint8_t)(a + 1)));     // monoton
    printf(fails ? "FAILED (%d)\n" : "ALL OK\n", fails); return fails != 0;
}
