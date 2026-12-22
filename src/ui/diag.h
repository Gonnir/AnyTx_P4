#pragma once
// Input Info: USB-felsorolás diagnosztika (hol akad el a vezérlő), nyers jelentés hexben, élő tengelyek és
// gombok, valamint a CRSF/ELRS vonal számlálói. Az adatot az RP2040 küldi, amíg az oldal nyitva van.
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
