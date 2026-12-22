#include "theme.h"
#include "widgets.h"
#include <string.h>

namespace ui {
static uint32_t mix(uint32_t a, uint32_t b, int pa) {   // pa/100 arányban a, a többi b
    auto ch = [&](int sh) { return (((a >> sh) & 255) * pa + ((b >> sh) & 255) * (100 - pa)) / 100; };
    return (ch(16) << 16) | (ch(8) << 8) | ch(0);
}

namespace {
struct Pal { const char* name; uint32_t bg0,bg1,card,card2,well,line,text,muted,dim,acc,acc2,ok,warn,bad,vio,bar,bar2,logo,btx,edge; bool square,solid,bar_,bold; };
const Pal PALS[] = {
 { "Midnight",     0x05080E,0x0D1522,0x121A28,0x1B2638,0x0A1019,0x2B3A52,0xEEF3FA,0x8696AE,0x56667E,0x22D3EE,0x3B82F6,0x34D399,0xFBBF24,0xF87171,0xA78BFA,0x22D3EE,0x3B82F6,0x22D3EE,0x04222A,0,        false,false,false,false },
 { "Neon square",  0x09090D,0x0F0F16,0x13131B,0x1B1B27,0x0B0B11,0x2D2D3D,0xF4F4F0,0x8E8EA6,0x5C5C72,0xFCEE0A,0x00F0FF,0x39E58C,0xFF9F1C,0xFF2A6D,0xC77DFF,0x00F0FF,0x00F0FF,0x00F0FF,0x09090D,0xFCEE0A,true, true, true, true  },
 { "Blue light",   0xEEF2F8,0xEEF2F8,0xFFFFFF,0xE4EAF3,0xE6ECF4,0xD3DBE8,0x0E1A33,0x5B6780,0x8592A8,0x0F66D0,0x0B4FA6,0x0B8A4A,0xB36B00,0xD0302F,0x7A3CE0,0x0F66D0,0x0F66D0,0x0F66D0,0xFFFFFF,0xD3DBE8,false,true, false,false },
};
const int NPAL = (int)(sizeof PALS / sizeof PALS[0]);
}
int theme_count() { return NPAL; }
const char* theme_name(int i) { return PALS[(i >= 0 && i < NPAL) ? i : 0].name; }
void theme_apply(int i) {
    const Pal& t = PALS[(i >= 0 && i < NPAL) ? i : 0];
    BG0 = t.bg0; BG1 = t.bg1; CARD = t.card; CARD2 = t.card2; WELL = t.well; LINE = t.line; TEXT = t.text; MUTED = t.muted; DIM = t.dim;
    ACC = t.acc; ACC2 = t.acc2; OK = t.ok; WARN = t.warn; BAD = t.bad; VIO = t.vio; BAR = t.bar; BAR2 = t.bar2; LOGO = t.logo; BTX = t.btx;
    STICK_EDGE = t.edge; g_square = t.square; g_solidBtn = t.solid; g_cardBar = t.bar_; g_flat = t.solid;
    // 4,3" 480x800 (~217 ppi): a két legkisebb méret egy fokkal nagyobb, mint a 3,5"-es panelen, hogy kézben is olvasható legyen
    g_f12 = t.bold ? &anytx_bold_14 : &lv_font_montserrat_14; g_f14 = t.bold ? &anytx_bold_16 : &lv_font_montserrat_16;
    g_f16 = t.bold ? &anytx_bold_16 : &lv_font_montserrat_16; g_f20 = t.bold ? &anytx_bold_20 : &lv_font_montserrat_20;
    g_f24 = t.bold ? &anytx_bold_24 : &lv_font_montserrat_24; g_f28 = t.bold ? &anytx_bold_28 : &lv_font_montserrat_28;
    g_f32 = t.bold ? &anytx_bold_32 : &lv_font_montserrat_32; g_f48 = t.bold ? &anytx_bold_48 : &lv_font_montserrat_48;
    g_fdig = t.bold ? &anytx_digits_bold_112 : &anytx_digits_medium_112;
    if (theme_light()) { KEYX = 0xF4D4D8; KOK = 0xBFE9CF; KALT = 0xD3E3F8; SUBROW = 0xE9F1FC; PTBG = 0xFFFFFF; SCRIMS = BG0; PRESS2 = 0xDCE6F4; SWKNOB = 0xFFFFFF; }
    else { KEYX = 0x2A2233; KOK = 0x0F7A5A; KALT = 0x17475A; SUBROW = 0x14222F; PTBG = 0x0B1220; SCRIMS = 0x050913; PRESS2 = 0x0F2030; SWKNOB = 0x8FA3BD; }
    SEL = t.solid ? mix(t.acc, t.card, 22) : 0x14566A;
}

lv_obj_t* make_plain(lv_obj_t* p, int x, int y, int w, int h) {
    lv_obj_t* o = lv_obj_create(p);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

lv_obj_t* make_card(lv_obj_t* p, int x, int y, int w, int h, int radius) {
    lv_obj_t* o = lv_obj_create(p);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(o, R(radius), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    if (g_flat) { lv_obj_set_style_bg_color(o, col(CARD), 0); lv_obj_set_style_bg_grad_dir(o, LV_GRAD_DIR_NONE, 0); }   // színátmenet nélküli kártya
    else {
        lv_obj_set_style_bg_color(o, col(CARD2), 0);
        lv_obj_set_style_bg_grad_color(o, col(CARD), 0);
        lv_obj_set_style_bg_grad_dir(o, LV_GRAD_DIR_VER, 0);
    }
    lv_obj_set_style_border_width(o, 1, 0);
    lv_obj_set_style_border_color(o, col(LINE), 0);
    lv_obj_set_style_border_opa(o, LV_OPA_70, 0);
    return o;
}

lv_obj_t* make_label(lv_obj_t* p, const char* txt, const lv_font_t* f, uint32_t color) {
    lv_obj_t* l = lv_label_create(p);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, col(color), 0);
    return l;
}

lv_obj_t* make_bar(lv_obj_t* p, int w, int h, bool symmetrical, uint32_t c1, uint32_t c2, int vmin, int vmax) {
    lv_obj_t* b = lv_bar_create(p);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, w, h);
    lv_bar_set_range(b, vmin, vmax);
    lv_bar_set_mode(b, symmetrical ? LV_BAR_MODE_SYMMETRICAL : LV_BAR_MODE_NORMAL);
    lv_obj_set_style_radius(b, R(h / 2), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, col(WELL), 0);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_set_style_border_color(b, col(LINE), 0);
    lv_obj_set_style_border_opa(b, LV_OPA_50, 0);
    lv_obj_set_style_radius(b, R(h / 2), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(b, col(c2), LV_PART_INDICATOR);   // felül világosabb
    lv_obj_set_style_bg_grad_color(b, col(c1), LV_PART_INDICATOR);   // alul sötétebb (a vízszintes átmenet itt nem renderel)
    lv_obj_set_style_bg_grad_dir(b, g_flat ? LV_GRAD_DIR_NONE : LV_GRAD_DIR_VER, LV_PART_INDICATOR);
    return b;
}

void make_pressable(lv_obj_t* o, uint32_t pressed_bg) {
    if (g_solidBtn) pressed_bg = mix(pressed_bg, CARD, 40);   // tömör témánál a lenyomás ne legyen vakítóan világos
    static lv_style_transition_dsc_t tr;
    static const lv_style_prop_t props[] = { LV_STYLE_BG_COLOR, LV_STYLE_BG_GRAD_COLOR, LV_STYLE_PROP_INV };
    static bool init = false;
    if (!init) { lv_style_transition_dsc_init(&tr, props, lv_anim_path_ease_out, 120, 0, nullptr); init = true; }
    lv_obj_set_style_transition(o, &tr, 0);
    lv_obj_set_style_bg_color(o, col(pressed_bg), LV_STATE_PRESSED);
    lv_obj_set_style_bg_grad_color(o, col(pressed_bg), LV_STATE_PRESSED);
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
}

void set_text_if_changed(lv_obj_t* l, const char* t) {
    const char* cur = lv_label_get_text(l);
    if (strcmp(cur, t) != 0) lv_label_set_text(l, t);
}

static void anim_opa(void* o, int32_t v) { lv_obj_set_style_opa((lv_obj_t*)o, (lv_opa_t)v, 0); }
void fade_in(lv_obj_t* o, uint32_t ms) {
    lv_anim_t a; lv_anim_init(&a);
    lv_anim_set_var(&a, o); lv_anim_set_exec_cb(&a, anim_opa);
    lv_anim_set_values(&a, 0, 255); lv_anim_set_duration(&a, ms);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);
}

// ── toast ──
static lv_obj_t* g_toast = nullptr;
static lv_timer_t* g_toast_tm = nullptr;
static void toast_kill(lv_timer_t*) {
    if (g_toast) { lv_obj_delete(g_toast); g_toast = nullptr; }
    if (g_toast_tm) { lv_timer_delete(g_toast_tm); g_toast_tm = nullptr; }
}
void toast(const char* text, uint32_t color) {
    toast_kill(nullptr);
    lv_obj_t* t = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(t);
    lv_obj_set_size(t, LV_SIZE_CONTENT, 38);
    lv_obj_set_style_pad_hor(t, 18, 0);
    lv_obj_set_style_radius(t, R(19), 0);
    lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(t, col(WELL), 0);
    lv_obj_set_style_border_width(t, 2, 0);
    lv_obj_set_style_border_color(t, col(color), 0);
    lv_obj_set_style_shadow_width(t, 24, 0);
    lv_obj_set_style_shadow_color(t, col(color), 0);
    lv_obj_set_style_shadow_opa(t, LV_OPA_30, 0);
    lv_obj_remove_flag(t, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
    lv_obj_t* l = make_label(t, text, F16, TEXT);
    lv_obj_center(l);
    lv_obj_align(t, LV_ALIGN_BOTTOM_MID, 0, -(TAB_H + 18));
    fade_in(t, 160);
    g_toast = t;
    g_toast_tm = lv_timer_create(toast_kill, 1800, nullptr);
}

} // namespace ui
