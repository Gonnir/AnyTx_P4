#pragma once
#include <Arduino.h>
#include "config.h"
#include "config_manager.h"
#include "library.h"
#include "crsf.h"
#include "input.h"
#include "logic_eval.h"
#include "voice.h"

// ═══════════════════════════════════════════════════════════════════════════════
//  Engine – the "brain" of AnyTx without the user interface
//
//  This is the part of the original UIEngine that is not drawing: timers, Special Functions,
//  sound events, trim/inactivity monitoring, overrides, profile handling. The logic is
//  word for word from the original, only the joystick menu and the OLED are missing from it.
//  Displaying and editing are done by the panel through the link (link.h).
// ═══════════════════════════════════════════════════════════════════════════════

enum class SaveResult : uint8_t { OK = 0, NO_TARGET, FAILED, FULL };

class Engine {
public:
    struct TimerRT {
        int32_t  value_s  = 0;    // current value, seconds
        uint32_t accum_ms = 0;    // remainder within a second
        bool     running  = false;
        uint16_t last_min = 0;    // the last minute announced
    };

    void begin(ConfigManager* cfg, CRSFEngine* crsf, InputManager* input,
               Library* lib, ChannelMixer* mixer, VoiceSink* voice);

    // ── In every cycle ──────────────────────────────────────────────────────
    // Directly after mixing, before the channels are sent to the output.
    void applyOverrides(uint16_t ch[CRSF_NUM_CHANNELS], const InputState& in);
    // At the end of the cycle: sound events, Special Functions, timers.
    void update(const uint16_t ch_out[CRSF_NUM_CHANNELS], const InputState& in, uint32_t now);

    // ── State (passed by loop()) ────────────────────────────────────────────
    void setThrottleWarn(bool w) { _thr_warn = w; }
    void setTxCut(bool c)        { _tx_cut = c; }
    void setSafeMode(bool m)     { _safe_mode = m; }
    void setDevice(uint16_t vid, uint16_t pid) { _vid = vid; _pid = pid; _plugged = true; }
    void setUnplugged() { _plugged = false; }          // the VID / PID of the last device stay
    bool throttleWarn() const { return _thr_warn; }
    bool txCut()        const { return _tx_cut; }
    bool safeMode()     const { return _safe_mode; }
    uint16_t deviceVid() const { return _vid; }
    uint16_t devicePid() const { return _pid; }

    uint16_t overriddenChannelMask() const;
    const TimerRT& timerRT(uint8_t i) const { return _timer_rt[i < MAX_TIMERS ? i : 0]; }
    // Logic switches: once per cycle before mixing; prev = the output of the previous cycle. The result goes into in.logic.
    void     updateLogic(InputState& in, const uint16_t* prev, uint32_t now);
    uint16_t takeGvChanged() { uint16_t m = _gv_changed; _gv_changed = 0; return m; }   // the GVs modified by Adjust GV (for the panel)
    uint16_t logicState() const { return _lsev.state(); }

    // ── Timers ───────────────────────────────────────────────────────────────
    // Sets every timer to its configured start value and stops it.
    void resetTimers();
    void playTimerOver(uint8_t i);    // the sound of the expired timer (EdgeTX: timer 1/2/3 elapsed)
    void playLinkUp();                // first connection / return
    // Restarting a timer (new or deleted timer, change of type or start value).
    void resetTimer(uint8_t i);
    // After editing. full_reset: new/deleted timer or change of type -> restarts like the original;
    // otherwise the value of a count-down that is not running follows the configured start value.
    void timerConfigChanged(uint8_t i, bool full_reset);

    // ── Failsafe capture ─────────────────────────────────────────────────────
    // Captures the current output as the Fixed value failsafe: first..first+count-1.
    void captureFailsafe(uint8_t first, uint8_t count);

    // ── Library: radios (input profiles) and their models (library.h) ─────────────────────────────────────────
    Library* library() { return _lib; }
    bool storeAvailable() const { return _lib && _lib->available(); }
    uint16_t curRadio() const { return _radio; }
    uint16_t curModel() const { return _model; }
    const char* radioName() const { return _radio_name; }
    const char* modelName() const { return _model_name; }
    // Loading a radio (the controls, the calibration) and its most recently used model (or the first).
    // persist = false: at start-up / on device connection it is not marked dirty (no write during USB traffic).
    bool loadRadio(uint16_t r, bool send_model_id, bool persist = true);
    bool loadModel(uint16_t m, bool send_model_id, bool persist = true);
    // Saving: the active radio + model. If there is no active radio: creates a new one (bound to the connected device),
    // if there is no active model: a new one under the radio.
    SaveResult saveActive();
    // New radio: kind 0 = bound to the connected USB device, 1 = the radio's own buttons / pots (panel, virtual;
    // without an external input), 2 = manual (copy of the current controls). Loads it and saves an initial model under it.
    enum RadioKind : uint8_t { RADIO_USB = 0, RADIO_BUILTIN = 1, RADIO_MANUAL = 2 };
    uint16_t newRadio(const char* name, uint8_t kind);
    uint16_t addUsbRadio(const char* name);
    uint16_t newModel(const char* name, bool copyCurrent);              // under the active radio; loads it
    bool deleteRadio(uint16_t r);
    bool renameRadio(uint16_t r, const char* name);
    bool bindRadio(uint16_t r);                                         // binds it to the connected device
    bool deleteModel(uint16_t m);
    bool renameModel(uint16_t m, const char* name);
    bool setModelImage(uint16_t r, uint16_t m, const char* name);   // picture of the saved model; the live one too if it is loaded
    void ensureBuiltinRadio();        // in an empty library: a "BUILT-IN" radio (the own buttons / pots) and a model (does not load it)
    bool onDeviceConnected(uint16_t vid, uint16_t pid);                 // loading the radio bound to the device (if there is one; otherwise the current one stays)
    // Defaults without a saved radio / model (inputs and mixers according to the input mode)
    void applyNoProfileDefaults();
    void persistActiveOutput();       // writes the model's output (profile_out) into the active model's file
    void defaultModel(ModelData& md, bool builtin) const;
    // Rules for names: A-Z, 0-9, "- _ . :" and space, at most 15 characters.
    static bool sanitizeName(const char* in, char* out, size_t out_sz);
    void companionLibraryChanged();   // the web editor rewrote the library (refreshing the list / names)

private:
    ConfigManager* _cfg   = nullptr;
    CRSFEngine*    _crsf  = nullptr;
    InputManager*  _input = nullptr;
    Library*       _lib   = nullptr;
    ChannelMixer*  _mixer = nullptr;
    VoiceSink*     _voice = nullptr;

    const uint16_t* _live = nullptr;     // the last output channels
    InputState      _in;

    bool _thr_warn = false, _tx_cut = false, _safe_mode = false;
    uint16_t _vid = 0, _pid = 0; bool _plugged = false;

    TimerRT  _timer_rt[MAX_TIMERS];
    uint32_t _timer_last_ms = 0;
    bool     _sf_was[MAX_SPECIAL_FUNCS] = {};
    uint32_t _say_at[MAX_SPECIAL_FUNCS] = {};   // Say value: time of the last announcement (for the repeat)
    uint32_t _now = 0;
    void     sayTelem(uint8_t sensor);
    bool     _trig_was[MAX_SOUND_TRIGGERS] = {};
    struct TAlarmRT { uint32_t since = 0, last = 0; } _ta[TELEM_MAX_ALARMS];   // state of the telemetry alarms
    void checkTelemAlarms(uint32_t now);
    LogicEval _lsev;

    bool     _voice_link_was = false, _voice_thr_warn_was = false, _link_was_found = false, _link_ever = false;
    uint8_t  _voice_sig_tier = 0;      // 0 good, 1 weak, 2 critical

    int8_t   _last_trim[TRIM_MAX] = {};
    bool     _trim_init = false;

    bool     _activity_init = false;
    uint32_t _last_buttons_seen = 0;
    uint16_t _last_virt_seen = 0;
    uint32_t _last_vax_seen = 0;
    uint32_t _last_pbtn_seen = 0;
    int16_t  _last_pax_seen[PANEL_SLOTS] = {};
    int16_t  _last_axes_seen[MAX_INPUT_AXES] = {};
    uint32_t _last_activity_ms = 0, _last_inactivity_alarm_ms = 0;

    uint16_t    _radio = 0, _model = 0;                     // the active radio and model (0 = not saved)
    char        _radio_name[LIB_NAME] = {}, _model_name[LIB_NAME] = {};
    void        setActive(uint16_t r, const char* rname, uint16_t m, const char* mname);

    void playEvent(SoundEvent se);
    void checkSoundTriggers(const InputState& in);
    void checkTrimEvents();
    void checkInactivity(const InputState& in, uint32_t now);
    bool sfTriggerActive(const SpecialFunction& f, const InputState& in, const uint16_t* chv = nullptr) const;
    bool sfConditionMet(const SpecialFunction& f, const InputState& in, const uint16_t* chv = nullptr) const;
    void tickSpecialFunctions(const InputState& in);
    void fillLs(LsInputs& x, const InputState& in, const uint16_t* chv, WireTelem& t, int32_t* tv, uint32_t now) const;
    void adjustGv(const SpecialFunction& f, const InputState& in, bool edge);
    uint16_t _gv_changed = 0;
    void tickTimers(uint32_t now);
};
