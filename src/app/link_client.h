#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  LinkClient: the panel-side protocol client (Arduino-independent).
//
//  - HELLO handshake, 1 Hz heartbeat, link loss detection, resynchronisation
//  - loading the complete set of settings on connection (series of CFG_GETs)
//  - SETs with optimistic cache update, merging SETs of the same key
//    (dragging a slider does not flood the line), waiting for ACK, with retransmission
//  - one request under way at a time: simple and predictable
// ═══════════════════════════════════════════════════════════════════════════════
#include "anytx_link.h"
#include "model.h"

struct LinkTransport {
    virtual ~LinkTransport() {}
    virtual size_t   write(const uint8_t* d, size_t n) = 0;
    virtual int      read() = 0;          // -1 if there is no byte
    virtual uint32_t ms() = 0;
};

struct LinkEventSink {
    virtual ~LinkEventSink() {}
    virtual void onEvent(uint8_t ev, uint16_t arg) = 0;
};

// Receiver of the RP -> panel tunnel bytes (AnyTxCompanion text protocol over Wi-Fi).
struct TunnelSink {
    virtual ~TunnelSink() {}
    virtual void onTunnel(const uint8_t* d, uint8_t n) = 0;
};

class LinkClient {
public:
    LinkClient(LinkTransport& t, Model& m) : _t(t), _m(m) {}
    void setEventSink(LinkEventSink* s) { _sink = s; }
    void setTunnelSink(TunnelSink* s) { _tsink = s; }
    void poll();                          // to be called in every loop iteration

    // Settings: the cache is updated immediately, the SET goes into the queue.
    void setGlobal(const WireGlobal& v)            { _m.global = v; bump(); put(CS_GLOBAL, 0, &v, sizeof v); }
    void setSound(const WireSound& v)              { _m.sound  = v; bump(); put(CS_SOUND,  0, &v, sizeof v); }
    void setProfileMeta(const WireProfileMeta& v)  { _m.prof   = v; bump(); put(CS_PROFILE,0, &v, sizeof v); }
    void setExpo(uint8_t i, const WireExpo& v)     { if (i < EXPO_MAX)          { _m.expo[i] = v; bump(); put(CS_EXPO, i, &v, sizeof v); } }
    void setInputName(uint8_t i, const WireName& v){ if (i < NUM_INPUTS)        { _m.in_name[i] = v; bump(); put(CS_INNAME, i, &v, sizeof v); } }
    void setOutput(uint8_t i, const WireOutput& v) { if (i < NUM_OUTPUTS)       { _m.out[i] = v; bump(); put(CS_OUTPUT, i, &v, sizeof v); } }
    void setCurve(uint8_t i, const WireCurve& v)   { if (i < CURVE_MAX)         { _m.curve[i] = v; bump(); put(CS_CURVE, i, &v, sizeof v); } }
    void setTrims(const WireTrims& v)              { _m.trims = v; bump(); put(CS_TRIMS, 0, &v, sizeof v); }
    void setTrimBtns(const WireTrimBtns& v)        { _m.tbtn = v; bump(); put(CS_TRIMBTN, 0, &v, sizeof v); }
    void setGVar(uint8_t i, const WireGVar& v)     { if (i < GVAR_MAX)          { _m.gv[i] = v; bump(); put(CS_GVAR, i, &v, sizeof v); } }
    void setControl(uint8_t i, const WireControl& v){ if (i < CTL_MAX)          { _m.ctl[i] = v; bump(); put(CS_CONTROL, i, &v, sizeof v); } }
    void setPanelPin(uint8_t i, const WirePanelPin& v) { if (i < LINK_PANEL_SLOTS) { _m.pio[i] = v; bump(); put(CS_PANELIO, i, &v, sizeof v); } }
    void setCal(uint8_t i, const WireCal& v)       { if (i < LINK_MAX_AXES)     { _m.cal[i] = v; bump(); put(CS_CAL,     i, &v, sizeof v); } }
    void setSF(uint8_t i, const WireSF& v)         { if (i < LINK_MAX_SF)       { _m.sf[i]  = v; bump(); put(CS_SF,      i, &v, sizeof v); } }
    void setMixLine(uint8_t i, const WireMixLine& v) { if (i < MIXL_MAX)        { _m.mixl[i] = v; bump(); put(CS_MIXL, i, &v, sizeof v); } }
    void setLogic(uint8_t i, const WireLogic& v)   { if (i < LS_MAX)            { _m.ls[i] = v; bump(); put(CS_LOGIC, i, &v, sizeof v); } }
    void setTAlarm(uint8_t i, const WireTAlarm& v) { if (i < TELEM_MAX_ALARMS)  { _m.talarm[i] = v; bump(); put(CS_TALARM, i, &v, sizeof v); } }
    void setTimer(uint8_t i, const WireTimer& v)   { if (i < LINK_MAX_TIMERS)   { _m.tm[i]  = v; bump(); put(CS_TIMER,   i, &v, sizeof v); } }

    void commit(bool toProfile);          // saving to flash (optionally into the profile too)
    void command(uint8_t cmd, int32_t arg = 0);
    void profileCmd(const WireProfCmd& c);
    void requestLib(uint8_t kind, uint16_t radio, uint16_t offset);   // one page of the library (Model.lib)
    void elrsRequest(uint8_t op);
    void elrsWrite(const WireElrsWrite& w);

    // Tunnel (panel -> RP): queueing bytes in pieces of LINK_TUNNEL_MAX, keeping their order. false = no room
    // (the caller retries later); the queue never gets partial data.
    bool     tunnelSend(const uint8_t* d, size_t n);
    uint32_t tunnelDropped() const { return _tun_drop; }

    // State of the display's virtual buttons (bit i = Virt i+1). Sent without ACK by poll().
    void     setVirtual(uint16_t mask) { _virt = mask; }
    void     setVirtualAxis(uint8_t i, int8_t pct) { if (i < LINK_MAX_VAXIS) _vax[i] = pct < -100 ? -100 : (pct > 100 ? 100 : pct); }
    uint16_t virtual_() const { return _virt; }

    bool     busy() const { return _busy || _qn; }
    uint32_t pending() const { return _qn + (_busy ? 1 : 0); }

private:
    enum { QMAX = 160, DMAX = 132 };  // the synchronisation (~300 GETs) is queued gradually (_sync_*), so there is always room for the UI
    struct Req {
        uint8_t type = 0, len = 0, section = 0, index = 0;
        bool    isGet = false, isSet = false;
        uint8_t tries = 0;
        uint8_t data[DMAX];
    };

    LinkTransport& _t;
    Model&         _m;
    LinkEventSink* _sink = nullptr;
    TunnelSink*    _tsink = nullptr;
    uint32_t       _tun_drop = 0, _hold_until = 0; bool _hold = false;
    uint16_t       _virt = 0, _virt_sent = 0; uint32_t _virt_ms = 0;
    int8_t         _vax[LINK_MAX_VAXIS] = {}, _vax_sent[LINK_MAX_VAXIS] = {}; bool _vax_once = false;
    LinkParser     _parser;

    Req      _q[QMAX];
    uint8_t  _qn = 0;
    Req      _cur;
    bool     _busy = false;
    uint8_t  _seq = 0, _cur_seq = 0;
    uint32_t _sent_ms = 0, _last_ping = 0, _last_hello = 0;
    bool     _started = false;
    uint8_t  _sync_sec = 0; uint16_t _sync_idx = 0; bool _syncing = false;   // the next GET of the synchronisation
    uint64_t _ok[20] = {};                                              // the indices received per section
    void     feedSync();
    bool     _have_boot = false;
    uint32_t _boot_id = 0;

    void bump() { _m.rev++; }
    void sendFrame(uint8_t type, uint8_t seq, const void* p, uint8_t len);
    void enqueue(const Req& r, bool front = false);
    void put(uint8_t section, uint8_t index, const void* data, uint8_t len);   // SET
    void get(uint8_t section, uint8_t index);
    void pump(uint32_t now);
    void onFrame(const LinkFrame& f, uint32_t now);
    void applyCfg(uint8_t section, uint8_t index, const uint8_t* d, uint8_t n);
    const void* cacheFor(uint8_t section, uint8_t index, size_t& sz);
    void startSync();
    void complete();
    void checkSynced();
    void sendHello();
};
