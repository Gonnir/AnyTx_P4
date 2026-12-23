#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  The model's picture on the home screen (Model image widget).
//
//  The pictures are on the SD card: <root>/images/ (on the card: /anytx/images/). Which widget shows which
//  has to be chosen in the home screen editor (the widget's ✎ button); the file name is stored
//  in the layout (HomeLayout::img_name), so the picture does not depend on the preset's name.
//  It can be PNG (with transparency) and baseline (not progressive) JPEG, at most 2048 × 2048 pixels and 8 MB.
//  The picture is decompressed once and scaled down proportionally to the widget's box (PSRAM, ARGB8888): there is
//  no more resizing when drawing. Portable (runs in the simulator too); the decoders are the lodepng and TJpgDec parts of LVGL.
// ═══════════════════════════════════════════════════════════════════════════════
#include <lvgl.h>
#include <stddef.h>
#include <stdint.h>

namespace ui {

constexpr int MODEL_IMAGE_MAX_SIDE  = 2048;
constexpr long MODEL_IMAGE_MAX_FILE = 8L * 1024 * 1024;

constexpr int MODEL_IMAGE_NAME = 48;   // = HOME_IMG_NAME

// Picture files of the folder dir (.png / .jpg / .jpeg, lower- and upper-case extension), in alphabetical order, at most max.
// Only files with ASCII names shorter than 47 characters (these are readable in the picker). Returns the count.
int model_image_list(const char* dir, char (*names)[MODEL_IMAGE_NAME], int max);

// Loading, decompressing and fitting proportionally into the boxW × boxH box (the whole picture is visible).
// The result is an ARGB8888 draw buffer (freed by the caller: lv_draw_buf_destroy). nullptr: error, the reason is in err.
lv_draw_buf_t* model_image_load(const char* path, int boxW, int boxH, char* err, size_t en);

} // namespace ui
