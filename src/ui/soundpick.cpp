#include "soundpick.h"
#include "theme.h"
#include "widgets.h"
#include "textkb.h"
#include "sound.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>

namespace ui {

namespace {
const SoundIndex* catalog = nullptr;
const int MAX_ROWS = 60;

struct Pick {
    bool open = false; char title[40] = {}; uint16_t cur = 0; SoundPickCb cb = nullptr; void* user = nullptr;
    char query[24] = {};
    lv_obj_t *backdrop = nullptr, *searchBox = nullptr, *searchLbl = nullptr, *clearBtn = nullptr, *cancel = nullptr, *list = nullptr, *info = nullptr;
    int rows = 0; lv_obj_t *item[MAX_ROWS + 2] = {}, *prev[MAX_ROWS + 2] = {}; int itemTrack[MAX_ROWS + 2] = {};   // + "Off" + the selected one
    uint16_t order[SoundIndex::MAX]; int nOrder = 0;
    const char* zeroList = nullptr;   // label of row 0 (nullptr: "Off (no sound)")
} p;

// "0114_hello world.wav" -> "hello world"; "SYSTEM/hello.wav" -> "hello"
void pretty(const char* file, char* out, size_t n) {
    const char* sl = strrchr(file, '/'); if (sl) file = sl + 1;
    const char* s = file; while (isdigit((unsigned char)*s)) s++;
    if (!*s || *s == '.') s = file;                                    // "0042.wav": the number itself is the name
    while (*s == '_' || *s == '-' || *s == ' ' || *s == '.') s++;
    size_t k = 0; for (; *s && k + 1 < n; s++, k++) out[k] = *s == '_' ? ' ' : *s;
    out[k] = 0; char* d = strrchr(out, '.'); if (d) *d = 0;
}
bool contains_ci(const char* hay, const char* needle) {
    if (!needle[0]) return true;
    size_t nl = strlen(needle);
    for (; *hay; hay++) { size_t i = 0; while (i < nl && hay[i] && tolower((unsigned char)hay[i]) == tolower((unsigned char)needle[i])) i++; if (i == nl) return true; }
    return false;
}
// the name shown in the list: the text of the EdgeTX pack ("telemetry lost"), otherwise from the file name
void display_name(int idx, char* out, size_t n) {
    const char* t = catalog->textAt(idx);
    if (t) snprintf(out, n, "%s", t); else pretty(catalog->nameAt(idx), out, n);
}
// sorting: 0 = own file (2000+), 1 = phrase / event sound, 2 = spoken number ("42"; "point five" is not one)
uint32_t sort_key(int idx) {
    uint16_t id = catalog->idAt(idx); const char* t = catalog->textAt(idx);
    int rank = 1;
    if (catalog->edgetx && id >= 2000) rank = 0;
    else if (t && *t) { rank = 2; for (const char* q = t; *q; q++) if (!isdigit((unsigned char)*q)) { rank = 1; break; } }
    return ((uint32_t)rank << 16) | id;
}
void vis(lv_obj_t* o, bool show) { if (show) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }

void close_pick() { if (!p.open) return; p.open = false; lv_obj_delete_async(p.backdrop); p.backdrop = nullptr; }
void choose(uint16_t track) { SoundPickCb cb = p.cb; void* u = p.user; close_pick(); if (cb) cb(track, u); }
void item_click(lv_event_t* e) { choose((uint16_t)(intptr_t)lv_event_get_user_data(e)); }
void prev_click(lv_event_t* e) { sound_preview((uint16_t)(intptr_t)lv_event_get_user_data(e)); }
void cancel_click(lv_event_t*) { close_pick(); }

void add_row(int track, const char* num, const char* name, bool isCur, bool playable) {
    lv_obj_t* b = lv_obj_create(p.list); lv_obj_remove_style_all(b);
    lv_obj_set_size(b, 452, SY(50)); lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE); lv_obj_add_flag(b, LV_OBJ_FLAG_SCROLL_CHAIN);
    lv_obj_set_style_radius(b, R(14), 0); lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, col(isCur ? SEL : CARD2), 0); lv_obj_set_style_bg_grad_color(b, col(isCur ? SEL : CARD2), 0);
    lv_obj_set_style_border_width(b, isCur ? 2 : 1, 0); lv_obj_set_style_border_color(b, col(isCur ? ACC : LINE), 0);
    make_pressable(b, ACC2);
    lv_obj_t* l1 = make_label(b, num, F16, ACC); lv_obj_align(l1, LV_ALIGN_LEFT_MID, 16, 0);
    lv_obj_t* l2 = make_label(b, name, F16, TEXT); lv_label_set_long_mode(l2, LV_LABEL_LONG_DOT); lv_obj_set_size(l2, 270, LH(20)); lv_obj_align(l2, LV_ALIGN_LEFT_MID, 70, 0);
    if (isCur) { lv_obj_t* ck = make_label(b, LV_SYMBOL_OK, F16, ACC); lv_obj_align(ck, LV_ALIGN_RIGHT_MID, -70, 0); }
    lv_obj_add_event_cb(b, item_click, LV_EVENT_CLICKED, (void*)(intptr_t)track);
    p.item[p.rows] = b; p.itemTrack[p.rows] = track; p.prev[p.rows] = nullptr;
    if (playable) {
        lv_obj_t* pb = pill_button(b, LV_SYMBOL_PLAY, 52, 0, SY(38)); lv_obj_align(pb, LV_ALIGN_RIGHT_MID, -6, 0);
        lv_obj_add_event_cb(pb, prev_click, LV_EVENT_CLICKED, (void*)(intptr_t)track); p.prev[p.rows] = pb;
    }
    p.rows++;
}

void rebuild() {
    lv_obj_clean(p.list); p.rows = 0;
    char num[8], nm[48]; int shown = 0, matches = 0;
    if (!p.query[0]) add_row(0, "-", p.zeroList ? p.zeroList : "Off (no sound)", p.cur == 0, false);
    // the selected sound is always visible (the list shows only the first MAX_ROWS hits)
    int curIdx = -1;
    if (!p.query[0] && p.cur) for (int i = 0; i < p.nOrder && curIdx < 0; i++) if (catalog->idAt(p.order[i]) == p.cur && i >= MAX_ROWS - 1) curIdx = p.order[i];
    if (curIdx >= 0) { display_name(curIdx, nm, sizeof nm); snprintf(num, sizeof num, "%u", p.cur); add_row(p.cur, num, nm, true, true); }
    for (int i = 0; i < p.nOrder; i++) {
        int idx = p.order[i]; display_name(idx, nm, sizeof nm);
        char hay[96]; snprintf(hay, sizeof hay, "%u %s %s", catalog->idAt(idx), nm, catalog->nameAt(idx));
        if (!contains_ci(hay, p.query)) continue;
        if (idx == curIdx) continue;                                   // already there
        matches++;
        if (shown >= MAX_ROWS) continue;
        snprintf(num, sizeof num, "%u", catalog->idAt(idx));
        add_row(catalog->idAt(idx), num, nm, catalog->idAt(idx) == p.cur, true); shown++;
    }
    char b[96];
    if (!catalog || catalog->count() == 0) snprintf(b, sizeof b, "No sounds on the SD card (SOUNDS/en from the EdgeTX pack) - 123: type a number");
    else if (matches == 0) snprintf(b, sizeof b, "No file matches \"%s\"", p.query);
    else if (matches > shown) snprintf(b, sizeof b, "%d of %d files shown - refine the search", shown, matches);
    else snprintf(b, sizeof b, "%d file%s", matches, matches == 1 ? "" : "s");
    set_text_if_changed(p.info, b);
    set_text_if_changed(p.searchLbl, p.query[0] ? p.query : "Search by name or number");
    lv_obj_set_style_text_color(p.searchLbl, col(p.query[0] ? TEXT : MUTED), 0);
    vis(p.clearBtn, p.query[0] != 0);
    lv_obj_scroll_to_y(p.list, 0, LV_ANIM_OFF);
}

void search_done(bool ok, const char* text, void*) {
    if (!ok || !p.open) return;
    strncpy(p.query, text, sizeof p.query - 1); p.query[sizeof p.query - 1] = 0;
    int e = (int)strlen(p.query); while (e > 0 && p.query[e - 1] == ' ') p.query[--e] = 0;
    rebuild();
}
void search_click(lv_event_t*) { textkb_open("Search sounds", p.query, 20, search_done, nullptr); }
void clear_click(lv_event_t*) { p.query[0] = 0; rebuild(); }
void num_done(bool ok, int32_t v, void*) { if (ok && p.open) choose((uint16_t)v); }
void num_click(lv_event_t*) { static const NumSpec s = { 0, 2999, 1, 0, "", "Track number" }; number_prompt(s, p.cur, num_done, nullptr); }
} // namespace

void sound_set_catalog(const SoundIndex* idx) { catalog = idx; }
const SoundIndex* sound_dbg_catalog() { return catalog; }

void sound_label(uint16_t track, char* out, size_t n) {
    if (!track) { snprintf(out, n, "Off"); return; }
    const char* f = catalog ? catalog->find(track) : nullptr;
    if (!f) { snprintf(out, n, "%u  (no file)", track); return; }
    const char* t = catalog->text(track);
    char nm[48]; if (t) snprintf(nm, sizeof nm, "%s", t); else pretty(f, nm, sizeof nm);
    snprintf(out, n, "%u  %s", track, nm);
}

void soundpick_open(const char* title, uint16_t cur, SoundPickCb cb, void* user) {
    if (p.open) return;
    p.open = true; p.zeroList = nullptr; p.cur = cur; p.cb = cb; p.user = user; p.query[0] = 0; snprintf(p.title, sizeof p.title, "%s", title ? title : "Sound");
    p.nOrder = 0;
    if (catalog) {                                                // own files, phrases, finally the numbers; within those by id
        for (int i = 0; i < catalog->count(); i++) {
            uint32_t ki = sort_key(i);
            int j = p.nOrder++; while (j > 0 && sort_key(p.order[j - 1]) > ki) { p.order[j] = p.order[j - 1]; j--; }
            p.order[j] = (uint16_t)i;
        }
    }
    lv_obj_t* bd = lv_obj_create(lv_layer_top()); lv_obj_remove_style_all(bd);
    lv_obj_set_size(bd, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_opa(bd, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(bd, col(SCRIMS), 0);
    lv_obj_add_flag(bd, LV_OBJ_FLAG_CLICKABLE); p.backdrop = bd;

    lv_obj_t* t = make_label(bd, p.title, F20, TEXT); lv_obj_set_pos(t, 16, SY(12)); lv_label_set_long_mode(t, LV_LABEL_LONG_DOT); lv_obj_set_width(t, 260);
    p.cancel = pill_button(bd, "Cancel", 100, 0, SY(40)); lv_obj_set_pos(p.cancel, 364, SY(6)); lv_obj_add_event_cb(p.cancel, cancel_click, LV_EVENT_CLICKED, nullptr); lv_obj_add_flag(p.cancel, LV_OBJ_FLAG_USER_2);
    lv_obj_t* nb = pill_button(bd, "123", 72, 0, SY(40)); lv_obj_set_pos(nb, 284, SY(6)); lv_obj_add_event_cb(nb, num_click, LV_EVENT_CLICKED, nullptr);

    p.searchBox = make_card(bd, 10, SY(54), 460, SY(44), SY(22));
    lv_obj_set_style_bg_color(p.searchBox, col(WELL), 0); lv_obj_set_style_bg_grad_color(p.searchBox, col(WELL), 0);
    lv_obj_set_style_border_width(p.searchBox, 2, 0); lv_obj_set_style_border_color(p.searchBox, col(ACC), 0); lv_obj_set_style_border_opa(p.searchBox, LV_OPA_60, 0);
    make_pressable(p.searchBox, PRESS2); lv_obj_add_event_cb(p.searchBox, search_click, LV_EVENT_CLICKED, nullptr);
    lv_obj_t* mag = make_label(p.searchBox, LV_SYMBOL_EDIT, F16, ACC); lv_obj_align(mag, LV_ALIGN_LEFT_MID, 8, 0);
    p.searchLbl = make_label(p.searchBox, "", F16, MUTED); lv_obj_align(p.searchLbl, LV_ALIGN_LEFT_MID, 40, 0); lv_label_set_long_mode(p.searchLbl, LV_LABEL_LONG_DOT); lv_obj_set_size(p.searchLbl, 330, LH(20));
    p.clearBtn = pill_button(p.searchBox, LV_SYMBOL_CLOSE, 44, 0, SY(34)); lv_obj_align(p.clearBtn, LV_ALIGN_RIGHT_MID, -4, 0); lv_obj_add_event_cb(p.clearBtn, clear_click, LV_EVENT_CLICKED, nullptr);

    p.info = make_label(bd, "", F12, MUTED); lv_obj_set_pos(p.info, 18, SY(103)); lv_obj_set_size(p.info, 440, LH(16)); lv_label_set_long_mode(p.info, LV_LABEL_LONG_DOT);
    p.list = lv_obj_create(bd); lv_obj_remove_style_all(p.list); lv_obj_set_pos(p.list, 10, SY(122)); lv_obj_set_size(p.list, 460, SCR_H - SY(122) - SY(12));
    lv_obj_set_flex_flow(p.list, LV_FLEX_FLOW_COLUMN); lv_obj_set_style_pad_row(p.list, SY(6), 0); scroll_style(p.list);
    rebuild();
    // the currently selected row is scrolled into the visible part
    for (int i = 0; i < p.rows; i++) if (p.itemTrack[i] == (int)p.cur && p.cur) { lv_obj_scroll_to_view(p.item[i], LV_ANIM_OFF); break; }
    fade_in(bd, 140);
}
bool soundpick_is_open() { return p.open; }

namespace {
struct FState { char title[40]; SoundPickCb cb; void* user; uint16_t track; lv_obj_t *box, *lbl; const char *zf = nullptr, *zl = nullptr; };
void fs_render(FState* s) { char b[SoundIndex::NAME + 12]; if (!s->track && s->zf) snprintf(b, sizeof b, "%s", s->zf); else sound_label(s->track, b, sizeof b); set_text_if_changed(s->lbl, b); }
void fs_picked(uint16_t t, void* u) { FState* s = (FState*)u; if (!lv_obj_is_valid(s->box)) return; if (t != s->track) { s->track = t; fs_render(s); if (s->cb) s->cb(t, s->user); } }
void fs_click(lv_event_t* e) { FState* s = (FState*)lv_event_get_user_data(e); soundpick_open(s->title, s->track, fs_picked, s); if (s->zl && p.open) { p.zeroList = s->zl; rebuild(); } }
void fs_delete(lv_event_t* e) { FState* s = (FState*)lv_event_get_user_data(e); dbg_unregister_field(s->box); delete s; }
}

lv_obj_t* sound_field_create(lv_obj_t* parent, const char* title, uint16_t cur, SoundPickCb cb, void* user) {
    FState* s = new FState{}; snprintf(s->title, sizeof s->title, "%s", title); s->cb = cb; s->user = user; s->track = cur;
    lv_obj_t* box = well_create(parent); s->box = box;
    lv_obj_add_flag(box, LV_OBJ_FLAG_CLICKABLE); make_pressable(box, PRESS2);
    s->lbl = make_label(box, "", F14, TEXT); lv_label_set_long_mode(s->lbl, LV_LABEL_LONG_DOT); lv_obj_set_size(s->lbl, 160, LH(18)); lv_obj_align(s->lbl, LV_ALIGN_LEFT_MID, 18, 0);
    lv_obj_t* ar = make_label(box, LV_SYMBOL_DOWN, F14, ACC); lv_obj_align(ar, LV_ALIGN_RIGHT_MID, -18, 0);
    fs_render(s);
    lv_obj_add_event_cb(box, fs_click, LV_EVENT_CLICKED, s);
    lv_obj_add_event_cb(box, fs_delete, LV_EVENT_DELETE, s);
    lv_obj_set_user_data(box, s);
    dbg_register_field(box, s->title);
    return box;
}
void sound_field_set(lv_obj_t* f, uint16_t track) { FState* s = (FState*)lv_obj_get_user_data(f); if (s->track != track) { s->track = track; fs_render(s); } }
bool sound_field_busy(lv_obj_t*) { return p.open; }
void sound_field_zero_label(lv_obj_t* f, const char* field, const char* list) { FState* s = (FState*)lv_obj_get_user_data(f); s->zf = field; s->zl = list; fs_render(s); }

lv_obj_t* soundpick_dbg_item(int track) { for (int i = 0; i < p.rows; i++) if (p.itemTrack[i] == track) return p.item[i]; return nullptr; }
lv_obj_t* soundpick_dbg_preview(int track) { for (int i = 0; i < p.rows; i++) if (p.itemTrack[i] == track) return p.prev[i]; return nullptr; }
lv_obj_t* soundpick_dbg_search() { return p.searchBox; }
lv_obj_t* soundpick_dbg_cancel() { return p.cancel; }
int       soundpick_dbg_rows() { return p.rows; }

} // namespace ui
