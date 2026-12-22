#pragma once
// Panel I/O: a JP1 szabad lábainak beállítása (egy láb = egy gomb vagy egy potméter), élő értékkel,
// tengelyeknél kalibrálással. A lábak funkciója globális; hogy a betöltött modell (profil) használja-e
// őket, az profilonként kapcsolható (itt és a Model fülön is).
#include <lvgl.h>
#include "../app/model.h"
#include "../app/link_client.h"

namespace ui {

void pio_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)());
void pio_open();
void pio_close();
bool pio_is_open();
void pio_update();                       // élő értékek + halasztott lista-újraépítés
void pio_refresh();                      // a konfiguráció változott

const char* pio_pin_name(int slot);      // "IO49"
const char* pio_src_label(int slot, bool axis, char* b, size_t n);   // "IO49 pot" / "IO28 button"
// A választókban csak a lapon létező források szerepelnek: pozíció a listában <-> a forrás indexe (axis: SRC_PAXIS, különben SRC_PBTN)
bool pio_src_here(bool axis, int idx);
int  pio_src_at(bool axis, int pos);     // -1: nincs több
int  pio_src_pos(bool axis, int idx);    // -1: ezen a lapon nincs
const char* const* pio_opts(int* n);     // a gombok: "IO28  (button)", "Exp GP2  (button)"...

lv_obj_t* pio_dbg_list();
lv_obj_t* pio_dbg_back();
lv_obj_t* pio_dbg_btn(const char* what, int i);   // "edit" (láb i), "use", "calstart", "calnext", "calreset"
lv_obj_t* pio_dbg_live(int i);                    // a láb élő értékének címkéje (főnézet)
lv_obj_t* pio_dbg_ads_state();
lv_obj_t* pio_dbg_iox_state();
lv_obj_t* pio_dbg_iox_btns();
lv_obj_t* pio_dbg_title();                    // az ADS1115 állapotsora

} // namespace ui
