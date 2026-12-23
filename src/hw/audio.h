#pragma once
// Replacement of the DFPlayer: plays WAV from SD over I2S, in a separate FreeRTOS task (on core 0),
// so that LVGL drawing does not make it stutter. Commands arrive in a queue, the calls do not block.
#include <stdint.h>
#include "../audio/sound_index.h"

void audio_begin(const SoundIndex* idx, const char* dir);
void audio_play(uint16_t track);        // starts immediately, interrupts the previous one and the queue (preview)
void audio_enqueue(uint16_t track);     // queued (max. 4), starts at the end of the previous one: used by the RP's EV_PLAY_TRACK
void audio_stop();
void audio_set_volume(uint8_t v);       // 0..30, the old DFPlayer scale
bool audio_busy();
// Beep with the tone generator (src/audio/tone.h): kind = LinkBeep, mixed over the file playback, does not stop it.
void audio_beep(uint8_t kind, uint8_t param);
void audio_set_beep(uint8_t level_pct, bool fallback);   // level relative to the main volume (0 = silent); missing file -> alarm beep
