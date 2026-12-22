#pragma once
#include <stdint.h>
// Kijelző + érintés + LVGL port (Arduino_GFX AXS15231B, teljes képkockás frissítés, szoftveres forgatás).
void backlight_set(uint8_t percent);   // háttérvilágítás PWM-mel, 0..100 %
bool display_grab(uint16_t* dst, int y1, int y2);   // a kijelzőn lévő kép y1..y2 sorai (RGB565) a dst azonos helyére
void display_begin();          // a lv_init() UTÁN hívandó; létrehozza az LVGL kijelzőt és az érintő-indevet
