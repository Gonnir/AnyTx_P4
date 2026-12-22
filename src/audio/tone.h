#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  Hanggenerátor (csipogás) - külön csipogó nélkül, a hangszórón.
//
//  Rövid szinuszhangok sora (frekvencia + hossz, 0 Hz = szünet), 44,1 kHz sztereó int16 kimenettel.
//  A mix() HOZZÁADJA a hangot a pufferhez (a fájllejátszás fölé), telítéssel - így egy trim-csipogás
//  nem szakít meg egy bemondást. Minden hang 3 ms-os fel- és lefutást kap, hogy ne kattanjon.
//  A minták (pattern) a csipogás fajtáját írják le; a motor csak a fajtát és egy értéket küld
//  (LinkBeep), a hang itt áll elő. Hardvertől független: a gépen is tesztelhető (sim/test_tone.cpp).
// ═══════════════════════════════════════════════════════════════════════════════
#include <stdint.h>
#include <stddef.h>
#include <math.h>
#include "anytx_link.h"

struct ToneGen {
    static constexpr int RATE = 44100;
    static constexpr int QN   = 16;              // a sor hossza (szakaszok)
    static constexpr int RAMP = RATE * 3 / 1000; // 3 ms fel- / lefutás (mintában)

    struct Seg { uint16_t hz, ms; };

    ToneGen() { if (!_tableReady) { for (int i = 0; i < 256; i++) _sin[i] = (int16_t)lrintf(32767.0f * sinf(6.2831853f * i / 256.0f)); _tableReady = true; } }

    void clear() { _n = 0; _cur = false; }
    bool active() const { return _cur || _n; }
    bool push(uint16_t hz, uint16_t ms) {
        if (_n >= QN || !ms) return false;
        _q[(_head + _n) % QN] = { hz, ms }; _n++;
        return true;
    }

    // A csipogás-minták. param: BEEP_TRIM -> a trim +100 (0..200), BEEP_TRIM_LIMIT -> 1 = felső, 0 = alsó vég,
    // BEEP_COUNTDOWN -> hátralévő másodpercek.
    void pattern(uint8_t kind, uint8_t param) {
        switch (kind) {
        case BEEP_TRIM: {                                    // a magasság a trim helyzetét követi (600..1600 Hz)
            if (_n > 4) return;                              // gyors ismétlésnél ne torlódjon fel
            int p = param > 200 ? 200 : param;
            push((uint16_t)(600 + p * 5), 25);
            break; }
        case BEEP_TRIM_CENTER:                               // középen: két rövid, magas hang
            push(1400, 40); push(0, 40); push(1400, 40);
            break;
        case BEEP_TRIM_LIMIT:                                // végállás: hosszabb, magas (felső) vagy mély (alsó) hang
            push(param ? 2000 : 400, 160);
            break;
        case BEEP_COUNTDOWN:                                 // visszaszámlálás: az utolsó 3 mp hangosabb és magasabb
            if (param <= 3) push(1600, 140); else push(1000, 60);
            break;
        case BEEP_ALERT:                                     // tartalék riasztás (nincs hangfájl / SD-kártya)
            push(880, 130); push(0, 60); push(660, 130);
            break;
        case BEEP_TEST:
        default:
            push(1000, 200);
            break;
        }
    }

    // A hang hozzáadása a pufferhez (sztereó, L,R,L,R...). amp: a csúcsamplitúdó (0..32767).
    void mix(int16_t* buf, size_t frames, int32_t amp) {
        for (size_t i = 0; i < frames; i++) {
            if (!_cur) {
                if (!_n) return;
                Seg s = _q[_head]; _head = (_head + 1) % QN; _n--;
                _total = _left = (int32_t)s.ms * RATE / 1000; _hz = s.hz; _phase = 0;
                _inc = (uint32_t)(((uint64_t)s.hz << 32) / RATE);
                _cur = true;
            }
            if (_hz && amp > 0) {
                int32_t pos = _total - _left, env = 256;               // burkoló, 0..256
                if (pos < RAMP) env = pos * 256 / RAMP;
                if (_left < RAMP && _left * 256 / RAMP < env) env = _left * 256 / RAMP;
                int32_t v = ((int32_t)_sin[_phase >> 24] * amp >> 15) * env >> 8;
                _phase += _inc;
                for (int ch = 0; ch < 2; ch++) {
                    int32_t o = buf[2 * i + ch] + v;
                    buf[2 * i + ch] = (int16_t)(o > 32767 ? 32767 : (o < -32768 ? -32768 : o));
                }
            }
            if (--_left <= 0) _cur = false;
        }
    }

    // Csúcsamplitúdó a hangerőből (0..30, mint a fájloknál: négyzetes) és a csipogás szintjéből (0..100 %).
    static int32_t amplitude(uint8_t volume, uint8_t level_pct) {
        if (volume > 30) volume = 30; if (level_pct > 100) level_pct = 100;
        return (int32_t)(14000L * volume * volume / 900 * level_pct / 100);
    }

private:
    Seg      _q[QN];
    uint8_t  _head = 0, _n = 0;
    bool     _cur = false;
    uint16_t _hz = 0;
    int32_t  _left = 0, _total = 0;
    uint32_t _phase = 0, _inc = 0;
    static inline int16_t _sin[256];
    static inline bool    _tableReady = false;
};
