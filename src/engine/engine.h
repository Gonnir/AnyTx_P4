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
               Library* lib, ChannelMixer* mixer, VoiceSink* voice);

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
    uint16_t takeGvChanged() { uint16_t m = _gv_changed; _gv_changed = 0; return m; }   // az Adjust GV által módosított GV-k (a panelnek)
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

    // ── Könyvtár: rádiók (input-profilok) és modelljeik (library.h) ─────────────────────────────────────────
    Library* library() { return _lib; }
    bool storeAvailable() const { return _lib && _lib->available(); }
    uint16_t curRadio() const { return _radio; }
    uint16_t curModel() const { return _model; }
    const char* radioName() const { return _radio_name; }
    const char* modelName() const { return _model_name; }
    // Rádió betöltése (a vezérlők, a kalibráció) és a legutóbb használt modelljéé (vagy az elsőé).
    // persist = false: induláskor / eszközcsatlakozáskor nem jelöl szennyezettnek (nincs írás USB-forgalom közben).
    bool loadRadio(uint16_t r, bool send_model_id, bool persist = true);
    bool loadModel(uint16_t m, bool send_model_id, bool persist = true);
    // Mentés: az aktív rádió + modell. Ha nincs aktív rádió: újat hoz létre (a csatlakoztatott eszközhöz kötve),
    // ha nincs aktív modell: újat a rádió alatt.
    SaveResult saveActive();
    // Új rádió: kind 0 = a csatlakoztatott USB-eszközhöz kötve, 1 = a rádió saját gombjai / potjai (panel, virtuális;
    // külső bemenet nélkül), 2 = kézi (a mostani vezérlők másolata). Betölti, és egy kezdő modellt is ment alá.
    enum RadioKind : uint8_t { RADIO_USB = 0, RADIO_BUILTIN = 1, RADIO_MANUAL = 2 };
    uint16_t newRadio(const char* name, uint8_t kind);
    uint16_t newModel(const char* name, bool copyCurrent);              // az aktív rádió alá; betölti
    bool deleteRadio(uint16_t r);
    bool renameRadio(uint16_t r, const char* name);
    bool bindRadio(uint16_t r);                                         // a csatlakoztatott eszközhöz köti
    bool deleteModel(uint16_t m);
    bool renameModel(uint16_t m, const char* name);
    bool setModelImage(uint16_t r, uint16_t m, const char* name);   // a mentett modell képe; a betöltöttnél az élő is
    void ensureBuiltinRadio();        // üres könyvtárban: egy "BUILT-IN" rádió (a saját gombok / potok) és egy modell (nem tölti be)
    void onDeviceConnected(uint16_t vid, uint16_t pid);                 // az eszközhöz kötött rádió betöltése (ha van; különben marad a mostani)
    // Alapértékek mentett rádió / modell nélkül (az üzemmód szerinti bemenetek, keverők)
    void applyNoProfileDefaults();
    void persistActiveOutput();       // a modell kimenetét (profile_out) beírja az aktív modell fájljába
    void defaultModel(ModelData& md, bool builtin) const;
    // A nevek szabályai: A-Z, 0-9, "- _ . :" és szóköz, legfeljebb 15 karakter.
    static bool sanitizeName(const char* in, char* out, size_t out_sz);
    void companionLibraryChanged();   // a webes szerkesztő átírta a könyvtárat (lista / nevek frissítése)

private:
    ConfigManager* _cfg   = nullptr;
    CRSFEngine*    _crsf  = nullptr;
    InputManager*  _input = nullptr;
    Library*       _lib   = nullptr;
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

    int8_t   _last_trim[TRIM_MAX] = {};
    bool     _trim_init = false;

    bool     _activity_init = false;
    uint32_t _last_buttons_seen = 0;
    uint16_t _last_virt_seen = 0;
    uint32_t _last_vax_seen = 0;
    uint16_t _last_pbtn_seen = 0;
    int16_t  _last_pax_seen[PANEL_SLOTS] = {};
    int16_t  _last_axes_seen[MAX_INPUT_AXES] = {};
    uint32_t _last_activity_ms = 0, _last_inactivity_alarm_ms = 0;

    uint16_t    _radio = 0, _model = 0;                     // az aktív rádió és modell (0 = nincs mentve)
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
