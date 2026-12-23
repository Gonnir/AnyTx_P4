#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  AnyTx engine – hardware abstraction
//
//  In the RP2040 version the engine called the pico-SDK directly (gpio_set_inover, SerialPIO,
//  watchdog_hw, add_alarm_in_us ...). In the ESP32-P4 port these went behind a thin layer:
//    - hal_esp32.cpp     the real implementation (ESP-IDF UART, gptimer, task watchdog, RTC memory)
//    - sim/engine_hal_sim.cpp  host implementation for the simulator and the tests
//  The logic of the engine (mixer, CRSF, Engine, LinkServer, Companion) is the same code with both.
// ═══════════════════════════════════════════════════════════════════════════════
#include <stdint.h>
#include <stddef.h>
#include "config.h"          // JoyReport

// ── CRSF line towards the ELRS module ───────────────────────────────────────────────
// In half duplex (single-wire JR module) the TX pin is driven only while transmitting, then it becomes a high-impedance
// input with a weak pull-up/pull-down (the idle level depends on the polarity).
struct CrsfPort {
    virtual ~CrsfPort() {}
    // single_pin: transmission and reception on the same pin (PIN_CRSF_TX), PIN_CRSF_RX is not used.
    virtual void   begin(uint32_t baud, bool single_pin) = 0;
    virtual void   setInvert(bool tx_invert, bool rx_invert) = 0;
    virtual void   driveTx(bool drive, bool idle_low) = 0;   // drive=false: releases the line (idle_low: pull-down)
    virtual size_t write(const uint8_t* d, size_t n) = 0;
    virtual void   flush() = 0;                               // waits until the last bit has gone out too
    virtual int    available() = 0;
    virtual int    read() = 0;                                // -1 if there is no byte
};

// ── Auxiliary serial input (SBUS / CRSF aux / the pot-button packet of a second RP2040) ──
enum class AuxFormat : uint8_t { NONE = 0, SBUS_8E2_INV, UART_8N1, IOX_8N1 };   // IOX_8N1: the RP2040 I/O expander (it may have its own pin on the board: PIN_IOX_RX)
struct AuxPort {
    virtual ~AuxPort() {}
    virtual void begin(uint32_t baud, AuxFormat fmt) = 0;
    virtual void end() = 0;
    virtual int  available() = 0;
    virtual int  read() = 0;
};

CrsfPort& hal_crsf_port();
AuxPort&  hal_aux_port();
AuxPort&  hal_iox_port();      // the input of the RP2040 I/O expander; if it is the same as AUX, the two exclude each other

// ── PPM ──────────────────────────────────────────────────────────────────────────
// Both directions are timed by hardware: with edges in software (measured / switched from an interrupt) the other tasks made the channels
// jump by +-40 µs, that is +-8 %.
// Input: on every rising edge calls edge() with the time since the previous one (µs), from an interrupt.
void hal_ppm_in_begin(int pin, void (*edge)(uint32_t dt_us));
// Output: frame() gives one frame: lengths of alternating active / idle sections in µs (an even number, the last is the sync gap);
// 0 = be silent now. Called once per frame, from a task different from the engine's.
static const int PPM_FRAME_SEGS = 2 * 17;
void hal_ppm_out_begin(int pin, bool invert, int (*frame)(void* arg, uint32_t us[PPM_FRAME_SEGS]), void* arg);
void hal_ppm_out_end();

// ── USB joystick (OutputMode::USB_JOY): HID device on the high-speed USB-C port ─────────────
bool hal_joy_begin();                                   // once, at start-up (instead of the USB host)
void hal_joy_send(const JoyReport& r);                  // the latest state; sending is in its own task, does not block
bool hal_joy_mounted();                                 // the PC has recognised (enumerated) it and it is not suspended


// The BOOT button is pressed (where it makes sense on the board): the USB port then stays with the PC.
bool hal_boot_button();

// Short critical section (for data shared by the PPM interrupt and the engine; safe on both cores).
void hal_crit_enter();
void hal_crit_exit();
void hal_crit_enter_isr();
void hal_crit_exit_isr();
// Memory barrier for the seqlock between the cores (it was "dmb" on the RP2040).
#define HAL_DMB() __sync_synchronize()

// ── Panel I/O (the free pins of JP1): one pin = one button or one axis ───────────────
// func: 0 = off (input, without a pull), 1 = digital input (pull-up; pull_down: pull-down), 2 = analog (ADC)
void hal_pio_setup(int gpio, uint8_t func, bool pull_down);
int  hal_pio_read(int gpio, uint8_t func);                // digital: level 0/1, analog: 0..4095, error: -1
// ADS1115 on the I2C bus (its own background task measures the enabled channels in turn, 860 samples/s).
void    hal_ads_config(uint8_t chmask);                   // bit i = measure A(i); 0 = off
int     hal_ads_read(uint8_t ch);                         // latest measurement 0..32767; -1 = none (off / not found)
uint8_t hal_ads_addr();                                   // 0 = off, 1 = not found, 0x48..0x4B = at this address

// ── Other ───────────────────────────────────────────────────────────────────────
void     hal_led(uint8_t r, uint8_t g, uint8_t b);      // optional WS2812 (PIN_LED < 0: nothing)
void     hal_wdt_begin(uint32_t timeout_ms);              // watches the engine's task
void     hal_wdt_feed();
uint32_t hal_random32();
void     hal_reboot();                                    // immediate restart (deliberate)

// Reboot guard (see reboot_guard.h): survives a software / watchdog restart, but not a power cut.
struct HalBootInfo { bool crashed; };                      // the previous run ended with a crash (watchdog/panic)
HalBootInfo hal_boot_info();
uint32_t*   hal_noinit_words();                            // 4 32-bit words that survive a restart ([3] is free)

// ── File system: the engine's settings and profiles (LittleFS on the ESP32, a folder on the host) ──
// With an SD card we store there (/sdcard/anytx), otherwise on the internal flash's LittleFS partition.
const char* hal_fs_root();                                 // e.g. "/sdcard/anytx" - "/settings.bin" is appended to this
bool        hal_fs_mount();
void        hal_fs_set_sd(bool present);                   // to be called before starting the engine (main.cpp)
// Saving in the background: an SD write takes 50-90 ms, the engine loop (and with it the RC frames) cannot stop that long. It copies the data.
// 1: accepted, 0: the previous write is still running (try again later), -1: no background writing (the caller should write itself).
int         hal_fs_save_async(const char* rel, const char* tmp_rel, const void* data, size_t n);
void        hal_fs_save_wait();                            // waits for the background write in progress (before a direct write / restart)
// File operation from the engine loop: done by another task (core 0), and while it lasts the engine runs pump() (control, RC frames).
// From another task, or without a pump (start-up), it runs in place. Every operation in storage.h goes through this (fsRun).
void        hal_fs_run(void (*fn)(void*), void* arg);
void        hal_fs_set_pump(void (*pump)());               // to be called from the engine's task; nullptr: switches it off
bool        hal_fs_on_sd();                                // the settings are on the card
