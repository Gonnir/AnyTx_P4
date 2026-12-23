#pragma once
// Input Info: USB enumeration diagnostics (where the controller gets stuck), the raw report in hex, live axes and
// buttons, and the counters of the CRSF/ELRS line. The data is sent by the RP2040 while the page is open.
#include <lvgl.h>
#include "../app/model.h"
#include "../app/link_client.h"

namespace ui {

void diag_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)());
void diag_open();
void diag_close();
bool diag_is_open();
void diag_refresh();
void diag_update();

lv_obj_t* diag_dbg_back();
lv_obj_t* diag_dbg_tab(int i);        // 0 USB, 1 Raw, 2 Axes, 3 Link
int       diag_dbg_tab_active();
const char* diag_dbg_verdict();
const char* diag_dbg_hex();

} // namespace ui
