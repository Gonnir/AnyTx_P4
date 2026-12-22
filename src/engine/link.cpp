#include "link.h"
#include "hal.h"

// ═══════════════════════════════════════════════════════════════════════════════
//  Wire <-> AppConfig átalakítás és ellenőrzés
// ═══════════════════════════════════════════════════════════════════════════════
namespace {

inline bool is_bool01(uint8_t v) { return v <= 1; }
inline bool in_range(int v, int lo, int hi) { return v >= lo && v <= hi; }

WireChannel toWire(const ChannelConfig& c, const ChannelRate2& r, const ChannelOut& o) {
    WireChannel w = {};
    w.lim_min = o.min; w.lim_max = o.max; w.subtrim = o.subtrim; w.slow_up = o.slow_up; w.slow_dn = o.slow_dn;
    w.dr_on = r.on; w.dr_weight = r.weight; w.dr_expo = r.expo; w.dr_curve_on = r.curve_on;
    for (uint8_t i = 0; i < 5; i++) w.dr_curve[i] = r.curve[i];
    w.base = (uint8_t)c.base;
    for (uint8_t i = 0; i < LINK_MAX_MIX_SRC; i++) {
        w.src[i].type = (uint8_t)c.src[i].type;   w.src[i].index = c.src[i].index;
        w.src[i].weight = c.src[i].weight;        w.src[i].target = (uint8_t)c.src[i].target;
        w.src[i].btn_mode = (uint8_t)c.src[i].btn_mode;
    }
    w.expo = c.expo; w.curve_on = c.curve_on;
    for (uint8_t i = 0; i < 5; i++) w.curve[i] = c.curve[i];
    w.weight = c.weight; w.trim = c.trim;
    w.fs_mode = (uint8_t)c.fs_mode; w.fs_value = c.fs_value;
    w.trim_up = c.trim_up; w.trim_dn = c.trim_dn; w.trim_step = c.trim_step;
    return w;
}

void fromWire(ChannelConfig& c, ChannelRate2& r, ChannelOut& o, const WireChannel& w) {
    o.min = w.lim_min; o.max = w.lim_max; o.subtrim = w.subtrim; o.slow_up = w.slow_up; o.slow_dn = w.slow_dn;
    r.on = w.dr_on != 0; r.weight = w.dr_weight; r.expo = w.dr_expo; r.curve_on = w.dr_curve_on != 0;
    for (uint8_t i = 0; i < 5; i++) r.curve[i] = w.dr_curve[i];
    c.base = (MixTarget)w.base;
    for (uint8_t i = 0; i < LINK_MAX_MIX_SRC; i++) {
        c.src[i].type = (SourceType)w.src[i].type;   c.src[i].index = w.src[i].index;
        c.src[i].weight = w.src[i].weight;           c.src[i].target = (MixTarget)w.src[i].target;
        c.src[i].btn_mode = (ButtonMode)w.src[i].btn_mode;
    }
    c.expo = w.expo; c.curve_on = w.curve_on != 0;
    for (uint8_t i = 0; i < 5; i++) c.curve[i] = w.curve[i];
    c.weight = w.weight; c.trim = w.trim;
    c.fs_mode = (FailsafeMode)w.fs_mode; c.fs_value = w.fs_value;
    c.trim_up = w.trim_up; c.trim_dn = w.trim_dn; c.trim_step = w.trim_step;
}

bool validChannel(const WireChannel& w) {
    if (w.base > (uint8_t)MixTarget::HI) return false;
    for (uint8_t i = 0; i < LINK_MAX_MIX_SRC; i++) {
        const WireMix& m = w.src[i];
        if (!mixSourceValid(m.type, m.index)) return false;   // a CHANNEL csak SF-trigger lehet
        if (m.type == (uint8_t)SourceType::VAXIS && m.index >= MAX_VIRT_AXES) return false;
        if (m.type == (uint8_t)SourceType::VIRT && m.index >= MAX_VIRT_BUTTONS) return false;
        if (!in_range(m.weight, -100, 100)) return false;
        if (m.target > (uint8_t)MixTarget::HI || m.btn_mode > (uint8_t)ButtonMode::STICKY) return false;
        if (m.type == (uint8_t)SourceType::AXIS   && m.index >= MAX_INPUT_AXES)    return false;
        if (m.type == (uint8_t)SourceType::BUTTON && m.index >= MAX_INPUT_BUTTONS) return false;
    }
    if (!in_range(w.expo, -100, 100) || !is_bool01(w.curve_on)) return false;
    for (uint8_t i = 0; i < 5; i++) if (!in_range(w.curve[i], -100, 100)) return false;
    if (!in_range(w.weight, -125, 125) || !in_range(w.trim, -100, 100)) return false;
    if (w.fs_mode > (uint8_t)FailsafeMode::VALUE || !in_range(w.fs_value, -100, 100)) return false;
    if (!trimCodeValid(w.trim_up) || !trimCodeValid(w.trim_dn)) return false;
    if (!in_range(w.trim_step, 1, 25)) return false;
    if (!is_bool01(w.dr_on) || !is_bool01(w.dr_curve_on) || !in_range(w.dr_weight, -125, 125) || !in_range(w.dr_expo, -100, 100)) return false;
    for (uint8_t i = 0; i < 5; i++) if (!in_range(w.dr_curve[i], -100, 100)) return false;
    if (!in_range(w.lim_min, -100, 0) || !in_range(w.lim_max, 0, 100) || !in_range(w.subtrim, -500, 500)) return false;
    if (w.slow_up > 100 || w.slow_dn > 100) return false;
    return true;
}

WireSF toWire(const SpecialFunction& f) {
    WireSF w = {};
    w.type = (uint8_t)f.type; w.trig_type = (uint8_t)f.trig_type; w.trig_index = f.trig_index;
    w.trig_threshold = f.trig_threshold; w.trig_rising = f.trig_rising; w.fire_active = f.fire_active;
    w.override_ch = f.override_ch; w.override_pct = f.override_pct; w.sound_track = f.sound_track;
    w.timer_idx = f.timer_idx; w.timer_set_s = f.timer_set_s; w.vol_min = f.vol_min; w.vol_max = f.vol_max;
    return w;
}

void fromWire(SpecialFunction& f, const WireSF& w) {
    f.type = (SFType)w.type; f.trig_type = (SourceType)w.trig_type; f.trig_index = w.trig_index;
    f.trig_threshold = w.trig_threshold; f.trig_rising = w.trig_rising != 0; f.fire_active = w.fire_active != 0;
    f.override_ch = w.override_ch; f.override_pct = w.override_pct; f.sound_track = w.sound_track;
    f.timer_idx = w.timer_idx; f.timer_set_s = w.timer_set_s; f.vol_min = w.vol_min; f.vol_max = w.vol_max;
}

bool validSf(const WireSF& w) {
    if (w.type >= (uint8_t)SFType::_COUNT || w.trig_type > (uint8_t)SourceType::LOGIC || w.trig_type == (uint8_t)SourceType::VAXIS) return false;
    if (w.trig_type == (uint8_t)SourceType::LOGIC && w.trig_index >= LS_MAX) return false;
    if (!panelSrcIndexOk((SourceType)w.trig_type, w.trig_index)) return false;
    if (w.trig_type == (uint8_t)SourceType::VIRT && w.trig_index >= MAX_VIRT_BUTTONS) return false;
    if (!is_bool01(w.trig_rising) || !is_bool01(w.fire_active)) return false;
    if (w.trig_type == (uint8_t)SourceType::AXIS    && w.trig_index >= MAX_INPUT_AXES)    return false;
    if (w.trig_type == (uint8_t)SourceType::BUTTON  && w.trig_index >= MAX_INPUT_BUTTONS) return false;
    if (w.trig_type == (uint8_t)SourceType::CHANNEL && (w.trig_index >= CRSF_NUM_CHANNELS ||
                                                        !in_range(w.trig_threshold, -100, 100))) return false;
    if (!in_range(w.override_pct, -100, 100)) return false;
    if (w.type == (uint8_t)SFType::OVERRIDE_CHANNEL && w.override_ch >= CRSF_NUM_CHANNELS) return false;
    if (w.type == (uint8_t)SFType::DUAL_RATE && w.override_ch > SF_DR_ALL) return false;
    if (w.type == (uint8_t)SFType::SAY_VALUE && (w.override_ch >= TS_COUNT || !TELEM_SENSORS[w.override_ch].numeric || w.override_ch == TS_NONE || w.timer_set_s > 600)) return false;
    if (w.type >= (uint8_t)SFType::TIMER_SET && w.type != (uint8_t)SFType::VOLUME && w.type != (uint8_t)SFType::DUAL_RATE && w.type != (uint8_t)SFType::SAY_VALUE && w.timer_idx >= MAX_TIMERS) return false;
    if (w.type == (uint8_t)SFType::TIMER_SET && w.timer_set_s > 5999) return false;
    if (w.type == (uint8_t)SFType::VOLUME && (w.vol_min > 30 || w.vol_max > 30)) return false;
    return true;
}

WireGlobal toWire(const AppConfig& c) {
    WireGlobal w = {};
    w.mode = (uint8_t)c.mode; w.out_mode = (uint8_t)c.out_mode;
    w.crsf_invert = c.crsf_invert; w.crsf_half_duplex = c.crsf_half_duplex; w.crsf_single_pin = c.crsf_single_pin;
    w.crsf_auto_pol = c.crsf_auto_pol; w.hid_port = c.hid_port; w.force_raw_hid = c.force_raw_hid;
    w.stall_recovery = c.stall_recovery; w.ppm_channels = c.ppm.channels; w.ppm_frame_us = c.ppm.frame_us;
    w.ppm_pulse_us = c.ppm.pulse_us; w.ppm_invert = c.ppm.invert; w.thr_check = c.thr_check; w.thr_ch = c.thr_ch;
    w.loss_action = (uint8_t)c.loss_action; w.loss_grace_ms = c.loss_grace_ms;
    w.inact_enabled = c.inactivity.enabled; w.inact_minutes = c.inactivity.minutes;
    return w;
}

WireSound toWireSound(const AppConfig& c) {
    WireSound w = {};
    w.enabled = c.sound.enabled; w.volume = c.sound.volume;
    for (uint8_t i = 0; i < LINK_SOUND_EVENTS; i++) w.event_track[i] = c.sound.event_track[i];
    for (uint8_t i = 0; i < LINK_MAX_TRIGGERS; i++) {
        const SoundTrigger& t = c.sound.triggers[i];
        w.triggers[i].type = (uint8_t)t.type; w.triggers[i].index = t.index;
        w.triggers[i].threshold = t.threshold; w.triggers[i].rising = t.rising; w.triggers[i].track = t.track;
    }
    return w;
}

static_assert(LINK_NUM_CHANNELS == CRSF_NUM_CHANNELS, "csatornaszám");
static_assert(LINK_MAX_AXES == MAX_INPUT_AXES, "tengelyszám");
static_assert(LINK_MAX_SF == MAX_SPECIAL_FUNCS, "SF-szám");
static_assert(LINK_MAX_TIMERS == MAX_TIMERS, "timerszám");
static_assert(LINK_MAX_TRIGGERS == MAX_SOUND_TRIGGERS, "triggerszám");
static_assert(LINK_SOUND_EVENTS == SOUND_EVENT_COUNT, "hangesemény-szám");
static_assert(LINK_PROFILE_NAME == PROFILE_NAME_LEN, "profilnév-hossz");

} // namespace

// ═══════════════════════════════════════════════════════════════════════════════
//  Kezdés, adás-vétel
// ═══════════════════════════════════════════════════════════════════════════════
void LinkServer::begin(LinkIO* io, LinkPlatform* plat, ConfigManager* cfg, CRSFEngine* crsf, InputManager* input,
                       ChannelMixer* mixer, Engine* engine, UsbDiag* diag, uint32_t boot_id) {
    _io = io; _plat = plat; _cfg = cfg; _crsf = crsf; _input = input; _mixer = mixer; _eng = engine; _diag = diag;
    _boot_id = boot_id;
    for (auto& c : _ch) c = CRSF_CHANNEL_MID;
    _volume = cfg->cfg.sound.volume > 30 ? 30 : cfg->cfg.sound.volume;
    _voice_enabled = cfg->cfg.sound.enabled;
    _next_hello = 300;                           // az első HELLO-jelzés az indulás után 300 ms-mal
}

bool LinkServer::put(uint8_t type, uint8_t seq, const void* p, uint8_t len, bool droppable) {
    uint16_t need = (uint16_t)len + ANYTX_LINK_OVERHEAD;
    // Az eldobható folyam csak akkor kerül be, ha bőven marad hely a válaszoknak.
    uint16_t free_b = TXN - _tx_n;
    if (free_b < need || (droppable && free_b < TXN / 2)) { _tx_drop++; return false; }
    uint8_t f[ANYTX_LINK_MAX_FRAME];
    size_t n = linkEncode(f, type, seq, p, len);
    for (size_t i = 0; i < n; i++) { _tx[_tx_head] = f[i]; _tx_head = (uint16_t)((_tx_head + 1) % TXN); }
    _tx_n = (uint16_t)(_tx_n + n);
    return true;
}

void LinkServer::pumpTx(bool all) {
    while (_tx_n) {
        int w = all ? 64 : _io->writable();
        if (w < 1) w = 1;                         // egy bájt mindig mehet: legfeljebb pár µs-ig vár
        if (w > 64) w = 64;
        uint16_t chunk = _tx_n < (uint16_t)w ? _tx_n : (uint16_t)w;
        uint16_t till_end = (uint16_t)(TXN - _tx_tail);
        if (chunk > till_end) chunk = till_end;
        _io->write(&_tx[_tx_tail], chunk);
        _tx_tail = (uint16_t)((_tx_tail + chunk) % TXN);
        _tx_n = (uint16_t)(_tx_n - chunk);
        if (!all) break;
    }
}

void LinkServer::ack(uint8_t of_type, uint8_t of_seq, uint8_t code) {
    WireAck a = { of_type, of_seq, code };
    put(code == ERR_NONE ? MSG_ACK : MSG_NAK, of_seq, &a, sizeof a, false);
}

void LinkServer::sendHello() {
    WireHello h = {};
    h.proto = ANYTX_LINK_VERSION; h.role = 0; h.fw = 0x0100; h.cfg_version = CONFIG_VERSION; h.boot_id = _boot_id;
    put(MSG_HELLO, 0, &h, sizeof h, false);
}

void LinkServer::event(uint8_t ev, uint16_t arg) {
    if (!_alive) return;
    WireEvent e = { ev, arg };
    put(MSG_EVENT, _seq_out++, &e, sizeof e, false);
}

void LinkServer::play(uint16_t track) {
    if (!_voice_enabled || !track) return;
    event(EV_PLAY_TRACK, track);
}

void LinkServer::beep(uint8_t kind, uint8_t param) {
    if (!_voice_enabled || !kind) return;
    event(EV_BEEP, (uint16_t)((kind << 8) | param));
}

void LinkServer::setVolume(uint8_t v) {
    if (v > 30) v = 30;
    _volume = v;
    if (_alive && v != _volume_sent) { _volume_sent = v; event(EV_SET_VOLUME, v); }
}

void LinkServer::notifyProfileChanged() {
    event(EV_PROFILE, 0);
    _post_proflist = true;
}

void LinkServer::scheduleReboot(bool safe) {
    if (_reboot_pending) return;
    if (_cfg->pendingSave()) _cfg->save();       // a nem mentett módosítás ne vesszen el
    _reboot_pending = true; _reboot_safe = safe; _reboot_at = _now + 500;
    event(EV_REBOOTING, safe ? 1 : 0);
}

void LinkServer::onContact() {
    _lr_valid = false;
    _slow_force = true; _slow_have = false;
    _fast_due = _slow_due = _now;
    // A panel hangja a jelenlegi hangerővel induljon, és az indulási hang is szólaljon meg.
    _volume_sent = _volume;
    event(EV_SET_VOLUME, _volume);
    if (_startup_track) {
        if ((int32_t)(_startup_deadline - _now) > 0) play(_startup_track);
        _startup_track = 0;
    }
    _dev_was = _in.connected; _mod_was = _crsf->deviceFound();
}

// ═══════════════════════════════════════════════════════════════════════════════
//  Fő ciklus
// ═══════════════════════════════════════════════════════════════════════════════
void LinkServer::service(const uint16_t ch[CRSF_NUM_CHANNELS], const InputState& in, uint32_t now) {
    _now = now;
    for (uint8_t i = 0; i < CRSF_NUM_CHANNELS; i++) _ch[i] = ch[i];
    _in = in;

    // ── vétel (egy hívásban legfeljebb 512 bájt, hogy a ciklus ne akadjon el) ──
    for (int budget = 512; budget > 0; budget--) {
        int c = _io->read();
        if (c < 0) break;
        if (_parser.push((uint8_t)c)) onFrame(_parser.frame());
    }

    // ── a panel él-e? ──
    // A virtuális gombok csak élő UI mellett számítanak: ha 1 s-ig nem jön állapot, elengedettnek vesszük őket.
    if (_virt && (now - _virt_ms) > 1000) _virt = 0;
    // A motor által módosított csatornák (trim-gombok) a panel gyorsítótárába: kéretlen CFG_DATA, legfeljebb 50 Hz-en
    if (_post_ch && _alive && now - _post_ch_ms >= 20) {
        _post_ch_ms = now;
        for (uint8_t i = 0; i < CRSF_NUM_CHANNELS; i++) if (_post_ch & (1u << i)) { _post_ch &= (uint16_t)~(1u << i); sendCfg(CS_CHANNEL, i, 0); }
    }
    if (!_alive) _post_ch = 0;
    if (_alive && (now - _last_rx) > 3000) {
        _alive = false; _diag_on = false; _slow_have = false; _volume_sent = 255; _lr_valid = false;
        _tun_rx_head = _tun_rx_tail = _tun_rx_n = 0;     // egy elmaradt panel tunnel-bájtjai nem élhetik túl a munkamenetet
    }
    // Ha a panel eltűnt egy kalibrálás közben, a nyers tengelyérték nem maradhat a kimeneten.
    if (_cal_bypass && !_alive) { _input->setCalBypass(false); _cal_bypass = false; }

    if (!_alive) {
        // Amíg nincs panel, 1 s-onként HELLO-jelzést adunk: így találja meg a későn induló panel is.
        if ((int32_t)(now - _next_hello) >= 0) { _next_hello = now + 1000; sendHello(); }
    } else {
        flushPost();                              // az INO által kért utólagos küldések (pl. notifyProfileChanged)
        // modul / eszköz váltás -> esemény
        bool dev = in.connected, mod = _crsf->deviceFound();
        if (dev != _dev_was) { _dev_was = dev; event(EV_DEVICE, dev ? 1 : 0); }
        if (mod != _mod_was) { _mod_was = mod; event(EV_MODULE, mod ? 1 : 0); }

        // ── folyamok ──
        uint32_t period = 1000u / (_fast_hz ? _fast_hz : 30);
        if ((int32_t)(now - _fast_due) >= 0) { _fast_due = now + period; sendFast(); }
        sendSlow(false);
        if ((int32_t)(now - _telem_due) >= 0) { _telem_due = now + 200; WireTelem t = _crsf->telemetry(now); put(MSG_TELEM, _seq_out++, &t, sizeof t, false); }
        if (_diag_on && (int32_t)(now - _diag_due) >= 0) { _diag_due = now + 200; sendDiag(); }
        elrsPump();
    }

    // A futó kimenet (CRSF / PPM / USB joystick) csak induláskor állítható be: ha a beállítások szerinti
    // (profil vagy készülék-alap) eltér tőle, elmentjük - a profil fájljába is a kimenetét - és újraindulunk.
    // Ugyanolyan kimenetű profil betöltésekor nincs újraindítás.
    if (!_reboot_pending && effectiveOut(_cfg->cfg) != _run_out) {
        _eng->persistActiveOutput();
        _cfg->save();
        scheduleReboot(false);
    }

    if (_reboot_pending && (int32_t)(now - _reboot_at) >= 0) {
        pumpTx(true);                             // az EV_REBOOTING még kimegy
        _plat->reboot(_reboot_safe);
        _reboot_pending = false;                  // hoston a hívás visszatér; eszközön nem
    }

    pumpTx(false);
}

// ═══════════════════════════════════════════════════════════════════════════════
//  Folyamok
// ═══════════════════════════════════════════════════════════════════════════════
void LinkServer::sendFast() {
    WireFast f = {};
    for (uint8_t i = 0; i < LINK_NUM_CHANNELS; i++) f.ch[i] = _ch[i];
    for (uint8_t i = 0; i < LINK_MAX_AXES; i++) f.axes[i] = _in.axes[i];
    f.buttons = _in.buttons; f.num_axes = _in.num_axes; f.num_buttons = _in.num_buttons;
    static_assert(LINK_PANEL_SLOTS == PANEL_SLOTS && LINK_PANEL_PINS == PANEL_IO_PINS, "panel slots");
    for (uint8_t i = 0; i < PANEL_SLOTS; i++) {
        f.pio_raw[i] = _in.praw[i];
        f.pio_val[i] = _in.pval[i];
    }
    f.pio_btn = _in.pbtn_live; f.pio_on = _in.panel_on; f.ads_addr = _in.ads_addr;
    f.dr_active = _mixer ? _mixer->rate2Active() : 0;
    f.ls_state = _in.logic;
    put(MSG_FAST, _seq_out++, &f, sizeof f, true);
}

void LinkServer::sendSlow(bool force) {
    WireSlow s = {};
    uint8_t fl = 0;
    if (_in.connected)         fl |= LF_CONNECTED;
    if (_mixer->inFailsafe())  fl |= LF_FAILSAFE;
    if (_eng->txCut())         fl |= LF_TX_CUT;
    if (_eng->throttleWarn())  fl |= LF_THR_WARN;
    bool present = _run_out == OutputMode::USB_JOY ? hal_joy_mounted()
                 : _crsf->deviceFound();
    if (present) fl |= LF_MODULE;                 // CRSF: a modul válaszol; joystick: a PC felismerte
    LinkStats ls = _crsf->linkStats();
    if (ls.valid)              fl |= LF_LINK_OK;
    if (_eng->safeMode())      fl |= LF_SAFE_MODE;
    if (_cfg->pendingSave())   fl |= LF_DIRTY;
    s.out_state = 0;                                // (a régi Bluetooth-kimenet állapota volt)
    s.flags = fl; s.mode = (uint8_t)_cfg->cfg.mode; s.source = (uint8_t)_in.source; s.out_mode = (uint8_t)_run_out;   // a ténylegesen futó kimenet
    s.override_mask = _eng->overriddenChannelMask();
    uint16_t vid, pid;
    if (_eng->activeProfile(vid, pid)) {
        s.prof_vid = vid; s.prof_pid = pid;
        strncpy(s.prof_name, _eng->modelName(), LINK_PROFILE_NAME - 1);
    }
    s.link.lq = ls.lq; s.link.rssi1 = ls.rssi1; s.link.rssi2 = ls.rssi2; s.link.snr = ls.snr;
    s.link.antenna = ls.antenna; s.link.rf_mode = ls.rf_mode; s.link.tx_pwr_idx = ls.tx_pwr_idx;
    s.link.dl_lq = ls.dl_lq; s.link.dl_rssi = ls.dl_rssi; s.link.dl_snr = ls.dl_snr;
    for (uint8_t i = 0; i < LINK_MAX_TIMERS; i++) {
        const Engine::TimerRT& t = _eng->timerRT(i);
        int32_t v = t.value_s; if (v > 32767) v = 32767; if (v < -32768) v = -32768;
        s.timers[i].value_s = (int16_t)v; s.timers[i].running = t.running;
    }
    s.model_id = _cfg->cfg.model_id;
    s.elrs_count = _crsf->discoveryDone(); s.elrs_total = _crsf->discoveryTotal();

    bool changed = !_slow_have || memcmp(&s, &_slow_last, sizeof s) != 0;
    uint32_t since = _now - _slow_sent;
    // Változáskor legfeljebb 10 Hz, egyébként 5 Hz-es "életjel".
    if (_slow_force || force || (changed && since >= 100) || since >= 200) {
        if (put(MSG_SLOW, _seq_out++, &s, sizeof s, true)) { _slow_last = s; _slow_have = true; _slow_sent = _now; _slow_force = false; }
    }
}

void LinkServer::sendDiag() {
    WireDiag d = {};
    const UsbDiag& u = *_diag;
    d.mounts = u.mounts; d.hid_mounts = u.hid_mounts; d.cdc_mounts = u.cdc_mounts;
    d.vid = u.last_vid; d.pid = u.last_pid; d.desc_len = u.desc_len;
    d.reports = u.reports; d.xinput_rpts = u.xinput_rpts; d.xfer_fail = u.xfer_fail; d.core1_stall = u.core1_stall;
    d.hid_stuck = u.hid_stuck; d.report_age_ms = u.report_age_ms; d.aborts = u.aborts;
    d.decode_ok = u.decode_ok; d.decode_fail = u.decode_fail;
    d.map_axes = u.map_axes; d.map_btns = u.map_btns; d.last_rpt_len = u.last_rpt_len;
    d.flags = (u.xinput_open ? DG_XINPUT_OPEN : 0) | (u.xinput_out ? DG_XINPUT_OUT : 0) | (u.raw_mode ? DG_RAW_MODE : 0) |
              (u.used_rid ? DG_USED_RID : 0) | (u.rid_fallback ? DG_RID_FALLBACK : 0);
    d.hid_itf = u.hid_itf; d.ps_type = u.ps_type; d.raw_len = u.raw_len > 16 ? 16 : u.raw_len;
    for (uint8_t i = 0; i < 16; i++) d.raw[i] = u.raw[i];
    d.crsf_rx_bytes = _crsf->rxBytes(); d.crsf_rx_frames = _crsf->rxFrames(); d.crsf_rx_bad = _crsf->rxBad();
    d.crsf_flags = (_crsf->echoVerified() ? CD_ECHO_OK : 0) | (_crsf->synced() ? CD_SYNCED : 0) |
                   (_crsf->deviceFound() ? CD_FOUND : 0) | (_crsf->rxInverted() ? CD_RX_INVERTED : 0);
    strncpy(d.module, _crsf->deviceName(), sizeof(d.module) - 1);
    put(MSG_DIAG, _seq_out++, &d, sizeof d, true);
}

// ═══════════════════════════════════════════════════════════════════════════════
//  Bejövő keretek
// ═══════════════════════════════════════════════════════════════════════════════
void LinkServer::onFrame(const LinkFrame& f) {
    _rx_frames++;
    _last_rx = _now;
    if (!_alive) { _alive = true; onContact(); }

    switch (f.type) {
    case MSG_HELLO:                               // minden panel-HELLO-ra HELLO a válasz, és új munkamenet kezdődik
        _lr_valid = false;
        sendHello();
        break;
    case MSG_PING:
        put(MSG_PONG, f.seq, f.payload, f.len, false);
        break;
    case MSG_VIRT:                                 // a virtuális gombok állapota (nyugta nélkül, a UI ismétli)
        if (f.len >= 2) { _virt = (uint16_t)(f.payload[0] | (f.payload[1] << 8)); _virt_ms = _now; }
        // A tengelyek (ha a keret hozza őket) a helyükön maradnak, mint egy valódi potméter: kimaradáskor sem ugranak.
        if (f.len >= 2 + MAX_VIRT_AXES) for (uint8_t i = 0; i < MAX_VIRT_AXES; i++) {
            int v = (int8_t)f.payload[2 + i]; if (v < -100) v = -100; if (v > 100) v = 100;
            int32_t r = (v * 32768 + (v >= 0 ? 50 : -50)) / 100;            // kerekítve: a 6 állás pontosan -100/-60/-20/+20/+60/+100% legyen
            _vax[i] = (int16_t)(r > 32767 ? 32767 : r);
        }
        break;
    case MSG_CFG_GET: case MSG_CFG_SET: case MSG_CFG_COMMIT:
    case MSG_PROF_LIST: case MSG_PROF_CMD: case MSG_CMD:
    case MSG_ELRS_REQ: case MSG_ELRS_WRITE: case MSG_TUNNEL: {
        // Elveszett ACK miatti újraküldés: ugyanazt a választ ismételjük, nem hajtjuk végre újra
        // (egy második "új profil mentése" két slotot csinálna).
        bool is_get = f.type == MSG_CFG_GET;
        if (!is_get && _lr_valid && f.type == _lr_type && f.seq == _lr_seq) { ack(f.type, f.seq, _lr_code); break; }
        uint8_t code = handle(f);
        _lr_valid = true; _lr_type = f.type; _lr_seq = f.seq; _lr_code = code;
        if (!is_get || code != ERR_NONE) ack(f.type, f.seq, code);   // a GET válasza maga a CFG_DATA
        flushPost();
        break; }
    default: break;                                // ismeretlen típus: figyelmen kívül hagyjuk
    }
}

// ── Tunnel ───────────────────────────────────────────────────────────────────
uint8_t LinkServer::tunnelIn(const LinkFrame& f) {
    if (f.len > LINK_TUNNEL_MAX) return ERR_SIZE;
    if (TUNN - _tun_rx_n < f.len) return ERR_BUSY;           // a panel kis késéssel, új seq-szel újraküldi
    for (uint8_t i = 0; i < f.len; i++) { _tun_rx[_tun_rx_head] = f.payload[i]; _tun_rx_head = (uint16_t)((_tun_rx_head + 1) % TUNN); }
    _tun_rx_n = (uint16_t)(_tun_rx_n + f.len);
    return ERR_NONE;
}
int LinkServer::tunnelRead() {
    if (!_tun_rx_n) return -1;
    uint8_t b = _tun_rx[_tun_rx_tail]; _tun_rx_tail = (uint16_t)((_tun_rx_tail + 1) % TUNN); _tun_rx_n--;
    return b;
}
void LinkServer::tunnelWrite(const uint8_t* d, size_t n) {
    while (n) {
        if (!_alive) return;                                  // nincs panel: a kimenet elesik, nem blokkolunk
        uint8_t k = n < LINK_TUNNEL_MAX ? (uint8_t)n : (uint8_t)LINK_TUNNEL_MAX;
        if (!put(MSG_TUNNEL, _seq_out++, d, k, false)) { pumpTx(true); continue; }   // tele a gyűrű: kiürítjük, majd újra
        d += k; n -= k;
    }
}

void LinkServer::flushPost() {
    if (_post_toast)      { event(EV_TOAST, _post_toast); _post_toast = 0; }
    if (_post_profile_ev) { event(EV_PROFILE, 0); _post_profile_ev = false; }
    if (_post_proflist)   { _post_proflist = false; profList(); }
    if (_post_global)     { _post_global = false; sendCfg(CS_GLOBAL, 0, 0); }
}

uint8_t LinkServer::handle(const LinkFrame& f) {
    switch (f.type) {
        case MSG_CFG_GET:    return cfgGet(f);
        case MSG_CFG_SET:    return cfgSet(f);
        case MSG_CFG_COMMIT: return cfgCommit(f);
        case MSG_PROF_LIST:  return profList();
        case MSG_PROF_CMD:   return profCmd(f);
        case MSG_CMD:        return command(f);
        case MSG_ELRS_REQ:   return elrsReq(f);
        case MSG_ELRS_WRITE: return elrsWrite(f);
        case MSG_TUNNEL:     return tunnelIn(f);
    }
    return ERR_UNKNOWN;
}

// ═══════════════════════════════════════════════════════════════════════════════
//  Beállítások olvasása
// ═══════════════════════════════════════════════════════════════════════════════
void LinkServer::sendCfg(uint8_t sec, uint8_t idx, uint8_t seq) {
    uint8_t buf[2 + 80];
    buf[0] = sec; buf[1] = idx;
    size_t n = 0;
    const AppConfig& c = _cfg->cfg;
    switch (sec) {
        case CS_GLOBAL:  { WireGlobal w = toWire(c); n = sizeof w; memcpy(buf + 2, &w, n); break; }
        case CS_CHANNEL: { WireChannel w = toWire(c.channels[idx], c.rate2[idx], c.chout[idx]); n = sizeof w; memcpy(buf + 2, &w, n); break; }
        case CS_CAL:     { WireCal w = { c.cal[idx].min, c.cal[idx].center, c.cal[idx].max, c.cal[idx].deadband }; n = sizeof w; memcpy(buf + 2, &w, n); break; }
        case CS_SF:      { WireSF w = toWire(c.sf[idx]); n = sizeof w; memcpy(buf + 2, &w, n); break; }
        case CS_TALARM:  { if (idx >= TELEM_MAX_ALARMS) return; n = sizeof(WireTAlarm); memcpy(buf + 2, &c.talarm[idx], n); break; }
        case CS_LOGIC:   { if (idx >= LS_MAX) return; n = sizeof(WireLogic); memcpy(buf + 2, &c.ls[idx], n); break; }
        case CS_MIXL:    { if (idx >= MIXL_MAX) return; n = sizeof(WireMixLine); memcpy(buf + 2, &c.mixl[idx], n); break; }
        case CS_TIMER:   { WireTimer w = { c.timers[idx].enabled, (uint8_t)c.timers[idx].kind, c.timers[idx].start_s, c.timer_minute_call[idx] }; n = sizeof w; memcpy(buf + 2, &w, n); break; }
        case CS_SOUND:   { WireSound w = toWireSound(c); n = sizeof w; memcpy(buf + 2, &w, n); break; }
        case CS_PROFILE: { WireProfileMeta w = { c.model_id, c.trim_sound_off, (uint8_t)c.panel_io_on, c.profile_out }; n = sizeof w; memcpy(buf + 2, &w, n); break; }
        case CS_PANELIO: { const PanelPinCfg& p = panelSlotCfg(c, idx); WirePanelPin w = { (uint8_t)p.func, (uint8_t)p.invert, p.min, p.center, p.max, p.deadband };
                           n = sizeof w; memcpy(buf + 2, &w, n); break; }
        default: return;
    }
    put(MSG_CFG_DATA, seq, buf, (uint8_t)(2 + n), false);
}

uint8_t LinkServer::cfgGet(const LinkFrame& f) {
    if (f.len != 2) return ERR_SIZE;
    uint8_t sec = f.payload[0], idx = f.payload[1];
    uint8_t max_idx;
    switch (sec) {
        case CS_GLOBAL: case CS_SOUND: case CS_PROFILE: max_idx = 1; break;
        case CS_CHANNEL: max_idx = LINK_NUM_CHANNELS; break;
        case CS_CAL:     max_idx = LINK_MAX_AXES; break;
        case CS_PANELIO: max_idx = PANEL_SLOTS; break;
        case CS_SF:      max_idx = LINK_MAX_SF; break;
        case CS_TALARM:  max_idx = TELEM_MAX_ALARMS; break;
        case CS_LOGIC:   max_idx = LS_MAX; break;
        case CS_MIXL:    max_idx = MIXL_MAX; break;
        case CS_TIMER:   max_idx = LINK_MAX_TIMERS; break;
        default: return ERR_UNKNOWN;
    }
    if (idx >= max_idx) return ERR_RANGE;
    sendCfg(sec, idx, f.seq);
    return ERR_NONE;
}

// ═══════════════════════════════════════════════════════════════════════════════
//  Beállítások írása (csak RAM; a flash-be a COMMIT / az automatikus mentés ír)
// ═══════════════════════════════════════════════════════════════════════════════
uint8_t LinkServer::cfgSet(const LinkFrame& f) {
    if (f.len < 2) return ERR_SIZE;
    uint8_t sec = f.payload[0], idx = f.payload[1];
    const uint8_t* d = f.payload + 2; uint8_t n = f.len - 2;
    switch (sec) {
        case CS_GLOBAL:  { if (n != sizeof(WireGlobal))      return ERR_SIZE; WireGlobal w;      memcpy(&w, d, sizeof w); return setGlobal(w); }
        case CS_CHANNEL: { if (n != sizeof(WireChannel))     return ERR_SIZE; if (idx >= LINK_NUM_CHANNELS) return ERR_RANGE; WireChannel w; memcpy(&w, d, sizeof w); return setChannel(idx, w); }
        case CS_CAL:     { if (n != sizeof(WireCal))         return ERR_SIZE; if (idx >= LINK_MAX_AXES)     return ERR_RANGE; WireCal w;     memcpy(&w, d, sizeof w); return setCal(idx, w); }
        case CS_SF:      { if (n != sizeof(WireSF))          return ERR_SIZE; if (idx >= LINK_MAX_SF)       return ERR_RANGE; WireSF w;      memcpy(&w, d, sizeof w); return setSf(idx, w); }
        case CS_TALARM:  { if (n != sizeof(WireTAlarm))      return ERR_SIZE; if (idx >= TELEM_MAX_ALARMS)  return ERR_RANGE; WireTAlarm w;  memcpy(&w, d, sizeof w);
                           if (!talarm_valid(w)) return ERR_RANGE; _cfg->cfg.talarm[idx] = w; _cfg->markDirty(); return ERR_NONE; }
        case CS_LOGIC:   { if (n != sizeof(WireLogic))       return ERR_SIZE; if (idx >= LS_MAX)            return ERR_RANGE; WireLogic w;   memcpy(&w, d, sizeof w);
                           if (!ls_valid(w)) return ERR_RANGE; _cfg->cfg.ls[idx] = w; _cfg->markDirty(); return ERR_NONE; }
        case CS_MIXL:    { if (n != sizeof(WireMixLine))     return ERR_SIZE; if (idx >= MIXL_MAX)          return ERR_RANGE; WireMixLine w; memcpy(&w, d, sizeof w);
                           if (!mixl_valid(w)) return ERR_RANGE; if (w.src_type == LSO_NONE) w = WireMixLine{}; _cfg->cfg.mixl[idx] = w; _cfg->markDirty(); return ERR_NONE; }
        case CS_TIMER:   { if (n != sizeof(WireTimer))       return ERR_SIZE; if (idx >= LINK_MAX_TIMERS)   return ERR_RANGE; WireTimer w;   memcpy(&w, d, sizeof w); return setTimer(idx, w); }
        case CS_SOUND:   { if (n != sizeof(WireSound))       return ERR_SIZE; WireSound w;       memcpy(&w, d, sizeof w); return setSound(w); }
        case CS_PROFILE: { if (n != sizeof(WireProfileMeta)) return ERR_SIZE; WireProfileMeta w; memcpy(&w, d, sizeof w); return setProfileMeta(w); }
        case CS_PANELIO: { if (n != sizeof(WirePanelPin))    return ERR_SIZE; if (idx >= PANEL_SLOTS)       return ERR_RANGE; WirePanelPin w; memcpy(&w, d, sizeof w); return setPanelPin(idx, w); }
    }
    return ERR_UNKNOWN;
}

uint8_t LinkServer::setGlobal(const WireGlobal& w) {
    if (w.mode >= (uint8_t)DeviceMode::_COUNT || w.out_mode > (uint8_t)OutputMode::USB_JOY) return ERR_RANGE;
    if (!is_bool01(w.crsf_invert) || !is_bool01(w.crsf_half_duplex) || !is_bool01(w.crsf_single_pin) || !is_bool01(w.crsf_auto_pol) ||
        !is_bool01(w.force_raw_hid) || !is_bool01(w.stall_recovery) || !is_bool01(w.ppm_invert) || !is_bool01(w.thr_check) ||
        !is_bool01(w.inact_enabled)) return ERR_RANGE;
    if (w.hid_port > 1 || w.thr_ch >= CRSF_NUM_CHANNELS || w.loss_action > (uint8_t)LinkLossAction::CUT_TX) return ERR_RANGE;
    if (!in_range(w.ppm_channels, 2, PPM_OUT_MAX_CH) || !in_range(w.ppm_frame_us, 5000, 40000) ||
        !in_range(w.ppm_pulse_us, 100, 1000) || w.loss_grace_ms > 5000 || !in_range(w.inact_minutes, 1, 99)) return ERR_RANGE;

    AppConfig& c = _cfg->cfg;

    // Más bemeneti eszköz: a csatornák alapra állnak, és az eszköz újraindul (mint az eredetiben).
    if (w.mode != (uint8_t)c.mode) {
        _cfg->setDefaults((DeviceMode)w.mode);   // az új alapértékek érvényesek; a régi eszköz profilja nem töltődik vissza
        _cfg->save();
        scheduleReboot(false);
        return ERR_NONE;
    }

    bool out_chg = w.out_mode != (uint8_t)c.out_mode;
    bool inv_chg = (w.crsf_invert != 0) != c.crsf_invert;
    bool auto_chg = (w.crsf_auto_pol != 0) != c.crsf_auto_pol;
    bool ppm_chg = w.ppm_channels != c.ppm.channels || w.ppm_frame_us != c.ppm.frame_us ||
                   w.ppm_pulse_us != c.ppm.pulse_us || (w.ppm_invert != 0) != c.ppm.invert;

    c.out_mode = (OutputMode)w.out_mode;
    c.crsf_invert = w.crsf_invert; c.crsf_half_duplex = w.crsf_half_duplex; c.crsf_single_pin = w.crsf_single_pin;
    c.crsf_auto_pol = w.crsf_auto_pol; c.hid_port = w.hid_port; c.force_raw_hid = w.force_raw_hid;
    c.stall_recovery = w.stall_recovery; c.ppm.channels = (uint8_t)w.ppm_channels; c.ppm.frame_us = w.ppm_frame_us;
    c.ppm.pulse_us = w.ppm_pulse_us; c.ppm.invert = w.ppm_invert; c.thr_check = w.thr_check; c.thr_ch = w.thr_ch;
    c.loss_action = (LinkLossAction)w.loss_action; c.loss_grace_ms = w.loss_grace_ms;
    c.inactivity.enabled = w.inact_enabled; c.inactivity.minutes = w.inact_minutes;

    (void)out_chg;                                // ha a futó kimenet változik, service() ment és újraindít
    if (inv_chg) {
        // A kézi választás véget vet az automatikus keresésnek (mint az eredeti menüben); élőben érvényes.
        c.crsf_auto_pol = false;
        _crsf->setInvert(c.crsf_invert);
        _crsf->setAutoPolarity(false);
        _post_global = true;                      // a panel gyorsítótára ne maradjon az "auto = be" értéken
    } else if (auto_chg) {
        _crsf->setAutoPolarity(c.crsf_auto_pol);
    }
    if (ppm_chg && _run_out == OutputMode::PPM) _plat->ppmApply(c.ppm);
    _cfg->markDirty();
    return ERR_NONE;
}

uint8_t LinkServer::setChannel(uint8_t idx, const WireChannel& w) {
    if (!validChannel(w)) return ERR_RANGE;
    fromWire(_cfg->cfg.channels[idx], _cfg->cfg.rate2[idx], _cfg->cfg.chout[idx], w);
    _cfg->markDirty();
    return ERR_NONE;
}

uint8_t LinkServer::setCal(uint8_t idx, const WireCal& w) {
    if (w.deadband > 25) return ERR_RANGE;
    AxisCal& a = _cfg->cfg.cal[idx];
    a.min = w.min; a.center = w.center; a.max = w.max; a.deadband = w.deadband;
    _cfg->markDirty();
    return ERR_NONE;
}

uint8_t LinkServer::setSf(uint8_t idx, const WireSF& w) {
    if (!validSf(w)) return ERR_RANGE;
    fromWire(_cfg->cfg.sf[idx], w);
    _cfg->markDirty();
    return ERR_NONE;
}

uint8_t LinkServer::setTimer(uint8_t idx, const WireTimer& w) {
    if (!is_bool01(w.enabled) || w.kind > (uint8_t)TimerKind::COUNTUP || w.start_s > 5999 || !is_bool01(w.minute_call)) return ERR_RANGE;
    AppConfig& c = _cfg->cfg;
    TimerDef& t = c.timers[idx];
    // Új, törölt vagy más típusú timer újraindul; az induló érték szerkesztése a nem futó visszaszámlálót követi.
    bool full = (w.enabled != 0) != t.enabled || (TimerKind)w.kind != t.kind;
    t.enabled = w.enabled; t.kind = (TimerKind)w.kind; t.start_s = w.start_s;
    c.timer_minute_call[idx] = w.minute_call;
    _eng->timerConfigChanged(idx, full);
    _cfg->markDirty();
    return ERR_NONE;
}

uint8_t LinkServer::setSound(const WireSound& w) {
    if (!is_bool01(w.enabled) || w.volume > 30) return ERR_RANGE;
    for (uint8_t i = 0; i < LINK_MAX_TRIGGERS; i++) {
        const WireSoundTrig& t = w.triggers[i];
        if (t.type > (uint8_t)SourceType::LOGIC || (t.type == (uint8_t)SourceType::LOGIC && t.index >= LS_MAX) || t.type == (uint8_t)SourceType::CHANNEL || t.type == (uint8_t)SourceType::VAXIS || !is_bool01(t.rising)) return ERR_RANGE;
        if (!panelSrcIndexOk((SourceType)t.type, t.index)) return ERR_RANGE;
        if (t.type == (uint8_t)SourceType::VIRT && t.index >= MAX_VIRT_BUTTONS) return ERR_RANGE;
        if (t.type == (uint8_t)SourceType::AXIS   && t.index >= MAX_INPUT_AXES)    return ERR_RANGE;
        if (t.type == (uint8_t)SourceType::BUTTON && t.index >= MAX_INPUT_BUTTONS) return ERR_RANGE;
    }
    SoundConfig& s = _cfg->cfg.sound;
    s.enabled = w.enabled; s.volume = w.volume;
    for (uint8_t i = 0; i < LINK_SOUND_EVENTS; i++) s.event_track[i] = w.event_track[i];
    for (uint8_t i = 0; i < LINK_MAX_TRIGGERS; i++) {
        SoundTrigger& t = s.triggers[i];
        t.type = (SourceType)w.triggers[i].type; t.index = w.triggers[i].index; t.threshold = w.triggers[i].threshold;
        t.rising = w.triggers[i].rising != 0; t.track = w.triggers[i].track;
    }
    setEnabled(s.enabled);
    setVolume(s.volume);                          // a panel hangerejét ez az esemény állítja be
    _cfg->markDirty();
    return ERR_NONE;
}

uint8_t LinkServer::setProfileMeta(const WireProfileMeta& w) {
    AppConfig& c = _cfg->cfg;
    bool id_chg = w.model_id != c.model_id;
    if (w.panel_io > 1 || w.out_sel > 3) return ERR_RANGE;
    c.model_id = w.model_id; c.trim_sound_off = w.trim_sound_off; c.panel_io_on = w.panel_io; c.profile_out = w.out_sel;   // más kimenet: service() indítja újra
    if (id_chg) _crsf->sendModelId(c.model_id);   // azonnal a modulnak, mint az eredetiben
    _cfg->markDirty();
    return ERR_NONE;
}

uint8_t LinkServer::setPanelPin(uint8_t idx, const WirePanelPin& w) {
    if (w.func > PF_AXIS || w.invert > 1 || w.deadband > 25) return ERR_RANGE;
    if (w.func == PF_AXIS && !panelPinAnalog(idx)) return ERR_RANGE;           // tengely csak analóg lábon
    if (w.func == PF_BUTTON && !panelSlotCanButton(idx)) return ERR_RANGE;     // az ADS csak potméter
    if (w.min < 0 || w.max > panelRawMax(idx) || w.min >= w.max || w.center <= w.min || w.center >= w.max) return ERR_RANGE;
    PanelPinCfg& p = panelSlotCfg(_cfg->cfg, idx);
    p.func = (PanelFunc)w.func; p.invert = w.invert; p.min = w.min; p.center = w.center; p.max = w.max; p.deadband = w.deadband;
    _cfg->markDirty();
    return ERR_NONE;
}

// ═══════════════════════════════════════════════════════════════════════════════
//  Mentés
// ═══════════════════════════════════════════════════════════════════════════════
uint8_t LinkServer::cfgCommit(const LinkFrame& f) {
    bool to_profile = f.len >= 1 && (f.payload[0] & 1);
    { uint16_t pv, pp; if (_eng->activeProfile(pv, pp)) to_profile = true; }   // aktív profilnál a Save a profilba is ír, különben újraindításkor / újracsatlakozáskor a régi profil felülírná
    if (!_cfg->save()) { _post_toast = TOAST_FLASH_ERROR; return ERR_FLASH; }
    if (!to_profile) { _post_toast = TOAST_SAVED; return ERR_NONE; }
    switch (_eng->saveActiveProfile()) {
        case SaveResult::OK:        _post_toast = TOAST_PROFILE_SAVED; _post_proflist = true; return ERR_NONE;
        case SaveResult::NO_TARGET: _post_toast = TOAST_NO_PROFILE;    return ERR_STATE;
        case SaveResult::FULL:      _post_toast = TOAST_FLASH_ERROR;   return ERR_BUSY;
        default:                    _post_toast = TOAST_FLASH_ERROR;   return ERR_FLASH;
    }
}

// ═══════════════════════════════════════════════════════════════════════════════
//  Profilok
// ═══════════════════════════════════════════════════════════════════════════════
uint8_t LinkServer::profList() {
    _eng->refreshProfiles();
    uint8_t n = _eng->profileCount();
    uint16_t av = 0, ap = 0; bool has_active = _eng->activeProfile(av, ap);
    if (n == 0) {                                 // az üres lista jelzése: egy 0 összegű elem
        WireProfItem it = {}; it.index = 0; it.total = 0;
        put(MSG_PROF_ITEM, _seq_out++, &it, sizeof it, false);
        return ERR_NONE;
    }
    for (uint8_t i = 0; i < n; i++) {
        const ProfileInfo& p = _eng->profileAt(i);
        WireProfItem it = {};
        it.index = i; it.total = n; it.vid = p.vid; it.pid = p.pid;
        memcpy(it.name, p.name, LINK_PROFILE_NAME); it.name[LINK_PROFILE_NAME - 1] = 0;
        it.active = has_active && p.vid == av && p.pid == ap;
        it.out_sel = p.out_sel;
        put(MSG_PROF_ITEM, _seq_out++, &it, sizeof it, false);
    }
    return ERR_NONE;
}

uint8_t LinkServer::profCmd(const LinkFrame& f) {
    if (f.len != sizeof(WireProfCmd)) return ERR_SIZE;
    WireProfCmd c; memcpy(&c, f.payload, sizeof c);
    c.name[LINK_PROFILE_NAME - 1] = 0;
    if (!_eng->storeAvailable()) { _post_toast = TOAST_FLASH_ERROR; return ERR_FLASH; }

    switch (c.op) {
        case PROF_LOAD:
            if (!_eng->loadProfile(c.vid, c.pid, true)) return ERR_NOT_FOUND;
            _post_toast = TOAST_PROFILE_LOADED; _post_profile_ev = true; _post_proflist = true;
            return ERR_NONE;
        case PROF_DELETE:
            if (!_eng->deleteProfile(c.vid, c.pid)) return ERR_NOT_FOUND;
            _post_toast = TOAST_PROFILE_DELETED; _post_proflist = true;
            return ERR_NONE;
        case PROF_RENAME:
            if (!_eng->renameProfile(c.vid, c.pid, c.name)) return ERR_NOT_FOUND;
            _post_proflist = true;
            return ERR_NONE;
        case PROF_SAVE_ACTIVE:
        case PROF_SAVE_NEW: {
            SaveResult r = c.op == PROF_SAVE_NEW ? _eng->saveNewProfile(c.name) : _eng->saveActiveProfile();
            switch (r) {
                case SaveResult::OK:        _post_toast = TOAST_PROFILE_SAVED; _post_proflist = true; return ERR_NONE;
                case SaveResult::NO_TARGET: _post_toast = TOAST_NO_PROFILE;    return ERR_STATE;
                case SaveResult::FULL:      _post_toast = TOAST_FLASH_ERROR;   return ERR_BUSY;
                default:                    _post_toast = TOAST_FLASH_ERROR;   return ERR_FLASH;
            }
        }
    }
    return ERR_UNKNOWN;
}

// ═══════════════════════════════════════════════════════════════════════════════
//  Parancsok
// ═══════════════════════════════════════════════════════════════════════════════
uint8_t LinkServer::command(const LinkFrame& f) {
    if (f.len != sizeof(WireCmd)) return ERR_SIZE;
    WireCmd c; memcpy(&c, f.payload, sizeof c);
    switch (c.cmd) {
        case CMD_REBOOT:       scheduleReboot(false); return ERR_NONE;
        case CMD_REBOOT_SAFE:  scheduleReboot(true);  return ERR_NONE;
        case CMD_CAL_BYPASS:
            if (c.arg != 0 && c.arg != 1) return ERR_RANGE;
            _cal_bypass = c.arg == 1;
            _input->setCalBypass(_cal_bypass);
            return ERR_NONE;
        case CMD_FS_CAPTURE:
            if (c.arg == 0xFF) _eng->captureFailsafe(0, CRSF_NUM_CHANNELS);
            else if (c.arg >= 0 && c.arg < CRSF_NUM_CHANNELS) _eng->captureFailsafe((uint8_t)c.arg, 1);
            else return ERR_RANGE;
            return ERR_NONE;
        case CMD_RESET_TIMERS: _eng->resetTimers(); return ERR_NONE;
        case CMD_STREAM_RATE:
            if (c.arg < 5 || c.arg > 100) return ERR_RANGE;
            _fast_hz = (uint8_t)c.arg;
            return ERR_NONE;
        case CMD_DIAG_STREAM:
            if (c.arg != 0 && c.arg != 1) return ERR_RANGE;
            _diag_on = c.arg == 1; _diag_due = _now;
            return ERR_NONE;
        case CMD_FACTORY_RESET: {
            if (c.arg != 0xA5) return ERR_RANGE;
            _eng->refreshProfiles();
            for (int i = (int)_eng->profileCount() - 1; i >= 0; i--) {
                ProfileInfo p = _eng->profileAt((uint8_t)i);
                _eng->deleteProfile(p.vid, p.pid);
            }
            _cfg->setDefaults(DeviceMode::USB_INPUT);
            if (!_cfg->save()) return ERR_FLASH;
            scheduleReboot(false);
            return ERR_NONE;
        }
    }
    return ERR_UNKNOWN;
}

// ═══════════════════════════════════════════════════════════════════════════════
//  ELRS modul paraméterfa
// ═══════════════════════════════════════════════════════════════════════════════
uint8_t LinkServer::elrsReq(const LinkFrame& f) {
    if (f.len != 1) return ERR_SIZE;
    if (f.payload[0] == 0) { _crsf->beginDiscovery(); elrsReset(); return ERR_NONE; }   // teljes újrabejárás
    if (f.payload[0] == 1) { elrsReset(); return ERR_NONE; }                              // csak újraküldés
    return ERR_RANGE;
}

void LinkServer::elrsPump() {
    if (_now - _elrs_last < 4) return;
    uint8_t n = _crsf->liveCount();
    for (uint8_t k = 0; k < n; k++) {
        uint8_t i = (uint8_t)((_elrs_rr + k) % n);
        const LiveParam* p = _crsf->liveAt(i);
        if (!p || p->field_id == 0 || p->field_id >= ELRS_MAX) continue;
        WireElrsParam w = {};
        w.field_id = p->field_id; w.parent = p->parent; w.type = (uint8_t)p->type; w.hidden = p->hidden;
        w.decimals = p->decimals; w.cmd_status = p->cmd_status;
        w.value = p->value; w.vmin = p->vmin; w.vmax = p->vmax; w.step = p->step;
        strncpy(w.name, p->name, sizeof(w.name) - 1);
        strncpy(w.text, p->text, sizeof(w.text) - 1);
        bool known = (_elrs_known >> w.field_id) & 1u;
        if (known && memcmp(&w, &_elrs_shadow[w.field_id], sizeof w) == 0) continue;
        if (!put(MSG_ELRS_PARAM, _seq_out++, &w, sizeof w, true)) return;      // tele a sor: később újra
        _elrs_shadow[w.field_id] = w; _elrs_known |= (uint64_t)1 << w.field_id;
        _elrs_rr = (uint8_t)((i + 1) % n); _elrs_last = _now;
        return;                                                                // egy mező ciklusonként
    }
}

uint8_t LinkServer::elrsWrite(const LinkFrame& f) {
    if (f.len != sizeof(WireElrsWrite)) return ERR_SIZE;
    WireElrsWrite w; memcpy(&w, f.payload, sizeof w);
    w.str[sizeof(w.str) - 1] = 0;
    const LiveParam* p = _crsf->liveByField(w.field_id);
    if (!p || w.field_id == 0) return ERR_NOT_FOUND;

    switch (w.kind) {
        case 0: {                                 // szám / felsorolás
            switch (p->type) {
                case ParamType::P_UINT8: case ParamType::P_INT8: case ParamType::P_UINT16: case ParamType::P_INT16:
                case ParamType::P_UINT32: case ParamType::P_INT32: case ParamType::P_FLOAT:
                    if (p->vmax > p->vmin && (w.value < p->vmin || w.value > p->vmax)) return ERR_RANGE;
                    break;
                case ParamType::P_TEXT_SELECTION:
                    if (w.value < 0 || w.value > 255) return ERR_RANGE;
                    break;
                default: return ERR_STATE;
            }
            _crsf->writeParamValue(*p, w.value);
            return ERR_NONE; }
        case 1:                                   // szöveg
            if (p->type != ParamType::P_STRING) return ERR_STATE;
            _crsf->writeParamString(*p, w.str);
            return ERR_NONE;
        case 2:                                   // parancs (Bind, Wi-Fi...)
            if (p->type != ParamType::P_COMMAND) return ERR_STATE;
            _crsf->writeParamCommand(w.field_id);
            return ERR_NONE;
    }
    return ERR_UNKNOWN;
}
