#pragma once
// Mix-forrás szerkesztő: egy csatorna egyik (a 3 közül) forrásának beállítása.
// Típus (nincs / tengely / gomb), Learn, sorszám, súly, gomboknál cél és működés.
#include <lvgl.h>
#include <stddef.h>
#include "../app/model.h"
#include "../app/link_client.h"

namespace ui {

void mixsrc_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)());
void mixsrc_open(int ch, int slot);
void mixsrc_close();
bool mixsrc_is_open();
void mixsrc_refresh();     // a modell változott
void mixsrc_update();      // ~30 Hz: élő bemenet-jelző

// "Axis 3", "Button 5", "Not assigned"
const char* src_label(const WireMix& s, char* buf, size_t n);
// teljes összefoglaló a csatorna-szerkesztő sorához: "Axis 3  ·  +100%"
const char* src_summary(const WireMix& s, char* buf, size_t n);

lv_obj_t* mixsrc_page();
lv_obj_t* mixsrc_dbg_back();
lv_obj_t* mixsrc_dbg_learn();
lv_obj_t* mixsrc_dbg_clear();

} // namespace ui
