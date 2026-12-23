#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  Guition JC3248W535 (ESP32-S3, 3,5" 320x480 IPS, AXS15231B, 16 MB flash, 8 MB PSRAM) – lábkiosztás
//  Forrás: a lap gyári kapcsolási rajza (JC3248W535 V1.0) és a kétchipes AnyTx_S3 kipróbált beállításai.
//  A motor lábai (CRSF, RP2040-link, AUX, panel I/O) tervezettek: az első bekötéskor vason ellenőrizendők.
//
//  Csatlakozók:
//    P2 (1,25 mm, 8 pólus): IO5, IO6, IO7, IO15, IO16, IO46, IO9, IO14 (ebben a sorrendben)
//    P3 és P4 (4 pólus, azonos bekötés): GND, 3,3 V, IO17, IO18
//    F1 (1,25 mm, 4 pólus): VIN (legfeljebb ~5,5 V), TXD (IO43), RXD (IO44), GND  – a soros napló (UART0)
//  Az IO5 a lap saját akkufeszültség-osztója; az IO46 strapping láb, kerülendő.
// ═══════════════════════════════════════════════════════════════════════════════

// ── A motor lábai ──
#ifndef PIN_CRSF_TX
#define PIN_CRSF_TX     17    // UART1 TX → ELRS modul (félduplex / egylábas módban ez a közös láb; a PPM kimenet is ez)
#endif
#ifndef PIN_CRSF_RX
#define PIN_CRSF_RX     18    // UART1 RX ← ELRS modul (kétvezetékes bekötésnél)
#endif
#ifndef PIN_AUX_RX
#define PIN_AUX_RX      14    // UART2 RX: SBUS (fordított) / CRSF aux
#endif
#ifndef PIN_PPM_IN
#define PIN_PPM_IN      14    // PPM bemenet: közös az AUX-szal (a bemeneti mód dönti el, melyik él)
#endif
#define PIN_IOX_RX      44    // az RP2040 I/O-bővítő (GP0) felől: az F1 csatlakozó RXD lába, a napló UART0-jának szabad vevője
#ifndef PIN_LED
#define PIN_LED         -1    // nincs státusz-LED
#endif
// A panel I/O 7 helye (AppConfig.pio[]): az első három digitális, a 4..7. analóg is (itt ADC1). -1 = ezen a lapon nincs
// ilyen láb. A helyek száma és sorrendje azonos a P4-ével, így a beállításfájlok csereszabatosak.
#define BOARD_PANEL_GPIO  { -1, -1, -1, 6, 7, 9, -1 }
#define BOARD_PANEL_TITLE "Board pins"
#define BOARD_PANEL_EITHER "IO6, IO7, IO9"  // ezek lehetnek gombok és potméterek is
#define BOARD_ADS_TITLE   "ADS1115 (I2C: SDA IO4 / SCL IO8)"
#define BOARD_IOX_WIRE    "GP0 to RXD (F1)"    // az RP2040-bővítő jelvezetéke
#define BOARD_USB_SERIAL  "ANYTX-S3"        // a USB-joystick sorozatszáma
#define BOARD_USB_PORT    "the USB-C port"
#define BOARD_WIFI_NATIVE 1          // 1 = a Wi-Fi a lap saját chipjében van, teljesen leállítható
#define BOARD_USB_SHARED  1                 // egyetlen USB-C: vezérlő VAGY PC (napló, feltöltés, joystick)
#define BOARD_IOX_UART0   1                 // a bővítő a napló UART0-jának vevőjén jön: nem osztozik az AUX-szal
#define BOARD_LOG_UART0   1                 // a napló az UART0-n is megy (F1 csatlakozó: IO43 TX, IO44 RX)
#define BOARD_BOOT_PIN    0                 // BOOT gomb: közvetlenül bekapcsolás után nyomva a port a PC-é marad

// ── Kijelző: AXS15231B, QSPI ──
#define PIN_LCD_CS    45     // strapping láb; a QSPI-busz használatakor ez rendben van
#define PIN_LCD_SCK   47
#define PIN_LCD_D0    21
#define PIN_LCD_D1    48
#define PIN_LCD_D2    40
#define PIN_LCD_D3    39
#define PIN_LCD_BL    1      // HIGH = háttérvilágítás, PWM
#ifndef LCD_QSPI_HZ
#define LCD_QSPI_HZ   60000000   // 80 MHz-en szétesett a kép (tesztelve), 60 MHz stabil; ha mégis hibás, 40000000
#endif
#define SCREEN_W 480         // fekvő tájolás (a panel natívan 320x480 álló)
#define SCREEN_H 320

// ── I2C busz: az AXS15231B-be integrált érintés (és egy esetleges ADS1115) ──
#define PIN_I2C_SDA    4
#define PIN_I2C_SCL    8
#define TOUCH_I2C_ADDR 0x3B

// ── SD-kártya: SPI (a kijelző az SPI2-n van, az SD az SPI3-at kapja) ──
#define PIN_SD_CS     10
#define PIN_SD_MOSI   11
#define PIN_SD_SCK    12
#define PIN_SD_MISO   13

// ── Hang: I2S a lapon lévő hangszóró-erősítő felé (kodek nélkül, MCLK sincs) ──
#define PIN_I2S_MCLK  -1
#define PIN_I2S_BCLK  42
#define PIN_I2S_LRCK  2
#define PIN_I2S_DOUT  41

// ── Opcionális fizikai vezérlők: UP / DOWN / OK / BACK gombok és forgó enkóder (lásd ui/nav.h) ──
// Alapból mind KI van (-1). Állítsd be a lábakat itt, vagy platformio.ini build_flags-ben (pl. -DPIN_ENC_A=7 -DPIN_ENC_B=9).
// A gombok és az enkóder GND-re húznak (belső felhúzó ellenállás be van kapcsolva).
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
#define PIN_ENC_A     -1     // enkóder A (CLK)
#endif
#ifndef PIN_ENC_B
#define PIN_ENC_B     -1     // enkóder B (DT)
#endif
#ifndef PIN_ENC_SW
#define PIN_ENC_SW    -1     // enkóder nyomógomb: ugyanaz, mint az OK (az OK gomb mellett is használható)
#endif
#ifndef ENC_STEPS
#define ENC_STEPS     4      // jelváltás/kattanás: 4 = teljes lépéses (a legtöbb KY-040/EC11), 2 = félléptékű
#endif
#ifndef ENC_REVERSE
#define ENC_REVERSE   0      // 1: ellenkező forgásirány
#endif

// ── Opcionális akkufeszültség-mérés (lásd README): a pack feszültségét ellenállásosztón át egy ADC1-es lábra kell vezetni ──
// ADC1: GPIO 1..10 (az ADC2 nem használható, amíg a Wi-Fi megy). 2 cellás packhoz javasolt: -DPIN_VBAT_ADC=6 (P2 csatlakozó 2. pólusa).
// Az osztó: pack(+) -- VBAT_R_TOP -- ADC láb -- VBAT_R_BOT -- GND, és 100 nF az ADC láb és a GND között.
// 100k / 47k: 8,4 V (2 cella) -> 2,69 V az ADC-n (a határ ~3,1 V); 3 cellához (12,6 V) 220k / 47k kell.
// Egy cellás akkuhoz (a lap saját JST akku-csatlakozója) a lapon már van osztó az IO5-re: -DPIN_VBAT_ADC=5 -DVBAT_R_TOP=33000 -DVBAT_R_BOT=100000,
// és Settings > Battery > cells = 1. (4,2 V-nál ez 3,16 V az ADC-n, kicsit a mérési tartomány szélén: 4,1 V fölött telítésbe mehet.)
#ifndef PIN_VBAT_ADC
#define PIN_VBAT_ADC  -1
#endif
#ifndef VBAT_R_TOP
#define VBAT_R_TOP    100000   // ohm
#endif
#ifndef VBAT_R_BOT
#define VBAT_R_BOT    47000    // ohm
#endif

// ── Memória ──
#define BOARD_LV_INTERNAL_RESERVE (1024 * 1024)   // az LVGL objektumai mind a PSRAM-ba: a belső RAM a Wi-Fi-é és a USB hosté
