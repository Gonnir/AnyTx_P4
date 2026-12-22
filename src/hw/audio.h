#pragma once
// A DFPlayer helyettesítője: SD-ről WAV-ot játszik I2S-en, külön FreeRTOS taszkban (a core 0-n),
// hogy az LVGL-rajzolás ne akassza meg. A parancsok sorban érkeznek, a hívások nem blokkolnak.
#include <stdint.h>
#include "../audio/sound_index.h"

void audio_begin(const SoundIndex* idx, const char* dir);
void audio_play(uint16_t track);        // azonnal indul, megszakítja az előzőt és a sort (előnézet)
void audio_enqueue(uint16_t track);     // sorba áll (max. 4), az előző végén indul: ezt használja az RP EV_PLAY_TRACK-ja
void audio_stop();
void audio_set_volume(uint8_t v);       // 0..30, a régi DFPlayer-skála
bool audio_busy();
// Csipogás a hanggenerátorral (src/audio/tone.h): kind = LinkBeep, a fájllejátszás fölé keverve, nem állítja le.
void audio_beep(uint8_t kind, uint8_t param);
void audio_set_beep(uint8_t level_pct, bool fallback);   // szint a fő hangerőhöz képest (0 = néma); hiányzó fájl -> riasztó csipogás
