#pragma once
// Sound picker: the track can be chosen by file name from a searchable list (the catalogue is built from the
// files of the SD card: "0114_hello.wav" -> 114, "hello"). Without a catalogue the track number can be entered as a number too.
#include <lvgl.h>
#include <stddef.h>
#include "../audio/sound_index.h"

namespace ui {

typedef void (*SoundPickCb)(uint16_t track, void* user);

void sound_set_catalog(const SoundIndex* idx);          // set by the firmware after reading the SD card
const SoundIndex* sound_dbg_catalog();
void sound_label(uint16_t track, char* out, size_t n);  // "114  hello" / "Off" / "217  (no file)"

void soundpick_open(const char* title, uint16_t cur, SoundPickCb cb, void* user);
bool soundpick_is_open();

// picker field for the settings rows: a tap opens the list
lv_obj_t* sound_field_create(lv_obj_t* parent, const char* title, uint16_t cur, SoundPickCb cb, void* user);
void      sound_field_set(lv_obj_t* f, uint16_t track);
void      sound_field_zero_label(lv_obj_t* f, const char* field, const char* list);   // the label of 0 (no sound), e.g. "Alert beep" for an alarm
bool      sound_field_busy(lv_obj_t* f);

lv_obj_t* soundpick_dbg_item(int track);   // the row of the list with the given track (0 = "Off"), or nullptr
lv_obj_t* soundpick_dbg_preview(int track);
lv_obj_t* soundpick_dbg_search();
lv_obj_t* soundpick_dbg_cancel();
int       soundpick_dbg_rows();

} // namespace ui
