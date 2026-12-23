#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  Menüváltási effektek ("glitch scan"): gyorsak és olcsók.
//
//  Az új oldal azonnal a helyén van; fölötte a RÉGI képernyő képe (a kijelző framebufferéből
//  másolva, nem újrarajzolva) egy neon pásztázó vonal mögött tűnik el. Képkockánként csak a
//  vonal által átsöpört sáv és néhány apró "glitch"-szelet rajzolódik újra, ezért a P4-en is
//  60 fps körül fut (nincs átlátszósági réteg, nincs teljes képernyős újrarajzolás).
//
//    FX_TAB  - fülváltás: vízszintes vonal fentről lefelé (190 ms)
//    FX_FWD  - belépés egy almenübe: függőleges vonal balról jobbra (170 ms)
//    FX_BACK - kilépés (vissza): függőleges vonal jobbról balra (170 ms)
//
//  Közben az oldal címe "dekódolódik" (véletlen jelekből áll össze), a fül-jelző átcsúszik.
// ═══════════════════════════════════════════════════════════════════════════════
#include <lvgl.h>
#include <stdint.h>

namespace ui {

enum FxKind : uint8_t { FX_TAB = 0, FX_FWD, FX_BACK };

// A kijelző aktuális képének sorai (y1..y2, teljes 480 px szélesség, RGB565) a dst azonos helyére.
// false = nem elérhető (ilyenkor nincs effekt, csak az azonnali váltás).
typedef bool (*FxGrabFn)(uint16_t* dst, int y1, int y2);
void fx_set_grabber(FxGrabFn fn);

void fx_hold(bool hold);              // indulás közben nincs effekt (a beállítás megmarad)
void fx_enable(bool on);                 // a Display > Menu animations kapcsoló
bool fx_enabled();
void fx_reveal(lv_obj_t* shown, FxKind k);   // közvetlenül azután hívandó, hogy a régi elrejtve, az új látható
bool fx_busy();
void fx_finish();                        // a futó effekt azonnali befejezése

// Cím beállítása: ha épp most indult (vagy indul) egy váltás, a szöveg pár képkocka alatt
// "dekódolódik"; egyébként azonnal (mint a set_text_if_changed).
void fx_title(lv_obj_t* lbl, const char* upcased);
// A fül-jelző átcsúszása a régi fül helyéről (ind: az új fül jelzője, dx: régi x - új x, px)
void fx_slide_indicator(lv_obj_t* ind, int dx);
// Rövid neon-villanás egy ikonon / feliraton (a fülváltásnál az új fül ikonja)
void fx_flicker(lv_obj_t* o, uint32_t final_color);

int      fx_dbg_scan();                  // a vonal helye (x vagy y), -1 = nincs effekt (teszt)
uint32_t fx_dbg_frames();                // ennyi effekt-képkocka (animációs lépés) volt eddig (teszt)

} // namespace ui
