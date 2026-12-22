#pragma once
#include <Arduino.h>
#include "config.h"
#include "config_manager.h"
#include "profiles.h"
#include "crsf.h"
#include "input.h"
#include "logic_eval.h"
#include "voice.h"

// ═══════════════════════════════════════════════════════════════════════════════
//  Engine – az AnyTx "agya" a kezelőfelület nélkül
//
//  Ez az eredeti UIEngine azon része, ami nem rajzolás: timerek, Special Functions,
//  hangesemények, trim-/inaktivitás-figyelés, override-ok, profilkezelés. A logika
//  szó szerint az eredetiből való, csak a joystick-menü és az OLED hiányzik belőle.
//  A kijelzést és a szerkesztést a panel végzi a link (link.h) segítségével.
// ═══════════════════════════════════════════════════════════════════════════════

enum class SaveResult : uint8_t { OK = 0, NO_TARGET, FAILED, FULL };

class Engine {
public:
    struct TimerRT {
        int32_t  value_s  = 0;    // aktuális érték, másodperc
        uint32_t accum_ms = 0;    // másodpercen belüli maradék
        bool     running  = false;
        uint16_t last_min = 0;    // az utoljára bemondott perc
    };

    void begin(ConfigManager* cfg, CRSFEngine* crsf, InputManager* input,
               ProfileStore* profiles, ChannelMixer* mixer, VoiceSink* voice);

    // ── Minden ciklusban ──────────────────────────────────────────────────────
    // Közvetlenül a keverés után, a csatornák kimenetre küldése előtt.
    void applyOverrides(uint16_t ch[CRSF_NUM_CHANNELS], const InputState& in);
    // A ciklus végén: hangesemények, Special Functions, timerek.
    void update(const uint16_t ch_out[CRSF_NUM_CHANNELS], const InputState& in, uint32_t now);

    // ── Állapot (a loop() adja át) ────────────────────────────────────────────
    void setThrottleWarn(bool w) { _thr_warn = w; }
    void setTxCut(bool c)        { _tx_cut = c; }
    void setSafeMode(bool m)     { _safe_mode = m; }
    void setDevice(uint16_t vid, uint16_t pid) { _vid = vid; _pid = pid; }
    bool throttleWarn() const { return _thr_warn; }
    bool txCut()        const { return _tx_cut; }
    bool safeMode()     const { return _safe_mode; }
    uint16_t deviceVid() const { return _vid; }
    uint16_t devicePid() const { return _pid; }

    uint16_t overriddenChannelMask() const;
    const TimerRT& timerRT(uint8_t i) const { return _timer_rt[i < MAX_TIMERS ? i : 0]; }
    // Logikai kapcsolók: ciklusonként a keverés előtt; prev = az előző ciklus kimenete. Az eredmény az in.logic-ba kerül.
    void     updateLogic(InputState& in, const uint16_t* prev, uint32_t now);
    uint16_t logicState() const { return _lsev.state(); }

    // ── Timerek ───────────────────────────────────────────────────────────────
    // Minden timert a konfigurált induló értékre állít és megállít.
    void resetTimers();
    void playTimerOver(uint8_t i);    // a lejárt időzítő hangja (EdgeTX: timer 1/2/3 elapsed)
    void playLinkUp();                // első kapcsolódás / visszatérés
    // Egy timer újraindítása (új vagy törölt timer, típus- vagy indulóérték-váltás).
    void resetTimer(uint8_t i);
    // Szerkesztés után. full_reset: új/törölt timer vagy típusváltás -> az eredetihez hasonlóan újraindul;
    // különben a nem futó visszaszámláló értéke követi a beállított induló értéket.
    void timerConfigChanged(uint8_t i, bool full_reset);

    // ── Failsafe-rögzítés ─────────────────────────────────────────────────────
    // A jelenlegi kimenetet rögzíti Fixed value failsafe-ként: first..first+count-1.
    void captureFailsafe(uint8_t first, uint8_t count);

    // ── Profilok ──────────────────────────────────────────────────────────────
    void refreshProfiles();
    uint8_t profileCount() const { return _pcount; }
    const ProfileInfo& profileAt(uint8_t i) const { return _plist[i]; }
    bool storeAvailable() const { return _prof && _prof->available(); }

    void setActiveProfile(uint16_t vid, uint16_t pid, const char* name);
    void setModelName(const char* n);
    bool activeProfile(uint16_t& vid, uint16_t& pid) const { vid = _active_vid; pid = _active_pid; return _active_valid; }
    const char* modelName() const { return _model_name; }

    // Betöltés: a vezérlő saját profilja csatlakozáskor (send_model_id = true: azonnal a modulnak).
    // persist = false: eszközcsatlakozáskor / induláskor nem jelöljük szennyezettnek a konfigurációt (nincs flash-írás USB-forgalom közben).
    bool loadProfile(uint16_t vid, uint16_t pid, bool send_model_id, bool persist = true);
    // "Save changes": az aktív profilba ment; ha nincs, a csatlakoztatott vezérlő profiljába.
    SaveResult saveActiveProfile();
    // Új, névvel ellátott slot-profil (üres névnél "Slot N").
    SaveResult saveNewProfile(const char* name);
    bool deleteProfile(uint16_t vid, uint16_t pid);
    bool renameProfile(uint16_t vid, uint16_t pid, const char* name);
    // Az eszközcsere / indulás utáni alapértelmezések (nincs mentett profil).
    void applyNoProfileDefaults();
    void persistActiveOutput();       // a profil kimenetét (profile_out) beírja az aktív profil fájljába

    // A "Slot" sorszámok és a név szabályai: A-Z, 0-9, "- _ . :" és szóköz, legfeljebb 13 karakter.
    static bool sanitizeName(const char* in, char* out, size_t out_sz);

    // ── AnyTxCompanion (soros beállító-link, lásd companion.h) ────────────────
    bool companionLoadProfile(uint16_t vid, uint16_t pid) { return loadProfile(vid, pid, false); }
    bool companionSaveActive() { return saveActiveProfile() == SaveResult::OK; }
    void companionProfilesChanged();

private:
    ConfigManager* _cfg   = nullptr;
    CRSFEngine*    _crsf  = nullptr;
    InputManager*  _input = nullptr;
    ProfileStore*  _prof  = nullptr;
    ChannelMixer*  _mixer = nullptr;
    VoiceSink*     _voice = nullptr;

    const uint16_t* _live = nullptr;     // az utolsó kimeneti csatornák
    InputState      _in;

    bool _thr_warn = false, _tx_cut = false, _safe_mode = false;
    uint16_t _vid = 0, _pid = 0;

    TimerRT  _timer_rt[MAX_TIMERS];
    uint32_t _timer_last_ms = 0;
    bool     _sf_was[MAX_SPECIAL_FUNCS] = {};
    uint32_t _say_at[MAX_SPECIAL_FUNCS] = {};   // Say value: az utolsó felolvasás ideje (ismétléshez)
    uint32_t _now = 0;
    void     sayTelem(uint8_t sensor);
    bool     _trig_was[MAX_SOUND_TRIGGERS] = {};
    struct TAlarmRT { uint32_t since = 0, last = 0; } _ta[TELEM_MAX_ALARMS];   // telemetria-riasztások állapota
    void checkTelemAlarms(uint32_t now);
    LogicEval _lsev;

    bool     _voice_link_was = false, _voice_thr_warn_was = false, _link_was_found = false, _link_ever = false;
    uint8_t  _voice_sig_tier = 0;      // 0 jó, 1 gyenge, 2 kritikus

    int8_t   _last_trim[CRSF_NUM_CHANNELS] = {};
    bool     _trim_init = false;

    bool     _activity_init = false;
    uint32_t _last_buttons_seen = 0;
    uint16_t _last_virt_seen = 0;
    uint32_t _last_vax_seen = 0;
    uint16_t _last_pbtn_seen = 0;
    int16_t  _last_pax_seen[PANEL_SLOTS] = {};
    int16_t  _last_axes_seen[MAX_INPUT_AXES] = {};
    uint32_t _last_activity_ms = 0, _last_inactivity_alarm_ms = 0;

    ProfileInfo _plist[MAX_PROFILES];
    uint8_t     _pcount = 0;
    char        _model_name[PROFILE_NAME_LEN] = {};
    bool        _active_valid = false;
    uint16_t    _active_vid = 0, _active_pid = 0;

    void playEvent(SoundEvent se);
    void checkSoundTriggers(const InputState& in);
    void checkTrimEvents();
    void checkInactivity(const InputState& in, uint32_t now);
    bool sfTriggerActive(const SpecialFunction& f, const InputState& in, const uint16_t* chv = nullptr) const;
    bool sfConditionMet(const SpecialFunction& f, const InputState& in, const uint16_t* chv = nullptr) const;
public:
    uint16_t dualRateMask(const InputState& in, const uint16_t* chv = nullptr) const;   // a mixer előtt (chv: az előző ciklus kimenete)
private:
    void tickSpecialFunctions(const InputState& in);
    void tickTimers(uint32_t now);
    void adoptProfile(uint16_t vid, uint16_t pid);
};
