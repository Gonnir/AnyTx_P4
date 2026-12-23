#pragma once
// Settings > Wireless: the panel's Wi-Fi for the AnyTxCompanion web UI (hotspot or home network), with an access key.
#include <lvgl.h>
#include "../net/wifi_ctl.h"

namespace ui {

void wireless_build(lv_obj_t* parent, WifiCtl* wifi, void (*onBack)());
void wireless_open();
void wireless_close();
bool wireless_is_open();
void wireless_refresh();              // refreshes from the model/state
void wireless_update();               // to be called from time to time: live state, finishing the search
void wireless_summary(char* out, size_t n);   // summary of the Settings row ("Off", "Hotspot AnyTx-4F2A", ...)

lv_obj_t*   wireless_dbg_back();
lv_obj_t*   wireless_dbg_mode();
lv_obj_t*   wireless_dbg_net();
lv_obj_t*   wireless_dbg_pass();
lv_obj_t*   wireless_dbg_newkey();
lv_obj_t*   wireless_dbg_autooff();
bool        wireless_dbg_visible(const char* what);   // "Network" | "Password" | "Key" | "Auto-off"
const char* wireless_dbg_line(int i);                 // the i-th row of the status card (0..3)

} // namespace ui
