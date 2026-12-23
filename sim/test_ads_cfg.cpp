// ADS1115 settings: defaults with an old file, sanitising. g++ -std=c++17 -Isrc -Ishared -Isim/host sim/test_ads_cfg.cpp
#include "engine/config.h"
#include "engine/config_manager.h"
#include <stdio.h>
#include <string.h>
#include <type_traits>
int main() {
    int f = 0;
    AppConfig a{}; if (a.ads[2].max != 26200 || a.pio[3].max != 3995) f++;
    static_assert(std::is_trivially_copyable<AppConfig>::value, "copyable");
    // old file: only the bytes before ads are present
    AppConfig old{}; memset(&old.ads, 0, sizeof old.ads);
    AppConfig tmp{}; memcpy(&tmp, &old, offsetof(AppConfig, ads)); if (tmp.ads[0].center != 13200) f++;
    PanelPinCfg p; p.func = PanelFunc::BUTTON; ConfigManager::sanitisePin(p, 8); if (p.func != PanelFunc::OFF) f++;
    p.func = PanelFunc::AXIS; p.min = 0; p.center = 0; p.max = 0; ConfigManager::sanitisePin(p, 8); if (p.func != PanelFunc::AXIS || p.max != 26200) f++;
    p.min = 100; p.center = 20000; p.max = 32767; ConfigManager::sanitisePin(p, 9); if (p.max != 32767) f++;
    p.min = 100; p.center = 20000; p.max = 32000; ConfigManager::sanitisePin(p, 4); if (p.max != 3995) f++;   // 4095 is the ceiling for a JP1 pin
    if (!panelSrcIndexOk(SourceType::PAXIS, 10) || panelSrcIndexOk(SourceType::PAXIS, 15) || !panelSrcIndexOk(SourceType::PBTN, 20) || panelSrcIndexOk(SourceType::PBTN, 21)) f++;
    // RP2040 expander: not in the old file, its default stays; sanitising follows the 0..32760 range; trim button 0x50..0x64
    memcpy(&tmp, &old, offsetof(AppConfig, usb_port) + 4); if (tmp.iox[3].func != PanelFunc::OFF || tmp.iox[3].center != 16380) f++;
    p.func = PanelFunc::BUTTON; ConfigManager::sanitisePin(p, 11); if (p.func != PanelFunc::OFF) f++;
    p.min = 5; p.center = 5; p.max = 5; ConfigManager::sanitisePin(p, 14); if (p.max != 31960) f++;
    if (&panelSlotCfg(tmp, 11) != &tmp.iox[0] || &panelSlotCfg(tmp, 10) != &tmp.ads[3]) f++;
    if (!trimCodeValid(0x64) || trimCodeValid(0x65) || !trim_code_ok(0x64) || trim_code_ok(0x65)) f++;
    printf(f ? "FAIL %d\n" : "ADS config OK\n", f); return f;
}
