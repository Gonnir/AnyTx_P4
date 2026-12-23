#pragma once
// Board profile: Guition JC4880P443 (ESP32-P4), 480×800, portrait. See ui/form.h.
#define FORM_NAME        "p4"
#define FORM_SCR_W       480
#define FORM_SCR_H       800
#define FORM_BAR_H       56
#define FORM_TAB_H       76
// Ratio of the vertical sizes and the fonts: the screen code counts in pixels of the 217 dpi P4 (SY(), F12..F48)
#define FORM_SY_NUM      1
#define FORM_SY_DEN      1
#define FORM_F10         12
#define FORM_F12         14
#define FORM_F14         16
#define FORM_F16         16
#define FORM_F20         20
#define FORM_F24         24
#define FORM_F28         28
#define FORM_F32         32
#define FORM_F48         48
#define FORM_FDIG        112           // the digits of the large timer
#define FORM_ONE_LINE_BARS 0          // status bar in two rows (logo, the model's name below it); on the tabs the name is below the icon
#define FORM_CH_COLS     2            // Channels: 2 × 8 channels
#define FORM_SHEET_ROWS  9            // picker list: at most this many rows can be seen without scrolling
#define FORM_CURVE_W     340          // narrower than the screen: the page can be scrolled next to it
#define FORM_CURVE_H     300          // curve editor: height of the graph
#define FORM_QR_PX       280          // Find model: size of the QR code
// Home screen: one page is this many units, one unit is this many pixels high
#define HOME_PAGE_UNITS  7
#define HOME_UNIT_PX     86
#define HOME_GAP_PX      6
#define HOME_PAD_TOP_PX  6
#define HOME_PAD_BOT_PX  6
#define HOME_DOTS_PX     18           // the strip of the page dots
#define HOME_DEFAULT_PAGE HW_GIMBALS, HW_TIMER, HW_LINK, HW_CH5_12
// Names as printed on the board, for the labels
#define FORM_USB_SHARED  0                       // two USB-Cs: separate for the controller and the PC, there is nothing to switch
#define FORM_USB_PORT    "High speed USB-C"
#define FORM_PIN_TX      "IO32"        // CRSF TX / single-wire / PPM out
