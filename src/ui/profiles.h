#pragma once
// A könyvtár az SD-kártyán, két külön képernyőként:
//   PROF_DEVICES (System › Input device › Input devices): a bemeneti eszközök (vezérlők, trimgombok, kalibráció):
//     választás / betöltés, új (beépített / USB-eszközhöz kötött / másolat), átnevezés, USB-kötés, törlés;
//   PROF_MODELS (Model › Models): a betöltött bemeneti eszköz modelljei: mentés, új (üres / másolat), betöltés,
//     átnevezés, törlés. Lapozva (LINK_LIB_PAGE tétel / lap).
#include <lvgl.h>
#include "../app/model.h"
#include "../app/link_client.h"

namespace ui {

void profiles_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)());
enum { PROF_DEVICES = 0, PROF_MODELS = 1 };
void profiles_open(int mode = PROF_MODELS);
void profiles_close();
bool profiles_is_open();
void profiles_refresh();
void profiles_update();               // képkockánként (a modellek képernyője a betöltött eszközt követi)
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
int       profiles_dbg_level();             // eszközök: 0 lista, 1 egy eszköz; modellek: 1 lista, 2 egy modell
int       profiles_dbg_mode();
lv_obj_t* profiles_dbg_thumb(int i);
lv_obj_t* profiles_dbg_picture();          // egy modell oldalán: a Picture mező
const char* profiles_dbg_picture_name();       // a modellek i. sorának kis képe (nullptr: nincs kép)
lv_obj_t* profiles_dbg_device_info();       // a modellek képernyőjén: melyik bemeneti eszközé

} // namespace ui
