#pragma once
#include <stddef.h>
#include "../audio/sound_index.h"
bool sd_begin();                                   // mounting the SD card (SDMMC, /sdcard); false if there is no card
bool sd_present();
void sd_scan(SoundIndex& idx, char* dirOut, size_t dirLen);   // the sound files: EdgeTX pack (/SOUNDS/en) or numbered files ("/sounds" / root)
