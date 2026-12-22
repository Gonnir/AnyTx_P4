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
    // panel = true: a panel potjai (SRC_PAXIS) és gombjai (SRC_PBTN) is számítanak (a pio_val / pio_btn mezőkből)
    void begin(const WireFast& in, TeachKind kind = TEACH_ANY, bool panel = false) {
        _kind = kind; _done = false; _result = TeachResult{}; _panel = panel;
        for (uint8_t i = 0; i < LINK_PANEL_SLOTS; i++) _pmn[i] = _pmx[i] = in.pio_val[i];
        _pbase = in.pio_btn; _pbest = 0; _pspan = 0;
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
        if (_panel) {
            if (_kind != TEACH_AXIS_ONLY) {
                uint16_t pressed = (uint16_t)(in.pio_btn & ~_pbase) & ((1u << LINK_PANEL_PINS) - 1);
                if (pressed) { uint8_t id = 0; while (!((pressed >> id) & 1u)) id++; _result.type = SRC_PBTN; _result.index = id; _done = true; return true; }
            }
            if (_kind != TEACH_BUTTON_ONLY) {
                for (uint8_t i = 0; i < LINK_PANEL_SLOTS; i++) {
                    int16_t v = in.pio_val[i]; if (v < _pmn[i]) _pmn[i] = v; if (v > _pmx[i]) _pmx[i] = v;
                    int32_t span = (int32_t)_pmx[i] - _pmn[i]; if (span > _pspan) { _pspan = span; _pbest = i; }
                }
                if (_pspan >= TEACH_AXIS_THRESHOLD * 2 && _pspan > _best_span) {
                    _result.type = SRC_PAXIS; _result.index = _pbest; _result.seen_min = _pmn[_pbest]; _result.seen_max = _pmx[_pbest];
                    _done = true; return true;
                }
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
    bool    _panel = false; int16_t _pmn[LINK_PANEL_SLOTS] = {}, _pmx[LINK_PANEL_SLOTS] = {}; uint16_t _pbase = 0; uint8_t _pbest = 0; int32_t _pspan = 0;
    int32_t _best_span = 0; uint8_t _best_idx = 0;
    uint32_t _base_btns = 0, _btn_cand = 0, _btn_time = 0; bool _btn_armed = false;
};
