#pragma once
// Közös mezők a bemenet-, keverő- és kimenet-szerkesztőkhöz (EdgeTX-szerkezet, shared/model_def.h):
//   - forrásválasztó: a megengedett forrásfajták elemei egy listában, a betanított vezérlők nevével
//   - súly / eltolás: szám vagy ±GVn (két sor: az érték és a "honnan")
//   - görbe-hivatkozás: nincs / Diff / Expo / Func / CVn (két sor)
#include <lvgl.h>
#include <stddef.h>
#include "widgets.h"
#include "../app/model.h"

namespace ui {

// Forrás-készletek
enum : uint32_t {
    SRCK_INPUT = 1u << LSO_INPUT, SRCK_AXIS = 1u << LSO_AXIS, SRCK_BUTTON = 1u << LSO_BUTTON, SRCK_CHANNEL = 1u << LSO_CHANNEL,
    SRCK_VIRT = 1u << LSO_VIRT, SRCK_VAXIS = 1u << LSO_VAXIS, SRCK_PAXIS = 1u << LSO_PAXIS, SRCK_PBTN = 1u << LSO_PBTN,
    SRCK_LOGIC = 1u << LSO_LOGIC, SRCK_MAX = 1u << LSO_MAX, SRCK_TRIM = 1u << LSO_TRIM, SRCK_GVAR = 1u << LSO_GVAR,
    SRCK_SWITCHES = SRCK_BUTTON | SRCK_VIRT | SRCK_PBTN | SRCK_LOGIC,
    SRCK_EXPO = SRCK_AXIS | SRCK_VAXIS | SRCK_PAXIS | SRCK_MAX | SRCK_TRIM | SRCK_GVAR | SRCK_SWITCHES,     // bemenet-sor forrása
    SRCK_MIX  = SRCK_INPUT | SRCK_EXPO | SRCK_CHANNEL,                                                     // keverősor forrása
    SRCK_ANALOG = SRCK_INPUT | SRCK_AXIS | SRCK_VAXIS | SRCK_PAXIS | SRCK_TRIM | SRCK_GVAR | SRCK_CHANNEL,  // értékforrás (Adjust GV)
};
typedef void (*SrcCb)(uint8_t type, uint8_t idx, void* user);

void        srcpick_init(Model* m);
const char* src_name(uint8_t t, uint8_t i, char* b, size_t n);        // "Aileron", "I1 Ail", "T2", "GV3", "MAX", "None"
// Választó: a kinds fajták elemei (noneLabel != nullptr: az első elem "nincs", típus 0)
lv_obj_t*   src_field_create(lv_obj_t* parent, const char* title, uint32_t kinds, const char* noneLabel, uint8_t t, uint8_t i, SrcCb cb, void* user);
void        src_field_set(lv_obj_t* f, uint8_t t, uint8_t i);    // a kijelölés frissítése (callback nélkül)
int         src_dbg_index(lv_obj_t* f, uint8_t t, uint8_t i);    // teszt: a forrás sorszáma a mező listájában (-1: nincs)

// Súly / eltolás: a list-be két sort tesz (az érték és a forrása: szám / GVn / -GVn). A cb az új tárolt értéket kapja.
struct WvalRows { lv_obj_t* num = nullptr; lv_obj_t* from = nullptr; };
WvalRows    wval_rows(lv_obj_t* list, const char* title, const char* hint, const NumSpec& spec, int cur, NumCb cb, void* user);
void        wval_text(int v, char* b, size_t n, const char* unit = "%");   // "+50%" vagy "GV2" / "-GV2"

// Görbe-hivatkozás: két sor (fajta, érték). A cb az új hivatkozást kapja.
typedef void (*CurveCb)(WireCurveRef ref, void* user);
struct CurveRows { lv_obj_t* kind = nullptr; lv_obj_t* val = nullptr; };
CurveRows   curve_rows(lv_obj_t* list, const char* hint, WireCurveRef cur, CurveCb cb, void* user);
const char* curveref_text(const WireCurveRef& r, char* b, size_t n);    // "" (nincs), "Expo 30", "Diff -20", "x>0", "CV2", "!CV2"
const char* const* curve_opts(bool withNone, bool withInverted, int* n); // "None", "CV1 name", ..., "!CV1", ...

} // namespace ui
