#pragma once
#include <stdint.h>
struct LinkIO;
// The real AnyTx engine on the host, with a simulated ELRS module and USB gamepad (engine_hal_sim.cpp).
void sim_engine_begin(LinkIO* io, const char* fsdir, bool keep = false);   // deletes the fsdir folder (unless keep), then engine_setup()
void sim_engine_reboot(LinkIO* io);                      // restart with the saved settings
void sim_engine_step();                                 // to be called every 1 ms
void sim_pad_plug(bool on);
void sim_pad_axis(int i, int16_t v);
void sim_pad_buttons(uint16_t b);
void sim_elrs_present(bool on);
void sim_telem_enable(bool on);          // the simulated receiver / FC sends telemetry (battery, GPS, baro, attitude, FC mode)
void sim_telem_batt(uint16_t dv);        // the simulated battery voltage, 0.1 V
void sim_pio_set(int gpio, int v);
void sim_ads_set(int ch, int v);                         // measured value of ADS1115 A0..A3 (0..32767)
void sim_ads_present(bool on, uint8_t addr = 0x48);      // whether the ADS1115 answers on the bus
void sim_elrs_sync(uint32_t us);                         // the module requests an RC interval (CRSF 0x3A), µs
extern uint32_t sim_fs_ms, sim_fs_calls;                 // simulated duration of one file operation under the engine, and their count
extern bool sim_fs_wiggle; extern uint32_t sim_fs_live;     // sticks moving meanwhile; how many changed RC frames went out during a file operation
uint32_t sim_elrs_rc_gap();                              // the longest gap between two RC frames (ms) since the last query
extern uint32_t sim_async_saves;                         // how many saves ran in the background
void sim_iox_present(bool on);                           // whether the RP2040 I/O expander is on the serial input
void sim_iox_button(int gp, bool down);                  // GP2..GP15
void sim_iox_pot(int gp, int v);                         // GP26..GP29, 0..32760
void sim_joy_plug(bool pc);                              // USB joystick mode: plugged into / unplugged from the PC
bool sim_joy_started();
const struct JoyReport& sim_joy_report();
uint32_t sim_joy_reports();
uint32_t sim_elrs_rc_frames();
int  sim_reboots();
bool sim_usb_host();                                    // the USB port belongs to the controller (the host is running)
void sim_boot_button(bool down);
extern uint32_t sim_ms;
