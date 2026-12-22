#pragma once
// Timers: a négy időzítő létrehozása, szerkesztése, törlése. Az időzítőket nem itt indítjuk:
// azokat a Special Functions sorok vezérlik (Run/Start/Stop/Reset/Set Timer), mint az eredetiben.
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
lv_obj_t* timers_dbg_row_button(int i);     // a lista i. sorának Edit / Add gombja
lv_obj_t* timers_dbg_delete();
bool      timers_dbg_in_edit();

} // namespace ui
