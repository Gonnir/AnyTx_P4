#include "textkb.h"
#include "theme.h"
#include "widgets.h"
#include <stdio.h>
#include <string.h>

namespace ui {

namespace {
struct Kb {
    bool open = false, sym = false, full = false, mask = false, reveal = false, shift = false; int page = 1;   // page: 1 | 2 on the symbol pages (full mode)
    char buf[72] = {}; int maxLen = 13;
    char title[40] = {};
    TextCb cb = nullptr; void* user = nullptr;
    lv_obj_t *backdrop = nullptr, *text = nullptr, *count = nullptr, *keys = nullptr, *hint = nullptr, *eye = nullptr;
} k;

void render() {
    char b[80]; int n = (int)strlen(k.buf);
    if (k.mask && !k.reveal) { int m = n < 30 ? n : 30; for (int i = 0; i < m; i++) b[i] = '*'; b[m] = 0; }
    else if (n > 28) snprintf(b, sizeof b, "...%s", k.buf + n - 25);          // with a long text its end is visible
    else snprintf(b, sizeof b, "%s", k.buf);
    set_text_if_changed(k.text, b[0] ? b : " ");
    snprintf(b, sizeof b, "%d / %d", (int)strlen(k.buf), k.maxLen); set_text_if_changed(k.count, b);
    lv_obj_set_style_text_color(k.count, col((int)strlen(k.buf) >= k.maxLen ? WARN : MUTED), 0);
}

void close_kb(bool ok) {
    if (!k.open) return;
    k.open = false; lv_obj_delete_async(k.backdrop); k.backdrop = nullptr;
    char out[72]; strncpy(out, k.buf, sizeof out); out[sizeof out - 1] = 0;
    if (k.cb) k.cb(ok, out, k.user);
}

void build_keys();

void key_click(lv_event_t* e) {
    int code = (int)(intptr_t)lv_event_get_user_data(e);
    int n = (int)strlen(k.buf);
    if (code == 1) { close_kb(false); return; }
    if (code == 2) { close_kb(true); return; }
    if (code == 3) { if (n) k.buf[n - 1] = 0; render(); return; }
    if (code == 4) { k.buf[0] = 0; render(); return; }
    if (code == 5) { k.sym = !k.sym; k.page = 1; k.shift = false; build_keys(); return; }
    if (code == 6) { k.shift = !k.shift; build_keys(); return; }                 // Shift (for one character)
    if (code == 7) { k.page = k.page == 1 ? 2 : 1; build_keys(); return; }       // between the symbol pages
    if (code == 8) { k.reveal = !k.reveal; if (k.eye) { lv_obj_t* l = lv_obj_get_child(k.eye, 0); lv_label_set_text(l, k.reveal ? LV_SYMBOL_EYE_CLOSE : LV_SYMBOL_EYE_OPEN);
                                     lv_obj_set_style_text_color(l, col(k.reveal ? ACC : MUTED), 0); } render(); return; }
    if (n >= k.maxLen) { toast(k.full ? "Text is full" : "Name is full", WARN); return; }
    k.buf[n] = (char)code; k.buf[n + 1] = 0; render();
    if (k.full && k.shift && code >= 'A' && code <= 'Z') { k.shift = false; build_keys(); }
}

lv_obj_t* key(int x, int y, int w, int h, const char* label, int code, uint32_t bg, const lv_font_t* f = F20) {
    lv_obj_t* b = lv_obj_create(k.keys); lv_obj_remove_style_all(b);
    lv_obj_set_pos(b, x, y); lv_obj_set_size(b, w, h); lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(b, R(10), 0); lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, col(bg), 0); lv_obj_set_style_bg_grad_color(b, col(bg), 0);
    lv_obj_set_style_border_width(b, 1, 0); lv_obj_set_style_border_color(b, col(LINE), 0);
    make_pressable(b, ACC2);
    lv_obj_center(make_label(b, label, f, TEXT));
    lv_obj_add_event_cb(b, key_click, LV_EVENT_CLICKED, (void*)(intptr_t)code);
    if (code == 1) lv_obj_add_flag(b, LV_OBJ_FLAG_USER_2);
    return b;
}

void build_keys() {
    lv_obj_clean(k.keys);
    const int KW = 45, G = 3, KH = SY(62), Y0 = 0, RG = SY(8);   // on a portrait display taller buttons, at the bottom
    static const char* const R1 = "QWERTYUIOP"; static const char* const R2 = "ASDFGHJKL"; static const char* const R3 = "ZXCVBNM";
    static const char* const S1 = "1234567890"; static const char* const S2 = "-_.:";
    if (k.full) {                                                      // full keyboard: lower case / Shift, two symbol pages
        static const char* const L1 = "qwertyuiop"; static const char* const L2 = "asdfghjkl"; static const char* const L3 = "zxcvbnm";
        static const char* const Y1[3] = { "", "1234567890", "[]{}#%^*+=" }; static const char* const Y2[3] = { "", "-/:;()$&@\"", "_\\|~<>`/;" };
        static const char* const Y3[3] = { "", ".,?!'", ".,?!'\"" };
        char u1[11], u2[10], u3[8];
        auto up = [](char* d, const char* s) { int i = 0; for (; s[i]; i++) d[i] = (char)(s[i] - 32); d[i] = 0; };
        up(u1, L1); up(u2, L2); up(u3, L3);
        const char *a1, *a2, *a3;
        if (!k.sym) { a1 = k.shift ? u1 : L1; a2 = k.shift ? u2 : L2; a3 = k.shift ? u3 : L3; } else { a1 = Y1[k.page]; a2 = Y2[k.page]; a3 = Y3[k.page]; }
        auto frow = [&](const char* s, int r, int x0) {
            for (int i = 0; s[i]; i++) { char t[2] = { s[i], 0 }; key(x0 + i * (KW + G), Y0 + r * (KH + RG), KW, KH, t, s[i], CARD2); }
        };
        frow(a1, 0, 1); frow(a2, 1, k.sym ? 1 : 25); frow(a3, 2, 49);
        if (!k.sym) { lv_obj_t* sh = key(1, Y0 + 2 * (KH + RG), KW, KH, "Aa", 6, k.shift ? 0x1F5FBF : KALT, F16); if (k.shift) { lv_obj_set_style_border_color(sh, col(ACC), 0); } }
        else key(1, Y0 + 2 * (KH + RG), KW, KH, k.page == 1 ? "#+=" : "123", 7, KALT, F14);
        key(1 + 8 * (KW + G) - 1, Y0 + 2 * (KH + RG), 2 * KW + G + 1, KH, LV_SYMBOL_BACKSPACE, 3, KEYX);
        int y4 = Y0 + 3 * (KH + RG);
        key(1, y4, 78, KH, k.sym ? "abc" : "123", 5, KALT, F16);
        key(83, y4, 156, KH, "SPACE", ' ', CARD2, F16);
        key(243, y4, 76, KH, "Cancel", 1, CARD2, F14);
        key(323, y4, 76, KH, "CLR", 4, KEYX, F14);
        lv_obj_t* ok2 = key(403, y4, 75, KH, LV_SYMBOL_OK, 2, KOK);
        lv_obj_set_style_border_color(ok2, col(OK), 0); lv_obj_set_style_border_opa(ok2, LV_OPA_COVER, 0);
        return;
    }
    const char* r1 = k.sym ? S1 : R1; const char* r2 = k.sym ? S2 : R2; const char* r3 = k.sym ? "" : R3;
    auto row = [&](const char* s, int r, int x0) {
        for (int i = 0; s[i]; i++) { char t[2] = { s[i], 0 }; key(x0 + i * (KW + G), Y0 + r * (KH + RG), KW, KH, t, s[i], CARD2); }
    };
    row(r1, 0, 1);
    row(r2, 1, k.sym ? 1 : 25);
    row(r3, 2, 49);
    key(1 + 8 * (KW + G) - 1, Y0 + 2 * (KH + RG), 2 * KW + G + 1, KH, LV_SYMBOL_BACKSPACE, 3, KEYX);
    int y3 = Y0 + 3 * (KH + RG);
    key(1, y3, 78, KH, k.sym ? "ABC" : "123", 5, KALT, F16);
    key(83, y3, 156, KH, "SPACE", ' ', CARD2, F16);
    key(243, y3, 76, KH, "Cancel", 1, CARD2, F14);
    key(323, y3, 76, KH, "CLR", 4, KEYX, F14);
    lv_obj_t* ok = key(403, y3, 75, KH, LV_SYMBOL_OK, 2, KOK);
    lv_obj_set_style_border_color(ok, col(OK), 0); lv_obj_set_style_border_opa(ok, LV_OPA_COVER, 0);
}
} // namespace

bool textkb_valid_char(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == ':' || c == ' ';
}

void textkb_open(const char* title, const char* initial, int maxLen, TextCb cb, void* user) { textkb_open_ex(title, initial, maxLen, 0, cb, user); }

void textkb_open_ex(const char* title, const char* initial, int maxLen, int flags, TextCb cb, void* user) {
    if (k.open) return;
    k.open = true; k.sym = false; k.page = 1; k.shift = false; k.reveal = false; k.cb = cb; k.user = user;
    k.full = (flags & TK_FULL) != 0; k.mask = (flags & TK_MASK) != 0;
    k.maxLen = k.full ? (maxLen > 0 && maxLen <= 64 ? maxLen : 32) : (maxLen > 0 && maxLen < 23 ? maxLen : 13);
    snprintf(k.title, sizeof k.title, "%s", title ? title : "Text");
    k.buf[0] = 0;
    for (int i = 0, n = 0; initial && initial[i] && n < k.maxLen; i++) {
        char c = initial[i];
        if (k.full) { if (c >= 32 && c < 127) k.buf[n++] = c, k.buf[n] = 0; continue; }     // full mode: any printable ASCII
        if (c >= 'a' && c <= 'z') c = (char)(c - 32);                                          // simple mode: upper-casing + filtering
        if (textkb_valid_char(c)) k.buf[n++] = c, k.buf[n] = 0;
    }
    lv_obj_t* bd = lv_obj_create(lv_layer_top()); lv_obj_remove_style_all(bd);
    lv_obj_set_size(bd, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_opa(bd, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(bd, col(SCRIMS), 0);
    lv_obj_add_flag(bd, LV_OBJ_FLAG_CLICKABLE); k.backdrop = bd;

    make_label(bd, k.title, F14, MUTED); lv_obj_set_pos(lv_obj_get_child(bd, 0), 14, SY(8));
    k.count = make_label(bd, "", F14, MUTED); lv_obj_align(k.count, LV_ALIGN_TOP_RIGHT, -14, SY(8));
    lv_obj_t* well = make_card(bd, 10, SY(28), 460, SY(48), SY(12));
    lv_obj_set_style_bg_color(well, col(WELL), 0); lv_obj_set_style_bg_grad_color(well, col(WELL), 0);
    lv_obj_set_style_border_width(well, 2, 0); lv_obj_set_style_border_color(well, col(ACC), 0); lv_obj_set_style_border_opa(well, LV_OPA_COVER, 0);
    k.text = make_label(well, " ", F24, TEXT); lv_obj_align(k.text, LV_ALIGN_LEFT_MID, 12, 0);
    lv_label_set_long_mode(k.text, LV_LABEL_LONG_CLIP); lv_obj_set_width(k.text, k.mask ? 376 : 430);
    k.keys = make_plain(bd, 1, SCR_H - 4 * (SY(62) + SY(8)) - SY(16), 478, 4 * (SY(62) + SY(8)));
    k.eye = nullptr;
    if (k.mask) {                                                       // masked text: "eye" button at the right edge of the field
        k.eye = lv_obj_create(well); lv_obj_remove_style_all(k.eye); lv_obj_set_size(k.eye, 52, SY(40));
        lv_obj_align(k.eye, LV_ALIGN_RIGHT_MID, -2, 0); lv_obj_set_ext_click_area(k.eye, 6);
        lv_obj_set_style_radius(k.eye, R(8), 0); lv_obj_set_style_bg_opa(k.eye, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(k.eye, col(CARD2), 0);
        lv_obj_remove_flag(k.eye, LV_OBJ_FLAG_SCROLLABLE); make_pressable(k.eye, ACC2);
        lv_obj_center(make_label(k.eye, LV_SYMBOL_EYE_OPEN, F20, MUTED));
        lv_obj_add_event_cb(k.eye, key_click, LV_EVENT_CLICKED, (void*)(intptr_t)8);
    }
    build_keys(); render();
    fade_in(bd, 140);
}
bool textkb_is_open() { return k.open; }

lv_obj_t* textkb_dbg_key(const char* label) {
    if (!k.open || !k.keys) return nullptr;
    if (strcmp(label, "DEL") == 0) label = LV_SYMBOL_BACKSPACE;
    if (strcmp(label, "OK") == 0) label = LV_SYMBOL_OK;
    for (uint32_t i = 0; i < lv_obj_get_child_count(k.keys); i++) {
        lv_obj_t* b = lv_obj_get_child(k.keys, (int32_t)i); lv_obj_t* l = lv_obj_get_child(b, 0);
        if (l && strcmp(lv_label_get_text(l), label) == 0) return b;
    }
    return nullptr;
}
const char* textkb_dbg_text() { return k.buf; }
lv_obj_t* textkb_dbg_eye() { return k.open ? k.eye : nullptr; }
const char* textkb_dbg_shown() { return k.text ? lv_label_get_text(k.text) : ""; }

} // namespace ui
