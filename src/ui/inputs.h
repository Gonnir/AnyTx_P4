#pragma once
// Inputs oldal (Model › Inputs), az EdgeTX szerint: I1..I16, bemenetenként több sor. Az első sor, amelynek a
// kapcsolója áll, adja a bemenet értékét: forrás -> görbe -> súly -> eltolás, és a sor trimje (T1..T8).
// Lista -> egy bemenet (név, sorok, új sor) -> egy sor szerkesztője.
#include <lvgl.h>
#include <stddef.h>
#include "../app/model.h"
#include "../app/link_client.h"

namespace ui {

void inputs_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)());
void inputs_open(int input = -1);          // -1: a lista; különben egy bemenet oldala
void inputs_close();
bool inputs_is_open();
void inputs_refresh();
void inputs_update();                      // élő értékek

const char* expo_text(const WireExpo& e, char* b, size_t n);   // "Aileron  100%  Expo 30  T1  (when SA)"
int         expo_count(const Model& m, int input);
// Új sor a bemenet sorai után (a tömb szabad helyére, a sorrendet megtartva). Visszaadja az indexet, vagy -1.
int         expo_insert(Model& m, LinkClient& link, int input, const WireExpo& e);

lv_obj_t*   inputs_dbg_back();
lv_obj_t*   inputs_dbg_input(int i);        // a lista i. bemenete
lv_obj_t*   inputs_dbg_line(int k);         // a bemenet oldalán a k. sor
lv_obj_t*   inputs_dbg_add();
lv_obj_t*   inputs_dbg_name();
int         inputs_dbg_level();             // 0 lista, 1 bemenet, 2 sor
int         inputs_dbg_sel_line();          // a szerkesztett sor tömbindexe

} // namespace ui
