#pragma once
// Opcionális fizikai vezérlők (UP/DOWN/OK/BACK gombok, forgó enkóder): a lábak a hw/board_pins.h-ban (-1 = nincs bekötve).
void hwinput_begin();      // a ui::init() UTÁN hívandó
void hwinput_poll();       // a loop() minden körében
bool hwinput_present();    // van-e legalább egy vezérlő beállítva
