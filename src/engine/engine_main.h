#pragma once
// A motor belépési pontjai (lásd engine_main.cpp). Az ESP32-n a motor saját taszkban fut (main.cpp),
// hoston a szimulátor lépteti.
struct LinkIO;
void engine_setup(LinkIO* ui_link);                   // egyszer
void engine_loop();                                   // folyamatosan (ESP32-n ~1 kHz)
bool engine_safe_mode();
const class IoxLink& engine_iox();                    // az RP2040 I/O-bővítő állapota (naplóhoz)
