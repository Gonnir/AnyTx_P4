#pragma once
#include <stdint.h>
// Kijelző + érintés + LVGL port; a megvalósítás laponként: hw/p4/display.cpp, hw/s3/display.cpp.
void backlight_set(uint8_t percent);   // háttérvilágítás PWM-mel, 0..100 %
bool display_grab(uint16_t* dst, int y1, int y2);   // a kijelzőn lévő kép y1..y2 sorai (RGB565) a dst azonos helyére
void display_release_ram();    // a Wi-Fi indítása előtt, a felület taszkjából: a kijelző a nagy belső puffereit a PSRAM-ba teszi
bool display_reclaim_ram();    // a Wi-Fi leállítása után, a felület taszkjából: vissza a gyors belső pufferbe; false = most nincs rá hely
typedef struct _lv_display_t lv_display_t;
void lv_mem_attach(lv_display_t* d);   // hw/lv_mem_esp.cpp: rajzolás közben a kis leírók belső RAM-ból
void display_begin();          // a lv_init() UTÁN hívandó; létrehozza az LVGL kijelzőt és az érintő-indevet
