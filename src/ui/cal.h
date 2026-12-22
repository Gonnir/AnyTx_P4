#pragma once
// Kalibráció: a tengelyek tényleges útjának és középpontjának rögzítése, holtsáv (deadband),
// visszaállítás. A varázsló 2 lépés (mint az eredeti): 1) mozgass mindent a végállásokba,
// 2) engedd el, hadd álljon középre. A nyers tengelyértékekhez a CMD_CAL_BYPASS kapcsolja ki
// az RP oldali kalibrációt, amíg a varázsló fut.
#include <lvgl.h>
#include "../app/model.h"
#include "../app/link_client.h"

namespace ui {

void cal_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)());
void cal_open();
void cal_close();            // varázsló közben is biztonságosan hívható (a bypass-t kikapcsolja)
bool cal_is_open();
void cal_refresh();
void cal_update();
int  cal_wizard_step();      // 0 = nincs varázsló, 1, 2

lv_obj_t* cal_page();
lv_obj_t* cal_dbg_back();
lv_obj_t* cal_dbg_start();
lv_obj_t* cal_dbg_reset();
lv_obj_t* cal_dbg_next();
lv_obj_t* cal_dbg_cancel();

} // namespace ui
