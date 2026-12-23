#pragma once
// Görbék (Model › Curves), az EdgeTX szerint: CV1..CV16, 2..17 pont, standard (egyenletes x) vagy custom
// (állítható x), simítással. Lista -> szerkesztő: grafikon (a pontok húzhatók), pontválasztó, y / x, pontszám,
// fajta, simítás, név. A rajz a motorral azonos függvénnyel (crv_custom, shared/model_def.h) készül.
#include <lvgl.h>
#include "../app/model.h"
#include "../app/link_client.h"

namespace ui {

void curve_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)());
void curve_open(int idx = -1, bool direct = false);   // -1: a lista; direct: a Vissza a hívóhoz tér (nem a listára)
void curve_close();
bool curve_is_open();
void curve_refresh();
void curve_update();

lv_obj_t* curve_page();
void      curve_dbg_point(int i, int* x, int* y);   // a pont középpontja, képernyő-koordinátában
lv_obj_t* curve_dbg_row(int i);
lv_obj_t* curve_dbg_reset();
lv_obj_t* curve_dbg_back();
lv_obj_t* curve_dbg_next();
int       curve_dbg_selected();
int       curve_dbg_scroll();                        // a szerkesztő görgetési helyzete
int       curve_dbg_index();                         // a szerkesztett görbe (-1: a lista)

} // namespace ui
