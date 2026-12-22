#pragma once
// Settings > Wireless: a panel Wi-Fi-je az AnyTxCompanion webes felülethez (hotspot vagy otthoni hálózat), hozzáférési kulccsal.
#include <lvgl.h>
#include "../net/wifi_ctl.h"

namespace ui {

void wireless_build(lv_obj_t* parent, WifiCtl* wifi, void (*onBack)());
void wireless_open();
void wireless_close();
bool wireless_is_open();
void wireless_refresh();              // modellből/állapotból frissít
void wireless_update();               // időnként hívandó: élő állapot, keresés befejezése
void wireless_summary(char* out, size_t n);   // a Settings sor összefoglalója ("Off", "Hotspot AnyTx-4F2A", ...)

lv_obj_t*   wireless_dbg_back();
lv_obj_t*   wireless_dbg_mode();
lv_obj_t*   wireless_dbg_net();
lv_obj_t*   wireless_dbg_pass();
lv_obj_t*   wireless_dbg_newkey();
lv_obj_t*   wireless_dbg_autooff();
bool        wireless_dbg_visible(const char* what);   // "Network" | "Password" | "Key" | "Auto-off"
const char* wireless_dbg_line(int i);                 // a státuszkártya i. sora (0..3)

} // namespace ui
