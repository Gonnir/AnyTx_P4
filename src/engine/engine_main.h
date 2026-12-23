#pragma once
// A motor belépési pontjai (lásd engine_main.cpp). Az ESP32-n a motor saját taszkban fut (main.cpp),
// hoston a szimulátor lépteti.
struct LinkIO;
void engine_setup(LinkIO* ui_link);                   // egyszer
void engine_loop();                                   // folyamatosan (ESP32-n ~1 kHz)
bool engine_safe_mode();
#include <stdint.h>
// Futásmérés 2 mp-es ablakokban (naplóhoz): a motorciklus kezdetei közti idő, és a CRSF-keretek üteme
struct EngineTiming { uint32_t loops = 0, gap_max = 0, busy_max = 0, busy_sum = 0, rc = 0, rc_min = 0, rc_avg = 0, rc_max = 0, sent = 0, echo_ok = 0, rx_frames = 0, rx_bad = 0; uint32_t in_frames = 0, in_bad = 0; const char* in_mode = nullptr; bool crsf = false, module = false; };
EngineTiming engine_timing();
uint8_t engine_companion_lines();                     // hány sort írt a Companion a legutóbbi körben (teszt)
const class IoxLink& engine_iox();                    // az RP2040 I/O-bővítő állapota (naplóhoz)
