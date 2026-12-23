#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  Board profile: the sizes of the UI per board. The code of the screens is common; only the constants pulled in here
//  differ. The board is chosen by the build environment (platformio.ini / sim/Makefile PROFILE=...):
//    ANYTX_BOARD_S3  – Guition JC3248W535 (ESP32-S3, 480×320 landscape)
//    ANYTX_BOARD_P4  – Guition JC4880P443 (ESP32-P4, 480×800 portrait), this is the default
//  Screen code should not look at the ANYTX_BOARD_* flags: whatever differs per board should get a name here.
//  Does not pull in LVGL: app/home_layout.h (and the unit tests) use this too.
// ═══════════════════════════════════════════════════════════════════════════════
#if defined(ANYTX_BOARD_S3)
#include "form_s3.h"
#else
#include "form_p4.h"
#endif

namespace ui {
constexpr int SCR_W = FORM_SCR_W, SCR_H = FORM_SCR_H;
constexpr int BAR_H = FORM_BAR_H, TAB_H = FORM_TAB_H;      // status bar at the top, tab bar at the bottom
constexpr int CONTENT_H = SCR_H - BAR_H - TAB_H;           // height of the contents of the screens and submenus
// A vertical size adjusted to the board's pixel density (P4: unchanged). Hairline sizes (< 4) are not reduced.
constexpr int SY(int v) { return v > -4 && v < 4 ? v : v < 0 ? -SY(-v) : (v * FORM_SY_NUM + FORM_SY_DEN / 2) / FORM_SY_DEN; }
// Fixed height of a one-line label: the font is one step smaller, but the row can never be below 16 px
constexpr int LH(int v) { return FORM_SY_NUM == FORM_SY_DEN || v <= 16 ? v : v - 2; }
constexpr int HEAD_H = SY(50);                             // the header of the pages (back button, title)
}
