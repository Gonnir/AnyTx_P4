// Evaluation of the logic switches (shared/logic.h). The engine calls it once per cycle, before mixing;
// the result (bit mask) goes into InputState.logic, from where the mixer, the special functions and the sound triggers read it.
// Order: L1..L16; a switch sees the lower-numbered ones fresh and the higher ones as in the previous cycle (like EdgeTX).
#pragma once
#include <stdint.h>
#include "logic.h"
#include "telem.h"
#include "input.h"
#include "config.h"

struct LsInputs {
    const InputState* in    = nullptr;
    const uint16_t*   chv   = nullptr;   // the channels (output of the previous cycle, CRSF units); nullptr: none
    const WireTelem*  tm    = nullptr;   // telemetry (with fresh bits); nullptr: none
    const int32_t*    timer = nullptr;   // the values of the 4 timers, seconds
    const int16_t*    inp   = nullptr;   // the inputs (previous cycle, -1024..1024)
    const int8_t*     trims = nullptr;   // T1..T8 (%)
    const WireGVar*   gv    = nullptr;   // GV1..GV9
};

class LogicEval {
public:
    void reset() { _st = 0; for (auto& r : _rt) r = RT{}; }
    uint16_t state() const { return _st; }

    // Value of an analog operand in its own unit (%, telemetry integer, seconds). false: none (e.g. stale telemetry).
    static bool analog(uint8_t t, uint8_t i, const LsInputs& x, int32_t* v) {
        const InputState* in = x.in;
        switch (t) {
            case LSO_AXIS:    if (!in || i >= in->num_axes) return false; *v = pct(in->axes[i]); return true;
            case LSO_VAXIS:   if (!in || i >= 8) return false; *v = pct(in->vaxes[i]); return true;
            case LSO_PAXIS:   if (!in || !in->panel_on || i >= ls_op_count(LSO_PAXIS)) return false; *v = pct(in->pax[i]); return true;
            case LSO_CHANNEL: if (!x.chv || i >= 16) return false;
                              *v = ((int32_t)x.chv[i] - CRSF_CHANNEL_MID) * 200 / (CRSF_CHANNEL_MAX - CRSF_CHANNEL_MIN); return true;
            case LSO_TELEM:   return x.tm && telem_get(*x.tm, i, v);
            case LSO_TIMER:   if (!x.timer || i >= 4) return false; *v = x.timer[i]; return true;
            case LSO_INPUT:   if (!x.inp || i >= 16) return false; *v = (int32_t)x.inp[i] * 100 / 1024; return true;
            case LSO_TRIM:    if (!x.trims || i >= 8) return false; *v = x.trims[i]; return true;
            case LSO_GVAR:    if (!x.gv || i >= GVAR_MAX) return false; *v = x.gv[i].value; return true;
            default: return false;
        }
    }
    bool boolean(uint8_t t, uint8_t i, const LsInputs& x) const {
        const InputState* in = x.in;
        switch (t) {
            case LSO_BUTTON: return in && i < in->num_buttons && ((in->buttons >> i) & 1u);
            case LSO_VIRT:   return in && i < 16 && ((in->virt >> i) & 1u);
            case LSO_PBTN:   return in && in->panel_on && i < ls_op_count(LSO_PBTN) && ((in->pbtn >> i) & 1u);
            case LSO_LOGIC:  return i < LS_MAX && ((_st >> i) & 1u);
            default: return false;
        }
    }

    uint16_t update(const WireLogic* ls, const LsInputs& x, uint32_t now) {
        for (uint8_t k = 0; k < LS_MAX; k++) {
            const WireLogic& l = ls[k]; RT& r = _rt[k];
            bool c = false;
            if (l.func == LS_NONE) { r = RT{}; setBit(k, false); continue; }
            bool andOk = l.and_type == LSO_NONE || (boolean(l.and_type, l.and_idx, x) != ((l.neg & LS_NEG_AND) != 0));
            bool a = false, b = false; int32_t va = 0, vb = 0;
            if (ls_func_cmp_x(l.func)) {
                if (analog(l.a_type, l.a_idx, x, &va)) {
                    int32_t m = (l.func == LS_ABS_GT_X || l.func == LS_ABS_LT_X) ? (va < 0 ? -va : va) : va;
                    c = (l.func == LS_A_GT_X || l.func == LS_ABS_GT_X) ? (m > l.x) : (m < l.x);
                }
            } else if (ls_func_cmp_b(l.func)) {
                if (analog(l.a_type, l.a_idx, x, &va) && analog(l.b_type, l.b_idx, x, &vb)) c = l.func == LS_A_GT_B ? va > vb : va < vb;
            } else if (ls_func_bool2(l.func)) {
                a = boolean(l.a_type, l.a_idx, x) != ((l.neg & LS_NEG_A) != 0);
                b = boolean(l.b_type, l.b_idx, x) != ((l.neg & LS_NEG_B) != 0);
                switch (l.func) {
                    case LS_AND: c = a && b; break;
                    case LS_OR:  c = a || b; break;
                    case LS_XOR: c = a != b; break;
                    default:     if (b) r.latched = false; else if (a) r.latched = true;   // Sticky: the off switch wins
                                 c = r.latched; break;
                }
            } else if (l.func == LS_TIMER) {                                              // on for x, off for x2 (0.1 s), while the AND holds
                if (!andOk) { r.cycle_t0 = 0; setBit(k, false); r.cond = false; continue; }
                if (!r.cycle_t0) r.cycle_t0 = now ? now : 1;
                uint32_t on = (uint32_t)l.x * 100, period = on + (uint32_t)l.x2 * 100;
                c = period ? ((now - r.cycle_t0) % period) < on : false;
                setBit(k, c); r.cond = c; continue;                                       // the timer has no delay / duration
            }
            c = c && andOk;
            if (c && !r.cond) r.since = now;                                              // the condition has just started to hold
            r.cond = c;
            bool out = c && (now - r.since) >= (uint32_t)l.delay * 100;
            if (out && l.duration && (now - r.since) >= ((uint32_t)l.delay + l.duration) * 100) out = false;   // pulse: once, for a given time
            setBit(k, out);
        }
        return _st;
    }
private:
    struct RT { uint32_t since = 0, cycle_t0 = 0; bool cond = false, latched = false; };
    RT _rt[LS_MAX];
    uint16_t _st = 0;
    void setBit(uint8_t k, bool on) { if (on) _st |= (uint16_t)(1u << k); else _st &= (uint16_t)~(1u << k); }
    static int32_t pct(int32_t raw) { return (raw * 100 + (raw >= 0 ? 16383 : -16383)) / 32767; }
};
