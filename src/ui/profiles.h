#pragma once
// Profiles: a modell-profilok listája (eszközhöz kötött és kézi "Slot" profilok), betöltés, mentés,
// új mentése névvel, átnevezés (billentyűzettel), törlés (hosszú nyomással), mint az eredeti Menu > Profiles.
#include <lvgl.h>
#include "../app/model.h"
#include "../app/link_client.h"

namespace ui {

void profiles_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)());
void profiles_open();
void profiles_close();
bool profiles_is_open();
void profiles_refresh();

lv_obj_t* profiles_dbg_back();
lv_obj_t* profiles_dbg_save();
lv_obj_t* profiles_dbg_new();
lv_obj_t* profiles_dbg_row(int i);
lv_obj_t* profiles_dbg_load();
lv_obj_t* profiles_dbg_rename();
lv_obj_t* profiles_dbg_delete();
bool      profiles_dbg_in_detail();

} // namespace ui
