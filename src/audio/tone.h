#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  Tone generator (beeping) - on the speaker, without a separate buzzer.
//
//  A queue of short sine tones (frequency + length, 0 Hz = pause), with 44.1 kHz stereo int16 output.
//  mix() ADDS the tone to the buffer (over the file playback), with saturation - so a trim beep
//  does not interrupt an announcement. Every tone gets a 3 ms rise and fall so that it does not click.
//  The patterns describe the kinds of beeps; the engine sends only the kind and a value
//  (LinkBeep), the sound is made here. Hardware-independent: can be tested on a PC too (sim/test_tone.cpp).
// ═══════════════════════════════════════════════════════════════════════════════
#include <stdint.h>
#include <stddef.h>
#include <math.h>
#include "anytx_link.h"

struct ToneGen {
    static constexpr int RATE = 44100;
    static constexpr int QN   = 16;              // length of the queue (sections)
    static constexpr int RAMP = RATE * 3 / 1000; // 3 ms rise / fall (in samples)

    struct Seg { uint16_t hz, ms; };

    ToneGen() { if (!_tableReady) { for (int i = 0; i < 256; i++) _sin[i] = (int16_t)lrintf(32767.0f * sinf(6.2831853f * i / 256.0f)); _tableReady = true; } }

    void clear() { _n = 0; _cur = false; }
    bool active() const { return _cur || _n; }
    bool push(uint16_t hz, uint16_t ms) {
        if (_n >= QN || !ms) return false;
        _q[(_head + _n) % QN] = { hz, ms }; _n++;
        return true;
    }

    // The beep patterns. param: BEEP_TRIM -> the trim +100 (0..200), BEEP_TRIM_LIMIT -> 1 = upper, 0 = lower end,
    // BEEP_COUNTDOWN -> seconds left.
    void pattern(uint8_t kind, uint8_t param) {
        switch (kind) {
        case BEEP_TRIM: {                                    // the pitch follows the position of the trim (600..1600 Hz)
            if (_n > 4) return;                              // should not pile up on a fast repeat
            int p = param > 200 ? 200 : param;
            push((uint16_t)(600 + p * 5), 25);
            break; }
        case BEEP_TRIM_CENTER:                               // at the centre: two short, high tones
            push(1400, 40); push(0, 40); push(1400, 40);
            break;
        case BEEP_TRIM_LIMIT:                                // end point: a longer, high (upper) or low (lower) tone
            push(param ? 2000 : 400, 160);
            break;
        case BEEP_COUNTDOWN:                                 // countdown: the last 3 s are louder and higher
            if (param <= 3) push(1600, 140); else push(1000, 60);
            break;
        case BEEP_ALERT:                                     // backup alarm (no sound file / SD card)
            push(880, 130); push(0, 60); push(660, 130);
            break;
        case BEEP_TEST:
        default:
            push(1000, 200);
            break;
        }
    }

    // Adding the tone to the buffer (stereo, L,R,L,R...). amp: the peak amplitude (0..32767).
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
                int32_t pos = _total - _left, env = 256;               // envelope, 0..256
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

    // Peak amplitude from the volume (0..30, quadratic as with files) and the beep level (0..100 %).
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
