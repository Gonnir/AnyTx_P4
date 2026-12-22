#pragma once
// Models (Model › Models): a könyvtár az SD-kártyán. Rádiók (input-profilok: vezérlők, trimgombok, kalibráció)
// és alattuk a modellek, lapozva. Betöltés, mentés, új rádió (beépített / USB-eszközhöz kötött / másolat),
// új modell (üres / másolat), átnevezés, USB-kötés, törlés.
#include <lvgl.h>
#include "../app/model.h"
#include "../app/link_client.h"

namespace ui {

void profiles_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)());
void profiles_open();
void profiles_close();
bool profiles_is_open();
void profiles_refresh();
void profiles_library_changed();      // EV_PROFILE arg 1: a látható lap újrakérése

lv_obj_t* profiles_dbg_back();
lv_obj_t* profiles_dbg_save();
lv_obj_t* profiles_dbg_new_radio();
lv_obj_t* profiles_dbg_new_model();
lv_obj_t* profiles_dbg_radio(int i);
lv_obj_t* profiles_dbg_model(int i);
lv_obj_t* profiles_dbg_load_radio();
lv_obj_t* profiles_dbg_load_model();
lv_obj_t* profiles_dbg_rename_model();
lv_obj_t* profiles_dbg_delete_model();
lv_obj_t* profiles_dbg_delete_radio();
lv_obj_t* profiles_dbg_next(int level);   // 0: rádiók, 1: modellek lapozója
int       profiles_dbg_level();

} // namespace ui
