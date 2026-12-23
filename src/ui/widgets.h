#pragma once
// Input elements: number field (−/+ and keypad), picker (enum) and switch.
#include <lvgl.h>
#include <stdint.h>
#include "form.h"

namespace ui {

struct NumSpec {
    int32_t     min, max, step;
    uint8_t     decimals;      // decimals of the value (the value is a scaled integer: 125 + decimals=1 → 12.5)
    const char* unit;          // e.g. "%", "ms" (may be nullptr)
    const char* title;         // shown in the keypad's header; should be a string literal
};
typedef void (*NumCb)(int32_t value, void* user);
typedef void (*ChoiceCb)(int index, void* user);
typedef void (*SwitchCb)(bool on, void* user);

constexpr int FIELD_W = 236;   // width of the number field and the picker
constexpr int FIELD_H = SY(48);    // height: easy to hit with a finger

lv_obj_t* num_field_create(lv_obj_t* parent, const NumSpec& spec, int32_t value, NumCb cb, void* user);
void      num_field_set(lv_obj_t* f, int32_t v);          // refreshes from the model, without a callback
int32_t   num_field_get(lv_obj_t* f);
void      num_field_nudge(lv_obj_t* f, int dir, int mult);   // buttons/encoder: dir ±1, mult = acceleration (limited according to the range); calls the callback
void      num_field_keypad(lv_obj_t* f);                      // opens the number keypad
bool      num_field_busy(lv_obj_t* f);                    // being pressed right now / the keypad is open

lv_obj_t* choice_field_create(lv_obj_t* parent, const char* title, const char* const* opts, int n,
                              int cur, ChoiceCb cb, void* user);
// Standalone picker sheet (without a field): cb is called with the new index if the selected item changes.
void      choice_sheet_open(const char* title, const char* const* opts, int n, int cur, ChoiceCb cb, void* user);
void      choice_field_set(lv_obj_t* f, int idx);
bool      choice_field_busy(lv_obj_t* f);
lv_obj_t* choice_dbg_item(int i);                // test: the i-th item of the open list
int       choice_dbg_cur(lv_obj_t* f);
int       choice_dbg_count(lv_obj_t* f);
bool      choice_dbg_is(lv_obj_t* f);            // test: is it a picker (drop-down) field

lv_obj_t* switch_create(lv_obj_t* parent, bool on, SwitchCb cb, void* user);
void      switch_set(lv_obj_t* sw, bool on);

// ── common page elements ──
// SCR_W, SCR_H, BAR_H, TAB_H, CONTENT_H: from the board profile (ui/form.h)
lv_obj_t* row_card(lv_obj_t* list, const char* title, const char* hint = nullptr, lv_obj_t** hintOut = nullptr);   // settings row
void      scroll_style(lv_obj_t* l);                                      // no momentum/elasticity, scroll bar at the side
lv_obj_t* make_list(lv_obj_t* parent, int y, int h);                     // vertically scrollable list of rows
lv_obj_t* pill_button(lv_obj_t* parent, const char* text, int w, uint32_t accent = 0, int h = SY(44));   // accent 0 = neutral
lv_obj_t* back_button(lv_obj_t* parent);                                 // "‹ Back" button in the top left corner
void      row_right(lv_obj_t* f, int dx = -10);                          // a field to the right edge of the row

// ── confirmation window ──
// hold = true: the OK button has to be held down (filling bar), so an accidental touch does not delete anything.
typedef void (*DialogCb)(bool confirmed, void* user);
void dialog_confirm(const char* title, const char* msg, const char* okLabel, uint32_t okColor, bool hold, DialogCb cb, void* user);
bool dialog_is_open();
lv_obj_t* dbg_dialog_ok();
lv_obj_t* dbg_dialog_cancel();

// Testability: the created fields can be looked up by name (based on title).
lv_obj_t* dbg_find_field(const char* title);
void      dbg_register_field(lv_obj_t* o, const char* name);
// names of the outputs (0 CRSF, 1 PPM, 2 USB joystick) and the actual output of a profile (out_sel 0 = the device default)
inline const char* out_name(int m) { return m == 1 ? "PPM trainer" : m == 2 ? "USB joystick" : "CRSF (ELRS)"; }
inline int profile_effective_out(uint8_t out_sel, uint8_t dev_default) { return out_sel >= 1 && out_sel <= 3 ? out_sel - 1 : dev_default; }     // custom fields (e.g. sound picker) into the test registry
void      dbg_unregister_field(lv_obj_t* o);
lv_obj_t* well_create(lv_obj_t* parent);                          // frame of a sunken field (FIELD_W x FIELD_H)
void      number_prompt(const NumSpec& spec, int32_t cur, void (*done)(bool ok, int32_t v, void* user), void* user);   // number keypad on its own
bool      keypad_is_open();

} // namespace ui
