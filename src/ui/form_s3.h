#pragma once
// Board profile: Guition JC3248W535 (ESP32-S3), 480×320, landscape. See ui/form.h.
#define FORM_NAME        "s3"
#define FORM_SCR_W       480
#define FORM_SCR_H       320
#define FORM_BAR_H       28
#define FORM_TAB_H       36
// 165 dpi instead of the P4's 217 dpi: at 3/4 of the pixel size every row, button and letter is physically as large as on the P4
#define FORM_SY_NUM      3
#define FORM_SY_DEN      4
#define FORM_F10         12
#define FORM_F12         12
#define FORM_F14         12
#define FORM_F16         14
#define FORM_F20         16
#define FORM_F24         20
#define FORM_F28         24
#define FORM_F32         24
#define FORM_F48         32
#define FORM_FDIG        72           // the digits of the large timer
#define FORM_ONE_LINE_BARS 1          // status bar and tab bar in one row (the name next to the logo / the icon)
#define FORM_CH_COLS     4            // Channels: 4 × 4 channels, without scrolling
#define FORM_SHEET_ROWS  5
#define FORM_CURVE_W     340
#define FORM_CURVE_H     160
#define FORM_QR_PX       180
// Home screen: 3 + 5 units + 4 gaps + 2 + page dots = 256 px
#define HOME_PAGE_UNITS  5
#define HOME_UNIT_PX     45
#define HOME_GAP_PX      4
#define HOME_PAD_TOP_PX  3
#define HOME_PAD_BOT_PX  2
#define HOME_DOTS_PX     10
#define HOME_DEFAULT_PAGE HW_GIMBALS, HW_TIMER, HW_LINK_BAR
// Names as printed on the board, for the labels
#define FORM_USB_SHARED  1                       // a single USB-C: can be switched from the menu (Input / PC)
#define FORM_USB_PORT    "USB-C"
#define FORM_PIN_TX      "IO17"        // CRSF TX / single-wire / PPM out
