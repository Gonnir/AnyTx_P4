#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  Guition JC3248W535 (ESP32-S3, 3.5" 320x480 IPS, AXS15231B, 16 MB flash, 8 MB PSRAM) – pinout
//  Source: the board's factory schematic (JC3248W535 V1.0) and the proven settings of the two-chip AnyTx_S3.
//  The engine's pins (CRSF, RP2040 link, AUX, panel I/O) are planned: to be checked on hardware at the first wiring.
//
//  Connectors:
//    P2 (1.25 mm, 8 pins): IO5, IO6, IO7, IO15, IO16, IO46, IO9, IO14 (in this order)
//    P3 and P4 (4 pins, same wiring): GND, 3.3 V, IO17, IO18
//    F1 (1.25 mm, 4 pins): VIN (at most ~5.5 V), TXD (IO43), RXD (IO44), GND  – the serial log (UART0)
//  IO5 is the board's own battery voltage divider; IO46 is a strapping pin, to be avoided.
// ═══════════════════════════════════════════════════════════════════════════════

// ── Pins of the engine ──
#ifndef PIN_CRSF_TX
#define PIN_CRSF_TX     17    // UART1 TX → ELRS module (in half duplex / one-pin mode this is the shared pin; it is the PPM output too)
#endif
#ifndef PIN_CRSF_RX
#define PIN_CRSF_RX     18    // UART1 RX ← ELRS module (with two-wire wiring)
#endif
#ifndef PIN_AUX_RX
#define PIN_AUX_RX      14    // UART2 RX: SBUS (inverted) / CRSF aux
#endif
#ifndef PIN_PPM_IN
#define PIN_PPM_IN      14    // PPM input: shared with AUX (the input mode decides which is alive)
#endif
#define PIN_IOX_RX      44    // from the RP2040 I/O expander (GP0): the RXD pin of connector F1, the free receiver of the log's UART0
#ifndef PIN_LED
#define PIN_LED         -1    // no status LED
#endif
// The 7 slots of the panel I/O (AppConfig.pio[]): the first three are digital, 4..7 analog too (ADC1 here). -1 = no such pin on
// this board. The number and order of the slots is the same as on the P4, so the settings files are interchangeable.
#define BOARD_PANEL_GPIO  { -1, -1, -1, 6, 7, 9, -1 }
#define BOARD_PANEL_TITLE "Board pins"
#define BOARD_PANEL_EITHER "IO6, IO7, IO9"  // these can be buttons and potentiometers alike
#define BOARD_ADS_TITLE   "ADS1115 (I2C: SDA IO4 / SCL IO8)"
#define BOARD_IOX_WIRE    "GP0 to RXD (F1)"    // signal wire of the RP2040 expander
#define BOARD_USB_SERIAL  "ANYTX-S3"        // serial number of the USB joystick
#define BOARD_USB_PORT    "the USB-C port"
#define BOARD_WIFI_NATIVE 1          // 1 = Wi-Fi is in the board's own chip, can be stopped completely
#define BOARD_USB_SHARED  1                 // a single USB-C: controller OR PC (log, upload, joystick)
#define BOARD_IOX_UART0   1                 // the expander comes in on the receiver of the log's UART0: not shared with AUX
#define BOARD_LOG_UART0   1                 // the log goes to UART0 too (connector F1: IO43 TX, IO44 RX)
#define BOARD_BOOT_PIN    0                 // BOOT button: pressed right after power-on the port stays with the PC

// ── Display: AXS15231B, QSPI ──
#define PIN_LCD_CS    45     // strapping pin; this is fine when the QSPI bus is used
#define PIN_LCD_SCK   47
#define PIN_LCD_D0    21
#define PIN_LCD_D1    48
#define PIN_LCD_D2    40
#define PIN_LCD_D3    39
#define PIN_LCD_BL    1      // HIGH = backlight, PWM
#ifndef LCD_QSPI_HZ
#define LCD_QSPI_HZ   60000000   // the picture fell apart at 80 MHz (tested), 60 MHz is stable; if it is still faulty, 40000000
#endif
#define SCREEN_W 480         // landscape orientation (the panel is natively 320x480 portrait)
#define SCREEN_H 320

// ── I2C bus: the touch integrated in the AXS15231B (and an optional ADS1115) ──
#define PIN_I2C_SDA    4
#define PIN_I2C_SCL    8
#define TOUCH_I2C_ADDR 0x3B

// ── SD card: SPI (the display is on SPI2, the SD card gets SPI3) ──
#define PIN_SD_CS     10
#define PIN_SD_MOSI   11
#define PIN_SD_SCK    12
#define PIN_SD_MISO   13

// ── Sound: I2S to the speaker amplifier on the board (without a codec, no MCLK either) ──
#define PIN_I2S_MCLK  -1
#define PIN_I2S_BCLK  42
#define PIN_I2S_LRCK  2
#define PIN_I2S_DOUT  41

// ── Optional physical controls: UP / DOWN / OK / BACK buttons and a rotary encoder (see ui/nav.h) ──
// All OFF by default (-1). Set the pins here or in build_flags in platformio.ini (e.g. -DPIN_ENC_A=7 -DPIN_ENC_B=9).
// The buttons and the encoder pull to GND (the internal pull-up resistor is on).
#ifndef PIN_BTN_UP
#define PIN_BTN_UP    -1
#endif
#ifndef PIN_BTN_DOWN
#define PIN_BTN_DOWN  -1
#endif
#ifndef PIN_BTN_OK
#define PIN_BTN_OK    -1
#endif
#ifndef PIN_BTN_BACK
#define PIN_BTN_BACK  -1
#endif
#ifndef PIN_ENC_A
#define PIN_ENC_A     -1     // encoder A (CLK)
#endif
#ifndef PIN_ENC_B
#define PIN_ENC_B     -1     // encoder B (DT)
#endif
#ifndef PIN_ENC_SW
#define PIN_ENC_SW    -1     // encoder push button: the same as OK (can be used beside the OK button too)
#endif
#ifndef ENC_STEPS
#define ENC_STEPS     4      // transitions/detent: 4 = full step (most KY-040/EC11), 2 = half step
#endif
#ifndef ENC_REVERSE
#define ENC_REVERSE   0      // 1: opposite direction of rotation
#endif

// ── Optional battery voltage measurement (see README): the pack voltage has to be led through a resistor divider to an ADC1 pin ──
// ADC1: GPIO 1..10 (ADC2 cannot be used while Wi-Fi is on). Recommended for a 2-cell pack: -DPIN_VBAT_ADC=6 (pin 2 of connector P2).
// The divider: pack(+) -- VBAT_R_TOP -- ADC pin -- VBAT_R_BOT -- GND, and 100 nF between the ADC pin and GND.
// 100k / 47k: 8.4 V (2 cells) -> 2.69 V on the ADC (the limit is ~3.1 V); 3 cells (12.6 V) need 220k / 47k.
// For a single-cell battery (the board's own JST battery connector) there is already a divider to IO5 on the board: -DPIN_VBAT_ADC=5 -DVBAT_R_TOP=33000 -DVBAT_R_BOT=100000,
// and Settings > Battery > cells = 1. (At 4.2 V this is 3.16 V on the ADC, slightly at the edge of the measuring range: it may saturate above 4.1 V.)
#ifndef PIN_VBAT_ADC
#define PIN_VBAT_ADC  -1
#endif
#ifndef VBAT_R_TOP
#define VBAT_R_TOP    100000   // ohm
#endif
#ifndef VBAT_R_BOT
#define VBAT_R_BOT    47000    // ohm
#endif

// ── Memory ──
#define BOARD_LV_INTERNAL_RESERVE (1024 * 1024)   // all LVGL objects into PSRAM: internal RAM belongs to Wi-Fi and the USB host
