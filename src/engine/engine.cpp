#include "engine.h"
#include "../audio/edgetx_ids.h"
#include "say.h"
#include "anytx_link.h"

// ═══════════════════════════════════════════════════════════════════════════════
//  Az eredeti UIEngine logikája (ui.cpp) a kezelőfelület nélkül. A viselkedés szándékosan
//  azonos: ugyanazok a küszöbök, ugyanaz a hiszterézis, ugyanaz a sorrend.
// ═══════════════════════════════════════════════════════════════════════════════

void Engine::begin(ConfigManager* cfg, CRSFEngine* crsf, InputManager* input,
                   ProfileStore* profiles, ChannelMixer* mixer, VoiceSink* voice) {
    _cfg = cfg; _crsf = crsf; _input = input; _prof = profiles; _mixer = mixer; _voice = voice;
    resetTimers();
    refreshProfiles();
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
        } else if (t.type == SourceType::PBTN && t.index < PANEL_IO_PINS) {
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
        for (uint8_t i = 0; i < CRSF_NUM_CHANNELS; i++) _last_trim[i] = _cfg->cfg.channels[i].trim;
        _trim_init = true;
        return;
    }
    // Sok csatorna egyszerre (profilbetöltés, visszaállítás): az nem trimelés, ne csipogjon minden csatorna.
    uint8_t nchg = 0;
    for (uint8_t i = 0; i < CRSF_NUM_CHANNELS; i++) if (_cfg->cfg.channels[i].trim != _last_trim[i]) nchg++;
    bool beeps = _voice && nchg <= 2;
    for (uint8_t i = 0; i < CRSF_NUM_CHANNELS; i++) {
        int8_t t = _cfg->cfg.channels[i].trim;
        if (t == _last_trim[i]) continue;
        // Csipogás minden lépésnél (a magasság a trim helyzetét követi), külön jelzés középen és a végeken.
        if (beeps && !((_cfg->cfg.trim_sound_off >> i) & 1u)) {
            if (t == 100 || t == -100) _voice->beep(BEEP_TRIM_LIMIT, t > 0 ? 1 : 0);
            else if (t == 0)           _voice->beep(BEEP_TRIM_CENTER, 0);
            else                       _voice->beep(BEEP_TRIM, (uint8_t)(t + 100));
        }
        // Bármelyik csatorna, bárhogyan jutott oda (trim-gomb vagy kézi szerkesztés): a jelzés
        // ugyanaz, mint egy valódi rádión - nem mondja meg, melyik csatorna, csak hogy elérte a határt.
        if (!((_cfg->cfg.trim_sound_off >> i) & 1u)) {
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
    if (f.trig_type == SourceType::PBTN && f.trig_index < PANEL_IO_PINS)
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
        const SpecialFunction& f = _cfg->cfg.sf[i];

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
                bool done = _cfg->cfg.timers[f.timer_idx].kind == TimerKind::COUNTDOWN && tr.value_s <= 0;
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
        if (f.type == SFType::NONE || f.type == SFType::OVERRIDE_CHANNEL || f.type == SFType::DUAL_RATE) { _sf_was[i] = false; continue; }   // szintalapúak: lásd lent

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
                    const TimerDef& td = _cfg->cfg.timers[f.timer_idx];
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

// Dual rate: a második rate-készletet használó csatornák (bit i = CH i+1). Szintalapú: amíg a feltétel áll.
// Csak azok a csatornák, amelyeken a dual rate be van kapcsolva (ChannelRate2::on).
uint16_t Engine::dualRateMask(const InputState& in, const uint16_t* chv) const {
    uint16_t want = 0;
    for (uint8_t i = 0; i < MAX_SPECIAL_FUNCS; i++) {
        const SpecialFunction& f = _cfg->cfg.sf[i];
        if (f.type != SFType::DUAL_RATE || f.override_ch > SF_DR_ALL) continue;
        if (!sfConditionMet(f, in, chv)) continue;
        want |= f.override_ch == SF_DR_ALL ? 0xFFFFu : (uint16_t)(1u << f.override_ch);
    }
    uint16_t on = 0;
    for (uint8_t i = 0; i < CRSF_NUM_CHANNELS; i++) if (_cfg->cfg.rate2[i].on) on |= (uint16_t)(1u << i);
    return want & on;
}

uint16_t Engine::overriddenChannelMask() const {
    if (_mixer && _mixer->inFailsafe()) return 0;   // failsafe-ben az override sem érvényes
    uint16_t mask = 0;
    for (uint8_t i = 0; i < MAX_SPECIAL_FUNCS; i++) {
        const SpecialFunction& f = _cfg->cfg.sf[i];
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
        const SpecialFunction& f = _cfg->cfg.sf[i];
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
        const TimerDef& td = _cfg->cfg.timers[i];
        if (!td.enabled) continue;
        TimerRT& tr = _timer_rt[i];
        if (!tr.running) continue;
        bool minute_call = _cfg->cfg.timer_minute_call[i];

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
    const TimerDef& td = _cfg->cfg.timers[i];
    if (td.enabled && td.kind == TimerKind::COUNTDOWN) _timer_rt[i].value_s = td.start_s;
}

void Engine::resetTimers() {
    for (uint8_t i = 0; i < MAX_TIMERS; i++) resetTimer(i);
}

void Engine::timerConfigChanged(uint8_t i, bool full_reset) {
    if (i >= MAX_TIMERS) return;
    const TimerDef& td = _cfg->cfg.timers[i];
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
        _cfg->cfg.channels[i].fs_value = (int8_t)constrain(pct, -100, 100);
        _cfg->cfg.channels[i].fs_mode  = FailsafeMode::VALUE;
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
        if (found && !_link_was_found) _crsf->sendModelId(_cfg->cfg.model_id);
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

void Engine::updateLogic(InputState& in, const uint16_t* prev, uint32_t now) {
    LsInputs x; x.in = &in; x.chv = prev;
    WireTelem t{}; if (_crsf) { t = _crsf->telemetry(now); x.tm = &t; }
    int32_t tv[MAX_TIMERS]; for (uint8_t i = 0; i < MAX_TIMERS; i++) tv[i] = _timer_rt[i].value_s; x.timer = tv;
    in.logic = _lsev.update(_cfg->cfg.ls, x, now);
}

void Engine::checkTelemAlarms(uint32_t now) {
    WireTelem t = _crsf->telemetry(now);
    for (uint8_t i = 0; i < TELEM_MAX_ALARMS; i++) {
        const WireTAlarm& a = _cfg->cfg.talarm[i];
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
void Engine::refreshProfiles() {
    _pcount = _prof ? _prof->list(_plist, MAX_PROFILES) : 0;
}

void Engine::setModelName(const char* n) {
    if (n && *n) { strncpy(_model_name, n, sizeof(_model_name) - 1); _model_name[sizeof(_model_name) - 1] = 0; }
    else           _model_name[0] = 0;
}

void Engine::setActiveProfile(uint16_t vid, uint16_t pid, const char* name) {
    _active_valid = (name && *name);
    _active_vid = vid; _active_pid = pid;
    setModelName(name);
    // Újraindítás után is ezt töltjük be (lustán kerül flash-be, mint minden más módosítás).
    if (_cfg && (_cfg->cfg.last_profile_valid != _active_valid ||
                 (_active_valid && (_cfg->cfg.last_profile_vid != vid || _cfg->cfg.last_profile_pid != pid)))) {
        _cfg->cfg.last_profile_valid = _active_valid;
        _cfg->cfg.last_profile_vid   = _active_valid ? vid : 0;
        _cfg->cfg.last_profile_pid   = _active_valid ? pid : 0;
        _cfg->markDirty();
    }
}

void Engine::adoptProfile(uint16_t vid, uint16_t pid) {
    for (uint8_t i = 0; i < _pcount; i++)
        if (_plist[i].vid == vid && _plist[i].pid == pid) { setActiveProfile(vid, pid, _plist[i].name); return; }
}

bool Engine::loadProfile(uint16_t vid, uint16_t pid, bool send_model_id, bool persist) {
    if (!_prof) return false;
    char nm[PROFILE_NAME_LEN] = {};
    _lsev.reset();                                    // a logikai kapcsolók állapota (késleltetés, sticky) a profilé
    if (!_prof->load(vid, pid, _cfg->cfg.channels, _cfg->cfg.cal, &_cfg->cfg.model_id, nm, sizeof(nm),
                     _cfg->cfg.sf, _cfg->cfg.timers, _cfg->cfg.timer_minute_call, &_cfg->cfg.trim_sound_off, &_cfg->cfg.panel_io_on, &_cfg->cfg.profile_out, _cfg->cfg.rate2, _cfg->cfg.chout, _cfg->cfg.talarm, _cfg->cfg.ls, _cfg->cfg.mixl))
        return false;
    resetTimers();
    if (persist) _cfg->markDirty();
    if (send_model_id) _crsf->sendModelId(_cfg->cfg.model_id);   // azonnal, nem csak a következő újracsatlakozáskor
    refreshProfiles();
    setActiveProfile(vid, pid, nm);
    return true;
}

SaveResult Engine::saveActiveProfile() {
    if (!storeAvailable()) return SaveResult::FAILED;
    refreshProfiles();
    // Az aktív profilba, ha van. Különben a csatlakoztatott vezérlő profiljába (mint az eredeti
    // "Save changes"), az esetleg átnevezett nevet megtartva.
    uint16_t vid, pid; const char* keep = nullptr;
    if (_active_valid) { vid = _active_vid; pid = _active_pid; keep = _model_name; }
    else if (_vid)     { vid = _vid; pid = _pid;
                         for (uint8_t i = 0; i < _pcount; i++) if (_plist[i].vid == vid && _plist[i].pid == pid) keep = _plist[i].name; }
    else return SaveResult::NO_TARGET;
    if (!_prof->exists(vid, pid) && _pcount >= MAX_PROFILES) return SaveResult::FULL;
    bool ok = _prof->save(vid, pid, keep, _cfg->cfg.channels, _cfg->cfg.cal, _cfg->cfg.model_id,
                          _cfg->cfg.sf, _cfg->cfg.timers, _cfg->cfg.timer_minute_call, _cfg->cfg.trim_sound_off, _cfg->cfg.panel_io_on, _cfg->cfg.profile_out, _cfg->cfg.rate2, _cfg->cfg.chout, _cfg->cfg.talarm, _cfg->cfg.ls, _cfg->cfg.mixl);
    if (!ok) return SaveResult::FAILED;
    refreshProfiles();
    adoptProfile(vid, pid);
    return SaveResult::OK;
}

bool Engine::sanitizeName(const char* in, char* out, size_t out_sz) {
    if (!out || out_sz == 0) return false;
    size_t n = 0, max = out_sz - 1 < (size_t)(PROFILE_NAME_LEN - 1) ? out_sz - 1 : (size_t)(PROFILE_NAME_LEN - 1);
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

SaveResult Engine::saveNewProfile(const char* name) {
    if (!storeAvailable()) return SaveResult::FAILED;
    refreshProfiles();
    if (_pcount >= MAX_PROFILES) return SaveResult::FULL;

    bool used[16] = {};
    for (uint8_t i = 0; i < _pcount; i++)
        if (_plist[i].vid == SLOT_PROFILE_VID && _plist[i].pid < 16) used[_plist[i].pid] = true;
    uint8_t slot = 0;
    while (slot < 16 && used[slot]) slot++;
    if (slot >= 16) return SaveResult::FULL;

    char nm[PROFILE_NAME_LEN];
    if (!sanitizeName(name, nm, sizeof nm)) snprintf(nm, sizeof nm, "Slot %d", slot + 1);
    if (!_prof->save(SLOT_PROFILE_VID, slot, nm, _cfg->cfg.channels, _cfg->cfg.cal, _cfg->cfg.model_id,
                     _cfg->cfg.sf, _cfg->cfg.timers, _cfg->cfg.timer_minute_call, _cfg->cfg.trim_sound_off, _cfg->cfg.panel_io_on, _cfg->cfg.profile_out, _cfg->cfg.rate2, _cfg->cfg.chout, _cfg->cfg.talarm, _cfg->cfg.ls, _cfg->cfg.mixl))
        return SaveResult::FAILED;
    refreshProfiles();
    setActiveProfile(SLOT_PROFILE_VID, slot, nm);   // innentől ezen a slotton vagyunk
    return SaveResult::OK;
}

bool Engine::deleteProfile(uint16_t vid, uint16_t pid) {
    if (!_prof || !_prof->exists(vid, pid)) return false;
    if (_active_valid && vid == _active_vid && pid == _active_pid) setActiveProfile(0, 0, nullptr);
    bool ok = _prof->remove(vid, pid);
    refreshProfiles();
    return ok;
}

bool Engine::renameProfile(uint16_t vid, uint16_t pid, const char* name) {
    char nm[PROFILE_NAME_LEN];
    if (!_prof || !sanitizeName(name, nm, sizeof nm)) return false;
    if (!_prof->rename(vid, pid, nm)) return false;
    if (_active_valid && vid == _active_vid && pid == _active_pid) setModelName(nm);
    refreshProfiles();
    return true;
}

void Engine::applyNoProfileDefaults() {
    ConfigManager::setChannelDefaults(_cfg->cfg.channels, _cfg->cfg.mode);
    for (uint8_t i = 0; i < MAX_INPUT_AXES; i++) _cfg->cfg.cal[i] = AxisCal{};
    // A Special Function-ök és a timerek is a profil részei: profil nélküli eszköznél üres sorok.
    for (uint8_t i = 0; i < MAX_SPECIAL_FUNCS; i++) _cfg->cfg.sf[i] = SpecialFunction{};
    for (uint8_t i = 0; i < MAX_TIMERS; i++) { _cfg->cfg.timers[i] = TimerDef{}; _cfg->cfg.timer_minute_call[i] = true; }
    _cfg->cfg.trim_sound_off = 0;
    _cfg->cfg.panel_io_on = false;                 // a panel I/O használata is profilonként van
    resetTimers();
    setActiveProfile(0, 0, nullptr);
}

// Az aktív profil fájljába csak a kimenetet írja (újraindítás előtt, hogy induláskor ugyanaz legyen)
void Engine::persistActiveOutput() {
    if (_prof && _active_valid) _prof->setOutSel(_active_vid, _active_pid, _cfg->cfg.profile_out);
}

void Engine::companionProfilesChanged() {
    refreshProfiles();
    if (!_active_valid) return;
    for (uint8_t i = 0; i < _pcount; i++)
        if (_plist[i].vid == _active_vid && _plist[i].pid == _active_pid) {
            setActiveProfile(_active_vid, _active_pid, _plist[i].name);
            return;
        }
    setActiveProfile(0, 0, nullptr);   // az aktívat törölték
}
