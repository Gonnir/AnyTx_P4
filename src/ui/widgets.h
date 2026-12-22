#pragma once
// Beviteli elemek: számmező (−/+ és billentyűzet), választó (enum) és kapcsoló.
#include <lvgl.h>
#include <stdint.h>

namespace ui {

struct NumSpec {
    int32_t     min, max, step;
    uint8_t     decimals;      // az érték tizedesjegyei (az érték skálázott egész: 125 + decimals=1 → 12.5)
    const char* unit;          // pl. "%", "ms" (lehet nullptr)
    const char* title;         // a billentyűzet fejlécében látszik; string literál legyen
};
typedef void (*NumCb)(int32_t value, void* user);
typedef void (*ChoiceCb)(int index, void* user);
typedef void (*SwitchCb)(bool on, void* user);

constexpr int FIELD_W = 236;   // a számmező és a választó szélessége
constexpr int FIELD_H = 48;    // magasság: ujjal kényelmesen eltalálható

lv_obj_t* num_field_create(lv_obj_t* parent, const NumSpec& spec, int32_t value, NumCb cb, void* user);
void      num_field_set(lv_obj_t* f, int32_t v);          // modellből frissít, callback nélkül
int32_t   num_field_get(lv_obj_t* f);
void      num_field_nudge(lv_obj_t* f, int dir, int mult);   // gombok/enkóder: dir ±1, mult = gyorsítás (a tartományhoz igazítva korlátozva); hívja a callbacket
void      num_field_keypad(lv_obj_t* f);                      // megnyitja a számbillentyűzetet
bool      num_field_busy(lv_obj_t* f);                    // épp nyomják / a billentyűzet nyitva van

lv_obj_t* choice_field_create(lv_obj_t* parent, const char* title, const char* const* opts, int n,
                              int cur, ChoiceCb cb, void* user);
// Önálló választólap (mező nélkül): a cb az új index-szel hívódik, ha a kiválasztott elem változik.
void      choice_sheet_open(const char* title, const char* const* opts, int n, int cur, ChoiceCb cb, void* user);
void      choice_field_set(lv_obj_t* f, int idx);
bool      choice_field_busy(lv_obj_t* f);
lv_obj_t* choice_dbg_item(int i);                // teszt: a megnyitott lista i. eleme
int       choice_dbg_cur(lv_obj_t* f);
int       choice_dbg_count(lv_obj_t* f);
bool      choice_dbg_is(lv_obj_t* f);            // teszt: választó (lenyíló) mező-e

lv_obj_t* switch_create(lv_obj_t* parent, bool on, SwitchCb cb, void* user);
void      switch_set(lv_obj_t* sw, bool on);

// ── közös oldal-elemek ──
constexpr int SCR_W = 480;                     // JC4880P443: 480x800, álló tájolás
constexpr int SCR_H = 800;
constexpr int BAR_H = 56, TAB_H = 76;          // állapotsor felül, fülsáv alul
constexpr int CONTENT_H = SCR_H - BAR_H - TAB_H;   // 668: a képernyők és almenük tartalmi magassága
lv_obj_t* row_card(lv_obj_t* list, const char* title, const char* hint = nullptr, lv_obj_t** hintOut = nullptr);   // 464×64 beállítás-sor
void      scroll_style(lv_obj_t* l);                                      // nincs lendület/rugalmasság, oldalsó görgetősáv
lv_obj_t* make_list(lv_obj_t* parent, int y, int h);                     // függőlegesen görgethető sorlista
lv_obj_t* pill_button(lv_obj_t* parent, const char* text, int w, uint32_t accent = 0, int h = 44);   // accent 0 = semleges
lv_obj_t* back_button(lv_obj_t* parent);                                 // "‹ Back" gomb a bal felső sarokban
void      row_right(lv_obj_t* f, int dx = -10);                          // mező a sor jobb szélére

// ── megerősítő ablak ──
// hold = true: az OK-gombot nyomva kell tartani (kitöltődő sáv), így egy véletlen érintés nem töröl semmit.
typedef void (*DialogCb)(bool confirmed, void* user);
void dialog_confirm(const char* title, const char* msg, const char* okLabel, uint32_t okColor, bool hold, DialogCb cb, void* user);
bool dialog_is_open();
lv_obj_t* dbg_dialog_ok();
lv_obj_t* dbg_dialog_cancel();

// Tesztelhetőség: a létrehozott mezők név szerint megkereshetők (title alapján).
lv_obj_t* dbg_find_field(const char* title);
void      dbg_register_field(lv_obj_t* o, const char* name);
// a kimenetek neve (0 CRSF, 1 PPM, 2 USB joystick) és egy profil tényleges kimenete (out_sel 0 = a készülék alapértéke)
inline const char* out_name(int m) { return m == 1 ? "PPM trainer" : m == 2 ? "USB joystick" : "CRSF (ELRS)"; }
inline int profile_effective_out(uint8_t out_sel, uint8_t dev_default) { return out_sel >= 1 && out_sel <= 3 ? out_sel - 1 : dev_default; }     // egyedi mezők (pl. hangválasztó) a tesztregiszterbe
void      dbg_unregister_field(lv_obj_t* o);
lv_obj_t* well_create(lv_obj_t* parent);                          // süllyesztett mező váza (FIELD_W x FIELD_H)
void      number_prompt(const NumSpec& spec, int32_t cur, void (*done)(bool ok, int32_t v, void* user), void* user);   // számbillentyűzet önállóan
bool      keypad_is_open();

} // namespace ui
