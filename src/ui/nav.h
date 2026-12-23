#pragma once
// Physical controls (optional): UP / DOWN / OK / BACK buttons and a rotary encoder (with or without a push button).
// The UI is still made for touch; this module moves a focus frame between the pressable elements,
// and translates the keys/rotation into the same events as touch. Called by hw/hwinput.cpp.
//
//   UP / DOWN, turning the encoder   previous / next element (wraps around at the end of the list)
//   OK, pressing the encoder         pressing the selected element (held: "press and hold" buttons work too)
//   OK on a number field             editing: UP/DOWN or turning = +/-, OK/BACK = done; holding OK opens the number keypad
//   BACK                             Back / Cancel button, closing a window; on a main tab other than Home goes to Home; held always Home
#include <lvgl.h>
#include <stdint.h>

namespace ui {

enum NavKey { NAV_UP = 0, NAV_DOWN = 1, NAV_OK = 2, NAV_BACK = 3 };

// The object flags (lv_obj_flag_t USER bits) set by the widgets
constexpr lv_obj_flag_t NAV_NOFOCUS = LV_OBJ_FLAG_USER_4;   // cannot be focused (e.g. the inner buttons of the number field, the pager)
constexpr lv_obj_flag_t NAV_IS_NUM  = LV_OBJ_FLAG_USER_3;   // box of a number field: a single focus element, with an edit mode
constexpr lv_obj_flag_t NAV_IS_BACK = LV_OBJ_FLAG_USER_2;   // a Back / Cancel type button: the BACK key presses this

void nav_init(bool (*blocked)(), void (*go_home)());   // blocked(): true while the keys cannot be used (loading cover)
void nav_key(NavKey k, bool down);                     // button press / release (called by the hw layer)
void nav_rotate(int delta, uint32_t now_ms);           // encoder: positive = clockwise
void nav_update();                                     // ~30 Hz: held buttons, long press, repeat, hiding the focus on touch
bool nav_visible();                                    // is the focus frame visible
void nav_hide();

// test
lv_obj_t* dbg_nav_focus();
int       dbg_nav_count();                              // number of focusable elements in the current scope
lv_obj_t* dbg_nav_item(int i);
bool      dbg_nav_editing();

} // namespace ui
