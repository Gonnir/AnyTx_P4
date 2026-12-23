#pragma once
#include <Arduino.h>
#include "hal.h"
#include "config.h"
#include "mixes.h"
#include "hid_parser.h"
#include "iox_link.h"
#include "sbus.h"

// ═══════════════════════════════════════════════════════════════════════════════
//  Unified input model
//
//  Every source — USB gamepad, Xbox controller, EdgeTX radio, SBUS receiver,
//  PPM stream, ELRS receiver — is normalised into:
//      axes[]   : int16, -32768 .. +32767
//      buttons  : 32-bit mask
//  so the channel-learning UI and mixer are identical in every device mode.
//
//  CROSS-CORE SAFETY
//  Core1 (USB callbacks) and Core0 (main loop) share this state. A blocking
//  mutex is unsuitable: TinyUSB callbacks can run in interrupt context, where
//  waiting on a lock held by the other core can stall the USB stack, and at
//  high report rates the contention alone was enough to wedge the firmware.
//
//  Instead the writer publishes through a sequence counter (seqlock):
//     odd  _seq → a write is in progress
//     even _seq → the published copy is stable
//  Readers copy, then re-check the counter, and retry if it moved. Nobody ever
//  blocks, so a deadlock is impossible by construction.
//
//  Only one task ever writes: the USB host task in USB_INPUT mode (through
//  the staging buffer below), the engine task in the serial modes. That is
//  enforced by update() returning early in USB mode.
// ═══════════════════════════════════════════════════════════════════════════════

struct InputState {
    int16_t     axes[MAX_INPUT_AXES]        = {};
    uint32_t    buttons                     = 0;
    bool        toggles[MAX_INPUT_BUTTONS]  = {};   // latched (sticky) buttons
    uint8_t     num_axes                    = 0;
    uint8_t     num_buttons                 = 0;
    bool        connected                   = false;
    bool        failsafe                    = false;
    InputSource source                      = InputSource::NONE;
    // The display's virtual buttons (not the device's): the engine fills them into the snapshot (engine_main.cpp).
    uint16_t    virt                        = 0;     // bit i = Virt i+1 pressed (16 buttons)
    bool        vtoggles[MAX_VIRT_BUTTONS]  = {};    // latched (sticky) state
    int16_t     vaxes[MAX_VIRT_AXES]        = {};    // the display's virtual axes, like axes[] (-32767..32767)
    // The buttons / axes wired directly to the panel (PanelIO, filled by the engine). panel_on = the profile uses them;
    // if not, pax / pbtn are zero, but praw (raw value for the display's setup screen) is alive then too.
    bool        panel_on                    = false;
    // slot: 0..6 the board's pins, 7..10 the ADS1115 A0..A3, 11..14 the RP2040 expander's potentiometers; button: 0..6 the pins, 7..20 the expander's
    int16_t     pax[PANEL_SLOTS]            = {};    // processed value (-32768..32767); ±32767 for a button
    uint32_t    pbtn                        = 0;     // bit i = the pin's button is pressed
    bool        ptoggles[PANEL_BTNS]        = {};    // latched (sticky) state
    int16_t     praw[PANEL_SLOTS]           = {};    // ADC 0..4095 (ADS: 0..32767) or the pin level (0/1)
    int16_t     pval[PANEL_SLOTS]           = {};    // processed value regardless of panel_on (for setup)
    uint32_t    pbtn_live                   = 0;     // state of the buttons regardless of panel_on (for setup)
    uint8_t     ads_addr                    = 0;     // ADS1115: 0 off, 1 not found, 0x48..0x4B found
    uint8_t     iox                         = 0;     // RP2040 I/O expander (IoxStatus): 0 the UART is taken, 1 not found, 2 alive
    bool        iox_lost                    = false; // the model uses the expander but it does not answer: failsafe
    uint16_t    logic                       = 0;     // bit i = logic switch L(i+1) is on (filled by the engine, before mixing)
};

// PPM ISR globals
extern volatile uint16_t g_ppm_raw[PPM_MAX_CH];
extern volatile uint8_t  g_ppm_count;
extern volatile bool     g_ppm_updated;
void ppm_isr(uint32_t dt_us);       // one rising edge, with the time since the previous one

class InputManager {
public:
    void begin(DeviceMode mode);
    void update();     // Core0: serial-input timeouts (no-op in USB mode)
    void pollAux();
    uint32_t frames() const { return _frames; }
    uint32_t sbusBad() const { return _sbus.bad; }
    const IoxLink& iox() const { return _iox; }    // Core0: SBUS / ELRS-RX serial + PPM

    // Lock-free read. Safe from either core, never blocks.
    InputState snapshot() const;

    // ══ Core1 USB callbacks ══════════════════════════════════════════════════
    // These do almost nothing: they copy the raw report into a staging buffer
    // and return. Decoding, mixing and publishing all happen on Core0 in
    // processUSB(). Keeping the USB callbacks short stops a fast-reporting
    // device from starving the USB task, which previously killed the whole
    // host stack under rapid stick movement.
    enum RptType : uint8_t { RPT_NONE = 0, RPT_HID, RPT_XINPUT, RPT_GIP,
                             RPT_DS3, RPT_DS4, RPT_DS5 };

    void submitReport(uint8_t type, const uint8_t* r, uint16_t len);
    void submitCDC(const uint8_t* b, uint32_t n);
    void setPresent(bool p);          // records a request; applied on Core0
    void notifyDisconnect() { setPresent(false); }

    // ══ Core0 ════════════════════════════════════════════════════════════════
    void processUSB();                // decode whatever Core1 staged

    // millis() when the device was last present. Lets the caller tell a brief
    // USB glitch apart from a deliberate unplug.
    uint32_t lastPresentMs() const { return _last_present_ms; }

    void setHIDMap(const HIDReportMap* map) { _hid_map = map; }

    // Calibration is applied when publishing, so _work keeps raw values.
    // Bypass feeds raw axes straight through, which the calibration wizard
    // needs in order to observe the true travel.
    void setCalibration(const AxisCal* cal) { _cal = cal; }
    void setCalBypass(bool b)               { _cal_bypass = b; }

    // Bypass the report descriptor and read the report as plain bytes:
    // byte N -> axis N, bit N -> button N. Takes effect on the very next
    // report, so the menu toggle can be judged instantly rather than needing
    // the device to be unplugged and back in.
    void setForceRaw(bool b)                { _force_raw = b; }

private:
    DeviceMode _mode = DeviceMode::USB_INPUT;

    InputState        _work;        // writer-owned working copy
    InputState        _pub;         // published copy
    volatile uint32_t _seq  = 0;    // seqlock counter

    uint32_t _last_recv    = 0;
    uint32_t _prev_buttons = 0;
    bool     _present      = false;

    const HIDReportMap* _hid_map = nullptr;

    // ── Core1 -> Core0 handoff ───────────────────────────────────────────────
    // Guarded by a sequence counter: odd while Core1 is writing. Core0 skips a
    // report if it was torn mid-copy; the next one arrives milliseconds later.
    volatile uint8_t  _stage[64]  = {};
    volatile uint8_t  _stage_len  = 0;
    volatile uint8_t  _stage_type = RPT_NONE;
    volatile uint32_t _stage_seq  = 0;
    uint32_t          _stage_seen = 0;

    // CDC arrives as a byte stream, so it gets a small ring buffer.
    volatile uint8_t  _cdc_ring[256] = {};
    volatile uint16_t _cdc_head = 0, _cdc_tail = 0;

    volatile int8_t   _present_req = -1;   // -1 none, 0 absent, 1 present

    // Sticky switch states are kept across a short dropout so a momentary USB
    // glitch does not silently disarm the model. A genuine unplug (longer than
    // STICKY_KEEP_MS) still clears them, which is the safe behaviour.
    bool     _tgl_saved[MAX_INPUT_BUTTONS] = {};
    uint32_t _absent_at       = 0;
    uint32_t _last_present_ms = 0;
    static const uint32_t STICKY_KEEP_MS = 3000;

    void parseHIDReport(const uint8_t* r, uint16_t len);
    void parseXInput   (const uint8_t* r, uint16_t len);
    void parseGIP      (const uint8_t* r, uint16_t len);
    void parsePS       (const uint8_t* r, uint16_t len, uint8_t type);
    void parseCDCByte  (uint8_t b);
    const AxisCal*      _cal        = nullptr;
    bool                _cal_bypass = false;
    bool                _force_raw  = false;

    SbusParser _sbus; uint32_t _aux_at = 0;        // time of the last serial byte (SBUS: silence between frames)
    uint32_t   _frames = 0;                       // accepted SBUS / PPM / ELRS receiver frames
    uint8_t _crsf_buf[64] = {};             uint8_t _crsf_len = 0;
    uint8_t _cdc_buf[64]  = {};             uint8_t _cdc_len  = 0;

    // ── Pot/Btn UART ─────────────────────────────────────────────────────────
    // SYNC1 SYNC2 NUM_POTS NUM_BUTTONS, then NUM_POTS x uint16 LE pot values,
    // then ceil(NUM_BUTTONS/8) packed button bytes, then an 8-bit sum
    // checksum. See README.txt. _pb_buf holds everything from NUM_POTS
    // onward (i.e. excluding the two sync bytes, which are handled by
    // _pb_sync directly), since the checksum is defined over exactly that
    // range and it saves re-deriving the offset later.
    uint8_t  _pb_buf[2 + MAX_INPUT_AXES * 2 + (MAX_INPUT_BUTTONS / 8) + 1] = {};
    uint8_t  _pb_len  = 0;    // bytes collected into _pb_buf so far
    uint8_t  _pb_sync = 0;    // 0 = need SYNC1, 1 = need SYNC2, 2 = collecting body
    uint16_t _pb_need = 0;    // total body length once the header is known (0 = not yet known)

    AuxPort* _aux = nullptr;

    void publish();                        // copy _work -> _pub via seqlock
    void parseSBUSByte(uint8_t b);
    void parseCRSFRxByte(uint8_t b);
    void parsePotBtnByte(uint8_t b);
    IoxLink _iox;                                   // RP2040 I/O expander
    void storeCRSFChannels(const uint8_t* payload, InputSource src);
    void edges(uint32_t nb);               // sticky-button latching
};

// ─── CHANNEL MIXER ───────────────────────────────────────────────────────────
class ChannelMixer {
public:
    // The mixer that follows EdgeTX (shared/model_def.h): input lines (the first active line per input) ->
    // mix lines (in order for the channels, delay, slow, Add / Multiply / Replace) -> outputs (curve,
    // subtrim, min / max scaling, direction) -> CRSF. Internally in EdgeTX units: -1024..1024 = -100..100 %.
    void mix(const ModelData& md, const InputState& in, uint16_t out[CRSF_NUM_CHANNELS]);
    const int16_t* inputValues() const { return _inv; }     // value of the inputs with the trim (-1024..1024)
    const uint8_t* activeLines() const { return _iline; }   // index of the active line per input (0xFF: none)
    const int32_t* channelValues() const { return _chv; }   // the channels before the output layer (-1024..)

    // True while the input link is considered lost
    bool inFailsafe() const { return _fs; }

    // Act on the trim buttons. Separate from mix() because it writes back to
    // the configuration, and only on the press edge - holding a button must
    // not run the trim away.
    // Returns true when a value changed, so the caller can schedule a save.
    // The trims T1..T8 with the radio's buttons. Returns which trim changed (bit i = T i+1).
    uint8_t applyTrimButtons(WireTrims& tr, const WireTrimBtns& btn, const InputState& in);

private:
    // Last values produced with a healthy link, used by HOLD failsafe.
    uint16_t _last[CRSF_NUM_CHANNELS] = {};
    bool     _fs        = false;
    bool     _slow_have = false;
    uint32_t _slow_ms = 0;
    bool     _have      = false;
    int16_t  _inv[NUM_INPUTS] = {}, _inv_nt[NUM_INPUTS] = {};   // value of the inputs with / without the trim
    uint8_t  _iline[NUM_INPUTS] = {};
    int32_t  _chv[CRSF_NUM_CHANNELS] = {};          // the channels (previous cycle: the CHANNEL source)
    struct MixRT { bool act = false, raw = false, prev = false, tgl = false; uint32_t t0 = 0; int32_t q8 = 0; bool have = false; };
    MixRT    _mrt[MIXL_MAX];                        // state of the mix lines: delay, slow, toggle
    bool     _seen_link = false;   // a good link has existed at least once
    // Held-button auto-repeat for trim buttons (EdgeTX-style): one step on
    // press, then repeats after a delay, faster the longer it is held, and
    // the repeat halts at centre until the button is released and pressed.
    // One entry per assignment: T1..T8 up, then T1..T8 down.
    static const uint32_t TRIM_CENTER_PAUSE_MS = 800;   // a held trim button waits this long at centre
    struct TrimKey { uint8_t code = 0xFF, reps = 0; bool held = false; uint32_t next = 0; };
    TrimKey  _tkey[2 * TRIM_MAX];
};
