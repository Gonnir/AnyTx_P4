#pragma once
// Lapprofil: Guition JC4880P443 (ESP32-P4), 480×800, álló. Lásd ui/form.h.
#define FORM_NAME        "p4"
#define FORM_SCR_W       480
#define FORM_SCR_H       800
#define FORM_BAR_H       56
#define FORM_TAB_H       76
// A függőleges méretek és a betűk aránya: a képernyőkód a 217 dpi-s P4 képpontjaiban számol (SY(), F12..F48)
#define FORM_SY_NUM      1
#define FORM_SY_DEN      1
#define FORM_F12         14
#define FORM_F14         16
#define FORM_F16         16
#define FORM_F20         20
#define FORM_F24         24
#define FORM_F28         28
#define FORM_F32         32
#define FORM_F48         48
#define FORM_FDIG        112           // a nagy időzítő számai
#define FORM_ONE_LINE_BARS 0          // állapotsor két sorban (logó, alatta a modell neve); a füleken az ikon alatt a név
#define FORM_CH_COLS     2            // Channels: 2 × 8 csatorna
#define FORM_SHEET_ROWS  9            // választólista: legfeljebb ennyi sor látszik görgetés nélkül
#define FORM_CURVE_W     340          // keskenyebb a képernyőnél: mellette görgethető a lap
#define FORM_CURVE_H     300          // görbeszerkesztő: a grafikon magassága
#define FORM_QR_PX       280          // Find model: a QR-kód mérete
// Kezdőképernyő: egy oldal ennyi egység, egy egység ennyi pixel magas
#define HOME_PAGE_UNITS  7
#define HOME_UNIT_PX     86
#define HOME_GAP_PX      6
#define HOME_PAD_TOP_PX  6
#define HOME_PAD_BOT_PX  6
#define HOME_DOTS_PX     18           // a lapjelző pontok sávja
#define HOME_DEFAULT_PAGE HW_GIMBALS, HW_TIMER, HW_LINK, HW_CH5_12
// A lapon olvasható nevek a feliratokban
#define FORM_USB_SHARED  0                       // két USB-C: a vezérlőé és a PC-é külön, nincs mit váltani
#define FORM_USB_PORT    "High speed USB-C"
#define FORM_PIN_TX      "IO32"        // CRSF TX / egyvezetékes / PPM ki
