#pragma once
// The controls of the radio (input profile) (System › Radio › Controls): teaching and naming the sticks, pots and buttons,
// the buttons of trims T1..T8. Teaching wizard: "move it / press it" -> name -> (for an axis) trim + / − button ->
// next. The names appear in every source picker. "Inputs from controls": makes inputs and mixers for the
// model from the taught axes.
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
// Makes inputs I1.. with their own trims and mixers CH1.. from the taught axes (in order) (replaces the old ones)
void controls_make_inputs(Model& m, LinkClient& link);

lv_obj_t* controls_dbg_back();
lv_obj_t* controls_dbg_teach();          // starting the wizard
lv_obj_t* controls_dbg_row(int i);       // rows of the taught controls
lv_obj_t* controls_dbg_trim(int t);      // the rows of T1..T8
lv_obj_t* controls_dbg_make();
int       controls_dbg_step();           // step of the wizard (0 = not running)

} // namespace ui
