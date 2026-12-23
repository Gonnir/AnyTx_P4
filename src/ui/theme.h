#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  Design system: colours, fonts, basic components. Every screen is built from these,
//  so the look can be tuned in one place.
// ═══════════════════════════════════════════════════════════════════════════════
#include <lvgl.h>

namespace ui {

// Palette: at run time, depends on the theme (theme_apply). The defaults are those of the "Midnight" theme.
inline uint32_t BG0   = 0x05080E;   // deepest background
inline uint32_t BG1   = 0x0D1522;   // top of the background gradient
inline uint32_t CARD  = 0x121A28;   // card
inline uint32_t CARD2 = 0x1B2638;   // lighter edge of a card / button
inline uint32_t WELL  = 0x0A1019;   // sunken field (entry bar)
inline uint32_t LINE  = 0x2B3A52;   // subtle frame
inline uint32_t TEXT  = 0xEEF3FA;
inline uint32_t MUTED = 0x8696AE;
inline uint32_t DIM   = 0x56667E;
inline uint32_t ACC   = 0x22D3EE;   // main accent
inline uint32_t ACC2  = 0x3B82F6;   // secondary accent (pressed state, end of the gradient)
inline uint32_t OK    = 0x34D399;
inline uint32_t WARN  = 0xFBBF24;
inline uint32_t BAD   = 0xF87171;
inline uint32_t VIO   = 0xA78BFA;   // override / special
inline uint32_t BAR   = 0x22D3EE;   // fill of the channel and trim bars (top)
inline uint32_t BAR2  = 0x3B82F6;   //   ...and bottom (gradient)
inline uint32_t LOGO  = 0x22D3EE;   // colour of the "ANY" text
inline uint32_t BTX   = 0x04222A;   // text on the solid (filled) buttons
inline uint32_t STICK_EDGE = 0;     // frame colour of the joystick box (0 = the usual subtle frame)
inline bool     g_square = false;   // with a square theme every rounding is 0
inline bool     g_solidBtn = false; // solid-colour buttons with dark text
inline bool     g_flat = false;     // cards and background without a gradient (flat)
inline uint32_t SEL = 0x14566A;     // background of a selected element
inline uint32_t KEYX = 0x2A2233, KOK = 0x0F7A5A, KALT = 0x17475A, SUBROW = 0x14222F, PTBG = 0x0B1220, SCRIMS = 0x050913, PRESS2 = 0x0F2030, SWKNOB = 0x8FA3BD;   // additional colours depending on the background
inline bool     g_cardBar = false;  // accent bar on the left edge of the settings rows

inline bool theme_light() { return (BG0 & 0xFF) > 0x80; }   // light background
inline int R(int r) { return g_square ? 0 : r; }   // the rounding adjusted to the theme

struct ThemeDef { const char* name; };
int         theme_count();
const char* theme_name(int i);
void        theme_apply(int i);    // to be called BEFORE building the UI; while running it takes effect only with a restart

inline lv_color_t col(uint32_t hex) { return lv_color_hex(hex); }

// The fonts depend on the theme: Midnight = built-in Montserrat, Neon square = bold Montserrat (src/ui/fonts)
extern "C" {
extern const lv_font_t anytx_bold_12, anytx_bold_14, anytx_bold_16, anytx_bold_20, anytx_bold_24, anytx_bold_28, anytx_bold_32, anytx_bold_48;
extern const lv_font_t anytx_digits_bold_112, anytx_digits_medium_112, anytx_digits_bold_72, anytx_digits_medium_72;   // only digits, ":", "+", "-", space (large timer)
}
inline const lv_font_t* g_f10 = &lv_font_montserrat_12;      // only for very narrow places (8 buttons in one row)
inline const lv_font_t* g_f12 = &lv_font_montserrat_12;
inline const lv_font_t* g_f14 = &lv_font_montserrat_14;
inline const lv_font_t* g_f16 = &lv_font_montserrat_16;
inline const lv_font_t* g_f20 = &lv_font_montserrat_20;
inline const lv_font_t* g_f24 = &lv_font_montserrat_24;
inline const lv_font_t* g_f28 = &lv_font_montserrat_28;
inline const lv_font_t* g_f32 = &lv_font_montserrat_32;
inline const lv_font_t* g_f48 = &lv_font_montserrat_48;
inline const lv_font_t* g_fdig = &anytx_digits_medium_112;
#define F10 (ui::g_f10)
#define F12 (ui::g_f12)
#define F14 (ui::g_f14)
#define F16 (ui::g_f16)
#define F20 (ui::g_f20)
#define F24 (ui::g_f24)
#define F28 (ui::g_f28)
#define F32 (ui::g_f32)
#define F48 (ui::g_f48)
#define FDIG (ui::g_fdig)   // 112 / 72 px, digits only

lv_obj_t* make_plain(lv_obj_t* parent, int x, int y, int w, int h);                 // transparent, non-scrollable container
lv_obj_t* make_card(lv_obj_t* parent, int x, int y, int w, int h, int radius = 14); // gradient card with a subtle frame
lv_obj_t* make_label(lv_obj_t* parent, const char* txt, const lv_font_t* f, uint32_t color);
lv_obj_t* make_bar(lv_obj_t* parent, int w, int h, bool symmetrical, uint32_t c1, uint32_t c2, int vmin = -100, int vmax = 100);
void      make_pressable(lv_obj_t* o, uint32_t pressed_bg);   // colour change on press with a gentle transition
void      set_text_if_changed(lv_obj_t* lbl, const char* txt);
void      set_title(lv_obj_t* lbl, const char* txt);                                 // all upper-case menu/page title
lv_obj_t* make_title(lv_obj_t* parent, const char* txt, const lv_font_t* f, uint32_t color);
void      fade_in(lv_obj_t* o, uint32_t ms = 200);
void      toast(const char* text, uint32_t color);            // a short notice at the bottom, disappears by itself

} // namespace ui
