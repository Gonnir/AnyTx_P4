#pragma once
// "Find model" page (Model › Telemetry and screen › Find model): the model's last GPS position (ui/gpslog.h)
// with coordinates, age, altitude and a QR code that the phone's camera opens as a map link.
#include <lvgl.h>
#include "../app/model.h"

namespace ui {

void findmodel_build(lv_obj_t* parent, Model* m, void (*onBack)());
void findmodel_open();
void findmodel_close();
bool findmodel_is_open();
void findmodel_update();          // every cycle (thinned to 2 Hz inside)

// QR code box with the map link: white frame, black modules (independent of the theme's colours, so that the phone can read it)
lv_obj_t* gps_qr_create(lv_obj_t* parent, int size);
void      gps_qr_set(lv_obj_t* box, int32_t lat, int32_t lon, bool valid);   // redraws only on a change

lv_obj_t*   findmodel_dbg_back();
const char* findmodel_dbg_url();      // the link in the QR code ("" if there is no position)
const char* findmodel_dbg_age();

} // namespace ui
