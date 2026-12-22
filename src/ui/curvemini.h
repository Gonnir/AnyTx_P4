#pragma once
#include <lvgl.h>
#include "../app/model.h"

namespace ui {

// Kis görbe-előnézet egy listakártyán: a sor görbéje (Expo / Diff / Function / CVn), rajta élőben mozgó ponttal,
// amely a forrás pillanatnyi értékét mutatja (be → ki). A kártyára koppintást a hívó köti be (CVn: a görbeszerkesztő).
lv_obj_t* curve_mini_create(lv_obj_t* list, const Model* m);
void      curve_mini_set(lv_obj_t* card, const WireCurveRef& r, int32_t x);   // x: a forrás értéke, -1024..1024
const char* curve_mini_text(lv_obj_t* card);                                // a be / ki felirat (teszthez)

// Egy forrás (LsOp) pillanatnyi értéke a kijelző oldalán, -1024..1024 (a motor gyors adataiból, a modell trim / GV
// értékeiből és a virtuális vezérlőkből). Kapcsolónál -1024 / +1024.
int32_t   src_live_value(const Model& m, uint8_t t, uint8_t i);

// Élő csatorna-sáv (-100..+100 %) egy fejléc jobb oldalára: középről induló kitöltés és az érték
lv_obj_t* live_bar_create(lv_obj_t* parent, int x, int y, int w);
void      live_bar_set(lv_obj_t* bar, int pct);
const char* live_bar_text(lv_obj_t* bar);

} // namespace ui
