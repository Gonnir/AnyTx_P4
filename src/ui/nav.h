#pragma once
// Fizikai vezérlők (opcionális): UP / DOWN / OK / BACK gombok és forgó enkóder (nyomógombbal vagy anélkül).
// A felület továbbra is érintésre készült; ez a modul egy fókuszkeretet mozgat a megnyomható elemek között,
// és a billentyűket/forgatást ugyanazokra az eseményekre fordítja le, mint az érintés. A hw/hwinput.cpp hívja.
//
//   UP / DOWN, enkóder forgatása   előző / következő elem (a lista végén körbefordul)
//   OK, enkóder nyomása            a kijelölt elem megnyomása (tartva: a "tartsd nyomva" gombok is működnek)
//   számmezőn OK                   szerkesztés: UP/DOWN vagy forgatás = +/-, OK/BACK = kész; OK-t tartva a számbillentyűzet nyílik
//   BACK                           Back / Cancel gomb, ablak bezárása; Home-on kívül a fő lapon Home-ra lép; tartva mindig Home
#include <lvgl.h>
#include <stdint.h>

namespace ui {

enum NavKey { NAV_UP = 0, NAV_DOWN = 1, NAV_OK = 2, NAV_BACK = 3 };

// Az objektum-jelzők (lv_obj_flag_t USER bitek), amiket a widgetek állítanak
constexpr lv_obj_flag_t NAV_NOFOCUS = LV_OBJ_FLAG_USER_4;   // nem kapcsolható fókuszba (pl. a számmező belső gombjai, a lapozó)
constexpr lv_obj_flag_t NAV_IS_NUM  = LV_OBJ_FLAG_USER_3;   // számmező doboza: egyetlen fókuszelem, szerkesztő móddal
constexpr lv_obj_flag_t NAV_IS_BACK = LV_OBJ_FLAG_USER_2;   // Back / Cancel jellegű gomb: a BACK billentyű ezt nyomja meg

void nav_init(bool (*blocked)(), void (*go_home)());   // blocked(): true, amíg a billentyűk nem használhatók (betöltő-fedőlap)
void nav_key(NavKey k, bool down);                     // gomb lenyomás / felengedés (a hw réteg hívja)
void nav_rotate(int delta, uint32_t now_ms);           // enkóder: pozitív = óramutató járásával megegyező
void nav_update();                                     // ~30 Hz: tartott gombok, hosszú nyomás, ismétlés, a fókusz eltüntetése érintéskor
bool nav_visible();                                    // látszik-e a fókuszkeret
void nav_hide();

// teszt
lv_obj_t* dbg_nav_focus();
int       dbg_nav_count();                              // a fókuszba kapcsolható elemek száma a pillanatnyi tartományban
lv_obj_t* dbg_nav_item(int i);
bool      dbg_nav_editing();

} // namespace ui
