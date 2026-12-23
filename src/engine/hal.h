#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  AnyTx motor – hardver-absztrakció
//
//  Az RP2040-es változatban a motor közvetlenül a pico-SDK-t hívta (gpio_set_inover, SerialPIO,
//  watchdog_hw, add_alarm_in_us ...). Az ESP32-P4-es portban ezek mögé egy vékony réteg került:
//    - hal_esp32.cpp     a valódi megvalósítás (ESP-IDF UART, gptimer, task watchdog, RTC-memória)
//    - sim/engine_hal_sim.cpp  hoston futó megvalósítás a szimulátorhoz és a tesztekhez
//  A motor logikája (keverő, CRSF, Engine, LinkServer, Companion) mindkettővel ugyanaz a kód.
// ═══════════════════════════════════════════════════════════════════════════════
#include <stdint.h>
#include <stddef.h>
#include "config.h"          // JoyReport

// ── CRSF vonal az ELRS modul felé ───────────────────────────────────────────────
// Félduplex (egy vezetékes JR modul) esetén a TX lábat csak adás idejére hajtjuk, utána nagyimpedanciás
// bemenet lesz gyenge felhúzással/lehúzással (a nyugalmi szint a polaritástól függ).
struct CrsfPort {
    virtual ~CrsfPort() {}
    // single_pin: adás és vétel ugyanazon a lábon (PIN_CRSF_TX), a PIN_CRSF_RX nincs használva.
    virtual void   begin(uint32_t baud, bool single_pin) = 0;
    virtual void   setInvert(bool tx_invert, bool rx_invert) = 0;
    virtual void   driveTx(bool drive, bool idle_low) = 0;   // drive=false: elengedi a vonalat (idle_low: lehúzás)
    virtual size_t write(const uint8_t* d, size_t n) = 0;
    virtual void   flush() = 0;                               // megvárja, amíg az utolsó bit is kiment
    virtual int    available() = 0;
    virtual int    read() = 0;                                // -1, ha nincs bájt
};

// ── Kiegészítő soros bemenet (SBUS / CRSF aux / második RP2040 pot-gomb csomagja) ──
enum class AuxFormat : uint8_t { NONE = 0, SBUS_8E2_INV, UART_8N1, IOX_8N1 };   // IOX_8N1: az RP2040 I/O-bővítő (a lapon külön lába lehet: PIN_IOX_RX)
struct AuxPort {
    virtual ~AuxPort() {}
    virtual void begin(uint32_t baud, AuxFormat fmt) = 0;
    virtual void end() = 0;
    virtual int  available() = 0;
    virtual int  read() = 0;
};

CrsfPort& hal_crsf_port();
AuxPort&  hal_aux_port();
AuxPort&  hal_iox_port();      // az RP2040 I/O-bővítő bemenete; ha ugyanaz, mint az AUX, a kettő kizárja egymást

// ── PPM ──────────────────────────────────────────────────────────────────────────
// Mindkét irányt hardver időzíti: szoftveres (megszakításból mért / kapcsolt) éleknél a többi feladat +-40 µs-ot, azaz +-8 %-ot
// ugráltatott a csatornákon.
// Bemenet: minden felfutó élnél az előző óta eltelt idővel (µs) hívja az edge()-et, megszakításból.
void hal_ppm_in_begin(int pin, void (*edge)(uint32_t dt_us));
// Kimenet: a frame() egy keretet ad: felváltva aktív / nyugalmi szakaszok hossza µs-ban (páros számú, az utolsó a szinkronszünet);
// 0 = most csend legyen. Keretenként hívódik, a motorétól különböző taszkból.
static const int PPM_FRAME_SEGS = 2 * 17;
void hal_ppm_out_begin(int pin, bool invert, int (*frame)(void* arg, uint32_t us[PPM_FRAME_SEGS]), void* arg);
void hal_ppm_out_end();

// ── USB joystick (OutputMode::USB_JOY): HID-eszköz a nagysebességű USB-C porton ─────────────
bool hal_joy_begin();                                   // egyszer, induláskor (a USB host helyett)
void hal_joy_send(const JoyReport& r);                  // a legutóbbi állapot; a küldés saját taszkban, nem blokkol
bool hal_joy_mounted();                                 // a PC felismerte (enumerálta) és nincs felfüggesztve


// A BOOT gomb nyomva van (ahol a lapon értelme van): a USB-port ekkor a PC-é marad.
bool hal_boot_button();

// Rövid kritikus szakasz (a PPM-megszakítás és a motor közös adataihoz; mindkét magon biztonságos).
void hal_crit_enter();
void hal_crit_exit();
void hal_crit_enter_isr();
void hal_crit_exit_isr();
// Memóriakorlát a magok közötti seqlock-hoz (RP2040-en "dmb" volt).
#define HAL_DMB() __sync_synchronize()

// ── Panel I/O (a JP1 szabad lábai): egy láb = egy gomb vagy egy tengely ───────────────
// func: 0 = kikapcsolva (bemenet, húzás nélkül), 1 = digitális bemenet (felhúzó; pull_down: lehúzó), 2 = analóg (ADC)
void hal_pio_setup(int gpio, uint8_t func, bool pull_down);
int  hal_pio_read(int gpio, uint8_t func);                // digitális: 0/1 szint, analóg: 0..4095, hiba: -1
// ADS1115 az I2C-buszon (saját háttértaszk méri a bekapcsolt csatornákat sorban, 860 minta/s).
void    hal_ads_config(uint8_t chmask);                   // bit i = A(i) mérése; 0 = ki
int     hal_ads_read(uint8_t ch);                         // legutóbbi mérés 0..32767; -1 = nincs (ki / nem található)
uint8_t hal_ads_addr();                                   // 0 = ki, 1 = nem található, 0x48..0x4B = ezen a címen

// ── Egyéb ───────────────────────────────────────────────────────────────────────
void     hal_led(uint8_t r, uint8_t g, uint8_t b);      // opcionális WS2812 (PIN_LED < 0: semmi)
void     hal_wdt_begin(uint32_t timeout_ms);              // a motor taszkját figyeli
void     hal_wdt_feed();
uint32_t hal_random32();
void     hal_reboot();                                    // azonnali újraindítás (szándékos)

// Újraindítás-őr (lásd reboot_guard.h): túléli a szoftveres / watchdog-újraindítást, a tápelvételt nem.
struct HalBootInfo { bool crashed; };                      // az előző futás összeomlással (watchdog/panic) ért véget
HalBootInfo hal_boot_info();
uint32_t*   hal_noinit_words();                            // 4 db 32 bites, újraindítást túlélő szó ([3] szabad)

// ── Fájlrendszer: a motor beállításai és profiljai (ESP32-n LittleFS, hoston egy mappa) ──
// Ha van SD-kártya, ott tároljuk (/sdcard/anytx), különben a belső flash LittleFS-partícióján.
const char* hal_fs_root();                                 // pl. "/sdcard/anytx" - ehhez fűzzük a "/settings.bin"-t
bool        hal_fs_mount();
void        hal_fs_set_sd(bool present);                   // a motor indítása előtt hívandó (main.cpp)
// Mentés a háttérben: egy SD-írás 50-90 ms, ennyire a motor köre (és vele az RC-keretek) nem állhat meg. Az adatot lemásolja.
// 1: átvette, 0: az előző írás még tart (később újra), -1: nincs háttérírás (a hívó maga írjon).
int         hal_fs_save_async(const char* rel, const char* tmp_rel, const void* data, size_t n);
void        hal_fs_save_wait();                            // megvárja a folyamatban lévő háttérírást (közvetlen írás / újraindítás előtt)
// Fájlművelet a motor köréből: egy másik taszk (core 0) végzi, és amíg tart, a motor a pump()-ot futtatja (vezérlés, RC-keretek).
// Más taszkból, vagy pump nélkül (indulás), helyben fut. A storage.h minden művelete ezen megy át (fsRun).
void        hal_fs_run(void (*fn)(void*), void* arg);
void        hal_fs_set_pump(void (*pump)());               // a motor taszkjából hívandó; nullptr: kikapcsol
bool        hal_fs_on_sd();                                // a beállítások a kártyán vannak
