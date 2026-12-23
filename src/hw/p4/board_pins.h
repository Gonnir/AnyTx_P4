#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  Guition JC4880P443C-I-W (ESP32-P4 + ESP32-C6, 4.3" 480x800 IPS, GT911) – pinout
//  Source: the manufacturer's schematic (JC4880P443_V1.0) and Arduino examples.
//  USB host / joystick: the P4's high-speed OTG = the "High speed USB" C connector. The other ("Full speed")
//  C connector is the USB-Serial/JTAG: upload, log and power supply.
// ═══════════════════════════════════════════════════════════════════════════════

// ─── PINS (Guition JC4880P443, ESP32-P4) ─────────────────────────────────────
// Every external signal is on the 2x13 JP1 header (according to the manufacturer's schematic). The pinout
// is in one place, here; it can be overridden with a build flag (-DPIN_CRSF_TX=...).
//
//   JP1 left column: 3V3 3V3 GND IO52 IO51 IO50 IO49 IO35 IO34 IO32 IO28 SDA SCL
//   JP1 right column: 5V  5V  GND IO33 IO31 IO30 IO29 GND  3V3  C6...(taken)
//   (IO35 is the BOOT strapping pin, to be avoided; SDA/SCL is on the I2C bus of the touch and the audio codec.)
//
// The old RP2040 panel UART (GP8/GP9) is gone: the user interface runs on the same chip,
// the engine and the UI talk over an in-memory pipe (hw/loopback_link.h).
#ifndef PIN_CRSF_TX
#define PIN_CRSF_TX     32    // UART1 TX → ELRS module (in half duplex/single-wire mode this is the shared pin)
#endif
#ifndef PIN_CRSF_RX
#define PIN_CRSF_RX     33    // UART1 RX ← ELRS module (with two-wire wiring)
#endif
#ifndef PIN_AUX_RX
#define PIN_AUX_RX      31    // UART2 RX: SBUS (inverted) / CRSF aux / the Pot-Btn packet of a second RP2040
#endif
#ifndef PIN_IOX_RX
#define PIN_IOX_RX      PIN_AUX_RX   // from the RP2040 I/O expander (GP0); shared with AUX
#endif
#ifndef PIN_PPM_IN
#define PIN_PPM_IN      30    // PPM input, rising edge
#endif
#ifndef PIN_LED
#define PIN_LED         -1    // optional WS2812 status LED (e.g. 28); -1 = none
#endif

// The 7 slots of the panel I/O (AppConfig.pio[]): the first three are digital, 4..7 analog too (ADC). -1 = no such pin on this board.
#define BOARD_PANEL_GPIO  { 28, 29, 34, 49, 50, 51, 52 }
#define BOARD_PANEL_TITLE "JP1 pins"
#define BOARD_PANEL_EITHER "IO49-52"        // these can be buttons and potentiometers alike
#define BOARD_ADS_TITLE   "ADS1115 (I2C: JP1 SDA / SCL)"
#define BOARD_IOX_WIRE    "GP0 to IO31"     // signal wire of the RP2040 expander
#define BOARD_USB_SERIAL  "ANYTX-P4"        // serial number of the USB joystick
#define BOARD_USB_PORT    "the high-speed USB-C port"
#define BOARD_WIFI_NATIVE 0          // 1 = Wi-Fi is in the board's own chip, can be stopped completely
#define BOARD_USB_SHARED  0                 // the port of the controller / joystick is separate from the port of upload and log
#define BOARD_IOX_UART0   0                 // the expander comes in on the AUX UART
#define BOARD_LOG_UART0   0
#define BOARD_BOOT_PIN    -1                // uploading always works on the other port, no need to force PC mode

// Display: ST7701 MIPI-DSI, 2 data lanes. The 2.5 V of the DSI PHY comes from channel 3 of the internal LDO.
#define PIN_LCD_RST        5
#define PIN_LCD_BL         23      // backlight (MP3202 boost EN), PWM
#define LCD_DSI_LDO_CHAN   3
#define LCD_DSI_LDO_MV     2500
#define SCREEN_W 480               // portrait orientation, the panel's native direction
#define SCREEN_H 800

// I2C bus: touch (GT911, 0x5D/0x14), audio codec (ES8311, 0x18), microphone ADC (ES7210), Qwiic/JP1 SDA-SCL
#define PIN_I2C_SDA        7
#define PIN_I2C_SCL        8

// Sound: ES8311 codec on I2S, with the enable of the NS4150 amplifier (the speaker goes to the board's 2-pin connector)
#define PIN_I2S_MCLK      13
#define PIN_I2S_BCLK      12
#define PIN_I2S_LRCK      10
#define PIN_I2S_DOUT       9       // -> ES8311 DSDIN
#define PIN_PA_EN         11       // amplifier enable (HIGH = on)
#define ES8311_ADDR     0x18

// SD card: SDMMC slot 0, 4-bit, native (IOMUX) pins; the card is powered from channel 4 of the internal LDO
#define PIN_SD_CLK        43
#define PIN_SD_CMD        44
#define PIN_SD_D0         39
#define PIN_SD_D1         40
#define PIN_SD_D2         41
#define PIN_SD_D3         42
#define SD_LDO_CHAN        4

// ── Optional physical controls: UP / DOWN / OK / BACK buttons and a rotary encoder (see ui/nav.h) ──
// Free pins on the JP1 header: IO49, IO50, IO51, IO52, IO34, IO28 (IO35 is a strapping pin, avoid it;
// IO29..33 belong to the engine, see above). All OFF (-1) by default; can be set with a build flag,
// e.g. -DPIN_ENC_A=49 -DPIN_ENC_B=50 -DPIN_ENC_SW=51. The buttons pull to GND (internal pull-up on).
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
#define PIN_ENC_A     -1
#endif
#ifndef PIN_ENC_B
#define PIN_ENC_B     -1
#endif
#ifndef PIN_ENC_SW
#define PIN_ENC_SW    -1
#endif
#ifndef ENC_STEPS
#define ENC_STEPS     4
#endif
#ifndef ENC_REVERSE
#define ENC_REVERSE   0
#endif

// ── Battery voltage ──
// The board's own single-cell battery connector reaches IO53 (ADC2) through a divider (BAT+ - 68k - IO53 - 100k - GND);
// it can be used freely on the P4 because Wi-Fi is on the C6. OFF by default, because without a battery the measurement would give
// meaningless alarms: for one cell -DPIN_VBAT_ADC=53 (the divider's default is set for this) and
// Settings > Battery > cells = 1. A multi-cell pack needs its own divider to a free ADC pin (e.g. IO49..52 ADC2).
#ifndef PIN_VBAT_ADC
#define PIN_VBAT_ADC  -1
#endif
#ifndef VBAT_R_TOP
#define VBAT_R_TOP    68000
#endif
#ifndef VBAT_R_BOT
#define VBAT_R_BOT    100000
#endif

// ── Memory ──
#define BOARD_LV_INTERNAL_RESERVE (110 * 1024)   // this much internal RAM stays free next to the LVGL objects
