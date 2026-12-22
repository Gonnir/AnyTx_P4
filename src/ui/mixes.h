#pragma once
// Mixes oldal (Model › Mixes), az EdgeTX szerint: legfeljebb 64 sor a 16 csatornára, csatornánként sorrendben.
// Egy sor: forrás -> görbe -> súly -> eltolás, kapcsolóval (és késleltetéssel), lassítással, Add / Multiply / Replace.
// Lista (csatornák) -> egy csatorna sorai (új sor) -> egy sor szerkesztője.
#include <lvgl.h>
#include <stddef.h>
#include "../app/model.h"
#include "../app/link_client.h"

namespace ui {

void mixes_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)());
void mixes_open(int ch = -1);              // -1: a csatornák listája; különben a csatorna sorai (a Vissza onnan a hívóhoz tér)
void mixes_close();
bool mixes_is_open();
void mixes_refresh();
void mixes_update();                       // élő értékek: a csatorna sávja a fejlécben, a görbe-előnézet pontja
void mixes_set_curve_opener(void (*fn)(int idx));   // a görbe-előnézetre koppintás: CVn szerkesztője (idx 0..15)
void mixes_suspend();                      // elrejti (a görbeszerkesztő idejére), az állapot megmarad
void mixes_resume();                       // vissza ugyanoda (a sor szerkesztője újraépül)

const char* mixl_text(const WireMixLine& l, char* b, size_t n);   // "+= I1 Ail  100%  Expo 30  (L2)"
int         mixl_count_to(const Model& m, int ch);                  // hány sor keveri ezt a csatornát
int         mixl_insert(Model& m, LinkClient& link, int ch, const WireMixLine& l);   // új sor a csatorna sorai után; index vagy -1

lv_obj_t*   mixes_dbg_back();
lv_obj_t*   mixes_dbg_row(int ch);         // a lista ch. csatornája
lv_obj_t*   mixes_dbg_line(int k);         // a csatorna oldalán a k. sor
lv_obj_t*   mixes_dbg_add();
const char* mixes_dbg_hint(int ch);
int         mixes_dbg_level();             // 0 lista, 1 csatorna, 2 sor
int         mixes_dbg_sel_line();
bool        mixes_dbg_in_edit();
lv_obj_t*   mixes_dbg_mini();             // a görbe-előnézet kártyája (nullptr, ha nincs görbe)
const char* mixes_dbg_bar_text();
bool        mixes_dbg_bar_visible();

} // namespace ui
