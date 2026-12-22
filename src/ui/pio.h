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
const char* const* pio_opts();           // 11 elem: "IO28 (button)" ... "ADS A3 (pot)"; gombhoz csak az első 7

lv_obj_t* pio_dbg_list();
lv_obj_t* pio_dbg_back();
lv_obj_t* pio_dbg_btn(const char* what, int i);   // "edit" (láb i), "use", "calstart", "calnext", "calreset"
lv_obj_t* pio_dbg_live(int i);                    // a láb élő értékének címkéje (főnézet)
lv_obj_t* pio_dbg_ads_state();
lv_obj_t* pio_dbg_title();                    // az ADS1115 állapotsora

} // namespace ui
