#pragma once
#include <stddef.h>
#include "../audio/sound_index.h"
bool sd_begin();                                   // SD csatolása (SDMMC, /sdcard); false, ha nincs kártya
bool sd_present();
void sd_scan(SoundIndex& idx, char* dirOut, size_t dirLen);   // a hangfájlok: EdgeTX csomag (/SOUNDS/en) vagy számozott fájlok ("/sounds" / gyökér)
