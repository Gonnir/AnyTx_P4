#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  The board's own part: this is all a new board has to implement (src/hw/p4/, src/hw/s3/).
//    board_pins.h   pins and constants of the board (the compiler finds it on the -Isrc/hw/<board> path)
//    display.cpp    display, touch, backlight (hw/display.h)
//    board.cpp      the functions below
//  Everything else in src/hw is common: engine HAL, USB host and joystick, sound, SD list, buttons, battery, LVGL memory.
// ═══════════════════════════════════════════════════════════════════════════════
#include <stdint.h>
namespace fs { class FS; }

const char* board_name();              // for the log: "ESP32-P4, JC4880P443"
void        board_early_init();        // at the start of setup(), before Serial
void        board_early_log();         // the result of the same for the log, after Serial

bool     board_sd_mount();             // mounting at /sdcard; false: no card
uint64_t board_sd_bytes();
fs::FS&  board_sd_fs();

void     board_amp_mute();             // before starting the sound: amplifier off (if it can be switched)
bool     board_codec_begin();          // after the I2S clocks have started: codec and amplifier on
