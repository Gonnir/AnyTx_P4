#pragma once
// Curves (Model › Curves), following EdgeTX: CV1..CV16, 2..17 points, standard (evenly spaced x) or custom
// (adjustable x), with smoothing. List -> editor: graph (the points can be dragged), point selector, y / x, number of points,
// kind, smoothing, name. The drawing uses the same function as the engine (crv_custom, shared/model_def.h).
#include <lvgl.h>
#include "../app/model.h"
#include "../app/link_client.h"

namespace ui {

void curve_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)());
void curve_open(int idx = -1, bool direct = false);   // -1: the list; direct: Back returns to the caller (not to the list)
void curve_close();
bool curve_is_open();
void curve_refresh();
void curve_update();

lv_obj_t* curve_page();
void      curve_dbg_point(int i, int* x, int* y);   // the centre of the point in screen coordinates
lv_obj_t* curve_dbg_row(int i);
lv_obj_t* curve_dbg_reset();
lv_obj_t* curve_dbg_back();
lv_obj_t* curve_dbg_next();
int       curve_dbg_selected();
int       curve_dbg_scroll();                        // scroll position of the editor
int       curve_dbg_index();                         // the edited curve (-1: the list)

} // namespace ui
