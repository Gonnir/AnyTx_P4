#pragma once
// Special Functions: EdgeTX-stílusú, kapcsoló által vezérelt lista (max. 12 sor). Egy sor egy mondat:
// "trigger, mikor, funkció, értékek", pl. "Button 3 pressed  ->  Play sound 217".
#include <lvgl.h>
#include "../app/model.h"
#include "../app/link_client.h"

namespace ui {

void sf_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)());
void sf_open();
void sf_close();
bool sf_is_open();
void sf_refresh();

const char* sf_trigger_text(const WireSF& f, char* b, size_t n);   // "Button 3 pressed", "Axis 2 above 50%", "CH5 below -20%"
const char* sf_function_text(const WireSF& f, char* b, size_t n);  // "Play sound 217", "Override CH3 to +50%"

lv_obj_t* sf_page();
lv_obj_t* sf_dbg_back();
lv_obj_t* sf_dbg_add();
lv_obj_t* sf_dbg_row(int slot);
lv_obj_t* sf_dbg_learn();
lv_obj_t* sf_dbg_delete();
bool      sf_dbg_in_edit();
int       sf_dbg_selected();

} // namespace ui
