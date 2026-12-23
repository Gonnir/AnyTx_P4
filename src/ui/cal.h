#pragma once
// Calibration: capturing the actual travel and centre of the axes, deadband,
// reset. The wizard has 2 steps (like the original): 1) move everything to its end points,
// 2) let go so that it returns to the centre. For the raw axis values CMD_CAL_BYPASS switches off
// the calibration on the RP side while the wizard is running.
#include <lvgl.h>
#include "../app/model.h"
#include "../app/link_client.h"

namespace ui {

void cal_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)());
void cal_open();
void cal_close();            // can be called safely during the wizard too (switches the bypass off)
bool cal_is_open();
void cal_refresh();
void cal_update();
int  cal_wizard_step();      // 0 = no wizard, 1, 2

lv_obj_t* cal_page();
lv_obj_t* cal_dbg_back();
lv_obj_t* cal_dbg_start();
lv_obj_t* cal_dbg_reset();
lv_obj_t* cal_dbg_next();
lv_obj_t* cal_dbg_cancel();

} // namespace ui
