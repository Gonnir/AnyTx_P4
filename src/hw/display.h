#pragma once
#include <stdint.h>
// Display + touch + LVGL port; the implementation is per board: hw/p4/display.cpp, hw/s3/display.cpp.
void backlight_set(uint8_t percent);   // backlight with PWM, 0..100 %
bool display_grab(uint16_t* dst, int y1, int y2);   // rows y1..y2 of the picture on the display (RGB565) to the same place in dst
void display_release_ram();    // before starting Wi-Fi, from the UI task: the display moves its large internal buffers to PSRAM
bool display_reclaim_ram();    // after stopping Wi-Fi, from the UI task: back into the fast internal buffer; false = no room for it now
typedef struct _lv_display_t lv_display_t;
void lv_mem_attach(lv_display_t* d);   // hw/lv_mem_esp.cpp: the small descriptors come from internal RAM while drawing
void display_begin();          // to be called AFTER lv_init(); creates the LVGL display and the touch indev
