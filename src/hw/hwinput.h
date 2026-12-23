#pragma once
// Optional physical controls (UP/DOWN/OK/BACK buttons, rotary encoder): the pins are in hw/board_pins.h (-1 = not wired).
void hwinput_begin();      // to be called AFTER ui::init()
void hwinput_poll();       // in every round of loop()
bool hwinput_present();    // whether at least one control is configured
