#pragma once
// Inputs page (Model › Inputs), following EdgeTX: I1..I16, several lines per input. The first line whose
// switch is on gives the value of the input: source -> curve -> weight -> offset, and the line's trim (T1..T8).
// List -> one input (name, lines, new line) -> editor of one line. The source and the switch can be picked from a
// list or learned (move it / press it, learn.h).
#include <lvgl.h>
#include <stddef.h>
#include "../app/model.h"
#include "../app/link_client.h"

namespace ui {

void inputs_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)());
void inputs_open(int input = -1);          // -1: the list; otherwise the page of one input
void inputs_close();
bool inputs_is_open();
void inputs_refresh();
void inputs_update();                      // live values

const char* expo_text(const WireExpo& e, char* b, size_t n);   // "Aileron  100%  Expo 30  T1  (when SA)"
int         expo_count(const Model& m, int input);
// New line after the input's lines (into a free place of the array, keeping the order). Returns the index, or -1.
int         expo_insert(Model& m, LinkClient& link, int input, const WireExpo& e);

lv_obj_t*   inputs_dbg_back();
lv_obj_t*   inputs_dbg_input(int i);        // the i-th input of the list
lv_obj_t*   inputs_dbg_line(int k);         // the k-th line on the input's page
lv_obj_t*   inputs_dbg_add();
lv_obj_t*   inputs_dbg_learn(int what);     // Learn button: 0 new line, 1 source, 2 switch of the open line
lv_obj_t*   inputs_dbg_name();
int         inputs_dbg_level();             // 0 list, 1 input, 2 line
int         inputs_dbg_sel_line();          // array index of the edited line

} // namespace ui
