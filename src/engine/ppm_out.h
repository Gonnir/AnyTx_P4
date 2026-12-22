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
//  Each channel occupies pulse + gap = 1000..2000 us, and the sync gap pads
//  the frame out to its full length so the receiving radio can find the start.
//
//  Timing comes from a hardware timer (ESP32: gptimer alarm in the ISR, see
//  hal_esp32.cpp), not the main loop, so jitter stays in the microsecond range
//  regardless of what else the firmware is doing. The state machine below is
//  the RP2040 version's, unchanged; only the timer and pin calls go through hal.h.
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

        for (uint8_t i = 0; i < PPM_OUT_MAX_CH; i++) _us[i] = _pending[i] = 1500;

        hal_ppm_pin_begin(_pin);
        idle();

        _self    = this;
        _phase   = 0;
        _idx     = 0;
        _spent   = 0;
        _running = true;
        hal_ppm_timer_start(1000, &PPMOut::trampoline, this);
    }

    void end() {
        if (!_running) return;
        _running = false;
        hal_ppm_timer_stop();
        idle();
    }

    bool running() const { return _running; }

    // Channel values in CRSF units; converted to microseconds here.
    void setChannels(const uint16_t ch[CRSF_NUM_CHANNELS]) {
        for (uint8_t i = 0; i < _num && i < CRSF_NUM_CHANNELS; i++) {
            int32_t us = map((int32_t)ch[i], CRSF_CHANNEL_MIN, CRSF_CHANNEL_MAX, 1000, 2000);
            _pending[i] = (uint16_t)constrain(us, 800, 2200);
        }
        _dirty = true;
    }

    // Stop pulsing without tearing the object down, so link loss can silence
    // the trainer output the same way it silences CRSF.
    void setEnabled(bool en) {
        _enabled = en;
        if (!en) idle();
    }

private:
    static PPMOut* _self;

    uint8_t  _pin   = 0;
    uint8_t  _num   = 8;
    uint16_t _frame = 22500;
    uint16_t _pulse = 300;
    bool     _invert = false;

    volatile uint16_t _us[PPM_OUT_MAX_CH]      = {};
    volatile uint16_t _pending[PPM_OUT_MAX_CH] = {};
    volatile bool     _dirty   = false;
    volatile bool     _enabled = true;
    volatile bool     _running = false;

    volatile uint8_t  _phase = 0;   // 0 = emit pulse, 1 = emit gap
    volatile uint8_t  _idx   = 0;
    volatile uint32_t _spent = 0;   // microseconds used so far this frame

    inline void idle()   { hal_ppm_pin_write(_pin, _invert ? 1 : 0); }
    inline void active() { hal_ppm_pin_write(_pin, _invert ? 0 : 1); }

    static uint32_t trampoline(void* ud) { return ((PPMOut*)ud)->tick(); }

    // Runs in interrupt context - keep it short.
    // Returns the delay to the next call in microseconds (0 = stop). The timer
    // schedules it relative to the previous alarm, so timing does not drift.
    uint32_t tick() {
        if (!_running) return 0;

        if (!_enabled) {                 // silent, but keep the timer alive
            idle();
            return _frame;
        }

        if (_phase == 0) {
            // Start of a channel pulse
            if (_idx == 0 && _dirty) {   // adopt new values at frame start
                for (uint8_t i = 0; i < PPM_OUT_MAX_CH; i++) _us[i] = _pending[i];
                _dirty = false;
            }
            active();
            _phase = 1;
            _spent += _pulse;
            return _pulse;
        }

        // Gap that completes this channel's slot
        idle();
        uint16_t slot = _us[_idx];
        uint32_t gap  = (slot > _pulse) ? (slot - _pulse) : 100;
        _spent += gap;
        _idx++;

        if (_idx >= _num) {
            // Final sync gap pads the frame to its full length
            _phase = 0;
            _idx   = 0;
            // _spent already includes this gap - adding it again shortened
            // every frame by one channel period, up to about 7% of the frame.
            uint32_t used = _spent;
            uint32_t sync = (_frame > used + 3000) ? (_frame - used) : 3000;
            _spent = 0;
            return gap + sync;
        }

        _phase = 0;
        return gap;
    }
};
