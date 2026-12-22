#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  A lap saját része: ennyit kell egy új lapnak megvalósítania (src/hw/p4/, src/hw/s3/).
//    board_pins.h   lábak és a lap állandói (a fordító a -Isrc/hw/<lap> útvonalon találja meg)
//    display.cpp    kijelző, érintés, háttérvilágítás (hw/display.h)
//    board.cpp      az alábbi függvények
//  Minden más a src/hw-ben közös: motor-HAL, USB host és joystick, hang, SD-lista, gombok, akku, LVGL-memória.
// ═══════════════════════════════════════════════════════════════════════════════
#include <stdint.h>
namespace fs { class FS; }

const char* board_name();              // a naplóba: "ESP32-P4, JC4880P443"
void        board_early_init();        // a setup() elején, a Serial előtt
void        board_early_log();         // ugyanennek az eredménye a naplóba, a Serial után

bool     board_sd_mount();             // csatolás a /sdcard pontra; false: nincs kártya
uint64_t board_sd_bytes();
fs::FS&  board_sd_fs();

void     board_amp_mute();             // a hang indítása előtt: az erősítő ki (ha kapcsolható)
bool     board_codec_begin();          // az I2S órajelek indulása után: kodek és erősítő be
