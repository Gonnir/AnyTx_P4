#pragma once
// Telemetria-oldal (Model › Telemetry): az élő szenzorértékek (csak a már látott szenzorok) és a profil
// 4 telemetria-riasztása (szenzor, alá / fölé, küszöb, hang vagy riasztó csipogás). A riasztásokat a
// motor értékeli ki (engine.cpp checkTelemAlarms); a szenzortábla közös (shared/telem.h).
#include <lvgl.h>
#include "../app/model.h"
#include "../app/link_client.h"

namespace ui {

void telem_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)());
void telem_open();
void telem_close();
bool telem_is_open();
void telem_refresh();          // a beállítások változtak (riasztások)
void telem_update();           // élő értékek (ciklusonként; belül 4 Hz-re ritkítva)

lv_obj_t*   telem_dbg_back();
lv_obj_t*   telem_dbg_alarm_row(int i);   // az i. riasztás "Edit" gombja
const char* telem_dbg_value(int sensor);  // a szenzor sorában kiírt érték ("" ha nem látszik)
const char* telem_dbg_alarm_hint(int i);
bool        telem_dbg_in_edit();

} // namespace ui
