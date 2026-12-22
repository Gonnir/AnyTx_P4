#pragma once
// 5 pontos görbeszerkesztő: a csatorna válaszgörbéje a -100/-50/0/+50/+100 bemeneti pontokban.
// A pontok függőlegesen húzhatók, vagy a kiválasztott pont kimenete -/+ gombbal és billentyűzettel
// pontosan megadható. A firmware a pontok között lineárisan interpolál, a rajz is így mutatja.
#include <lvgl.h>
#include "../app/model.h"
#include "../app/link_client.h"

namespace ui {

void curve_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)());
void curve_open(int ch, int rate = 0);   // rate 1: a dual rate második görbéje
void curve_close();
bool curve_is_open();
void curve_refresh();     // a modell változott: a rajz és a mezők frissítése
void curve_update();      // ~30 Hz: az élő bemeneti jelölő mozgatása

// tesztelhetőség
lv_obj_t* curve_page();
void      curve_dbg_point(int i, int* x, int* y);   // a pont középpontja, képernyő-koordinátában
lv_obj_t* curve_dbg_chip(int i);
lv_obj_t* curve_dbg_reset();
lv_obj_t* curve_dbg_back();
lv_obj_t* curve_dbg_switch();
int       curve_dbg_selected();

} // namespace ui
