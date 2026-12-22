#pragma once
// "Find model" oldal (Model › Telemetry and screen › Find model): a modell utolsó GPS-pozíciója (ui/gpslog.h)
// koordinátákkal, korral, magassággal, és egy QR-kóddal, amelyet a telefon kamerája térképes linkként nyit meg.
#include <lvgl.h>
#include "../app/model.h"

namespace ui {

void findmodel_build(lv_obj_t* parent, Model* m, void (*onBack)());
void findmodel_open();
void findmodel_close();
bool findmodel_is_open();
void findmodel_update();          // ciklusonként (belül 2 Hz-re ritkítva)

// QR-kód doboz a térképes linkkel: fehér keret, fekete modulok (a téma színeitől függetlenül, hogy a telefon beolvassa)
lv_obj_t* gps_qr_create(lv_obj_t* parent, int size);
void      gps_qr_set(lv_obj_t* box, int32_t lat, int32_t lon, bool valid);   // csak változáskor rajzol újra

lv_obj_t*   findmodel_dbg_back();
const char* findmodel_dbg_url();      // a QR-kódban lévő link ("" ha nincs pozíció)
const char* findmodel_dbg_age();

} // namespace ui
