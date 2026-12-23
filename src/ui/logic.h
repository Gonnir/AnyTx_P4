#pragma once
// Page of the logic switches (Model › Controls › Logic switches): 16 conditions (L1..L16) with live state and
// an editor. The evaluation runs in the engine (engine/logic_eval.h); here are only the setup and the display.
#include <lvgl.h>
#include "../app/model.h"
#include "../app/link_client.h"

namespace ui {

void logic_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)());
void logic_open();
void logic_close();
bool logic_is_open();
void logic_refresh();          // the settings changed
void logic_update();           // live state (every cycle)

// Text about a switch: "Battery < 10.5 V", "Button 2 AND L3", ... ("Not set" if empty)
const char* logic_text(const WireLogic& l, char* b, size_t n);
// Label of one operand: "Axis 3", "CH4", "Battery", "Timer 2", "L5", ...
const char* logic_op_label(uint8_t type, uint8_t idx, char* b, size_t n);
const char* const* logic_ls_opts();
const char* const* logic_items(uint8_t type, int* n);   // items of one operand kind for the picker (Axis 1.., CH1.., L1..)      // "L1 (Battery < 10.5 V)" ... (16 items) - for a picker list

lv_obj_t*   logic_dbg_back();
lv_obj_t*   logic_dbg_row(int i);
const char* logic_dbg_hint(int i);
bool        logic_dbg_on(int i);       // according to the row's live indicator
bool        logic_dbg_in_edit();

} // namespace ui
