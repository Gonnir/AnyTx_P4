#pragma once
// ELRS Setup: the live parameter tree of the connected module (like elrs.lua): folders with levels, enumeration
// picker, number and text editor, commands with confirmation and a live status line, read-only info.
// The RP2040 walks the tree, the panel displays it and sends the writes.
#include <lvgl.h>
#include "../app/model.h"
#include "../app/link_client.h"

namespace ui {

void elrs_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)());
void elrs_open();
void elrs_close();
bool elrs_is_open();
void elrs_refresh();

void      elrs_update();               // ~30 Hz: following the state of the reading
lv_obj_t* elrs_dbg_back();
lv_obj_t* elrs_dbg_row(int field_id);     // the row with the given id in the current list (or nullptr)
lv_obj_t* elrs_dbg_row_button(int field_id);
lv_obj_t* elrs_dbg_send();                // number editor: Send
lv_obj_t* elrs_dbg_cancel();
lv_obj_t* elrs_dbg_cmd_close();
lv_obj_t* elrs_dbg_refresh();
int       elrs_dbg_view();                // 0 list, 1 number editor, 2 command
int       elrs_dbg_depth();               // how many folders deep we are
int       elrs_dbg_rows();

} // namespace ui
