// ADS1115-beállítás: alapértékek régi fájlnál, tisztítás. g++ -std=c++17 -Isrc -Ishared -Isim/host sim/test_ads_cfg.cpp
#include "engine/config.h"
#include "engine/config_manager.h"
#include <stdio.h>
#include <string.h>
#include <type_traits>
int main() {
    int f = 0;
    AppConfig a{}; if (a.ads[2].max != 26200 || a.pio[3].max != 3995) f++;
    static_assert(std::is_trivially_copyable<AppConfig>::value, "copyable");
    // régi fájl: csak az ads előtti bájtok vannak meg
    AppConfig old{}; memset(&old.ads, 0, sizeof old.ads);
    AppConfig tmp{}; memcpy(&tmp, &old, offsetof(AppConfig, ads)); if (tmp.ads[0].center != 13200) f++;
    PanelPinCfg p; p.func = PanelFunc::BUTTON; ConfigManager::sanitisePin(p, 8); if (p.func != PanelFunc::OFF) f++;
    p.func = PanelFunc::AXIS; p.min = 0; p.center = 0; p.max = 0; ConfigManager::sanitisePin(p, 8); if (p.func != PanelFunc::AXIS || p.max != 26200) f++;
    p.min = 100; p.center = 20000; p.max = 32767; ConfigManager::sanitisePin(p, 9); if (p.max != 32767) f++;
    p.min = 100; p.center = 20000; p.max = 32000; ConfigManager::sanitisePin(p, 4); if (p.max != 3995) f++;   // a JP1-lábnál 4095 a plafon
    if (!panelSrcIndexOk(SourceType::PAXIS, 10) || panelSrcIndexOk(SourceType::PAXIS, 11) || panelSrcIndexOk(SourceType::PBTN, 7)) f++;
    printf(f ? "FAIL %d\n" : "ADS config OK\n", f); return f;
}
