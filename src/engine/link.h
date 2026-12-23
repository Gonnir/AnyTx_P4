#pragma once
#include <Arduino.h>
#include "anytx_link.h"
#include "config.h"
#include "config_manager.h"
#include "crsf.h"
#include "input.h"
#include "engine.h"
#include "usb_diag.h"
#include "voice.h"

// ═══════════════════════════════════════════════════════════════════════════════
//  LinkServer – the RP2040 side of the panel connection (see shared/anytx_link.h)
//
//  The RP2040 is the authoritative side: it holds the settings and mixes the channels, the panel only requests and
//  displays. It checks every incoming request (range, size) before writing it into the settings; a bad
//  request gets a NAK, on which the panel reads the valid value again. The server never blocks waiting for
//  the panel: outgoing data goes through a ring buffer, and the channel and status stream can be dropped.
//
//  It implements VoiceSink too: instead of the old DFPlayer it sends the sounds to the panel as events.
// ═══════════════════════════════════════════════════════════════════════════════

// Abstract interface of the serial line (Serial2 on Arduino, a memory pipe on the host).
struct LinkIO {
    virtual int  read() = 0;                              // -1 if there is no byte
    virtual int  writable() = 0;                          // how many bytes can be written without blocking (may be small)
    virtual void write(const uint8_t* d, size_t n) = 0;
    virtual ~LinkIO() {}
};

// What is hardware-dependent and not the link's business.
struct LinkPlatform {
    virtual void reboot(bool safe_mode) = 0;              // restart; safe_mode = without the USB host
    virtual void ppmApply(const PPMConfig& c) = 0;        // restarting the PPM output with the new timing
    virtual ~LinkPlatform() {}
};

class LinkServer : public VoiceSink {
public:
    void begin(LinkIO* io, LinkPlatform* plat, ConfigManager* cfg, CRSFEngine* crsf, InputManager* input,
               ChannelMixer* mixer, Engine* engine, UsbDiag* diag, uint32_t boot_id);

    // In every loop(). ch = the channels going to the output (after overrides), in = the input snapshot.
    void service(const uint16_t ch[CRSF_NUM_CHANNELS], const InputState& in, uint32_t now);
    void setRunningOutput(OutputMode m) { _run_out = m; }
    void setRunningUsb(UsbPort run, uint8_t configured) { _run_usb = (uint8_t)run; _boot_usb = configured; }

    // ── VoiceSink ─────────────────────────────────────────────────────────────
    void play(uint16_t track) override;
    void beep(uint8_t kind, uint8_t param) override;
    void setVolume(uint8_t v) override;
    void setEnabled(bool en) override { _voice_enabled = en; }
    // The start-up sound: played when the panel connects (but only within 20 s of start-up).
    void queueStartup(uint16_t track, uint32_t now) { _startup_track = track; _startup_deadline = now + 20000; }

    // ── Events (from the INO) ────────────────────────────────────────────────
    // The RP itself replaced the configuration (e.g. a controller's profile was loaded): the panel reads everything again.
    void notifyProfileChanged();
    void event(uint8_t ev, uint16_t arg);

    // ── Tunnel: the AnyTxCompanion text protocol over the panel's Wi-Fi ──────────────────────────
    // The Companion reads the incoming bytes (tunnelRead), tunnelWrite sends its answers back in MSG_TUNNEL frames.
    // tunnelWrite blocks deliberately (the long GET dump must not be lost), but only while the panel is alive.
    int  tunnelAvailable() const { return _tun_rx_n; }
    int  tunnelRead();
    void tunnelWrite(const uint8_t* d, size_t n);
    void tunnelFlush() { pumpTx(true); }

    bool panelAlive() const { return _alive; }
    uint16_t virtMask() const { return _virt; }    // the display's virtual buttons (bit i = Virt i+1, 16 of them)
    int16_t virtAxis(uint8_t i) const { return i < MAX_VIRT_AXES ? _vax[i] : 0; }   // the display's virtual axes (-32767..32767)
    void    notifyTrims() { _post_ch |= 1u; }                                        // the engine changed the trims (trim button): notifying the panel
    void    notifyGVar(uint8_t i) { if (i < GVAR_MAX) _post_ch |= (uint16_t)(2u << i); }   // a global variable (Adjust GV)
    uint32_t rxFrames() const { return _rx_frames; }
    uint32_t rxBad()    const { return _parser.bad(); }
    uint32_t txDropped() const { return _tx_drop; }
    uint32_t bootId()   const { return _boot_id; }
    bool calBypass()    const { return _cal_bypass; }

private:
    uint32_t _telem_due = 0;              // scheduling of MSG_TELEM (5 Hz)
    LinkIO*       _io = nullptr;
    LinkPlatform* _plat = nullptr;
    ConfigManager* _cfg = nullptr;
    CRSFEngine*   _crsf = nullptr;
    InputManager* _input = nullptr;
    ChannelMixer* _mixer = nullptr;
    Engine*       _eng = nullptr;
    UsbDiag*      _diag = nullptr;
    uint32_t      _boot_id = 0;

    // ── Reception ─────────────────────────────────────────────────────────────────
    LinkParser _parser;
    uint32_t   _rx_frames = 0;
    uint32_t   _last_rx = 0, _next_hello = 0;
    bool       _alive = false;
    uint16_t   _virt = 0; uint32_t _virt_ms = 0;
    int16_t    _vax[MAX_VIRT_AXES] = {};
    uint16_t   _post_ch = 0; uint32_t _post_ch_ms = 0;
    uint32_t   _now = 0;

    // The last request (type, seq) -> result. A request sent again (because of a lost ACK) is not executed
    // once more, only the earlier answer is repeated. Cleared on HELLO and on a new session.
    bool _lr_valid = false; uint8_t _lr_type = 0, _lr_seq = 0, _lr_code = 0;

    // ── Transmission ──────────────────────────────────────────────────────────────────
    static const uint16_t TXN = 2048;
    uint8_t  _tx[TXN];
    uint16_t _tx_head = 0, _tx_tail = 0, _tx_n = 0;
    uint32_t _tx_drop = 0;
    uint8_t  _seq_out = 0;
    bool put(uint8_t type, uint8_t seq, const void* p, uint8_t len, bool droppable);
    void pumpTx(bool all = false);
    void ack(uint8_t of_type, uint8_t of_seq, uint8_t code);
    void sendHello();

    // ── Folyamok ──────────────────────────────────────────────────────────────
    uint16_t _ch[CRSF_NUM_CHANNELS] = {};
    InputState _in;
    uint8_t  _fast_hz = 30;
    uint32_t _fast_due = 0, _slow_due = 0, _slow_sent = 0, _diag_due = 0;
    bool     _slow_force = false;
    WireSlow _slow_last;
    bool     _slow_have = false;
    bool     _diag_on = false;
    bool     _dev_was = false, _mod_was = false;
    void sendFast();
    void sendSlow(bool force);
    void sendDiag();

    // ── Sound ──────────────────────────────────────────────────────────────────
    bool     _voice_enabled = true;
    uint8_t  _volume = 20, _volume_sent = 255;
    uint16_t _startup_track = 0; uint32_t _startup_deadline = 0;

    // ── Requests ───────────────────────────────────────────────────────────────
    void onFrame(const LinkFrame& f);
    void onContact();
    uint8_t handle(const LinkFrame& f);
    uint8_t cfgGet(const LinkFrame& f);
    uint8_t cfgSet(const LinkFrame& f);
    uint8_t cfgCommit(const LinkFrame& f);
    uint8_t profList(const LinkFrame& f);
    void    sendLibPage();
    WireLibReq _lib_req = {}; bool _lib_pending = false;
    uint8_t profCmd(const LinkFrame& f);
    uint8_t command(const LinkFrame& f);
    uint8_t elrsReq(const LinkFrame& f);
    uint8_t elrsWrite(const LinkFrame& f);
    void sendCfg(uint8_t sec, uint8_t idx, uint8_t seq);
    uint8_t setGlobal(const WireGlobal& w);
    uint8_t setCal(uint8_t idx, const WireCal& w);
    uint8_t setSf(uint8_t idx, const WireSF& w);
    uint8_t setTimer(uint8_t idx, const WireTimer& w);
    uint8_t setSound(const WireSound& w);
    uint8_t setProfileMeta(const WireProfileMeta& w);
    uint8_t setPanelPin(uint8_t idx, const WirePanelPin& w);

    // Things to be sent AFTER the ACK (the panel waits for the ACK, the rest makes sense only after it).
    bool     _post_proflist = false, _post_profile_ev = false, _post_global = false;
    uint16_t _post_toast = 0;
    void flushPost();

    // ── Tunnel ──
    static const uint16_t TUNN = 1024;
    uint8_t  _tun_rx[TUNN];
    uint16_t _tun_rx_head = 0, _tun_rx_tail = 0, _tun_rx_n = 0;
    uint8_t tunnelIn(const LinkFrame& f);

    // ── Restart / calibration ──────────────────────────────────────────────
    bool _reboot_pending = false, _reboot_safe = false; uint32_t _reboot_at = 0;
    uint8_t _run_usb = 0, _boot_usb = 0;          // the actual role of the USB port, and the setting at start-up
    OutputMode _run_out = OutputMode::CRSF;       // the output started at start-up
    void scheduleReboot(bool safe);
    bool _cal_bypass = false;

    // ── Playing over the ELRS tree ────────────────────────────────────────────────────
    static const uint8_t ELRS_MAX = 48;                // = a panel MODEL_MAX_ELRS-e
    WireElrsParam _elrs_shadow[ELRS_MAX];
    uint64_t _elrs_known = 0;
    uint8_t  _elrs_rr = 0; uint32_t _elrs_last = 0;
    void elrsPump();
    void elrsReset() { _elrs_known = 0; _elrs_rr = 0; }
};
