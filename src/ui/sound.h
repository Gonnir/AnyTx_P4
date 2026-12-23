#pragma once
// Sound Setup: sound on/off, volume, track numbers of the 13 events (with preview) and the 6 user triggers.
// The panel itself plays the sound (from the SD card); the firmware connects the preview with sound_set_preview.
#include <lvgl.h>
#include "../app/model.h"
#include "../app/link_client.h"
#include "../app/panel_prefs.h"

namespace ui {

void sound_build(lv_obj_t* parent, Model* m, LinkClient* link, void (*onBack)());
void sound_open();
void sound_close();
bool sound_is_open();
void sound_refresh();
void sound_update();

typedef void (*SoundPreviewFn)(uint16_t track);
void sound_set_preview(SoundPreviewFn fn);       // called by the audio player task
void sound_preview(uint16_t track);
typedef void (*BeepPreviewFn)(uint8_t kind, uint8_t param);
void sound_set_beep_preview(BeepPreviewFn fn);   // trying out the beep (audio_beep)

const char* sound_event_label(int i);

// Sound of the battery alarms (tracks stored in the panel's own prefs): level 1 = low, 2 = critical. Respects the Voice switch and track 0.
void sound_set_prefs(PanelPrefs* p, void (*changed)());
void sound_play_battery(int level);

lv_obj_t* sound_dbg_back();
lv_obj_t* sound_dbg_events();
lv_obj_t* sound_dbg_triggers();
lv_obj_t* sound_dbg_play(int i);        // preview button of the i-th row of the events
lv_obj_t* sound_dbg_trig_row(int i);
lv_obj_t* sound_dbg_trig_learn();
lv_obj_t* sound_dbg_trig_play();
lv_obj_t* sound_dbg_trig_clear();
lv_obj_t* sound_dbg_beep_switch();
lv_obj_t* sound_dbg_beeps();             // Open button of the main page's Beeps row
lv_obj_t* sound_dbg_voice();
bool      sound_dbg_beep_rows_visible();
int       sound_dbg_view();              // 0 main page, 1 events, 2 trigger list, 3 trigger editor, 4 beeping

} // namespace ui
