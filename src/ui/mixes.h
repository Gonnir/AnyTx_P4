#pragma once
// Szabad keverősorok oldala (Model › Controls › Mixes): 16 sor, mindegyik egy forrást súllyal és eltolással
// hozzáad egy csatornához (vagy lecseréli), opcionálisan egy kapcsolóhoz kötve. A motor keveri (input.cpp, shared/mixes.h).
#include <lvgl.h>
#include "../app/model.h"
#include "../app/link_client.h"

namespace ui {

void mixes_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)());
void mixes_open();
void mixes_close();
bool mixes_is_open();
void mixes_refresh();

const char* mixl_text(const WireMixLine& l, char* b, size_t n);   // "CH3 += Axis 2 x 50%  (when Button 3)"
int         mixl_count_to(const Model& m, int ch);                  // hány sor keveri ezt a csatornát

lv_obj_t*   mixes_dbg_back();
lv_obj_t*   mixes_dbg_row(int i);
const char* mixes_dbg_hint(int i);
bool        mixes_dbg_in_edit();

} // namespace ui
