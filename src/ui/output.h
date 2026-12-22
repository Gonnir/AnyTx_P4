#pragma once
// Output Setup: a kimenet típusa (CRSF / PPM), CRSF polaritás, huzalozás (újraindítással), automatikus
// polaritás; PPM módban csatornaszám, keretidő, impulzusszélesség, polaritás. Mint az eredeti Link Setup.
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
bool      output_dbg_visible(const char* title);   // az adott mező kártyája látszik-e

} // namespace ui
