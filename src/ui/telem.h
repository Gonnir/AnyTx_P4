#pragma once
// Telemetry page (Model › Telemetry): the live sensor values (only the sensors already seen) and the profile's
// 4 telemetry alarms (sensor, below / above, threshold, sound or alarm beep). The alarms are evaluated
// by the engine (engine.cpp checkTelemAlarms); the sensor table is common (shared/telem.h).
#include <lvgl.h>
#include "../app/model.h"
#include "../app/link_client.h"

namespace ui {

void telem_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)());
void telem_open();
void telem_close();
bool telem_is_open();
void telem_refresh();          // the settings changed (alarms)
void telem_update();           // live values (every cycle; thinned to 4 Hz inside)

lv_obj_t*   telem_dbg_back();
lv_obj_t*   telem_dbg_alarm_row(int i);   // "Edit" button of the i-th alarm
const char* telem_dbg_value(int sensor);  // the value shown in the sensor's row ("" if not visible)
const char* telem_dbg_alarm_hint(int i);
bool        telem_dbg_in_edit();

} // namespace ui
