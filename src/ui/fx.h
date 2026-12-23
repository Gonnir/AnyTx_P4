#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  Menu transition effects ("glitch scan"): fast and cheap.
//
//  The new page is in place immediately; above it the picture of the OLD screen (copied from the display's framebuffer,
//  not redrawn) disappears behind a neon scanning line. Per frame only the band swept
//  by the line and a few small "glitch" slices are redrawn, so it runs at around 60 fps
//  on the P4 too (no transparency layer, no full-screen redraw).
//
//    FX_TAB  - tab change: horizontal line from top to bottom (190 ms)
//    FX_FWD  - entering a submenu: vertical line from left to right (170 ms)
//    FX_BACK - leaving (back): vertical line from right to left (170 ms)
//
//  Meanwhile the page title is "decoded" (assembled from random characters) and the tab indicator slides over.
// ═══════════════════════════════════════════════════════════════════════════════
#include <lvgl.h>
#include <stdint.h>

namespace ui {

enum FxKind : uint8_t { FX_TAB = 0, FX_FWD, FX_BACK };

// Rows of the display's current picture (y1..y2, full 480 px width, RGB565) to the same place in dst.
// false = not available (then there is no effect, only the immediate change).
typedef bool (*FxGrabFn)(uint16_t* dst, int y1, int y2);
void fx_set_grabber(FxGrabFn fn);

void fx_hold(bool hold);              // no effect during start-up (the setting is kept)
void fx_enable(bool on);                 // the Display > Menu animations switch
bool fx_enabled();
void fx_reveal(lv_obj_t* shown, FxKind k);   // to be called right after the old one is hidden and the new one is visible
bool fx_busy();
void fx_finish();                        // finishing the running effect immediately

// Setting a title: if a transition has just started (or is starting), the text is "decoded"
// within a few frames; otherwise immediately (like set_text_if_changed).
void fx_title(lv_obj_t* lbl, const char* upcased);
// Sliding the tab indicator from the place of the old tab (ind: the new tab's indicator, dx: old x - new x, px)
void fx_slide_indicator(lv_obj_t* ind, int dx);
// A short neon flash on an icon / label (the new tab's icon on a tab change)
void fx_flicker(lv_obj_t* o, uint32_t final_color);

int      fx_dbg_scan();                  // position of the line (x or y), -1 = no effect (test)
uint32_t fx_dbg_frames();                // number of effect frames (animation steps) so far (test)

} // namespace ui
