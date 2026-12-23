#pragma once
// Output Setup: type of the output (CRSF / PPM), CRSF polarity, wiring (with a restart), automatic
// polarity; in PPM mode number of channels, frame time, pulse width, polarity. Like the original Link Setup.
#include <lvgl.h>
#include "../app/model.h"
#include "../app/link_client.h"

namespace ui {

void output_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)());
void output_open();
void output_close();
bool output_is_open();
void output_refresh();

lv_obj_t* output_dbg_back();
lv_obj_t* output_dbg_status();
bool      output_dbg_visible(const char* title);   // whether the card of the given field is visible

} // namespace ui
