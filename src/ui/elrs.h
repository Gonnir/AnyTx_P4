#pragma once
// ELRS Setup: a csatlakoztatott modul élő paraméterfája (mint az elrs.lua): mappák szintekkel, felsorolás-
// választó, szám- és szövegszerkesztő, parancsok megerősítéssel és élő állapotsorral, csak-olvasható infók.
// A fát az RP2040 járja be, a panel megjeleníti és az írásokat elküldi.
#include <lvgl.h>
#include "../app/model.h"
#include "../app/link_client.h"

namespace ui {

void elrs_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)());
void elrs_open();
void elrs_close();
bool elrs_is_open();
void elrs_refresh();

void      elrs_update();               // ~30 Hz: az olvasási állapot követése
lv_obj_t* elrs_dbg_back();
lv_obj_t* elrs_dbg_row(int field_id);     // a jelenlegi lista adott azonosítójú sora (vagy nullptr)
lv_obj_t* elrs_dbg_row_button(int field_id);
lv_obj_t* elrs_dbg_send();                // számszerkesztő: Send
lv_obj_t* elrs_dbg_cancel();
lv_obj_t* elrs_dbg_cmd_close();
lv_obj_t* elrs_dbg_refresh();
int       elrs_dbg_view();                // 0 lista, 1 számszerkesztő, 2 parancs
int       elrs_dbg_depth();               // hány mappa mélyen vagyunk
int       elrs_dbg_rows();

} // namespace ui
