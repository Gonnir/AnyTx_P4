#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  Csatorna-tanítás (Learn) az ESP oldalon. A FAST folyamból (normalizált tengelyek és
//  gombok) megmondja, melyik tengelyt mozgatták meg legnagyobbat, vagy melyik gombot
//  nyomták meg. A logika az eredeti AnyTx teach.h-jával azonos; az idő paraméterként jön,
//  így hoston is tesztelhető.
// ═══════════════════════════════════════════════════════════════════════════════
#include "anytx_link.h"

#define TEACH_AXIS_THRESHOLD  12000   // ~18% teljes úthossz = szándékos mozdulat
#define TEACH_BTN_DEBOUNCE_MS 40

enum TeachKind : uint8_t { TEACH_ANY = 0, TEACH_BUTTON_ONLY, TEACH_AXIS_ONLY };

struct TeachResult { uint8_t type = SRC_NONE; uint8_t index = 0; int16_t seen_min = 0, seen_max = 0; };

class TeachDetector {
public:
    void begin(const WireFast& in, TeachKind kind = TEACH_ANY) {
        _kind = kind; _done = false; _result = TeachResult{};
        for (uint8_t i = 0; i < LINK_MAX_AXES; i++) _mn[i] = _mx[i] = (i < in.num_axes) ? in.axes[i] : 0;
        _base_btns = in.buttons; _btn_cand = 0; _btn_time = 0; _btn_armed = false; _best_idx = 0; _best_span = 0;
    }
    bool update(const WireFast& in, uint32_t now) {
        if (_done) return true;
        if (_kind != TEACH_BUTTON_ONLY) {
            for (uint8_t i = 0; i < in.num_axes && i < LINK_MAX_AXES; i++) {
                int16_t v = in.axes[i];
                if (v < _mn[i]) _mn[i] = v;
                if (v > _mx[i]) _mx[i] = v;
                int32_t span = (int32_t)_mx[i] - _mn[i];
                if (span > _best_span) { _best_span = span; _best_idx = i; }
            }
        }
        if (_kind != TEACH_AXIS_ONLY) {
            uint32_t pressed = in.buttons & ~_base_btns;       // a gomb nyomva volt induláskor? azt nem vesszük
            if (pressed && !_btn_armed) { _btn_cand = pressed; _btn_time = now; _btn_armed = true; }
            if (_btn_armed && (uint32_t)(now - _btn_time) >= TEACH_BTN_DEBOUNCE_MS) {
                if (in.buttons & _btn_cand) {
                    uint8_t id = 0; uint32_t m = _btn_cand; while (m && !(m & 1u)) { m >>= 1; id++; }
                    _result.type = SRC_BUTTON; _result.index = id; _done = true; return true;
                }
                _btn_armed = false; _btn_cand = 0;              // pattogás volt, nem valódi nyomás
            }
        }
        if (_kind != TEACH_BUTTON_ONLY && _best_span >= TEACH_AXIS_THRESHOLD && in.buttons == _base_btns) {
            _result.type = SRC_AXIS; _result.index = _best_idx;
            _result.seen_min = _mn[_best_idx]; _result.seen_max = _mx[_best_idx];
            _done = true; return true;
        }
        return false;
    }
    bool done() const { return _done; }
    const TeachResult& result() const { return _result; }
    // 0..1: a mozdulat előrehaladása a küszöb felé ("mozgasd tovább")
    float progress() const { float p = (float)_best_span / TEACH_AXIS_THRESHOLD; return p > 1 ? 1 : p; }
    uint8_t leading() const { return _best_idx; }
private:
    TeachKind _kind = TEACH_ANY; bool _done = false; TeachResult _result;
    int16_t _mn[LINK_MAX_AXES] = {}, _mx[LINK_MAX_AXES] = {};
    int32_t _best_span = 0; uint8_t _best_idx = 0;
    uint32_t _base_btns = 0, _btn_cand = 0, _btn_time = 0; bool _btn_armed = false;
};
