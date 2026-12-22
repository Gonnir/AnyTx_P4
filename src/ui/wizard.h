#pragma once
// Setup wizard: kérdésekkel végigvezet a modell csatornáinak és trim-gombjainak beállításán
// (repülő: quad / repülő / V-tail / szárnyas elevon / ikermotoros differenciális tolóerő;
//  autó: kormány + ESC, lánctalpas keverés; hajó: kormánylapát + motor, kétmotoros, vitorlás; a vezetési stílusok
//  előre beállítják a kormány expóját / kitérését, a gáz expóját, az előre- és hátra/fék-korlátot), majd
// egyetlen lépésben felírja a csatornákat. Csak a panelen él: a meglévő csatorna-modellt
// (3 mix-forrás, súly, trim-gomb) használja, az RP2040-nek nem kell hozzá semmi új.
#include <lvgl.h>
#include "../app/model.h"
#include "../app/link_client.h"

namespace ui {

void wizard_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)());
void wizard_open();
void wizard_close();
bool wizard_is_open();
void wizard_refresh();
void wizard_update();         // ~30 Hz: élő tengelyérték a sorokban

int       wizard_dbg_step();          // 0-tól, a látható lépések között
const char* wizard_dbg_step_name();
void      wizard_dbg_assign(int fn, int axis);   // teszt: a függvény (0 kormány/roll, 1 vitorla/pitch, 2 yaw, 3 gáz) tengelye; -1 = nincs
void      wizard_dbg_aux(int i, int type, int index);
lv_obj_t* wizard_dbg_next();
lv_obj_t* wizard_dbg_back();
lv_obj_t* wizard_dbg_skip();
lv_obj_t* wizard_dbg_none(int i);     // a Learn mellett lévő "None" gomb (ugyanaz az index)
lv_obj_t* wizard_dbg_btn(int i);      // az aktuális lépés i. gombja (Learn)
lv_obj_t* wizard_dbg_switch(int i);   // az aktuális lépés i. kapcsolója

} // namespace ui
