#pragma once
#include <Arduino.h>
#include "config.h"
#include "hal.h"

// ═══════════════════════════════════════════════════════════════════════════════
//  PPM output
//
//  Drives a standard PPM sum signal so the board can feed another radio's
//  trainer port instead of an ELRS module.
//
//  Frame layout, repeated every frame_us:
//      [pulse][gap][pulse][gap] ... [pulse][sync gap]
//  (N channels = N + 1 pulses: the last one closes channel N.)
//  Each channel occupies pulse + gap = 1000..2000 us, and the sync gap pads
//  the frame out to its full length so the receiving radio can find the start.
//
//  The pulses are timed by hardware (ESP32: the RMT peripheral, see hal_esp32.cpp);
//  this class only describes the next frame, so nothing else the firmware does can
//  move an edge.
// ═══════════════════════════════════════════════════════════════════════════════

class PPMOut {
public:
    void begin(uint8_t pin, const PPMConfig& cfg) {
        end();
        _pin = pin;

        _num    = constrain((int)cfg.channels, 2, PPM_OUT_MAX_CH);
        _frame  = constrain((int)cfg.frame_us, 5000, 40000);
        _pulse  = constrain((int)cfg.pulse_us,  100,  1000);
        _invert = cfg.invert;

        for (uint8_t i = 0; i < PPM_OUT_MAX_CH; i++) _us[i] = 1500;
        _running = true;
        hal_ppm_out_begin(_pin, _invert, &PPMOut::trampoline, this);
    }

    void end() {
        if (!_running) return;
        _running = false;
        hal_ppm_out_end();
    }

    bool running() const { return _running; }

    // Channel values in CRSF units; converted to microseconds here.
    void setChannels(const uint16_t ch[CRSF_NUM_CHANNELS]) {
        for (uint8_t i = 0; i < _num && i < CRSF_NUM_CHANNELS; i++) {
            int32_t us = map((int32_t)ch[i], CRSF_CHANNEL_MIN, CRSF_CHANNEL_MAX, 1000, 2000);
            _us[i] = (uint16_t)constrain(us, 800, 2200);
        }
    }

    // Stop pulsing without tearing the object down, so link loss can silence
    // the trainer output the same way it silences CRSF.
    void setEnabled(bool en) { _enabled = en; }

private:
    uint8_t  _pin   = 0;
    uint8_t  _num   = 8;
    uint16_t _frame = 22500;
    uint16_t _pulse = 300;
    bool     _invert = false;

    volatile uint16_t _us[PPM_OUT_MAX_CH] = {};
    volatile bool     _enabled = true;
    volatile bool     _running = false;

    static int trampoline(void* ud, uint32_t us[PPM_FRAME_SEGS]) { return ((PPMOut*)ud)->frame(us); }

    // One frame as active / idle segment lengths. N channels need N + 1 pulses: the last one closes channel N.
    int frame(uint32_t us[PPM_FRAME_SEGS]) {
        if (!_running || !_enabled) return 0;
        int n = 0; uint32_t used = 0;
        for (uint8_t i = 0; i < _num; i++) {
            const uint32_t slot = _us[i];
            us[n++] = _pulse; us[n++] = slot > _pulse ? slot - _pulse : 100;
            used += us[n - 2] + us[n - 1];
        }
        used += _pulse;
        us[n++] = _pulse; us[n++] = _frame > used + 4000 ? _frame - used : 4000;
        return n;
    }
};
