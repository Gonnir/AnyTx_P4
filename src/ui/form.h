#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  Lapprofil: a felület méretei laponként. A képernyők kódja közös; csak az itt behúzott konstansok
//  különböznek. A lapot a fordítási környezet választja (platformio.ini / sim/Makefile PROFILE=...):
//    ANYTX_BOARD_S3  – Guition JC3248W535 (ESP32-S3, 480×320 fekvő)
//    ANYTX_BOARD_P4  – Guition JC4880P443 (ESP32-P4, 480×800 álló), ez az alapértelmezett
//  A képernyőkód ne nézze az ANYTX_BOARD_* jeleket: ami laponként más, az itt kapjon nevet.
//  LVGL-t nem húz be: az app/home_layout.h (és az egységtesztek) is ezt használja.
// ═══════════════════════════════════════════════════════════════════════════════
#if defined(ANYTX_BOARD_S3)
#include "form_s3.h"
#else
#include "form_p4.h"
#endif

namespace ui {
constexpr int SCR_W = FORM_SCR_W, SCR_H = FORM_SCR_H;
constexpr int BAR_H = FORM_BAR_H, TAB_H = FORM_TAB_H;      // állapotsor felül, fülsáv alul
constexpr int CONTENT_H = SCR_H - BAR_H - TAB_H;           // a képernyők és almenük tartalmi magassága
}
