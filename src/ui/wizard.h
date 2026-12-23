#pragma once
// Setup wizard: leads through the setup of the model's channels and trim buttons with questions
// (aircraft: quad / plane / V-tail / flying wing elevon / twin-motor differential thrust;
//  car: steering + ESC, tank mixing; boat: rudder + motor, twin-motor, sailboat; the driving styles
//  preset the expo / travel of the steering, the expo of the throttle, the forward and reverse/brake limit), then
// writes the channels in a single step. Lives only on the panel: it uses the existing channel model
// (3 mix sources, weight, trim button), the RP2040 needs nothing new for it.
#include <lvgl.h>
#include "../app/model.h"
#include "../app/link_client.h"

namespace ui {

void wizard_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)());
void wizard_open();
void wizard_close();
bool wizard_is_open();
void wizard_refresh();
void wizard_update();         // ~30 Hz: live axis value in the rows

int       wizard_dbg_step();          // from 0, among the visible steps
const char* wizard_dbg_step_name();
void      wizard_dbg_assign(int fn, int axis);   // test: axis of the function (0 steering/roll, 1 sail/pitch, 2 yaw, 3 throttle); -1 = none
void      wizard_dbg_aux(int i, int type, int index);
lv_obj_t* wizard_dbg_next();
lv_obj_t* wizard_dbg_back();
lv_obj_t* wizard_dbg_skip();
lv_obj_t* wizard_dbg_none(int i);     // the "None" button next to Learn (the same index)
lv_obj_t* wizard_dbg_btn(int i);      // the i-th button of the current step (Learn)
lv_obj_t* wizard_dbg_switch(int i);   // the i-th switch of the current step

} // namespace ui
