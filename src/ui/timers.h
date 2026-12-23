#pragma once
// Timers: creating, editing and deleting the four timers. The timers are not started here:
// they are controlled by the Special Functions rows (Run/Start/Stop/Reset/Set Timer), as in the original.
#include <lvgl.h>
#include "../app/model.h"
#include "../app/link_client.h"

namespace ui {

void timers_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)());
void timers_open();
void timers_close();
bool timers_is_open();
void timers_refresh();

const char* timer_summary(const WireTimer& t, char* b, size_t n);   // "Countdown 05:00  -  minute call"

lv_obj_t* timers_page();
lv_obj_t* timers_dbg_back();
lv_obj_t* timers_dbg_row_button(int i);     // the Edit / Add button of the i-th row of the list
lv_obj_t* timers_dbg_delete();
bool      timers_dbg_in_edit();

} // namespace ui
