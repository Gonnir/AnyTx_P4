#include "engine.h"
#include "home_files.h"
#include "../audio/edgetx_ids.h"
#include "say.h"
#include "anytx_link.h"

// ═══════════════════════════════════════════════════════════════════════════════
//  Az eredeti UIEngine logikája (ui.cpp) a kezelőfelület nélkül. A viselkedés szándékosan
//  azonos: ugyanazok a küszöbök, ugyanaz a hiszterézis, ugyanaz a sorrend.
// ═══════════════════════════════════════════════════════════════════════════════

void Engine::begin(ConfigManager* cfg, CRSFEngine* crsf, InputManager* input,
                   Library* lib, ChannelMixer* mixer, VoiceSink* voice) {
    _cfg = cfg; _crsf = crsf; _input = input; _lib = lib; _mixer = mixer; _voice = voice;
    resetTimers();
}

void Engine::playEvent(SoundEvent se) {
    if (_voice && se < SOUND_EVENT_COUNT) {
        uint16_t t = _cfg->cfg.sound.event_track[se];
        if (t) _voice->play(t);
    }
}

// Az EdgeTX hangcsomaghoz igazított változatok: ha az eseményhez az alapértelmezett hang tartozik,
// a csomag pontosabb fájlját játsszuk (a sajátra cserélt hangot nem bántjuk).
void Engine::playTimerOver(uint8_t i) {
    if (!_voice) return;
    uint16_t t = _cfg->cfg.sound.event_track[SE_TIMER_OVER];
    if (t == ETX_TIMER1_OVER) {                       // "timer 1 elapsed" -> a lejárt időzítő saját száma
        static const uint16_t OVR[MAX_TIMERS] = { ETX_TIMER1_OVER, ETX_TIMER2_OVER, ETX_TIMER3_OVER, ETX_WARNING };
        t = OVR[i < MAX_TIMERS ? i : 0];              // a csomagban 3 időzítő van: a 4. "warning"
    }
    if (t) _voice->play(t);
}
void Engine::playLinkUp() {
    if (!_voice) return;
    uint16_t t = _cfg->cfg.sound.event_track[SE_LINK_UP];
    if (t == ETX_TELEM_OK && !_link_ever) t = ETX_TELEM_CONN;   // első kapcsolódás: "telemetry connected"
    _link_ever = true;
    if (t) _voice->play(t);
}

// ── Hangesemények ────────────────────────────────────────────────────────────
void Engine::checkSoundTriggers(const InputState& in) {
    for (uint8_t i = 0; i < MAX_SOUND_TRIGGERS; i++) {
        const SoundTrigger& t = _cfg->cfg.sound.triggers[i];
        bool active = false;
        if (t.type == SourceType::BUTTON && t.index < in.num_buttons) {
            active = (in.buttons >> t.index) & 1u;
        } else if (t.type == SourceType::VIRT && t.index < MAX_VIRT_BUTTONS) {
            active = (in.virt >> t.index) & 1u;
        } else if (t.type == SourceType::PBTN && t.index < PANEL_BTNS) {
            active = in.panel_on && ((in.pbtn >> t.index) & 1u);
        } else if (t.type == SourceType::LOGIC && t.index < LS_MAX) {
            active = (in.logic >> t.index) & 1u;
        } else if (t.type == SourceType::PAXIS && t.index < PANEL_SLOTS) {
            int16_t v = in.panel_on ? in.pax[t.index] : 0;
            active = in.panel_on && (t.rising ? (v >= t.threshold) : (v <= t.threshold));
        } else if (t.type == SourceType::AXIS && t.index < in.num_axes) {
            int16_t v = in.axes[t.index];
            active = t.rising ? (v >= t.threshold) : (v <= t.threshold);
        }
        if (active && !_trig_was[i] && t.track) _voice->play(t.track);
        _trig_was[i] = active;
    }
}

void Engine::checkTrimEvents() {
    if (!_trim_init) {
        for (uint8_t i = 0; i < TRIM_MAX; i++) _last_trim[i] = _cfg->cfg.md.trims.v[i];
        _trim_init = true;
        return;
    }
    // Sok csatorna egyszerre (profilbetöltés, visszaállítás): az nem trimelés, ne csipogjon minden csatorna.
    uint8_t nchg = 0;
    for (uint8_t i = 0; i < TRIM_MAX; i++) if (_cfg->cfg.md.trims.v[i] != _last_trim[i]) nchg++;
    bool beeps = _voice && nchg <= 2;
    for (uint8_t i = 0; i < TRIM_MAX; i++) {
        int8_t t = _cfg->cfg.md.trims.v[i];
        if (t == _last_trim[i]) continue;
        // Csipogás minden lépésnél (a magasság a trim helyzetét követi), külön jelzés középen és a végeken.
        if (beeps && !((_cfg->cfg.md.trim_sound_off >> i) & 1u)) {
            if (t == 100 || t == -100) _voice->beep(BEEP_TRIM_LIMIT, t > 0 ? 1 : 0);
            else if (t == 0)           _voice->beep(BEEP_TRIM_CENTER, 0);
            else                       _voice->beep(BEEP_TRIM, (uint8_t)(t + 100));
        }
        // Bármelyik csatorna, bárhogyan jutott oda (trim-gomb vagy kézi szerkesztés): a jelzés
        // ugyanaz, mint egy valódi rádión - nem mondja meg, melyik csatorna, csak hogy elérte a határt.
        if (!((_cfg->cfg.md.trim_sound_off >> i) & 1u)) {
            if      (t == 100)  playEvent(SE_TRIM_MAX);
            else if (t == -100) playEvent(SE_TRIM_MIN);
            else if (t == 0)    playEvent(SE_TRIM_CENTER);
        }
        _last_trim[i] = t;
    }
}

void Engine::checkInactivity(const InputState& in, uint32_t now) {
    if (!_activity_init) {
        _last_buttons_seen = in.buttons;
        for (uint8_t i = 0; i < MAX_INPUT_AXES; i++) _last_axes_seen[i] = in.axes[i];
        _last_activity_ms = _last_inactivity_alarm_ms = now;
        _activity_init = true;
        return;
    }
    uint32_t vsum = 0; for (uint8_t i = 0; i < MAX_VIRT_AXES; i++) vsum = vsum * 31 + (uint16_t)in.vaxes[i];
    bool moved = (in.buttons != _last_buttons_seen) || (in.virt != _last_virt_seen) || (vsum != _last_vax_seen) || (in.pbtn != _last_pbtn_seen);
    _last_buttons_seen = in.buttons; _last_virt_seen = in.virt; _last_vax_seen = vsum; _last_pbtn_seen = in.pbtn;
    for (uint8_t i = 0; i < PANEL_SLOTS; i++) {
        if (abs((int32_t)in.pax[i] - _last_pax_seen[i]) > 1500) moved = true;
        _last_pax_seen[i] = in.pax[i];
    }
    for (uint8_t i = 0; i < in.num_axes && i < MAX_INPUT_AXES; i++) {
        // Kis tűrés: egy üresjáratban álló kar kalibrációs zaja ne számítson mozgásnak.
        if (abs((int32_t)in.axes[i] - _last_axes_seen[i]) > 1500) moved = true;
        _last_axes_seen[i] = in.axes[i];
    }
    if (moved) { _last_activity_ms = _last_inactivity_alarm_ms = now; return; }

    if (!_cfg->cfg.inactivity.enabled) return;
    uint32_t threshold_ms = (uint32_t)_cfg->cfg.inactivity.minutes * 60000UL;
    if (threshold_ms == 0) return;
    if (now - _last_activity_ms >= threshold_ms && now - _last_inactivity_alarm_ms >= threshold_ms) {
        playEvent(SE_INACTIVITY);
        _last_inactivity_alarm_ms = now;
    }
}

// ── Special Functions ────────────────────────────────────────────────────────
bool Engine::sfTriggerActive(const SpecialFunction& f, const InputState& in, const uint16_t* chv) const {
    // Csatorna-trigger: a csatorna kimeneti értéke százalékban. chv = a keverő kimenete (override-
    // kiértékeléskor, még az override-ok előtt), különben az előző ciklus kimenete.
    if (f.trig_type == SourceType::CHANNEL && f.trig_index < CRSF_NUM_CHANNELS) {
        const uint16_t* src = chv ? chv : _live;
        if (!src) return false;
        int32_t pct = ((int32_t)src[f.trig_index] - CRSF_CHANNEL_MID) * 200 /
                      (CRSF_CHANNEL_MAX - CRSF_CHANNEL_MIN);
        return f.trig_rising ? (pct >= f.trig_threshold) : (pct <= f.trig_threshold);
    }
    if (f.trig_type == SourceType::BUTTON && f.trig_index < in.num_buttons)
        return (in.buttons >> f.trig_index) & 1u;
    if (f.trig_type == SourceType::VIRT && f.trig_index < MAX_VIRT_BUTTONS)
        return (in.virt >> f.trig_index) & 1u;
    if (f.trig_type == SourceType::PBTN && f.trig_index < PANEL_BTNS)
        return in.panel_on && ((in.pbtn >> f.trig_index) & 1u);
    if (f.trig_type == SourceType::LOGIC && f.trig_index < LS_MAX)
        return (in.logic >> f.trig_index) & 1u;
    if (f.trig_type == SourceType::PAXIS && f.trig_index < PANEL_SLOTS) {
        if (!in.panel_on) return false;
        int16_t v = in.pax[f.trig_index];
        return f.trig_rising ? (v >= f.trig_threshold) : (v <= f.trig_threshold);
    }
    if (f.trig_type == SourceType::AXIS && f.trig_index < in.num_axes) {
        int16_t v = in.axes[f.trig_index];
        return f.trig_rising ? (v >= f.trig_threshold) : (v <= f.trig_threshold);
    }
    return false;
}

bool Engine::sfConditionMet(const SpecialFunction& f, const InputState& in, const uint16_t* chv) const {
    return sfTriggerActive(f, in, chv) == f.fire_active;
}

// Minden funkció (az Override Channel és a Volume kivételével) egyszer fut, abban a pillanatban,
// amikor a feltétel teljesülni kezd. Az Override Channel szintalapú, a keverés közben fut
// (applyOverrides), a Volume folyamatosan követi a tengelyt.
void Engine::tickSpecialFunctions(const InputState& in) {
    for (uint8_t i = 0; i < MAX_SPECIAL_FUNCS; i++) {
        const SpecialFunction& f = _cfg->cfg.md.sf[i];

        if (f.type == SFType::VOLUME) {
            _sf_was[i] = false;
            if (_voice && f.trig_type == SourceType::CHANNEL && _live && f.trig_index < CRSF_NUM_CHANNELS) {
                int32_t span = (int32_t)f.vol_max - (int32_t)f.vol_min;
                int32_t vol  = f.vol_min + ((int32_t)(_live[f.trig_index] - CRSF_CHANNEL_MIN) * span) /
                                           (CRSF_CHANNEL_MAX - CRSF_CHANNEL_MIN);
                _voice->setVolume((uint8_t)constrain(vol, 0L, 30L));
            } else if (_voice && f.trig_type == SourceType::PAXIS && f.trig_index < PANEL_SLOTS && in.panel_on) {
                int32_t span = (int32_t)f.vol_max - (int32_t)f.vol_min;
                int32_t vol  = f.vol_min + ((int32_t)(in.pax[f.trig_index] + 32768) * span) / 65535;
                _voice->setVolume((uint8_t)constrain(vol, 0L, 30L));
            } else if (_voice && f.trig_type == SourceType::AXIS && f.trig_index < in.num_axes) {
                int32_t span = (int32_t)f.vol_max - (int32_t)f.vol_min;
                int32_t vol  = f.vol_min + ((int32_t)(in.axes[f.trig_index] + 32768) * span) / 65535;
                _voice->setVolume((uint8_t)constrain(vol, 0L, 30L));
            }
            continue;
        }

        // Run Timer szintalapú: a timer addig számol, amíg a feltétel áll. A lejárt visszaszámláló
        // nem indul újra (és a "timer over" sem hangzik el minden ciklusban).
        if (f.type == SFType::TIMER_RUN) {
            _sf_was[i] = false;
            if (f.timer_idx < MAX_TIMERS) {
                TimerRT& tr = _timer_rt[f.timer_idx];
                bool done = _cfg->cfg.md.timers[f.timer_idx].kind == TimerKind::COUNTDOWN && tr.value_s <= 0;
                tr.running = sfConditionMet(f, in) && !done;
            }
            continue;
        }

        // Say value: az élre felolvas, és ha van ismétlés, amíg a feltétel áll, annyi másodpercenként újra
        if (f.type == SFType::SAY_VALUE) {
            bool met = sfConditionMet(f, in);
            if (met && (!_sf_was[i] || (f.timer_set_s && _now - _say_at[i] >= (uint32_t)f.timer_set_s * 1000u))) { sayTelem(f.override_ch); _say_at[i] = _now; }
            _sf_was[i] = met;
            continue;
        }
        if (f.type == SFType::ADJUST_GV) {
            bool met = sfConditionMet(f, in);
            bool edge = met && !_sf_was[i]; _sf_was[i] = met;
            if (met && (f.timer_idx != 2 || edge)) adjustGv(f, in, edge);
            continue;
        }
        if (f.type == SFType::NONE || f.type == SFType::OVERRIDE_CHANNEL) { _sf_was[i] = false; continue; }   // szintalapúak: lásd lent

        bool met  = sfConditionMet(f, in);
        bool edge = met && !_sf_was[i];
        _sf_was[i] = met;
        if (!edge) continue;

        switch (f.type) {
            case SFType::PLAY_SOUND:
                if (_voice && f.sound_track) _voice->play(f.sound_track);
                break;
            case SFType::TIMER_SET:
                if (f.timer_idx < MAX_TIMERS) {
                    TimerRT& tr = _timer_rt[f.timer_idx];
                    tr.value_s = f.timer_set_s; tr.accum_ms = 0; tr.last_min = 0;
                }
                break;
            case SFType::TIMER_START:
                if (f.timer_idx < MAX_TIMERS) _timer_rt[f.timer_idx].running = true;
                break;
            case SFType::TIMER_STOP:
                if (f.timer_idx < MAX_TIMERS) _timer_rt[f.timer_idx].running = false;
                break;
            case SFType::TIMER_RESET:
                if (f.timer_idx < MAX_TIMERS) {
                    const TimerDef& td = _cfg->cfg.md.timers[f.timer_idx];
                    TimerRT&        tr = _timer_rt[f.timer_idx];
                    tr.value_s = (td.kind == TimerKind::COUNTDOWN) ? td.start_s : 0;
                    tr.accum_ms = 0; tr.last_min = 0;
                    static const uint16_t RS[3] = { ETX_TIMER1_RESET, ETX_TIMER2_RESET, ETX_TIMER3_RESET };
                    if (_voice && td.enabled && f.timer_idx < 3) _voice->play(RS[f.timer_idx]);   // "timer N reset"
                }
                break;
            default: break;
        }
    }
}

uint16_t Engine::overriddenChannelMask() const {
    if (_mixer && _mixer->inFailsafe()) return 0;   // failsafe-ben az override sem érvényes
    uint16_t mask = 0;
    for (uint8_t i = 0; i < MAX_SPECIAL_FUNCS; i++) {
        const SpecialFunction& f = _cfg->cfg.md.sf[i];
        if (f.type != SFType::OVERRIDE_CHANNEL) continue;
        if (f.override_ch >= CRSF_NUM_CHANNELS) continue;
        if (sfConditionMet(f, _in)) mask |= (uint16_t)(1u << f.override_ch);
    }
    return mask;
}

void Engine::applyOverrides(uint16_t ch[CRSF_NUM_CHANNELS], const InputState& in) {
    // A beállított failsafe-érték arra való, hogy a csatorna szándékosan egy adott helyre kerüljön,
    // ha a link elveszett - egy éppen aktív override nem írhatja felül.
    if (_mixer && _mixer->inFailsafe()) return;

    for (uint8_t i = 0; i < MAX_SPECIAL_FUNCS; i++) {
        const SpecialFunction& f = _cfg->cfg.md.sf[i];
        if (f.type != SFType::OVERRIDE_CHANNEL) continue;
        if (f.override_ch >= CRSF_NUM_CHANNELS) continue;
        if (!sfConditionMet(f, in, ch)) continue;
        int32_t v = CRSF_CHANNEL_MID + ((int32_t)f.override_pct * (CRSF_CHANNEL_MAX - CRSF_CHANNEL_MIN)) / 200;
        ch[f.override_ch] = (uint16_t)constrain(v, (long)CRSF_CHANNEL_MIN, (long)CRSF_CHANNEL_MAX);
    }
}

// ── Timerek ──────────────────────────────────────────────────────────────────
// Minden ciklusban számolnak, akármi is van a panelen: a háttérben futó visszaszámláló is időben lejár.
void Engine::tickTimers(uint32_t now) {
    uint32_t dt = now - _timer_last_ms;
    _timer_last_ms = now;
    if (dt > 500) dt = 500;   // első hívás vagy hosszú megakadás: ne ugorjon előre

    for (uint8_t i = 0; i < MAX_TIMERS; i++) {
        const TimerDef& td = _cfg->cfg.md.timers[i];
        if (!td.enabled) continue;
        TimerRT& tr = _timer_rt[i];
        if (!tr.running) continue;
        bool minute_call = _cfg->cfg.md.timer_minute_call[i];

        tr.accum_ms += dt;
        while (tr.accum_ms >= 1000) {
            tr.accum_ms -= 1000;
            if (td.kind == TimerKind::COUNTDOWN) {
                if (tr.value_s > 0) tr.value_s--;
                if (tr.value_s > 0 && tr.value_s <= 30 && _voice) _voice->beep(BEEP_COUNTDOWN, (uint8_t)tr.value_s);   // a kijelző dönti el, hány mp-től szól
                if (tr.value_s <= 0) {
                    tr.value_s = 0;
                    tr.running = false;
                    playTimerOver(i);
                } else if (minute_call && tr.value_s % 60 == 0) {
                    uint16_t mins = (uint16_t)(tr.value_s / 60);   // hátralévő percek
                    if (mins != tr.last_min) {
                        tr.last_min = mins;
                        if (_voice && mins <= 99) {
                            _voice->play(SPOKEN_NUMBER_BASE + mins);   // kimondott szám
                            uint16_t t = _cfg->cfg.sound.event_track[mins == 1 ? SE_MIN_CALL : SE_MINS_CALL];
                            if (t) _voice->play(t);                    // "minute" / "minutes"
                        }
                    }
                }
            } else {
                tr.value_s++;
                uint16_t mins = (uint16_t)(tr.value_s / 60);
                if (minute_call && tr.value_s % 60 == 0 && mins > 0 && mins != tr.last_min) {
                    tr.last_min = mins;
                    if (_voice && mins <= 99) {
                        _voice->play(SPOKEN_NUMBER_BASE + mins);
                        uint16_t t = _cfg->cfg.sound.event_track[mins == 1 ? SE_MIN_CALL : SE_MINS_CALL];
                        if (t) _voice->play(t);
                    }
                }
            }
        }
    }
}

void Engine::resetTimer(uint8_t i) {
    if (i >= MAX_TIMERS) return;
    _timer_rt[i] = TimerRT{};
    const TimerDef& td = _cfg->cfg.md.timers[i];
    if (td.enabled && td.kind == TimerKind::COUNTDOWN) _timer_rt[i].value_s = td.start_s;
}

void Engine::resetTimers() {
    for (uint8_t i = 0; i < MAX_TIMERS; i++) resetTimer(i);
}

void Engine::timerConfigChanged(uint8_t i, bool full_reset) {
    if (i >= MAX_TIMERS) return;
    const TimerDef& td = _cfg->cfg.md.timers[i];
    if (!td.enabled) { _timer_rt[i] = TimerRT{}; return; }
    if (full_reset)  { resetTimer(i); return; }
    TimerRT& tr = _timer_rt[i];
    if (!tr.running && td.kind == TimerKind::COUNTDOWN) { tr.value_s = td.start_s; tr.accum_ms = 0; tr.last_min = 0; }
}

// ── Failsafe-rögzítés ────────────────────────────────────────────────────────
void Engine::captureFailsafe(uint8_t first, uint8_t count) {
    if (!_live) return;
    for (uint8_t i = first; i < CRSF_NUM_CHANNELS && i < (uint16_t)first + count; i++) {
        int32_t pct = map((int32_t)_live[i], CRSF_CHANNEL_MIN, CRSF_CHANNEL_MAX, -100, 100);
        _cfg->cfg.md.out[i].fs_value = (int8_t)constrain(pct, -100, 100);
        _cfg->cfg.md.out[i].fs_mode  = 1;
    }
    _cfg->markDirty();
}

// ── Ciklusonkénti frissítés ──────────────────────────────────────────────────
void Engine::update(const uint16_t ch_out[CRSF_NUM_CHANNELS], const InputState& in, uint32_t now) {
    _live = ch_out;
    _in   = in;
    _now  = now;

    // A Model ID-t minden alkalommal újra elküldjük, amikor a modul (újra) felbukkan: egy resetelt
    // modul 0-s Model ID-val tér vissza, amíg nem kap újat (ugyanaz az ok, mint az EdgeTX-nél).
    {
        bool found = _crsf->deviceFound();
        if (found && !_link_was_found) _crsf->sendModelId(_cfg->cfg.md.model_id);
        _link_was_found = found;
    }

    if (_voice) {
        bool link = _crsf->deviceFound();
        if (link != _voice_link_was) {
            if (link) playLinkUp(); else playEvent(SE_LINK_LOST);
            _voice_link_was = link;
        }

        // Az indulási gáz-figyelmeztetés abban a pillanatban, amikor először megjelenik.
        if (_thr_warn != _voice_thr_warn_was) {
            if (_thr_warn) playEvent(SE_THR_WARN);
            _voice_thr_warn_was = _thr_warn;
        }

        // Linkminőség-szintek hiszterézissel, hogy a küszöb körül ingadozó érték ne váltogasson.
        // Csak a romlást mondja be, a javulás néma.
        LinkStats ls = _crsf->linkStats();
        if (ls.valid) {
            uint8_t tier = _voice_sig_tier;
            switch (tier) {
                case 0: if (ls.lq < 50) tier = 2; else if (ls.lq < 70) tier = 1; break;
                case 1: if (ls.lq < 50) tier = 2; else if (ls.lq >= 80) tier = 0; break;
                default: if (ls.lq >= 60) tier = 1; break;   // kritikusból
            }
            if (tier > _voice_sig_tier) playEvent(tier == 2 ? SE_SIG_CRIT : SE_SIG_LOW);
            _voice_sig_tier = tier;
        }

        checkSoundTriggers(in);
        checkTrimEvents();
        checkInactivity(in, now);
        checkTelemAlarms(now);
    }

    tickSpecialFunctions(in);
    tickTimers(now);
}

// ── Telemetria-riasztások ────────────────────────────────────────────────────
// Egy riasztás akkor szól, ha a szenzor friss és a feltétel 1 s-ig folyamatosan teljesül; amíg fennáll,
// 15 s-onként ismétlődik. Nincs friss adat (pl. a vevő elveszett): nem szól, és újraindul a figyelés
// (a kapcsolatvesztést a saját eseménye jelzi).
void Engine::sayTelem(uint8_t sensor) {
    if (!_voice || !_crsf) return;
    WireTelem t = _crsf->telemetry(_now); int32_t v;
    if (!telem_get(t, sensor, &v)) { _voice->play(ETX_TELEM_LOST); return; }       // nincs friss adat: "telemetry lost"
    uint16_t seq[SAY_MAX]; int n = say_value(sensor, v, seq, SAY_MAX);
    for (int k = 0; k < n; k++) _voice->play(seq[k]);
}

void Engine::fillLs(LsInputs& x, const InputState& in, const uint16_t* chv, WireTelem& t, int32_t* tv, uint32_t now) const {
    x.in = &in; x.chv = chv;
    if (_crsf) { t = _crsf->telemetry(now); x.tm = &t; }
    for (uint8_t i = 0; i < MAX_TIMERS; i++) tv[i] = _timer_rt[i].value_s;
    x.timer = tv;
    x.inp = _mixer ? _mixer->inputValues() : nullptr;
    x.trims = _cfg->cfg.md.trims.v; x.gv = _cfg->cfg.md.gv;
}

void Engine::updateLogic(InputState& in, const uint16_t* prev, uint32_t now) {
    LsInputs x; WireTelem t{}; int32_t tv[MAX_TIMERS];
    fillLs(x, in, prev, t, tv, now);
    in.logic = _lsev.update(_cfg->cfg.md.ls, x, now);
}

// Adjust GV (EdgeTX): érték és forrás szintalapú (amíg a feltétel áll), a léptetés az élre
void Engine::adjustGv(const SpecialFunction& f, const InputState& in, bool edge) {
    if (f.override_ch >= GVAR_MAX) return;
    WireGVar& g = _cfg->cfg.md.gv[f.override_ch];
    int32_t v = g.value, k = (int16_t)f.sound_track;
    if (f.timer_idx == 0) v = k;
    else if (f.timer_idx == 1) {
        LsInputs x; WireTelem t{}; int32_t tv[MAX_TIMERS]; fillLs(x, in, _live, t, tv, _now);
        int32_t s; if (!LogicEval::analog(f.vol_min, f.vol_max, x, &s)) return;
        v = g.prec ? s * 10 : s;
    } else if (edge) v += k;
    else return;
    v = constrain(v, (int32_t)g.min, (int32_t)g.max);
    if (v != g.value) { g.value = (int16_t)v; _gv_changed |= (uint16_t)(1u << f.override_ch); _cfg->markDirty(); }
}

void Engine::checkTelemAlarms(uint32_t now) {
    WireTelem t = _crsf->telemetry(now);
    for (uint8_t i = 0; i < TELEM_MAX_ALARMS; i++) {
        const WireTAlarm& a = _cfg->cfg.md.talarm[i];
        int32_t v; bool on = false;
        if (a.sensor && telem_get(t, a.sensor, &v)) on = a.above ? v > a.value : v < a.value;
        TAlarmRT& r = _ta[i];
        if (!on) { r.since = 0; r.last = 0; continue; }
        if (!r.since) { r.since = now ? now : 1; continue; }
        if (now - r.since < 1000) continue;
        if (r.last && now - r.last < 15000) continue;
        r.last = now ? now : 1;
        if (a.track) _voice->play(a.track); else _voice->beep(BEEP_ALERT, 0);
    }
}

// ── Profilok ─────────────────────────────────────────────────────────────────
void Engine::setActive(uint16_t r, const char* rname, uint16_t m, const char* mname) {
    char rn[sizeof _radio_name], mn[sizeof _model_name];               // a hívó gyakran a saját tárunkat adja: előbb másolat
    snprintf(rn, sizeof rn, "%s", r && rname ? rname : ""); snprintf(mn, sizeof mn, "%s", r && m && mname ? mname : "");
    _radio = r; _model = r ? m : 0;
    memcpy(_radio_name, rn, sizeof rn); memcpy(_model_name, mn, sizeof mn);
    if (_cfg && (_cfg->cfg.last_radio != _radio || _cfg->cfg.last_model != _model)) {   // újraindítás után is ezt töltjük be
        _cfg->cfg.last_radio = _radio; _cfg->cfg.last_model = _model; _cfg->markDirty();
    }
    if (_lib && _radio && _model) _lib->setLastModel(_radio, _model);
}

bool Engine::loadRadio(uint16_t r, bool send_model_id, bool persist) {
    if (!_lib) return false;
    FsHold hold;                                          // az új rádió és a régi modell együtt ne vezéreljen
    RadioData* rd = new RadioData(); char nm[LIB_NAME] = {}; uint16_t last = 0;
    bool ok = _lib->loadRadio(r, *rd, nm, nullptr, nullptr, &last);
    if (ok) {
        _cfg->cfg.rd = *rd;
        setActive(r, nm, 0, nullptr);
        // a legutóbbi modell, különben az első, különben alapértékek (mentetlen)
        if (!(last && loadModel(last, send_model_id, persist))) {
            LibItem first; int tot = 0;
            if (!(_lib->listModels(r, &first, 1, 0, &tot) == 1 && loadModel(first.id, send_model_id, persist))) {
                defaultModel(_cfg->cfg.md, _cfg->cfg.rd.panel_io_on); _lsev.reset(); resetTimers();
                if (send_model_id) _crsf->sendModelId(_cfg->cfg.md.model_id);
            }
        }
        if (persist) _cfg->markDirty();
    }
    delete rd; return ok;
}

bool Engine::loadModel(uint16_t m, bool send_model_id, bool persist) {
    if (!_lib || !_radio) return false;
    ModelData* md = new ModelData(); char nm[LIB_NAME] = {};
    bool ok = _lib->loadModel(_radio, m, *md, nm);
    if (ok) {
        _cfg->cfg.md = *md;
        _lsev.reset();                                    // a logikai kapcsolók állapota (késleltetés, sticky) a modellé
        resetTimers();
        if (persist) _cfg->markDirty();
        if (send_model_id) _crsf->sendModelId(_cfg->cfg.md.model_id);   // azonnal, nem csak a következő újracsatlakozáskor
        setActive(_radio, _radio_name, m, nm);
    }
    delete md; return ok;
}

SaveResult Engine::saveActive() {
    if (!storeAvailable()) return SaveResult::FAILED;
    if (!_radio) {                                        // még nincs rádió: a csatlakoztatott eszközhöz kötött újat
        char nm[LIB_NAME]; snprintf(nm, sizeof nm, _vid ? "USB %04X:%04X" : "Radio", _vid, _pid);
        uint16_t r = _lib->newRadio(_vid ? _vid : MANUAL_VID, _vid ? _pid : 0, nm, _cfg->cfg.rd);
        if (!r) return SaveResult::FAILED;
        setActive(r, nm, 0, nullptr);
    } else {                                              // a kötést (VID/PID) megtartja
        RadioData* tmp = new RadioData(); uint16_t v = MANUAL_VID, p = 0;
        bool had = _lib->loadRadio(_radio, *tmp, nullptr, &v, &p); delete tmp;
        if (!had || !_lib->saveRadio(_radio, v, p, _radio_name, _model, _cfg->cfg.rd)) return SaveResult::FAILED;
    }
    if (!_model) {
        char nm[24]; snprintf(nm, sizeof nm, "MODEL %d", _lib->modelCount(_radio) + 1);
        uint16_t m = _lib->newModel(_radio, nm, _cfg->cfg.md);
        if (!m) return SaveResult::FAILED;
        setActive(_radio, _radio_name, m, nm);
        return SaveResult::OK;
    }
    return _lib->saveModel(_radio, _model, _model_name, _cfg->cfg.md) ? SaveResult::OK : SaveResult::FAILED;
}

uint16_t Engine::newRadio(const char* name, uint8_t kind) {
    if (!storeAvailable()) return 0;
    if (kind == RADIO_USB && !_vid) return 0;                           // nincs csatlakoztatott eszköz
    FsHold hold;                                          // mint a loadRadio-nál
    char nm[LIB_NAME];
    if (!sanitizeName(name, nm, sizeof nm)) snprintf(nm, sizeof nm, kind == RADIO_BUILTIN ? "BUILT-IN" : kind == RADIO_USB ? "USB %04X:%04X" : "DEVICE", _vid, _pid);
    RadioData* rd = new RadioData();
    if (kind == RADIO_MANUAL) *rd = _cfg->cfg.rd;
    if (kind == RADIO_BUILTIN) rd->panel_io_on = true;                    // a saját gombok / potok
    uint16_t r = _lib->newRadio(kind == RADIO_USB ? _vid : MANUAL_VID, kind == RADIO_USB ? _pid : 0, nm, *rd);
    if (r) {
        _cfg->cfg.rd = *rd; setActive(r, nm, 0, nullptr);
        ModelData* md = new ModelData(); defaultModel(*md, kind == RADIO_BUILTIN);
        char mn[LIB_NAME] = "MODEL 1"; uint16_t m = _lib->newModel(r, mn, *md);
        _cfg->cfg.md = *md; delete md; _lsev.reset(); resetTimers();
        if (m) setActive(r, nm, m, mn);
        _cfg->markDirty();
    }
    delete rd; return r;
}

uint16_t Engine::newModel(const char* name, bool copyCurrent) {
    if (!storeAvailable()) return 0;
    if (!_radio && saveActive() != SaveResult::OK) return 0;       // előbb legyen rádió (és benne a mostani modell)
    char nm[24]; if (!sanitizeName(name, nm, LIB_NAME)) snprintf(nm, sizeof nm, "MODEL %d", _lib->modelCount(_radio) + 1);
    ModelData* md = new ModelData();
    if (copyCurrent) *md = _cfg->cfg.md; else defaultModel(*md, _cfg->cfg.rd.panel_io_on);
    uint16_t m = _lib->newModel(_radio, nm, *md);
    if (m) { _cfg->cfg.md = *md; _lsev.reset(); resetTimers(); _cfg->markDirty(); setActive(_radio, _radio_name, m, nm); }
    delete md; return m;
}

bool Engine::deleteRadio(uint16_t r) {
    if (!_lib) return false;
    {   LibItem it[16]; int tot = 0;                      // a modellek saját kezdőképernyői is
        for (int off = 0; ; off += 16) { int n = _lib->listModels(r, it, 16, off, &tot); for (int k = 0; k < n; k++) HomeFiles::remove(r, it[k].id); if (n < 16) break; } }
    if (!_lib->deleteRadio(r)) return false;
    if (r == _radio) setActive(0, nullptr, 0, nullptr);
    return true;
}
bool Engine::renameRadio(uint16_t r, const char* name) {
    char nm[LIB_NAME];
    if (!_lib || !sanitizeName(name, nm, sizeof nm) || !_lib->renameRadio(r, nm)) return false;
    if (r == _radio) snprintf(_radio_name, sizeof _radio_name, "%s", nm);
    return true;
}
bool Engine::bindRadio(uint16_t r) { return _lib && _vid && _lib->bindRadio(r, _vid, _pid); }
bool Engine::deleteModel(uint16_t m) {
    if (!_lib || !_radio || !_lib->deleteModel(_radio, m)) return false;
    HomeFiles::remove(_radio, m);
    if (m == _model) setActive(_radio, _radio_name, 0, nullptr);
    return true;
}
bool Engine::setModelImage(uint16_t r, uint16_t m, const char* name) {
    char b[MODEL_IMG_NAME] = {}; if (name) strncpy(b, name, MODEL_IMG_NAME - 1);
    if (!img_name_ok(b, sizeof b) || !_lib) return false;
    if (!_lib->setModelImage(r, m, b)) return false;
    if (r == _radio && m == _model) { memcpy(_cfg->cfg.md.image, b, sizeof b); _cfg->markDirty(); }
    return true;
}
bool Engine::renameModel(uint16_t m, const char* name) {
    char nm[LIB_NAME];
    if (!_lib || !_radio || !sanitizeName(name, nm, sizeof nm) || !_lib->renameModel(_radio, m, nm)) return false;
    if (m == _model) snprintf(_model_name, sizeof _model_name, "%s", nm);
    return true;
}

void Engine::ensureBuiltinRadio() {
    if (!storeAvailable()) return;
    LibItem it; int tot = 0; _lib->listRadios(&it, 1, 0, &tot);
    if (tot) return;
    RadioData* rd = new RadioData(); rd->panel_io_on = true;
    uint16_t r = _lib->newRadio(MANUAL_VID, 0, "BUILT-IN", *rd);
    if (r) { ModelData* md = new ModelData(); defaultModel(*md, true); _lib->newModel(r, "MODEL 1", *md); delete md; }
    delete rd;
}

void Engine::onDeviceConnected(uint16_t vid, uint16_t pid) {
    uint16_t r = _lib ? _lib->findRadio(vid, pid) : 0;
    if (r && r != _radio) loadRadio(r, true, false);                    // nincs hozzá kötött rádió: marad a mostani (pl. a beépített)
}

bool Engine::sanitizeName(const char* in, char* out, size_t out_sz) {
    if (!out || out_sz == 0) return false;
    size_t n = 0, max = out_sz - 1 < (size_t)(LIB_NAME - 1) ? out_sz - 1 : (size_t)(LIB_NAME - 1);
    for (; in && *in && n < max; in++) {
        char c = *in;
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        bool ok = (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == ':' || c == ' ';
        if (ok) out[n++] = c;
    }
    while (n > 0 && out[n - 1] == ' ') n--;
    out[n] = 0;
    return n > 0;
}

void Engine::defaultModel(ModelData& md, bool builtin) const { modelDefaults(md, _cfg->cfg, builtin); }

void Engine::applyNoProfileDefaults() {
    _cfg->cfg.rd = RadioData();
    defaultModel(_cfg->cfg.md, false);
    _lsev.reset();
    resetTimers();
    setActive(0, nullptr, 0, nullptr);
}

// Az aktív modell fájljába csak a kimenetet írja (újraindítás előtt, hogy induláskor ugyanaz legyen)
void Engine::persistActiveOutput() {
    if (_lib && _radio && _model) _lib->setModelOut(_radio, _model, _cfg->cfg.md.profile_out);
}

void Engine::companionLibraryChanged() {
    if (!_lib) return;
    if (_radio && !_lib->radioExists(_radio)) { setActive(0, nullptr, 0, nullptr); return; }
    if (_radio && _model && !_lib->modelExists(_radio, _model)) setActive(_radio, _radio_name, 0, nullptr);
}
