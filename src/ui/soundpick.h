#pragma once
// Hangválasztó: a sávot fájlnév alapján, kereshető listából lehet kiválasztani (a katalógus az SD-kártya
// fájljaiból épül: "0114_hello.wav" -> 114, "hello"). Katalógus nélkül a sávszám számként is megadható.
#include <lvgl.h>
#include <stddef.h>
#include "../audio/sound_index.h"

namespace ui {

typedef void (*SoundPickCb)(uint16_t track, void* user);

void sound_set_catalog(const SoundIndex* idx);          // a firmware az SD beolvasása után állítja be
const SoundIndex* sound_dbg_catalog();
void sound_label(uint16_t track, char* out, size_t n);  // "114  hello" / "Off" / "217  (no file)"

void soundpick_open(const char* title, uint16_t cur, SoundPickCb cb, void* user);
bool soundpick_is_open();

// választómező a beállítás-sorokba: a koppintás megnyitja a listát
lv_obj_t* sound_field_create(lv_obj_t* parent, const char* title, uint16_t cur, SoundPickCb cb, void* user);
void      sound_field_set(lv_obj_t* f, uint16_t track);
void      sound_field_zero_label(lv_obj_t* f, const char* field, const char* list);   // a 0 (nincs hang) felirata, pl. riasztásnál "Alert beep"
bool      sound_field_busy(lv_obj_t* f);

lv_obj_t* soundpick_dbg_item(int track);   // a lista adott sávú sora (0 = "Off"), vagy nullptr
lv_obj_t* soundpick_dbg_preview(int track);
lv_obj_t* soundpick_dbg_search();
lv_obj_t* soundpick_dbg_cancel();
int       soundpick_dbg_rows();

} // namespace ui
