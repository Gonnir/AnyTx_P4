#pragma once
// The library on the SD card, as two separate screens:
//   PROF_DEVICES (System › Input device › Input devices): the input devices (controls, trim buttons, calibration):
//     input type (USB, SBUS, ...), choose / load, new (built-in / bound to a USB device / copy), rename, USB binding, delete;
//   PROF_MODELS (Model › Models): the models of the loaded input device: save, new (empty / copy), load,
//     rename, delete. Paged (LINK_LIB_PAGE items / page).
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
void profiles_update();               // in every frame (the screen of the models follows the loaded device)
const char* input_type_name(int mode);      // DeviceMode
void profiles_library_changed();      // EV_PROFILE arg 1: requesting the visible page again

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
lv_obj_t* profiles_dbg_next(int level);   // pager of 0: radios, 1: models
int       profiles_dbg_level();             // devices: 0 list, 1 one device; models: 1 list, 2 one model
int       profiles_dbg_mode();
lv_obj_t* profiles_dbg_thumb(int i);
lv_obj_t* profiles_dbg_picture();          // on a model's page: the Picture field
const char* profiles_dbg_picture_name();       // small picture of the i-th row of the models (nullptr: no picture)
lv_obj_t* profiles_dbg_device_info();       // on the screen of the models: which input device's

} // namespace ui
