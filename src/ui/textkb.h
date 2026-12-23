#pragma once
// Text keyboard (profile name): English, upper case only, because the RP2040's rule for profile names is
// A-Z 0-9 - _ . : and space, at most 13 characters. The keyboard itself enforces the rule.
#include <lvgl.h>

namespace ui {

typedef void (*TextCb)(bool ok, const char* text, void* user);

void textkb_open(const char* title, const char* initial, int maxLen, TextCb cb, void* user);

// Full keyboard: lower and upper case (Shift), digits and punctuation, at most 64 characters (Wi-Fi name/password).
// TK_MASK: the text is shown as asterisks and can be revealed with the "eye" button at the right edge of the field.
enum { TK_FULL = 1, TK_MASK = 2 };
void textkb_open_ex(const char* title, const char* initial, int maxLen, int flags, TextCb cb, void* user);
bool textkb_is_open();
bool textkb_valid_char(char c);

lv_obj_t* textkb_dbg_key(const char* label);   // "Q", "7", "SPACE", "DEL", "CLR", "123"/"ABC", "OK", "Cancel"
const char* textkb_dbg_text();
lv_obj_t* textkb_dbg_eye();                     // the "eye" button (only with TK_MASK)
const char* textkb_dbg_shown();                 // the text visible in the entry bar

} // namespace ui
