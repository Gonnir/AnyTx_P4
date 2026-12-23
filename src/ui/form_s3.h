#pragma once
// Lapprofil: Guition JC3248W535 (ESP32-S3), 480×320, fekvő. Lásd ui/form.h.
#define FORM_NAME        "s3"
#define FORM_SCR_W       480
#define FORM_SCR_H       320
#define FORM_BAR_H       28
#define FORM_TAB_H       36
// 165 dpi a P4 217 dpi-je helyett: 3/4-es képpontmérettel minden sor, gomb és betű fizikailag akkora, mint a P4-en
#define FORM_SY_NUM      3
#define FORM_SY_DEN      4
#define FORM_F12         12
#define FORM_F14         12
#define FORM_F16         14
#define FORM_F20         16
#define FORM_F24         20
#define FORM_F28         24
#define FORM_F32         24
#define FORM_F48         32
#define FORM_FDIG        72           // a nagy időzítő számai
#define FORM_ONE_LINE_BARS 1          // állapotsor és fülsáv egy sorban (a név a logó, ill. az ikon mellett)
#define FORM_CH_COLS     4            // Channels: 4 × 4 csatorna, görgetés nélkül
#define FORM_SHEET_ROWS  5
#define FORM_CURVE_W     340
#define FORM_CURVE_H     160
#define FORM_QR_PX       180
// Kezdőképernyő: 3 + 5 egység + 4 köz + 2 + lapjelző = 256 px
#define HOME_PAGE_UNITS  5
#define HOME_UNIT_PX     45
#define HOME_GAP_PX      4
#define HOME_PAD_TOP_PX  3
#define HOME_PAD_BOT_PX  2
#define HOME_DOTS_PX     10
#define HOME_DEFAULT_PAGE HW_GIMBALS, HW_TIMER, HW_LINK_BAR
// A lapon olvasható nevek a feliratokban
#define FORM_USB_SHARED  1                       // egyetlen USB-C: a menüből váltható (Input / PC)
#define FORM_USB_PORT    "USB-C"
#define FORM_PIN_TX      "IO17"        // CRSF TX / egyvezetékes / PPM ki
