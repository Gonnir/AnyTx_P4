#pragma once
// Entry points of the engine (see engine_main.cpp). On the ESP32 the engine runs in its own task (main.cpp),
// on the host the simulator steps it.
struct LinkIO;
void engine_setup(LinkIO* ui_link);                   // once
void engine_loop();                                   // continuously (~1 kHz on the ESP32)
bool engine_safe_mode();
#include <stdint.h>
// Run-time measurement in 2 s windows (for the log): the time between the starts of the engine loops, and the interval of the CRSF frames
struct EngineTiming { uint32_t loops = 0, gap_max = 0, busy_max = 0, busy_sum = 0, rc = 0, rc_min = 0, rc_avg = 0, rc_max = 0, sent = 0, echo_ok = 0, rx_frames = 0, rx_bad = 0; uint32_t in_frames = 0, in_bad = 0; const char* in_mode = nullptr; bool crsf = false, module = false; };
EngineTiming engine_timing();
uint8_t engine_companion_lines();                     // how many lines the Companion wrote in the last loop (test)
const class IoxLink& engine_iox();                    // state of the RP2040 I/O expander (for the log)
