#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  Guition JC4880P443C-I-W (ESP32-P4 + ESP32-C6, 4,3" 480x800 IPS, GT911) – lábkiosztás
//  Forrás: a gyártói kapcsolási rajz (JC4880P443_V1.0) és a gyártói Arduino-példák.
//  USB host / joystick: a P4 nagysebességű OTG-je = a "High speed USB" C-csatlakozó. A másik ("Full speed")
//  C-csatlakozó a USB-Serial/JTAG: feltöltés, napló és tápellátás.
// ═══════════════════════════════════════════════════════════════════════════════

// ─── LÁBAK (Guition JC4880P443, ESP32-P4) ─────────────────────────────────────
// Minden külső jel a 2x13-as JP1 tüskesoron van (a gyártói kapcsolási rajz szerint). A lábkiosztás
// egy helyen, itt van; build flaggel (-DPIN_CRSF_TX=...) felülírható.
//
//   JP1 bal oszlop: 3V3 3V3 GND IO52 IO51 IO50 IO49 IO35 IO34 IO32 IO28 SDA SCL
//   JP1 jobb oszlop: 5V  5V  GND IO33 IO31 IO30 IO29 GND  3V3  C6...(foglalt)
//   (IO35 BOOT-strapping láb, kerülendő; az SDA/SCL az érintés és a hangkodek I2C-buszán van.)
//
// A régi RP2040-es panel-UART (GP8/GP9) megszűnt: a kezelőfelület ugyanazon a chipen fut,
// a motor és a UI memórián belüli csövön beszél (hw/loopback_link.h).
#ifndef PIN_CRSF_TX
#define PIN_CRSF_TX     32    // UART1 TX → ELRS modul (félduplex/egy vezetékes módban ez a közös láb)
#endif
#ifndef PIN_CRSF_RX
#define PIN_CRSF_RX     33    // UART1 RX ← ELRS modul (kétvezetékes bekötésnél)
#endif
#ifndef PIN_AUX_RX
#define PIN_AUX_RX      31    // UART2 RX: SBUS (fordított) / CRSF aux / második RP2040 Pot-Btn csomagja
#endif
#ifndef PIN_IOX_RX
#define PIN_IOX_RX      PIN_AUX_RX   // az RP2040 I/O-bővítő (GP0) felől; közös az AUX-szal
#endif
#ifndef PIN_PPM_IN
#define PIN_PPM_IN      30    // PPM bemenet, felfutó él
#endif
#ifndef PIN_LED
#define PIN_LED         -1    // opcionális WS2812 státusz-LED (pl. 28); -1 = nincs
#endif

// A panel I/O 7 helye (AppConfig.pio[]): az első három digitális, a 4..7. analóg is (ADC). -1 = ezen a lapon nincs ilyen láb.
#define BOARD_PANEL_GPIO  { 28, 29, 34, 49, 50, 51, 52 }
#define BOARD_PANEL_TITLE "JP1 pins"
#define BOARD_PANEL_EITHER "IO49-52"        // ezek lehetnek gombok és potméterek is
#define BOARD_ADS_TITLE   "ADS1115 (I2C: JP1 SDA / SCL)"
#define BOARD_IOX_WIRE    "GP0 to IO31"     // az RP2040-bővítő jelvezetéke
#define BOARD_USB_SERIAL  "ANYTX-P4"        // a USB-joystick sorozatszáma
#define BOARD_USB_PORT    "the high-speed USB-C port"
#define BOARD_WIFI_NATIVE 0          // 1 = a Wi-Fi a lap saját chipjében van, teljesen leállítható
#define BOARD_USB_SHARED  0                 // a vezérlő / joystick portja külön van a feltöltés és a napló portjától
#define BOARD_IOX_UART0   0                 // a bővítő az AUX-UART-on jön
#define BOARD_LOG_UART0   0
#define BOARD_BOOT_PIN    -1                // a feltöltés a másik porton mindig megy, nem kell PC-módba kényszeríteni

// Kijelző: ST7701 MIPI-DSI, 2 adatsáv. A DSI PHY 2,5 V-ját a belső LDO 3-as csatornája adja.
#define PIN_LCD_RST        5
#define PIN_LCD_BL         23      // háttérvilágítás (MP3202 boost EN), PWM
#define LCD_DSI_LDO_CHAN   3
#define LCD_DSI_LDO_MV     2500
#define SCREEN_W 480               // álló tájolás, a panel natív iránya
#define SCREEN_H 800

// I2C busz: érintés (GT911, 0x5D/0x14), hangkodek (ES8311, 0x18), mikrofon-ADC (ES7210), Qwiic/JP1 SDA-SCL
#define PIN_I2C_SDA        7
#define PIN_I2C_SCL        8

// Hang: ES8311 kodek I2S-en, NS4150-es erősítő engedélyezővel (a hangszóró a lap 2 pólusú csatlakozójára)
#define PIN_I2S_MCLK      13
#define PIN_I2S_BCLK      12
#define PIN_I2S_LRCK      10
#define PIN_I2S_DOUT       9       // -> ES8311 DSDIN
#define PIN_PA_EN         11       // erősítő engedélyezés (HIGH = be)
#define ES8311_ADDR     0x18

// SD-kártya: SDMMC slot 0, 4 bites, natív (IOMUX) lábak; a kártya tápja a belső LDO 4-es csatornájáról
#define PIN_SD_CLK        43
#define PIN_SD_CMD        44
#define PIN_SD_D0         39
#define PIN_SD_D1         40
#define PIN_SD_D2         41
#define PIN_SD_D3         42
#define SD_LDO_CHAN        4

// ── Opcionális fizikai vezérlők: UP / DOWN / OK / BACK gombok és forgó enkóder (lásd ui/nav.h) ──
// Szabad lábak a JP1 tüskesoron: IO49, IO50, IO51, IO52, IO34, IO28 (az IO35 strapping láb, kerüld;
// az IO29..33 a motoré, lásd fent). Alapból mind KI (-1); build flaggel állítható,
// pl. -DPIN_ENC_A=49 -DPIN_ENC_B=50 -DPIN_ENC_SW=51. A gombok GND-re húznak (belső felhúzó be).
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

// ── Akkufeszültség ──
// A lap saját egycellás akkucsatlakozója osztón át (BAT+ - 68k - IO53 - 100k - GND) az IO53-ra jut (ADC2,
// a P4-en szabadon használható, mert a Wi-Fi a C6-on van). Alapból KI, mert akku nélkül a mérés értelmetlen
// riasztásokat adna: egy cellához -DPIN_VBAT_ADC=53 (az osztó alapértéke ehhez van beállítva), és
// Settings > Battery > cells = 1. Többcellás packhoz saját osztó kell egy szabad ADC-lábra (pl. IO49..52 ADC2).
#ifndef PIN_VBAT_ADC
#define PIN_VBAT_ADC  -1
#endif
#ifndef VBAT_R_TOP
#define VBAT_R_TOP    68000
#endif
#ifndef VBAT_R_BOT
#define VBAT_R_BOT    100000
#endif

// ── Memória ──
#define BOARD_LV_INTERNAL_RESERVE (110 * 1024)   // ennyi belső RAM marad szabadon az LVGL objektumai mellett
