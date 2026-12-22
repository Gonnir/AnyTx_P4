#pragma once
// Globális változók (Model › Global variables), az EdgeTX szerint, repülési módok nélkül: GV1..GV9, név, érték,
// min / max, tizedes, felugró jelzés. Súlyként / eltolásként (±GVn) és forrásként használhatók; az "Adjust GV"
// speciális funkció állítja őket.
#include <lvgl.h>
#include "../app/model.h"
#include "../app/link_client.h"

namespace ui {

void gvars_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)());
void gvars_open();
void gvars_close();
bool gvars_is_open();
void gvars_refresh();
const char* gvar_value_text(const WireGVar& g, int v, char* b, size_t n);   // "12" vagy "1.2"

lv_obj_t* gvars_dbg_back();
lv_obj_t* gvars_dbg_row(int i);
bool      gvars_dbg_in_edit();

} // namespace ui
