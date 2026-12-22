#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  A modell képe a kezdőképernyőn (Model image widget).
//
//  A képek az SD-kártyán vannak: <gyökér>/images/ (a kártyán: /anytx/images/). Hogy melyik widget melyiket
//  mutatja, azt a kezdőképernyő szerkesztőjében kell kiválasztani (a widget ✎ gombja); a fájlnév az
//  elrendezésben tárolódik (HomeLayout::img_name), így a kép nem függ a preset nevétől.
//  PNG (átlátszósággal) és alap JPEG (nem progresszív) lehet, legfeljebb 2048 × 2048 pixel és 8 MB.
//  A képet egyszer tömöríti ki, és arányosan a widget dobozára kicsinyíti (PSRAM, ARGB8888): rajzoláskor
//  nincs több átméretezés. Hordozható (a szimulátorban is fut); a dekóderek az LVGL lodepng- és TJpgDec-része.
// ═══════════════════════════════════════════════════════════════════════════════
#include <lvgl.h>
#include <stddef.h>
#include <stdint.h>

namespace ui {

constexpr int MODEL_IMAGE_MAX_SIDE  = 2048;
constexpr long MODEL_IMAGE_MAX_FILE = 8L * 1024 * 1024;

constexpr int MODEL_IMAGE_NAME = 48;   // = HOME_IMG_NAME

// A dir mappa képfájljai (.png / .jpg / .jpeg, kis- és nagybetűs kiterjesztés), ábécérendben, legfeljebb max db.
// Csak a 47 karakternél rövidebb, ASCII nevű fájlok (a választóban így olvashatók). Visszatérés: a darabszám.
int model_image_list(const char* dir, char (*names)[MODEL_IMAGE_NAME], int max);

// Betöltés, kitömörítés és arányos illesztés a boxW × boxH dobozba (a kép teljes egészében látszik).
// Az eredmény egy ARGB8888 draw buffer (a hívó szabadítja: lv_draw_buf_destroy). nullptr: hiba, az ok az err-ben.
lv_draw_buf_t* model_image_load(const char* path, int boxW, int boxH, char* err, size_t en);

} // namespace ui
