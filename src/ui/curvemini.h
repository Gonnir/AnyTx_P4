#pragma once
#include <lvgl.h>
#include "../app/model.h"

namespace ui {

// Small curve preview on a list card: the line's curve (Expo / Diff / Function / CVn), with a live moving dot on it
// that shows the current value of the source (in → out). The caller wires up tapping the card (CVn: the curve editor).
lv_obj_t* curve_mini_create(lv_obj_t* list, const Model* m);
void      curve_mini_set(lv_obj_t* card, const WireCurveRef& r, int32_t x);   // x: value of the source, -1024..1024
const char* curve_mini_text(lv_obj_t* card);                                // the in / out label (for the test)

// Current value of a source (LsOp) on the display side, -1024..1024 (from the engine's fast data, the model's trim / GV
// values and the virtual controls). For a switch -1024 / +1024.
int32_t   src_live_value(const Model& m, uint8_t t, uint8_t i);

// Live channel bar (-100..+100 %) on the right side of a header: a fill starting from the centre and the value
lv_obj_t* live_bar_create(lv_obj_t* parent, int x, int y, int w);
void      live_bar_set(lv_obj_t* bar, int pct);
const char* live_bar_text(lv_obj_t* bar);

} // namespace ui
