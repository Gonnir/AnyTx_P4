#pragma once
#include <stdint.h>
struct LinkIO;
// A valódi AnyTx-motor hoston, szimulált ELRS-modullal és USB gamepaddal (engine_hal_sim.cpp).
void sim_engine_begin(LinkIO* io, const char* fsdir);   // a fsdir mappát törli, majd engine_setup()
void sim_engine_reboot(LinkIO* io);                      // újraindítás a mentett beállításokkal
void sim_engine_step();                                 // 1 ms-onként hívandó
void sim_pad_plug(bool on);
void sim_pad_axis(int i, int16_t v);
void sim_pad_buttons(uint16_t b);
void sim_elrs_present(bool on);
void sim_telem_enable(bool on);          // a szimulált vevő / FC telemetriát küld (akku, GPS, baro, helyzet, FC-mód)
void sim_telem_batt(uint16_t dv);        // a szimulált akkufeszültség, 0,1 V
void sim_pio_set(int gpio, int v);
void sim_ads_set(int ch, int v);                         // ADS1115 A0..A3 mért értéke (0..32767)
void sim_ads_present(bool on, uint8_t addr = 0x48);      // válaszol-e az ADS1115 a buszon
void sim_elrs_sync(uint32_t us);                         // a modul RC-ütemet kér (CRSF 0x3A), µs
extern uint32_t sim_fs_ms, sim_fs_calls;                 // egy fájlművelet szimulált ideje a motor alatt, és a darabszámuk
extern bool sim_fs_wiggle; extern uint32_t sim_fs_live;     // közben mozgó botok; hány megváltozott RC-keret ment ki fájlművelet alatt
uint32_t sim_elrs_rc_gap();                              // a leghosszabb szünet két RC-keret között (ms) a legutóbbi lekérdezés óta
extern uint32_t sim_async_saves;                         // hány mentés ment a háttérben
void sim_iox_present(bool on);                           // az RP2040 I/O-bővítő a soros bemeneten van-e
void sim_iox_button(int gp, bool down);                  // GP2..GP15
void sim_iox_pot(int gp, int v);                         // GP26..GP29, 0..32760
void sim_joy_plug(bool pc);                              // USB joystick mód: a PC-be dugva / kihúzva
bool sim_joy_started();
const struct JoyReport& sim_joy_report();
uint32_t sim_joy_reports();
uint32_t sim_elrs_rc_frames();
int  sim_reboots();
bool sim_usb_host();                                    // a USB-port a vezérlőé (fut a host)
void sim_boot_button(bool down);
extern uint32_t sim_ms;
