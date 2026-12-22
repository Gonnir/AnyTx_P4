#pragma once
// Szöveges billentyűzet (profilnév): angol, csak nagybetű, mert az RP2040 profilnév-szabálya
// A-Z 0-9 - _ . : és szóköz, legfeljebb 13 karakter. A szabályt a billentyűzet maga kényszeríti ki.
#include <lvgl.h>

namespace ui {

typedef void (*TextCb)(bool ok, const char* text, void* user);

void textkb_open(const char* title, const char* initial, int maxLen, TextCb cb, void* user);

// Teljes billentyűzet: kis- és nagybetű (Shift), számok és írásjelek, legfeljebb 64 karakter (Wi-Fi név/jelszó).
// TK_MASK: a szöveg csillagozva látszik, a mező jobb szélén lévő "szem" gombbal felfedhető.
enum { TK_FULL = 1, TK_MASK = 2 };
void textkb_open_ex(const char* title, const char* initial, int maxLen, int flags, TextCb cb, void* user);
bool textkb_is_open();
bool textkb_valid_char(char c);

lv_obj_t* textkb_dbg_key(const char* label);   // "Q", "7", "SPACE", "DEL", "CLR", "123"/"ABC", "OK", "Cancel"
const char* textkb_dbg_text();
lv_obj_t* textkb_dbg_eye();                     // a "szem" gomb (csak TK_MASK-nál)
const char* textkb_dbg_shown();                 // a beviteli sávban látszó szöveg

} // namespace ui
