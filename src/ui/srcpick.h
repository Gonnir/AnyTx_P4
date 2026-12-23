#pragma once
// Common fields for the input, mixer and output editors (EdgeTX structure, shared/model_def.h):
//   - source picker: the items of the allowed source kinds in one list, with the names of the taught controls
//   - weight / offset: a number or ±GVn (two rows: the value and "where from")
//   - curve reference: none / Diff / Expo / Func / CVn (two rows)
#include <lvgl.h>
#include <stddef.h>
#include "widgets.h"
#include "../app/model.h"

namespace ui {

// Source sets
enum : uint32_t {
    SRCK_INPUT = 1u << LSO_INPUT, SRCK_AXIS = 1u << LSO_AXIS, SRCK_BUTTON = 1u << LSO_BUTTON, SRCK_CHANNEL = 1u << LSO_CHANNEL,
    SRCK_VIRT = 1u << LSO_VIRT, SRCK_VAXIS = 1u << LSO_VAXIS, SRCK_PAXIS = 1u << LSO_PAXIS, SRCK_PBTN = 1u << LSO_PBTN,
    SRCK_LOGIC = 1u << LSO_LOGIC, SRCK_MAX = 1u << LSO_MAX, SRCK_TRIM = 1u << LSO_TRIM, SRCK_GVAR = 1u << LSO_GVAR,
    SRCK_SWITCHES = SRCK_BUTTON | SRCK_VIRT | SRCK_PBTN | SRCK_LOGIC,
    SRCK_EXPO = SRCK_AXIS | SRCK_VAXIS | SRCK_PAXIS | SRCK_MAX | SRCK_TRIM | SRCK_GVAR | SRCK_SWITCHES,     // source of an input line
    SRCK_MIX  = SRCK_INPUT | SRCK_EXPO | SRCK_CHANNEL,                                                     // source of a mix line
    SRCK_ANALOG = SRCK_INPUT | SRCK_AXIS | SRCK_VAXIS | SRCK_PAXIS | SRCK_TRIM | SRCK_GVAR | SRCK_CHANNEL,  // value source (Adjust GV)
};
typedef void (*SrcCb)(uint8_t type, uint8_t idx, void* user);

void        srcpick_init(Model* m);
const char* src_name(uint8_t t, uint8_t i, char* b, size_t n);        // "Aileron", "I1 Ail", "T2", "GV3", "MAX", "None"
// Picker: items of the given kinds (noneLabel != nullptr: the first item is "none", type 0)
lv_obj_t*   src_field_create(lv_obj_t* parent, const char* title, uint32_t kinds, const char* noneLabel, uint8_t t, uint8_t i, SrcCb cb, void* user);
void        src_field_set(lv_obj_t* f, uint8_t t, uint8_t i);    // updating the selection (without a callback)
int         src_dbg_index(lv_obj_t* f, uint8_t t, uint8_t i);    // test: number of the source in the field's list (-1: none)

// Weight / offset: puts two rows into list (the value and its source: number / GVn / -GVn). cb gets the new stored value.
struct WvalRows { lv_obj_t* num = nullptr; lv_obj_t* from = nullptr; };
WvalRows    wval_rows(lv_obj_t* list, const char* title, const char* hint, const NumSpec& spec, int cur, NumCb cb, void* user);
void        wval_text(int v, char* b, size_t n, const char* unit = "%");   // "+50%" or "GV2" / "-GV2"

// Curve reference: two rows (kind, value). cb gets the new reference.
typedef void (*CurveCb)(WireCurveRef ref, void* user);
struct CurveRows { lv_obj_t* kind = nullptr; lv_obj_t* val = nullptr; };
CurveRows   curve_rows(lv_obj_t* list, const char* hint, WireCurveRef cur, CurveCb cb, void* user);
const char* curveref_text(const WireCurveRef& r, char* b, size_t n);    // "" (none), "Expo 30", "Diff -20", "x>0", "CV2", "!CV2"
const char* const* curve_opts(bool withNone, bool withInverted, int* n); // "None", "CV1 name", ..., "!CV1", ...

} // namespace ui
