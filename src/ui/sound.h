#pragma once
// Sound Setup: hang be/ki, hangerő, a 13 esemény sávszáma (előnézettel) és a 6 felhasználói trigger.
// A hangot maga a panel játssza (SD-kártyáról); az előnézetet a firmware köti be a sound_set_preview-val.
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
void sound_set_preview(SoundPreviewFn fn);       // a hanglejátszó taszk ezt hívja le
void sound_preview(uint16_t track);
typedef void (*BeepPreviewFn)(uint8_t kind, uint8_t param);
void sound_set_beep_preview(BeepPreviewFn fn);   // a csipogás kipróbálása (audio_beep)

const char* sound_event_label(int i);

// Akku-riasztások hangja (a panel saját prefs-ében tárolt sávok): level 1 = alacsony, 2 = kritikus. A Voice kapcsolót és a 0 sávot tiszteletben tartja.
void sound_set_prefs(PanelPrefs* p, void (*changed)());
void sound_play_battery(int level);

lv_obj_t* sound_dbg_back();
lv_obj_t* sound_dbg_events();
lv_obj_t* sound_dbg_triggers();
lv_obj_t* sound_dbg_play(int i);        // az események i. sorának előnézet-gombja
lv_obj_t* sound_dbg_trig_row(int i);
lv_obj_t* sound_dbg_trig_learn();
lv_obj_t* sound_dbg_trig_play();
lv_obj_t* sound_dbg_trig_clear();
lv_obj_t* sound_dbg_beep_switch();
lv_obj_t* sound_dbg_beeps();             // a főoldal Beeps sorának Open gombja
lv_obj_t* sound_dbg_voice();
bool      sound_dbg_beep_rows_visible();
int       sound_dbg_view();              // 0 főoldal, 1 események, 2 trigger-lista, 3 trigger-szerkesztő, 4 csipogás

} // namespace ui
