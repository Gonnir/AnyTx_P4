#pragma once
// A rádió (input-profil) vezérlői (System › Radio › Controls): a botok, potok, gombok betanítása és elnevezése,
// a T1..T8 trimek gombjai. Betanító varázsló: "mozdítsd meg / nyomd meg" -> név -> (tengelynél) trim + / − gomb ->
// következő. A nevek minden forrásválasztóban megjelennek. "Inputs from controls": a betanított tengelyekből
// bemeneteket és keverőket készít a modellnek.
#include <lvgl.h>
#include <stddef.h>
#include "../app/model.h"
#include "../app/link_client.h"

namespace ui {

void controls_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)());
void controls_open();
void controls_close();
bool controls_is_open();
void controls_refresh();

const char* trim_btn_label(uint8_t code, char* b, size_t n);    // "Button 5", "Virt 2", "IO28 button", "Not assigned"
// A betanított tengelyekből (sorrendben) I1.. bemenetek a saját trimjükkel és CH1.. keverők (a régieket lecseréli)
void controls_make_inputs(Model& m, LinkClient& link);

lv_obj_t* controls_dbg_back();
lv_obj_t* controls_dbg_teach();          // a varázsló indítása
lv_obj_t* controls_dbg_row(int i);       // a betanított vezérlők sorai
lv_obj_t* controls_dbg_trim(int t);      // a T1..T8 sorai
lv_obj_t* controls_dbg_make();
int       controls_dbg_step();           // a varázsló lépése (0 = nem fut)

} // namespace ui
