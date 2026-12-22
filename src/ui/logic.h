#pragma once
// Logikai kapcsolók oldala (Model › Controls › Logic switches): 16 feltétel (L1..L16) élő állapottal és
// szerkesztővel. A kiértékelés a motorban fut (engine/logic_eval.h); itt csak a beállítás és a kijelzés.
#include <lvgl.h>
#include "../app/model.h"
#include "../app/link_client.h"

namespace ui {

void logic_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)());
void logic_open();
void logic_close();
bool logic_is_open();
void logic_refresh();          // a beállítások változtak
void logic_update();           // élő állapot (ciklusonként)

// Szöveg egy kapcsolóról: "Battery < 10.5 V", "Button 2 AND L3", ... ("Not set" ha üres)
const char* logic_text(const WireLogic& l, char* b, size_t n);
// Egy operandus címkéje: "Axis 3", "CH4", "Battery", "Timer 2", "L5", ...
const char* logic_op_label(uint8_t type, uint8_t idx, char* b, size_t n);
const char* const* logic_ls_opts();
const char* const* logic_items(uint8_t type, int* n);   // egy operandus-fajta elemei a választóhoz (Axis 1.., CH1.., L1..)      // "L1 (Battery < 10.5 V)" ... (16 elem) - választólistához

lv_obj_t*   logic_dbg_back();
lv_obj_t*   logic_dbg_row(int i);
const char* logic_dbg_hint(int i);
bool        logic_dbg_on(int i);       // a sor élő jelzője szerint
bool        logic_dbg_in_edit();

} // namespace ui
