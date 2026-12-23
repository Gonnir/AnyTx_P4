#include "link.h"
#include "hal.h"

// ═══════════════════════════════════════════════════════════════════════════════
//  Wire <-> AppConfig conversion and checking
// ═══════════════════════════════════════════════════════════════════════════════
namespace {

inline bool is_bool01(uint8_t v) { return v <= 1; }
inline bool in_range(int v, int lo, int hi) { return v >= lo && v <= hi; }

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
    if (w.type == (uint8_t)SFType::SAY_VALUE && (w.override_ch >= TS_COUNT || !TELEM_SENSORS[w.override_ch].numeric || w.override_ch == TS_NONE || w.timer_set_s > 600)) return false;
    if (w.type == (uint8_t)SFType::ADJUST_GV && (w.override_ch >= GVAR_MAX || w.timer_idx > 2 || (int16_t)w.sound_track < -1024 || (int16_t)w.sound_track > 1024 ||
                                                 (w.timer_idx == 1 && !ls_op_valid(w.vol_min, w.vol_max, true)))) return false;
    if (w.type >= (uint8_t)SFType::TIMER_SET && w.type != (uint8_t)SFType::VOLUME && w.type != (uint8_t)SFType::SAY_VALUE && w.type != (uint8_t)SFType::ADJUST_GV && w.timer_idx >= MAX_TIMERS) return false;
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
    w.inact_enabled = c.inactivity.enabled; w.inact_minutes = c.inactivity.minutes; w.usb_port = c.usb_port;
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

static_assert(LINK_NUM_CHANNELS == CRSF_NUM_CHANNELS, "number of channels");
static_assert(LINK_MAX_AXES == MAX_INPUT_AXES, "number of axes");
static_assert(LINK_MAX_SF == MAX_SPECIAL_FUNCS, "number of SFs");
static_assert(LINK_MAX_TIMERS == MAX_TIMERS, "number of timers");
static_assert(LINK_MAX_TRIGGERS == MAX_SOUND_TRIGGERS, "number of triggers");
static_assert(LINK_SOUND_EVENTS == SOUND_EVENT_COUNT, "number of sound events");
static_assert(LINK_PROFILE_NAME == PROFILE_NAME_LEN, "profile name length");

} // namespace

// ═══════════════════════════════════════════════════════════════════════════════
//  Start, transmission and reception
// ═══════════════════════════════════════════════════════════════════════════════
void LinkServer::begin(LinkIO* io, LinkPlatform* plat, ConfigManager* cfg, CRSFEngine* crsf, InputManager* input,
                       ChannelMixer* mixer, Engine* engine, UsbDiag* diag, uint32_t boot_id) {
    _io = io; _plat = plat; _cfg = cfg; _crsf = crsf; _input = input; _mixer = mixer; _eng = engine; _diag = diag;
    _boot_id = boot_id;
    for (auto& c : _ch) c = CRSF_CHANNEL_MID;
    _volume = cfg->cfg.sound.volume > 30 ? 30 : cfg->cfg.sound.volume;
    _voice_enabled = cfg->cfg.sound.enabled;
    _next_hello = 300;                           // the first HELLO signal 300 ms after start-up
}

bool LinkServer::put(uint8_t type, uint8_t seq, const void* p, uint8_t len, bool droppable) {
    uint16_t need = (uint16_t)len + ANYTX_LINK_OVERHEAD;
    // A droppable stream is queued only if plenty of room remains for the answers.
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
        if (w < 1) w = 1;                         // one byte can always go: waits at most a few µs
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
    if (_cfg->pendingSave()) _cfg->save();       // the unsaved change should not be lost
    _reboot_pending = true; _reboot_safe = safe; _reboot_at = _now + 500;
    event(EV_REBOOTING, safe ? 1 : 0);
}

void LinkServer::onContact() {
    _lr_valid = false;
    _slow_force = true; _slow_have = false;
    _fast_due = _slow_due = _now;
    // The panel's sound should start with the current volume, and the start-up sound should be played too.
    _volume_sent = _volume;
    event(EV_SET_VOLUME, _volume);
    if (_startup_track) {
        if ((int32_t)(_startup_deadline - _now) > 0) play(_startup_track);
        _startup_track = 0;
    }
    _dev_was = _in.connected; _mod_was = _crsf->deviceFound();
}

// ═══════════════════════════════════════════════════════════════════════════════
//  Main loop
// ═══════════════════════════════════════════════════════════════════════════════
void LinkServer::service(const uint16_t ch[CRSF_NUM_CHANNELS], const InputState& in, uint32_t now) {
    _now = now;
    for (uint8_t i = 0; i < CRSF_NUM_CHANNELS; i++) _ch[i] = ch[i];
    _in = in;

    // ── reception (at most 512 bytes per call so that the loop does not stall) ──
    for (int budget = 512; budget > 0; budget--) {
        int c = _io->read();
        if (c < 0) break;
        if (_parser.push((uint8_t)c)) onFrame(_parser.frame());
    }

    // ── is the panel alive? ──
    // The virtual buttons count only with a live UI: if no state arrives for 1 s, they are treated as released.
    if (_virt && (now - _virt_ms) > 1000) _virt = 0;
    // Channels modified by the engine (trim buttons) into the panel's cache: unsolicited CFG_DATA, at 50 Hz at most
    if (_post_ch && _alive && now - _post_ch_ms >= 20) {
        _post_ch_ms = now;
        if (_post_ch & 1u)   sendCfg(CS_TRIMS, 0, 0);                 // bit 0: the trims
        for (uint8_t i = 0; i < GVAR_MAX; i++) if (_post_ch & (2u << i)) sendCfg(CS_GVAR, i, 0);   // bits 1..9: the global variables
        _post_ch = 0;
    }
    if (!_alive) _post_ch = 0;
    if (_alive && (now - _last_rx) > 3000) {
        _alive = false; _diag_on = false; _slow_have = false; _volume_sent = 255; _lr_valid = false;
        _tun_rx_head = _tun_rx_tail = _tun_rx_n = 0;     // the tunnel bytes of a panel that has gone cannot outlive the session
    }
    // If the panel disappeared during a calibration, the raw axis value cannot stay on the output.
    if (_cal_bypass && !_alive) { _input->setCalBypass(false); _cal_bypass = false; }

    if (!_alive) {
        // While there is no panel, a HELLO signal is given every 1 s: this way a panel starting late finds us too.
        if ((int32_t)(now - _next_hello) >= 0) { _next_hello = now + 1000; sendHello(); }
    } else {
        flushPost();                              // deferred sends requested by the INO (e.g. notifyProfileChanged)
        // module / device change -> event
        bool dev = in.connected, mod = _crsf->deviceFound();
        if (dev != _dev_was) { _dev_was = dev; event(EV_DEVICE, dev ? 1 : 0); }
        if (mod != _mod_was) { _mod_was = mod; event(EV_MODULE, mod ? 1 : 0); }

        // ── streams ──
        uint32_t period = 1000u / (_fast_hz ? _fast_hz : 30);
        if ((int32_t)(now - _fast_due) >= 0) { _fast_due = now + period; sendFast(); }
        sendSlow(false);
        if ((int32_t)(now - _telem_due) >= 0) { _telem_due = now + 200; WireTelem t = _crsf->telemetry(now); put(MSG_TELEM, _seq_out++, &t, sizeof t, false); }
        if (_diag_on && (int32_t)(now - _diag_due) >= 0) { _diag_due = now + 200; sendDiag(); }
        elrsPump();
    }

    // The running output (CRSF / PPM / USB joystick) can be set only at start-up: if the one in the settings
    // (profile or device default) differs from it, we save - the output into the profile's file too - and restart.
    // Loading a profile with the same output does not restart.
    if (!_reboot_pending && effectiveOut(_cfg->cfg) != _run_out) {
        _eng->persistActiveOutput();
        _cfg->save();
        scheduleReboot(false);
    }

    // The role of the USB port can be set only at start-up too. With the joystick output the port belongs to the PC anyway: saving is enough there.
    if (BOARD_USB_SHARED && !_reboot_pending && _cfg->cfg.usb_port != _boot_usb && _run_out != OutputMode::USB_JOY) {
        _cfg->save();
        scheduleReboot(false);
    }

    if (_reboot_pending && (int32_t)(now - _reboot_at) >= 0) {
        pumpTx(true);                             // EV_REBOOTING still goes out
        _plat->reboot(_reboot_safe);
        _reboot_pending = false;                  // on the host the call returns; on the device it does not
    }

    pumpTx(false);
}

// ═══════════════════════════════════════════════════════════════════════════════
//  Streams
// ═══════════════════════════════════════════════════════════════════════════════
void LinkServer::sendFast() {
    WireFast f = {};
    for (uint8_t i = 0; i < LINK_NUM_CHANNELS; i++) f.ch[i] = _ch[i];
    for (uint8_t i = 0; i < LINK_MAX_AXES; i++) f.axes[i] = _in.axes[i];
    f.buttons = _in.buttons; f.num_axes = _in.num_axes; f.num_buttons = _in.num_buttons;
    static_assert(LINK_PANEL_SLOTS == PANEL_SLOTS && LINK_PANEL_PINS == PANEL_IO_PINS && LINK_PANEL_BTNS == PANEL_BTNS, "panel slots");
    for (uint8_t i = 0; i < PANEL_SLOTS; i++) {
        f.pio_raw[i] = _in.praw[i];
        f.pio_val[i] = _in.pval[i];
    }
    f.pio_btn = _in.pbtn_live; f.pio_on = _in.panel_on; f.ads_addr = _in.ads_addr; f.iox = _in.iox;
    f.ls_state = _in.logic;
    if (_mixer) for (uint8_t i = 0; i < NUM_INPUTS; i++) { f.inp[i] = _mixer->inputValues()[i]; f.iline[i] = _mixer->activeLines()[i]; }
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
    if (present) fl |= LF_MODULE;                 // CRSF: the module answers; joystick: the PC has recognised it
    LinkStats ls = _crsf->linkStats();
    if (ls.valid)              fl |= LF_LINK_OK;
    if (_eng->safeMode())      fl |= LF_SAFE_MODE;
    if (_cfg->pendingSave())   fl |= LF_DIRTY;
    s.usb_run = _run_usb;
    s.flags = fl; s.mode = (uint8_t)_cfg->cfg.mode; s.source = (uint8_t)_in.source; s.out_mode = (uint8_t)_run_out;   // the output actually running
    s.override_mask = _eng->overriddenChannelMask();
    s.radio = _eng->curRadio(); s.model = _eng->curModel();
    strncpy(s.radio_name, _eng->radioName(), LINK_PROFILE_NAME - 1);
    strncpy(s.prof_name, _eng->modelName(), LINK_PROFILE_NAME - 1);
    static_assert(LINK_IMG_NAME == MODEL_IMG_NAME, "image name size");
    memcpy(s.model_img, _cfg->cfg.md.image, LINK_IMG_NAME); s.model_img[LINK_IMG_NAME - 1] = 0;
    s.link.lq = ls.lq; s.link.rssi1 = ls.rssi1; s.link.rssi2 = ls.rssi2; s.link.snr = ls.snr;
    s.link.antenna = ls.antenna; s.link.rf_mode = ls.rf_mode; s.link.tx_pwr_idx = ls.tx_pwr_idx;
    s.link.dl_lq = ls.dl_lq; s.link.dl_rssi = ls.dl_rssi; s.link.dl_snr = ls.dl_snr;
    for (uint8_t i = 0; i < LINK_MAX_TIMERS; i++) {
        const Engine::TimerRT& t = _eng->timerRT(i);
        int32_t v = t.value_s; if (v > 32767) v = 32767; if (v < -32768) v = -32768;
        s.timers[i].value_s = (int16_t)v; s.timers[i].running = t.running;
    }
    s.model_id = _cfg->cfg.md.model_id;
    s.elrs_count = _crsf->discoveryDone(); s.elrs_total = _crsf->discoveryTotal();

    bool changed = !_slow_have || memcmp(&s, &_slow_last, sizeof s) != 0;
    uint32_t since = _now - _slow_sent;
    // On a change at most 10 Hz, otherwise a 5 Hz "sign of life".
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
//  Incoming frames
// ═══════════════════════════════════════════════════════════════════════════════
void LinkServer::onFrame(const LinkFrame& f) {
    _rx_frames++;
    _last_rx = _now;
    if (!_alive) { _alive = true; onContact(); }

    switch (f.type) {
    case MSG_HELLO:                               // every panel HELLO is answered with a HELLO, and a new session begins
        _lr_valid = false;
        sendHello();
        break;
    case MSG_PING:
        put(MSG_PONG, f.seq, f.payload, f.len, false);
        break;
    case MSG_VIRT:                                 // state of the virtual buttons (without ACK, the UI repeats it)
        if (f.len >= 2) { _virt = (uint16_t)(f.payload[0] | (f.payload[1] << 8)); _virt_ms = _now; }
        // The axes (if the frame brings them) stay in place like a real potentiometer: they do not jump on a dropout either.
        if (f.len >= 2 + MAX_VIRT_AXES) for (uint8_t i = 0; i < MAX_VIRT_AXES; i++) {
            int v = (int8_t)f.payload[2 + i]; if (v < -100) v = -100; if (v > 100) v = 100;
            int32_t r = (v * 32768 + (v >= 0 ? 50 : -50)) / 100;            // rounded: the 6 positions should be exactly -100/-60/-20/+20/+60/+100%
            _vax[i] = (int16_t)(r > 32767 ? 32767 : r);
        }
        break;
    case MSG_CFG_GET: case MSG_CFG_SET: case MSG_CFG_COMMIT:
    case MSG_PROF_LIST: case MSG_PROF_CMD: case MSG_CMD:
    case MSG_ELRS_REQ: case MSG_ELRS_WRITE: case MSG_TUNNEL: {
        // Retransmission because of a lost ACK: the same answer is repeated, it is not executed again
        // (a second "save new profile" would create two slots).
        bool is_get = f.type == MSG_CFG_GET;
        if (!is_get && _lr_valid && f.type == _lr_type && f.seq == _lr_seq) { ack(f.type, f.seq, _lr_code); break; }
        uint8_t code = handle(f);
        _lr_valid = true; _lr_type = f.type; _lr_seq = f.seq; _lr_code = code;
        if (!is_get || code != ERR_NONE) ack(f.type, f.seq, code);   // the answer to a GET is the CFG_DATA itself
        flushPost();
        break; }
    default: break;                                // unknown type: ignored
    }
}

// ── Tunnel ───────────────────────────────────────────────────────────────────
uint8_t LinkServer::tunnelIn(const LinkFrame& f) {
    if (f.len > LINK_TUNNEL_MAX) return ERR_SIZE;
    if (TUNN - _tun_rx_n < f.len) return ERR_BUSY;           // the panel sends it again a little later, with a new seq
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
        if (!_alive) return;                                  // no panel: the output is dropped, we do not block
        uint8_t k = n < LINK_TUNNEL_MAX ? (uint8_t)n : (uint8_t)LINK_TUNNEL_MAX;
        if (!put(MSG_TUNNEL, _seq_out++, d, k, false)) { pumpTx(true); continue; }   // the ring is full: flush it, then again
        d += k; n -= k;
    }
}

void LinkServer::flushPost() {
    if (_post_toast)      { event(EV_TOAST, _post_toast); _post_toast = 0; }
    if (_post_profile_ev) { event(EV_PROFILE, 0); _post_profile_ev = false; }
    if (_post_proflist)   { _post_proflist = false; event(EV_PROFILE, 1); }   // the library changed: the panel reads its lists again
    if (_post_global)     { _post_global = false; sendCfg(CS_GLOBAL, 0, 0); }
    if (_lib_pending)     { _lib_pending = false; sendLibPage(); }
}

uint8_t LinkServer::handle(const LinkFrame& f) {
    switch (f.type) {
        case MSG_CFG_GET:    return cfgGet(f);
        case MSG_CFG_SET:    return cfgSet(f);
        case MSG_CFG_COMMIT: return cfgCommit(f);
        case MSG_PROF_LIST:  return profList(f);
        case MSG_PROF_CMD:   return profCmd(f);
        case MSG_CMD:        return command(f);
        case MSG_ELRS_REQ:   return elrsReq(f);
        case MSG_ELRS_WRITE: return elrsWrite(f);
        case MSG_TUNNEL:     return tunnelIn(f);
    }
    return ERR_UNKNOWN;
}

// ═══════════════════════════════════════════════════════════════════════════════
//  Reading settings
// ═══════════════════════════════════════════════════════════════════════════════
void LinkServer::sendCfg(uint8_t sec, uint8_t idx, uint8_t seq) {
    uint8_t buf[2 + 80];
    buf[0] = sec; buf[1] = idx;
    size_t n = 0;
    const AppConfig& c = _cfg->cfg;
    switch (sec) {
        case CS_GLOBAL:  { WireGlobal w = toWire(c); n = sizeof w; memcpy(buf + 2, &w, n); break; }
        case CS_EXPO:    { if (idx >= EXPO_MAX) return; n = sizeof(WireExpo); memcpy(buf + 2, &c.md.expo[idx], n); break; }
        case CS_INNAME:  { if (idx >= NUM_INPUTS) return; n = sizeof(WireName); memcpy(buf + 2, &c.md.in_name[idx], n); break; }
        case CS_CURVE:   { if (idx >= CURVE_MAX) return; n = sizeof(WireCurve); memcpy(buf + 2, &c.md.curve[idx], n); break; }
        case CS_TRIMS:   { n = sizeof(WireTrims); memcpy(buf + 2, &c.md.trims, n); break; }
        case CS_TRIMBTN: { n = sizeof(WireTrimBtns); memcpy(buf + 2, &c.rd.tbtn, n); break; }
        case CS_GVAR:    { if (idx >= GVAR_MAX) return; n = sizeof(WireGVar); memcpy(buf + 2, &c.md.gv[idx], n); break; }
        case CS_OUTPUT:  { if (idx >= NUM_OUTPUTS) return; n = sizeof(WireOutput); memcpy(buf + 2, &c.md.out[idx], n); break; }
        case CS_CONTROL: { if (idx >= CTL_MAX) return; n = sizeof(WireControl); memcpy(buf + 2, &c.rd.ctl[idx], n); break; }
        case CS_CAL:     { const AxisCal& a = c.rd.cal[idx]; WireCal w = { a.min, a.center, a.max, a.deadband }; n = sizeof w; memcpy(buf + 2, &w, n); break; }
        case CS_SF:      { WireSF w = toWire(c.md.sf[idx]); n = sizeof w; memcpy(buf + 2, &w, n); break; }
        case CS_TALARM:  { if (idx >= TELEM_MAX_ALARMS) return; n = sizeof(WireTAlarm); memcpy(buf + 2, &c.md.talarm[idx], n); break; }
        case CS_LOGIC:   { if (idx >= LS_MAX) return; n = sizeof(WireLogic); memcpy(buf + 2, &c.md.ls[idx], n); break; }
        case CS_MIXL:    { if (idx >= MIXL_MAX) return; n = sizeof(WireMixLine); memcpy(buf + 2, &c.md.mixl[idx], n); break; }
        case CS_TIMER:   { WireTimer w = { c.md.timers[idx].enabled, (uint8_t)c.md.timers[idx].kind, c.md.timers[idx].start_s, c.md.timer_minute_call[idx] }; n = sizeof w; memcpy(buf + 2, &w, n); break; }
        case CS_SOUND:   { WireSound w = toWireSound(c); n = sizeof w; memcpy(buf + 2, &w, n); break; }
        case CS_PROFILE: { WireProfileMeta w = { c.md.model_id, c.md.trim_sound_off, (uint8_t)c.rd.panel_io_on, c.md.profile_out }; n = sizeof w; memcpy(buf + 2, &w, n); break; }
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
        case CS_GLOBAL: case CS_SOUND: case CS_PROFILE: case CS_TRIMS: case CS_TRIMBTN: max_idx = 1; break;
        case CS_EXPO:    max_idx = EXPO_MAX; break;
        case CS_INNAME:  max_idx = NUM_INPUTS; break;
        case CS_CURVE:   max_idx = CURVE_MAX; break;
        case CS_GVAR:    max_idx = GVAR_MAX; break;
        case CS_OUTPUT:  max_idx = NUM_OUTPUTS; break;
        case CS_CONTROL: max_idx = CTL_MAX; break;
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
//  Writing settings (RAM only; flash is written by COMMIT / the automatic save)
// ═══════════════════════════════════════════════════════════════════════════════
uint8_t LinkServer::cfgSet(const LinkFrame& f) {
    if (f.len < 2) return ERR_SIZE;
    uint8_t sec = f.payload[0], idx = f.payload[1];
    const uint8_t* d = f.payload + 2; uint8_t n = f.len - 2;
    switch (sec) {
        case CS_GLOBAL:  { if (n != sizeof(WireGlobal))      return ERR_SIZE; WireGlobal w;      memcpy(&w, d, sizeof w); return setGlobal(w); }
        case CS_EXPO:    { if (n != sizeof(WireExpo))        return ERR_SIZE; if (idx >= EXPO_MAX)          return ERR_RANGE; WireExpo w;    memcpy(&w, d, sizeof w);
                           if (!expo_valid(w)) return ERR_RANGE; if (w.src_type == LSO_NONE) w = WireExpo{}; _cfg->cfg.md.expo[idx] = w; _cfg->markDirty(); return ERR_NONE; }
        case CS_INNAME:  { if (n != sizeof(WireName))        return ERR_SIZE; if (idx >= NUM_INPUTS)        return ERR_RANGE; WireName w;    memcpy(&w, d, sizeof w);
                           if (!name_ok(w.name, IO_NAME)) return ERR_RANGE; _cfg->cfg.md.in_name[idx] = w; _cfg->markDirty(); return ERR_NONE; }
        case CS_CURVE:   { if (n != sizeof(WireCurve))       return ERR_SIZE; if (idx >= CURVE_MAX)         return ERR_RANGE; WireCurve w;   memcpy(&w, d, sizeof w);
                           if (!curve_valid(w)) return ERR_RANGE; _cfg->cfg.md.curve[idx] = w; _cfg->markDirty(); return ERR_NONE; }
        case CS_TRIMS:   { if (n != sizeof(WireTrims))       return ERR_SIZE; WireTrims w; memcpy(&w, d, sizeof w);
                           if (!trims_valid(w)) return ERR_RANGE; _cfg->cfg.md.trims = w; _cfg->markDirty(); return ERR_NONE; }
        case CS_TRIMBTN: { if (n != sizeof(WireTrimBtns))    return ERR_SIZE; WireTrimBtns w; memcpy(&w, d, sizeof w);
                           if (!trimbtns_valid(w)) return ERR_RANGE; _cfg->cfg.rd.tbtn = w; _cfg->markDirty(); return ERR_NONE; }
        case CS_GVAR:    { if (n != sizeof(WireGVar))        return ERR_SIZE; if (idx >= GVAR_MAX)          return ERR_RANGE; WireGVar w;    memcpy(&w, d, sizeof w);
                           if (!gvar_valid(w)) return ERR_RANGE; _cfg->cfg.md.gv[idx] = w; _cfg->markDirty(); return ERR_NONE; }
        case CS_OUTPUT:  { if (n != sizeof(WireOutput))      return ERR_SIZE; if (idx >= NUM_OUTPUTS)       return ERR_RANGE; WireOutput w;  memcpy(&w, d, sizeof w);
                           if (!output_valid(w)) return ERR_RANGE; _cfg->cfg.md.out[idx] = w; _cfg->markDirty(); return ERR_NONE; }
        case CS_CONTROL: { if (n != sizeof(WireControl))     return ERR_SIZE; if (idx >= CTL_MAX)           return ERR_RANGE; WireControl w; memcpy(&w, d, sizeof w);
                           if (!control_valid(w)) return ERR_RANGE; if (w.type == LSO_NONE) w = WireControl{}; _cfg->cfg.rd.ctl[idx] = w; _cfg->markDirty(); return ERR_NONE; }
        case CS_CAL:     { if (n != sizeof(WireCal))         return ERR_SIZE; if (idx >= LINK_MAX_AXES)     return ERR_RANGE; WireCal w;     memcpy(&w, d, sizeof w); return setCal(idx, w); }
        case CS_SF:      { if (n != sizeof(WireSF))          return ERR_SIZE; if (idx >= LINK_MAX_SF)       return ERR_RANGE; WireSF w;      memcpy(&w, d, sizeof w); return setSf(idx, w); }
        case CS_TALARM:  { if (n != sizeof(WireTAlarm))      return ERR_SIZE; if (idx >= TELEM_MAX_ALARMS)  return ERR_RANGE; WireTAlarm w;  memcpy(&w, d, sizeof w);
                           if (!talarm_valid(w)) return ERR_RANGE; _cfg->cfg.md.talarm[idx] = w; _cfg->markDirty(); return ERR_NONE; }
        case CS_LOGIC:   { if (n != sizeof(WireLogic))       return ERR_SIZE; if (idx >= LS_MAX)            return ERR_RANGE; WireLogic w;   memcpy(&w, d, sizeof w);
                           if (!ls_valid(w)) return ERR_RANGE; _cfg->cfg.md.ls[idx] = w; _cfg->markDirty(); return ERR_NONE; }
        case CS_MIXL:    { if (n != sizeof(WireMixLine))     return ERR_SIZE; if (idx >= MIXL_MAX)          return ERR_RANGE; WireMixLine w; memcpy(&w, d, sizeof w);
                           if (!mixl_valid(w)) return ERR_RANGE; if (w.src_type == LSO_NONE) w = WireMixLine{}; _cfg->cfg.md.mixl[idx] = w; _cfg->markDirty(); return ERR_NONE; }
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
    if (w.hid_port > 1 || w.usb_port > 1 || w.thr_ch >= CRSF_NUM_CHANNELS || w.loss_action > (uint8_t)LinkLossAction::CUT_TX) return ERR_RANGE;
    if (!in_range(w.ppm_channels, 2, PPM_OUT_MAX_CH) || !in_range(w.ppm_frame_us, 5000, 40000) ||
        !in_range(w.ppm_pulse_us, 100, 1000) || w.loss_grace_ms > 5000 || !in_range(w.inact_minutes, 1, 99)) return ERR_RANGE;

    AppConfig& c = _cfg->cfg;

    // Another input device: the channels go to their defaults and the device restarts (as in the original).
    if (w.mode != (uint8_t)c.mode) {
        const uint8_t usb = c.usb_port;          // the role of the port belongs to the board, not to the input device
        _cfg->setDefaults((DeviceMode)w.mode);   // the new defaults are in effect; the old device's profile is not loaded back
        c.usb_port = usb;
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
    c.usb_port = w.usb_port;                      // service() saves and restarts

    (void)out_chg;                                // if the running output changes, service() saves and restarts
    if (inv_chg) {
        // A manual choice ends the automatic search (as in the original menu); takes effect live.
        c.crsf_auto_pol = false;
        _crsf->setInvert(c.crsf_invert);
        _crsf->setAutoPolarity(false);
        _post_global = true;                      // the panel's cache should not stay at "auto = on"
    } else if (auto_chg) {
        _crsf->setAutoPolarity(c.crsf_auto_pol);
    }
    if (ppm_chg && _run_out == OutputMode::PPM) _plat->ppmApply(c.ppm);
    _cfg->markDirty();
    return ERR_NONE;
}

uint8_t LinkServer::setCal(uint8_t idx, const WireCal& w) {
    if (w.deadband > 25) return ERR_RANGE;
    AxisCal& a = _cfg->cfg.rd.cal[idx];
    a.min = w.min; a.center = w.center; a.max = w.max; a.deadband = w.deadband;
    _cfg->markDirty();
    return ERR_NONE;
}

uint8_t LinkServer::setSf(uint8_t idx, const WireSF& w) {
    if (!validSf(w)) return ERR_RANGE;
    fromWire(_cfg->cfg.md.sf[idx], w);
    _cfg->markDirty();
    return ERR_NONE;
}

uint8_t LinkServer::setTimer(uint8_t idx, const WireTimer& w) {
    if (!is_bool01(w.enabled) || w.kind > (uint8_t)TimerKind::COUNTUP || w.start_s > 5999 || !is_bool01(w.minute_call)) return ERR_RANGE;
    AppConfig& c = _cfg->cfg;
    TimerDef& t = c.md.timers[idx];
    // A new or deleted timer, or one with a changed type, restarts; editing the start value follows a count-down that is not running.
    bool full = (w.enabled != 0) != t.enabled || (TimerKind)w.kind != t.kind;
    t.enabled = w.enabled; t.kind = (TimerKind)w.kind; t.start_s = w.start_s;
    c.md.timer_minute_call[idx] = w.minute_call;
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
    setVolume(s.volume);                          // this event sets the panel's volume
    _cfg->markDirty();
    return ERR_NONE;
}

uint8_t LinkServer::setProfileMeta(const WireProfileMeta& w) {
    AppConfig& c = _cfg->cfg;
    bool id_chg = w.model_id != c.md.model_id;
    if (w.panel_io > 1 || w.out_sel > 3) return ERR_RANGE;
    c.md.model_id = w.model_id; c.md.trim_sound_off = w.trim_sound_off; c.rd.panel_io_on = w.panel_io; c.md.profile_out = w.out_sel;   // another output: service() restarts
    if (id_chg) _crsf->sendModelId(c.md.model_id);   // to the module immediately, as in the original
    _cfg->markDirty();
    return ERR_NONE;
}

uint8_t LinkServer::setPanelPin(uint8_t idx, const WirePanelPin& w) {
    if (w.func > PF_AXIS || w.invert > 1 || w.deadband > 25) return ERR_RANGE;
    if (w.func == PF_AXIS && !panelPinAnalog(idx)) return ERR_RANGE;           // axis only on an analog pin
    if (w.func == PF_BUTTON && !panelSlotCanButton(idx)) return ERR_RANGE;     // the ADS is potentiometer only
    if (w.min < 0 || w.max > panelRawMax(idx) || w.min >= w.max || w.center <= w.min || w.center >= w.max) return ERR_RANGE;
    PanelPinCfg& p = panelSlotCfg(_cfg->cfg, idx);
    p.func = (PanelFunc)w.func; p.invert = w.invert; p.min = w.min; p.center = w.center; p.max = w.max; p.deadband = w.deadband;
    _cfg->markDirty();
    return ERR_NONE;
}

// ═══════════════════════════════════════════════════════════════════════════════
//  Saving
// ═══════════════════════════════════════════════════════════════════════════════
uint8_t LinkServer::cfgCommit(const LinkFrame& f) {
    bool to_profile = f.len >= 1 && (f.payload[0] & 1);
    if (_eng->curRadio()) to_profile = true;      // with a saved radio Save also writes into the library, otherwise the old one would be loaded back on a restart
    if (!_cfg->save()) { _post_toast = TOAST_FLASH_ERROR; return ERR_FLASH; }
    if (!to_profile) { _post_toast = TOAST_SAVED; return ERR_NONE; }
    switch (_eng->saveActive()) {
        case SaveResult::OK:        _post_toast = TOAST_PROFILE_SAVED; _post_proflist = true; return ERR_NONE;
        case SaveResult::NO_TARGET: _post_toast = TOAST_NO_PROFILE;    return ERR_STATE;
        case SaveResult::FULL:      _post_toast = TOAST_FLASH_ERROR;   return ERR_BUSY;
        default:                    _post_toast = TOAST_FLASH_ERROR;   return ERR_FLASH;
    }
}

// ═══════════════════════════════════════════════════════════════════════════════
//  Profiles
// ═══════════════════════════════════════════════════════════════════════════════
uint8_t LinkServer::profList(const LinkFrame& f) {
    if (f.len != sizeof(WireLibReq)) return ERR_SIZE;
    WireLibReq q; memcpy(&q, f.payload, sizeof q);
    if (q.kind > LIB_MODELS) return ERR_RANGE;
    _lib_req = q; _lib_pending = true;            // after the ACK (flushPost)
    return ERR_NONE;
}

void LinkServer::sendLibPage() {
    Library* lib = _eng->library();
    LibItem items[LINK_LIB_PAGE]; int total = 0, n = 0;
    if (lib && lib->available())
        n = _lib_req.kind == LIB_RADIOS ? lib->listRadios(items, LINK_LIB_PAGE, _lib_req.offset, &total)
                                        : lib->listModels(_lib_req.radio, items, LINK_LIB_PAGE, _lib_req.offset, &total);
    if (n <= 0) {                                 // empty page: an item with id 0 carries the total
        WireLibItem it = {}; it.kind = _lib_req.kind; it.radio = _lib_req.radio; it.total = (uint16_t)total; it.index = _lib_req.offset;
        put(MSG_PROF_ITEM, _seq_out++, &it, sizeof it, false);
        return;
    }
    for (int i = 0; i < n; i++) {
        WireLibItem it = {};
        it.kind = _lib_req.kind; it.radio = _lib_req.kind == LIB_RADIOS ? items[i].id : _lib_req.radio;
        it.total = (uint16_t)total; it.index = (uint16_t)(_lib_req.offset + i); it.id = items[i].id;
        it.vid = items[i].vid; it.pid = items[i].pid; it.out_sel = items[i].out_sel;
        memcpy(it.name, items[i].name, LINK_PROFILE_NAME); it.name[LINK_PROFILE_NAME - 1] = 0;
        memcpy(it.image, items[i].image, LINK_IMG_NAME); it.image[LINK_IMG_NAME - 1] = 0;
        it.active = _lib_req.kind == LIB_RADIOS ? items[i].id == _eng->curRadio()
                                                : (_lib_req.radio == _eng->curRadio() && items[i].id == _eng->curModel());
        put(MSG_PROF_ITEM, _seq_out++, &it, sizeof it, false);
    }
}

uint8_t LinkServer::profCmd(const LinkFrame& f) {
    if (f.len != sizeof(WireProfCmd)) return ERR_SIZE;
    WireProfCmd c; memcpy(&c, f.payload, sizeof c);
    c.name[sizeof c.name - 1] = 0;
    if (c.op != LIB_SET_IMAGE) c.name[LINK_PROFILE_NAME - 1] = 0;          // name: at most 15 characters
    if (!_eng->storeAvailable()) { _post_toast = TOAST_FLASH_ERROR; return ERR_FLASH; }
    auto loaded = [&]() { _post_toast = TOAST_PROFILE_LOADED; _post_profile_ev = true; _post_proflist = true; return (uint8_t)ERR_NONE; };
    auto listed = [&]() { _post_proflist = true; return (uint8_t)ERR_NONE; };

    switch (c.op) {
        case LIB_LOAD_RADIO: return _eng->loadRadio(c.radio, true) ? loaded() : (uint8_t)ERR_NOT_FOUND;
        case LIB_LOAD_MODEL: {
            FsHold hold;                          // the radio's most recent model should not control meanwhile, not even for a moment
            if (c.radio != _eng->curRadio() && !_eng->loadRadio(c.radio, false)) return ERR_NOT_FOUND;
            return _eng->loadModel(c.model, true) ? loaded() : (uint8_t)ERR_NOT_FOUND;
        }
        case LIB_SAVE:
            switch (_eng->saveActive()) {
                case SaveResult::OK: _post_toast = TOAST_PROFILE_SAVED; _post_proflist = true; return ERR_NONE;
                default:             _post_toast = TOAST_FLASH_ERROR;   return ERR_FLASH;
            }
        case LIB_NEW_RADIO:
            if (c.arg > Engine::RADIO_MANUAL) return ERR_RANGE;
            if (c.arg == Engine::RADIO_USB && !_eng->deviceVid()) return ERR_STATE;
            if (!_eng->newRadio(c.name, c.arg)) { _post_toast = TOAST_FLASH_ERROR; return ERR_FLASH; }
            _post_toast = TOAST_PROFILE_SAVED; return loaded();
        case LIB_NEW_MODEL:
            if (c.arg > 1) return ERR_RANGE;
            if (!_eng->newModel(c.name, c.arg == 1)) { _post_toast = TOAST_FLASH_ERROR; return ERR_FLASH; }
            _post_toast = TOAST_PROFILE_SAVED; _post_profile_ev = true; _post_proflist = true; return ERR_NONE;
        case LIB_DEL_RADIO:
            if (!_eng->deleteRadio(c.radio)) return ERR_NOT_FOUND;
            _post_toast = TOAST_PROFILE_DELETED; return listed();
        case LIB_DEL_MODEL:
            if (c.radio != _eng->curRadio()) { Library* l = _eng->library(); if (!l || !l->deleteModel(c.radio, c.model)) return ERR_NOT_FOUND; }
            else if (!_eng->deleteModel(c.model)) return ERR_NOT_FOUND;
            _post_toast = TOAST_PROFILE_DELETED; return listed();
        case LIB_REN_RADIO: return _eng->renameRadio(c.radio, c.name) ? listed() : (uint8_t)ERR_NOT_FOUND;
        case LIB_REN_MODEL:
            if (c.radio != _eng->curRadio()) { char nm[LIB_NAME]; Library* l = _eng->library();
                if (!l || !Engine::sanitizeName(c.name, nm, sizeof nm) || !l->renameModel(c.radio, c.model, nm)) return ERR_NOT_FOUND; return listed(); }
            return _eng->renameModel(c.model, c.name) ? listed() : (uint8_t)ERR_NOT_FOUND;
        case LIB_BIND_RADIO:
            if (!_eng->deviceVid()) return ERR_STATE;
            return _eng->bindRadio(c.radio) ? listed() : (uint8_t)ERR_NOT_FOUND;
        case LIB_SET_IMAGE:
            return _eng->setModelImage(c.radio, c.model, c.name) ? listed() : (uint8_t)ERR_NOT_FOUND;
    }
    return ERR_UNKNOWN;
}

// ═══════════════════════════════════════════════════════════════════════════════
//  Commands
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
            if (Library* l = _eng->library()) for (int guard = 0; guard < 64; guard++) {   // the whole library
                LibItem it[8]; int tot = 0, n = l->listRadios(it, 8, 0, &tot);
                if (n <= 0) break;
                for (int k = 0; k < n; k++) _eng->deleteRadio(it[k].id);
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
//  ELRS module parameter tree
// ═══════════════════════════════════════════════════════════════════════════════
uint8_t LinkServer::elrsReq(const LinkFrame& f) {
    if (f.len != 1) return ERR_SIZE;
    if (f.payload[0] == 0) { _crsf->beginDiscovery(); elrsReset(); return ERR_NONE; }   // complete walk again
    if (f.payload[0] == 1) { elrsReset(); return ERR_NONE; }                              // only sends again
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
        if (!put(MSG_ELRS_PARAM, _seq_out++, &w, sizeof w, true)) return;      // the queue is full: again later
        _elrs_shadow[w.field_id] = w; _elrs_known |= (uint64_t)1 << w.field_id;
        _elrs_rr = (uint8_t)((i + 1) % n); _elrs_last = _now;
        return;                                                                // one field per cycle
    }
}

uint8_t LinkServer::elrsWrite(const LinkFrame& f) {
    if (f.len != sizeof(WireElrsWrite)) return ERR_SIZE;
    WireElrsWrite w; memcpy(&w, f.payload, sizeof w);
    w.str[sizeof(w.str) - 1] = 0;
    const LiveParam* p = _crsf->liveByField(w.field_id);
    if (!p || w.field_id == 0) return ERR_NOT_FOUND;

    switch (w.kind) {
        case 0: {                                 // number / enumeration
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
        case 1:                                   // text
            if (p->type != ParamType::P_STRING) return ERR_STATE;
            _crsf->writeParamString(*p, w.str);
            return ERR_NONE;
        case 2:                                   // command (Bind, Wi-Fi...)
            if (p->type != ParamType::P_COMMAND) return ERR_STATE;
            _crsf->writeParamCommand(w.field_id);
            return ERR_NONE;
    }
    return ERR_UNKNOWN;
}
