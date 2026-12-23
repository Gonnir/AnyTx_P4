// LVGL 9.2 configuration – common settings of the ESP32-S3 panel and the simulator running on the host.
#if 1
#ifndef LV_CONF_H
#define LV_CONF_H

#define LV_COLOR_DEPTH 16

#ifdef ARDUINO
#define LV_USE_STDLIB_MALLOC    LV_STDLIB_CUSTOM    // ESP32: hw/lv_mem_esp.cpp - leaves part of the internal RAM free for Wi-Fi, the rest goes to PSRAM
#else
#define LV_USE_STDLIB_MALLOC    LV_STDLIB_CLIB
#endif
#define LV_USE_STDLIB_STRING    LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF   LV_STDLIB_CLIB

#define LV_DEF_REFR_PERIOD      16
#define LV_OBJ_STYLE_CACHE      1      // without looking up styles that do not exist: faster drawing
#define LV_USE_PRIVATE_API      1      // ui/nav.cpp: focus driven by the buttons/encoder needs access to the filter of the event handlers
#define LV_USE_OS               LV_OS_NONE
#define LV_USE_LOG              0
#define LV_USE_FLOAT            0

// Drawing: software, RGB565 + ARGB8888 layers (for shadows and transparency)
#define LV_USE_DRAW_SW          1
#define LV_USE_DRAW_SW_ASM 0   /* no ARM assembly on the ESP32-S3 */
#define LV_DRAW_SW_SUPPORT_RGB565    1
#define LV_DRAW_SW_SUPPORT_ARGB8888  1
#define LV_DRAW_SW_SUPPORT_RGB888    0
#define LV_DRAW_SW_SUPPORT_XRGB8888  0
#define LV_DRAW_SW_SUPPORT_L8        0
#define LV_DRAW_SW_SUPPORT_AL88      0
#define LV_DRAW_SW_SUPPORT_A8        1
#define LV_DRAW_SW_SUPPORT_I1        0
#define LV_DRAW_SW_COMPLEX      1
#define LV_DRAW_SW_SHADOW_CACHE_SIZE 0

// Fonts: English only, so the built-in Montserrat is plenty
#define LV_FONT_MONTSERRAT_12   1
#define LV_FONT_MONTSERRAT_14   1
#define LV_FONT_MONTSERRAT_16   1
#define LV_FONT_MONTSERRAT_20   1
#define LV_FONT_MONTSERRAT_24   1
#define LV_FONT_MONTSERRAT_28   1
#define LV_FONT_MONTSERRAT_32   1
#define LV_FONT_MONTSERRAT_48   1
#define LV_FONT_DEFAULT         &lv_font_montserrat_16

// Pictures for the model picture widget (ui/model_image.cpp): PNG (lodepng) and baseline JPEG (TJpgDec)
#define LV_USE_LODEPNG          1
#define LV_USE_TJPGD            1
// QR code for the "Find model" page and the GPS widget (map link of the last position)
#define LV_USE_QRCODE           1

// Unused modules switched off (flash/RAM)
#define LV_USE_SNAPSHOT         0
#define LV_USE_DEMO_WIDGETS     0
#define LV_USE_THEME_DEFAULT    1
#define LV_THEME_DEFAULT_DARK   1

#endif
#endif
