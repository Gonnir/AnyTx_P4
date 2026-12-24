#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  AnyTx <-> Panel link protocol  (RP2040 Zero  <->  Guition JC3248W535 / ESP32-S3)
//
//  This file is the single shared source of truth for BOTH firmwares. It has no
//  Arduino dependency, so it compiles on RP2040, ESP32 and the host (tests) alike.
//
//  Physical layer:  UART1  GP8 (TX) / GP9 (RX)  <->  ESP UART RX/TX, 3.3 V,
//                  921600 8N1 (if the line is noisy: 460800).
//
//  Frame:   | 0xA5 | TYPE | SEQ | LEN | PAYLOAD[LEN] | CRC16 lo | CRC16 hi |
//           CRC16-CCITT-FALSE (poly 0x1021, init 0xFFFF) over TYPE..PAYLOAD.
//           LEN <= 255. After a bad frame the parser resynchronises byte by byte,
//           even if 0xA5 occurs inside the payload.
//
//  Handshake: the RP sends an unsolicited HELLO at start-up, and answers every panel HELLO with a
//           HELLO; the panel keeps sending HELLO (500 ms) until it sees an RP HELLO.
//
//  Principle: the RP2040 is the authoritative side. The ESP only requests and
//           displays; the RP2040 never waits for the ESP.
// ═══════════════════════════════════════════════════════════════════════════════
#include <stdint.h>
#include <stddef.h>
#include <string.h>

#define ANYTX_LINK_VERSION      17  // 17: RP2040 I/O expander (15 panel slots, 21 panel buttons, WireFast.iox); 16: switchable USB port (WireGlobal.usb_port, WireSlow.usb_run); 15: model picture (WireSlow.model_img, WireLibItem.image, LIB_SET_IMAGE, WireProfCmd.name 48); 14: EdgeTX model (CS_EXPO, CS_INNAME, CS_OUTPUT, CS_CURVE, CS_TRIMS, CS_GVAR, 64 mix lines; the radio: CS_CONTROL, CS_TRIMBTN; WireChannel and SF_DUAL_RATE removed, SF_ADJUST_GV), radio / model library (WireLibReq, WireLibItem); 13: free mix lines (CS_MIXL), SF_SAY_VALUE; 12: logic switches (CS_LOGIC, SRC_LOGIC, WireFast.ls_state); 11: servo end points (WireChannel.lim_*, subtrim, slow_*), telemetry (MSG_TELEM); 10: dual rate (WireChannel.dr_*, WireFast.dr_active, SF_DUAL_RATE); 9: own Bluetooth output removed (out 0..2, CMD 9 free); 8: Bluetooth output (out 3, WireSlow.out_state, CMD_BT_FORGET); 7: per-profile output (WireProfileMeta.out_sel), WireSlow.out_mode = the running output; 6: ADS1115 (11 panel slots, WireFast.ads_addr); 2: virtual buttons (MSG_VIRT, SRC_VIRT, virtual trim buttons); 3: virtual axes (SRC_VAXIS); 4: 16 virtual buttons; 5: panel I/O (SRC_PAXIS/PBTN, CS_PANELIO)
#define ANYTX_LINK_BAUD         921600
#define ANYTX_LINK_SOF          0xA5
#define ANYTX_LINK_MAX_PAYLOAD  255
#define ANYTX_LINK_OVERHEAD     6
#define ANYTX_LINK_MAX_FRAME    (ANYTX_LINK_MAX_PAYLOAD + ANYTX_LINK_OVERHEAD)

// Channel/timer/etc. sizes come from AnyTx's config.h; if they change there,
// the static_asserts below signal that the wire format has to be extended too.
#define LINK_NUM_CHANNELS   16
#define LINK_MAX_AXES       16
#define LINK_MAX_SF         12
#define LINK_MAX_TIMERS     4
#define LINK_MAX_TRIGGERS   6
#define LINK_SOUND_EVENTS   13
#define LINK_PROFILE_NAME   16    // name of the radio and the model (with terminator)
#define LINK_IMG_NAME       48    // file name of the model's picture in the SD images folder (with terminator)
#define LINK_TUNNEL_MAX     128   // a MSG_TUNNEL frame carries at most this many bytes

// ─── Message types ───────────────────────────────────────────────────────────
enum LinkMsg : uint8_t {
    // session
    MSG_HELLO       = 0x01,   // both directions: WireHello
    MSG_PING        = 0x02,   // ESP -> RP, 1 Hz heartbeat
    MSG_PONG        = 0x03,   // RP -> ESP
    MSG_ACK         = 0x04,   // WireAck
    MSG_NAK         = 0x05,   // WireAck (code = LinkErr)

    // RP -> ESP streams (unsolicited)
    MSG_FAST        = 0x10,   // WireFast, ~30-50 Hz
    MSG_SLOW        = 0x11,   // WireSlow, ~5 Hz and on change
    MSG_EVENT       = 0x12,   // WireEvent
    MSG_TELEM       = 0x14,   // RP -> ESP: WireTelem (shared/telem.h), ~5 Hz
    MSG_VIRT        = 0x13,   // UI -> engine: [mask lo][mask hi][8 × int8 axis %] virtual buttons (bit i = Virt i+1, 16 of them) and axes (-100..100), without ACK, repeated every 250 ms

    // settings (ESP requests, RP answers; SET goes only to RAM, COMMIT to flash)
    MSG_CFG_GET     = 0x20,   // [section][index]
    MSG_CFG_DATA    = 0x21,   // [section][index][wire struct]
    MSG_CFG_SET     = 0x22,   // [section][index][wire struct]  -> ACK/NAK
    MSG_CFG_COMMIT  = 0x23,   // [flags]  bit0: save into the profile too

    // library: radios (input profiles) and their models on the SD card, paged
    MSG_PROF_LIST   = 0x30,   // ESP requests: WireLibReq; RP: ACK, then a series of MSG_PROF_ITEM (at most LINK_LIB_PAGE, or one empty item if there are none)
    MSG_PROF_ITEM   = 0x31,   // WireLibItem
    MSG_PROF_CMD    = 0x32,   // WireProfCmd -> ACK/NAK

    // commands
    MSG_CMD         = 0x40,   // WireCmd -> ACK/NAK

    // ELRS module parameter tree (the RP2040 walks it, the ESP only displays it)
    MSG_ELRS_PARAM  = 0x50,   // RP -> ESP: WireElrsParam (on change)
    MSG_ELRS_REQ    = 0x51,   // ESP -> RP: [op]  0 = walk again, 1 = status
    MSG_ELRS_WRITE  = 0x52,   // ESP -> RP: WireElrsWrite

    // diagnostics (after CMD_DIAG_STREAM 1 the RP sends it at ~5 Hz; 0 stops it)
    MSG_DIAG        = 0x60,   // RP -> ESP: WireDiag

    // tunnel: the AnyTxCompanion text protocol without a cable (the panel's Wi-Fi <-> RP), raw byte stream
    MSG_TUNNEL      = 0x70,   // ESP -> RP: request (ACK; NAK/ERR_BUSY if the RP buffer is full). RP -> ESP: unsolicited. payload = bytes
};

enum LinkErr : uint8_t {
    ERR_NONE = 0, ERR_UNKNOWN = 1, ERR_RANGE = 2, ERR_BUSY = 3,
    ERR_NOT_FOUND = 4, ERR_SIZE = 5, ERR_FLASH = 6, ERR_STATE = 7
};

enum CfgSection : uint8_t {
    CS_GLOBAL  = 1,   // index 0            WireGlobal
    CS_EXPO    = 2,   // index 0..63        WireExpo (shared/model_def.h): the lines of the inputs
    CS_CAL     = 3,   // index 0..15        WireCal (belongs to the radio)
    CS_SF      = 4,   // index 0..11        WireSF
    CS_TIMER   = 5,   // index 0..3         WireTimer
    CS_SOUND   = 6,   // index 0            WireSound
    CS_PROFILE = 7,   // index 0            WireProfileMeta
    CS_PANELIO = 8,   // index 0..14        WirePanelPin (0..6: the board's pins, 7..10: ADS1115 A0..A3, 11..14: the RP2040 expander's GP26..29; global)
    CS_TALARM  = 9,   // index 0..3         WireTAlarm (shared/telem.h): telemetry alarms, per profile
    CS_LOGIC   = 10,  // index 0..15        WireLogic (shared/logic.h): logic switches, per profile
    CS_MIXL    = 11,  // index 0..63        WireMixLine (shared/model_def.h): the model's mix lines
    CS_OUTPUT  = 12,  // index 0..15        WireOutput: the model's outputs CH1..CH16
    CS_CONTROL = 13,  // index 0..23        WireControl: the radio's taught controls
    CS_INNAME  = 14,  // index 0..15        WireName: the names of the inputs
    CS_CURVE   = 15,  // index 0..15        WireCurve: CV1..CV16
    CS_TRIMS   = 16,  // index 0            WireTrims: the model's trims T1..T8 and the step
    CS_TRIMBTN = 17,  // index 0            WireTrimBtns: the radio's trim buttons
    CS_GVAR    = 18,  // index 0..8         WireGVar: GV1..GV9
};

enum LinkEvent : uint8_t {
    EV_PLAY_TRACK  = 1,   // arg16 = track/sound id (on the ESP's SD card)
    EV_SET_VOLUME  = 2,   // arg16 = 0..30 (the old DFPlayer scale is kept)
    EV_TOAST       = 3,   // arg16 = LinkToast
    EV_PROFILE     = 4,   // the active profile changed (details in SLOW)
    EV_DEVICE      = 5,   // controller connected / disconnected
    EV_MODULE      = 6,   // ELRS module found / lost
    EV_REBOOTING   = 7,   // the RP restarts in 500 ms
    EV_BEEP        = 8,   // arg16 = (LinkBeep << 8) | value: the display's tone generator beeps (src/audio/tone.h)
};

enum LinkToast : uint16_t {
    TOAST_SAVED = 1, TOAST_PROFILE_SAVED, TOAST_PROFILE_LOADED,
    TOAST_PROFILE_DELETED, TOAST_NO_PROFILE, TOAST_FLASH_ERROR
};

enum LinkCmd : uint8_t {
    CMD_REBOOT        = 1,
    CMD_REBOOT_SAFE   = 2,   // next start without the USB host
    CMD_CAL_BYPASS    = 3,   // arg: 0/1 – raw axis values for calibration
    CMD_FS_CAPTURE    = 4,   // arg: 0..15 = one channel, 0xFF = all
    CMD_RESET_TIMERS  = 5,
    CMD_STREAM_RATE   = 6,   // arg: FAST Hz (5..100)
    CMD_FACTORY_RESET = 7,   // arg: 0xA5 confirmation
    CMD_DIAG_STREAM   = 8,   // arg: 0/1 – MSG_DIAG stream off/on
    // 9: free (used to delete the old Bluetooth pairing)
};

// Type of the mix source and the Special Function trigger (same numbering as the RP's SourceType)
enum LinkSrc : uint8_t { SRC_NONE = 0, SRC_AXIS = 1, SRC_BUTTON = 2, SRC_CHANNEL = 3, SRC_VIRT = 4, SRC_VAXIS = 5, SRC_PAXIS = 6, SRC_PBTN = 7, SRC_LOGIC = 8 };   // SRC_PAXIS / SRC_PBTN: potentiometer / button wired to the panel's JP1 (index = pin number)   // SRC_VAXIS: the display's virtual axes (VAxis1-8: slider / 6-position switch)   // SRC_VIRT: the display's virtual buttons (Virt1-16)
#define LINK_MAX_VIRT   16
#define LINK_MAX_VAXIS  8
#define LINK_TRIM_VIRT0 0x40   // trim_up/trim_dn: 0x40..0x4F = Virt1..Virt16
#define LINK_TRIM_PANEL0 0x50  // trim_up/trim_dn: 0x50..0x64 = buttons wired to the panel / the expander
#define LINK_PANEL_PINS 7      // free pins of JP1: IO28, IO29, IO34 (digital), IO49..52 (analog too)
#include "board_pins.h"        // BOARD_PANEL_GPIO: the board's pins in the 7 slots (src/hw/<board>/board_pins.h)
static const int8_t LINK_PANEL_GPIO[LINK_PANEL_PINS] = BOARD_PANEL_GPIO;   // -1: not present on this board
#define LINK_PANEL_ADS   4      // the four inputs (A0..A3) of the ADS1115 on I2C, potentiometer only
#define LINK_PANEL_IOX   4      // the four potentiometers (GP26..GP29) of the RP2040 I/O expander, potentiometer only
#define LINK_PANEL_IOX0  (LINK_PANEL_PINS + LINK_PANEL_ADS)
#define LINK_PANEL_SLOTS (LINK_PANEL_IOX0 + LINK_PANEL_IOX)   // 0..6 pins, 7..10 ADS A0..A3, 11..14 expander (= the index of SRC_PAXIS)
#define LINK_PANEL_BTNS  (LINK_PANEL_PINS + 14)               // SRC_PBTN: 0..6 pins, 7..20 the expander's GP2..GP15 buttons
static inline bool linkSlotIsAds(uint8_t s) { return s >= LINK_PANEL_PINS && s < LINK_PANEL_IOX0; }
static inline bool linkSlotIsIox(uint8_t s) { return s >= LINK_PANEL_IOX0 && s < LINK_PANEL_SLOTS; }
enum LinkPanelFunc : uint8_t { PF_OFF = 0, PF_BUTTON = 1, PF_AXIS = 2 };
enum LinkTarget : uint8_t { TGT_LOW = 0, TGT_MID = 1, TGT_HIGH = 2 };
enum LinkBtnMode : uint8_t { BTN_MOMENTARY = 0, BTN_STICKY = 1 };
#define LINK_TRIM_BTN_NONE 0xFF
// Special Function types (same numbering as the RP's SFType; never reorder because of the saved values)
enum LinkSf : uint8_t { SF_NONE = 0, SF_OVERRIDE = 1, SF_PLAY_SOUND, SF_TIMER_SET, SF_TIMER_START, SF_TIMER_STOP, SF_TIMER_RESET, SF_VOLUME, SF_TIMER_RUN, SF_SAY_VALUE, SF_ADJUST_GV };   // SF_ADJUST_GV: override_ch = GV, timer_idx = mode (0 value, 1 source, 2 step), sound_track = value (int16), vol_min / vol_max = source   // SF_SAY_VALUE: override_ch = TS_* sensor, timer_set_s = repeat (s, 0 = once)
// kinds of EV_BEEP (the beep pattern is generated on the display side; the settings filter there)
enum LinkBeep : uint8_t { BEEP_TRIM = 1, BEEP_TRIM_CENTER = 2, BEEP_TRIM_LIMIT = 3, BEEP_COUNTDOWN = 4, BEEP_ALERT = 5, BEEP_TEST = 6 };

enum LinkFlags : uint8_t {
    LF_CONNECTED = 1 << 0,   // an input device is present
    LF_FAILSAFE  = 1 << 1,
    LF_TX_CUT    = 1 << 2,
    LF_THR_WARN  = 1 << 3,
    LF_MODULE    = 1 << 4,   // the ELRS module answers
    LF_LINK_OK   = 1 << 5,   // valid LINK_STATISTICS
    LF_SAFE_MODE = 1 << 6,
    LF_DIRTY     = 1 << 7,   // there are unsaved changes
};

// ─── Wire format (packed, little-endian) ─────────────────────────────────
#include "telem.h"
#include "logic.h"
#include "mixes.h"
#include "model_def.h"

#pragma pack(push, 1)

struct WireHello {
    uint8_t  proto;            // ANYTX_LINK_VERSION
    uint8_t  role;             // 0 = RP2040, 1 = panel
    uint16_t fw;               // firmware version (e.g. 0x0100)
    uint16_t cfg_version;      // CONFIG_VERSION on the RP, 0 on the panel
    uint32_t caps;             // future capability bits
    uint32_t boot_id;          // the RP picks a new (random) value at every start:
                               // this is how the panel knows that the RP has restarted and it has to
                               // synchronise again. The panel NEVER answers a HELLO with a HELLO.
};

struct WireAck {
    uint8_t  of_type;          // which request this answers
    uint8_t  of_seq;
    uint8_t  code;             // LinkErr
};

struct WireFast {              // 187 bytes
    uint16_t ch[LINK_NUM_CHANNELS];     // CRSF units 172..1811, after overrides
    int16_t  axes[LINK_MAX_AXES];       // normalised input, -32768..32767
    uint32_t buttons;
    uint8_t  num_axes;
    uint8_t  num_buttons;
    // panel I/O (for the setup screen, even if the profile does not use it)
    int16_t  pio_raw[LINK_PANEL_SLOTS]; // ADC 0..4095 (ADS: 0..32767) or the pin level (0/1)
    int16_t  pio_val[LINK_PANEL_SLOTS]; // processed (calibrated) value, -32768..32767
    uint32_t pio_btn;                   // bit i = panel button pressed (debounced)
    uint8_t  pio_on;                    // whether the active profile uses it
    uint8_t  ads_addr;                  // ADS1115: 0 = not used, 1 = not found, 0x48..0x4B = found at this address
    uint8_t  iox;                       // RP2040 expander: 0 = the UART is used by the input mode, 1 = not found, 2 = alive
    uint16_t ls_state;                  // bit i = logic switch L(i+1) is on
    int16_t  inp[16];                   // value of the inputs with the trim (-1024..1024)
    uint8_t  iline[16];                 // index of the active line per input (0xFF: none)
};

struct WireLink {
    uint8_t lq;  int8_t rssi1, rssi2, snr;
    uint8_t antenna, rf_mode, tx_pwr_idx;
    uint8_t dl_lq; int8_t dl_rssi, dl_snr;
};

struct WireTimerRT { int16_t value_s; uint8_t running; };

struct WireSlow {
    uint8_t     flags;                       // LinkFlags
    uint8_t     mode;                        // DeviceMode
    uint8_t     source;                      // InputSource
    uint8_t     out_mode;                    // OutputMode
    uint16_t    override_mask;               // bit i = channel i is held by an override
    uint16_t    radio, model;                // id of the active radio and model (0 = not saved)
    char        radio_name[LINK_PROFILE_NAME];
    char        prof_name[LINK_PROFILE_NAME];   // the model's name
    WireLink    link;
    WireTimerRT timers[LINK_MAX_TIMERS];
    uint8_t     model_id;
    uint8_t     elrs_count;                  // number of ELRS fields walked
    uint8_t     elrs_total;                  // expected total (0 = no walk in progress)
    uint8_t     usb_run;                     // UsbPort: the actual role of the USB port in this run
    char        model_img[LINK_IMG_NAME];    // picture of the loaded model ("": none)
};

struct WireEvent { uint8_t ev; uint16_t arg; };

// ── Settings ──
struct WireCal { int16_t min, center, max; uint8_t deadband; };

struct WireSF {                              // 16 bytes
    uint8_t  type, trig_type, trig_index;
    int16_t  trig_threshold;
    uint8_t  trig_rising, fire_active, override_ch;
    int8_t   override_pct;
    uint16_t sound_track;
    uint8_t  timer_idx;
    uint16_t timer_set_s;
    uint8_t  vol_min, vol_max;
};

struct WireTimer { uint8_t enabled, kind; uint16_t start_s; uint8_t minute_call; };

struct WireGlobal {                          // 23 bytes
    uint8_t  mode, out_mode;
    uint8_t  crsf_invert, crsf_half_duplex, crsf_single_pin, crsf_auto_pol;
    uint8_t  hid_port, force_raw_hid, stall_recovery;
    uint8_t  ppm_channels;  uint16_t ppm_frame_us, ppm_pulse_us;  uint8_t ppm_invert;
    uint8_t  thr_check, thr_ch;
    uint8_t  loss_action;   uint16_t loss_grace_ms;
    uint8_t  inact_enabled, inact_minutes;
    uint8_t  usb_port;                       // UsbPort: 0 = USB controller (host), 1 = PC; takes effect after a restart
};

struct WireSoundTrig { uint8_t type, index; int16_t threshold; uint8_t rising; uint16_t track; };

struct WireSound {                           // 70 bytes
    uint8_t  enabled, volume;
    uint16_t event_track[LINK_SOUND_EVENTS];
    WireSoundTrig triggers[LINK_MAX_TRIGGERS];
};

struct WireProfileMeta { uint8_t model_id; uint16_t trim_sound_off; uint8_t panel_io; uint8_t out_sel; };   // out_sel: the profile's output (0 = device default, 1 CRSF, 2 PPM, 3 USB joystick)   // panel_io: the profile uses the panel pins

// Function of one JP1 pin of the panel (CS_PANELIO, index = pin number)
struct WirePanelPin { uint8_t func, invert; int16_t min, center, max; uint8_t deadband; };

// ── Library ──
#define LINK_LIB_PAGE 8                       // at most this many items per request
enum LibKind : uint8_t { LIB_RADIOS = 0, LIB_MODELS = 1 };
struct WireLibReq  { uint8_t kind; uint16_t radio; uint16_t offset; };   // radio: for LIB_MODELS, which radio's models
struct WireLibItem {
    uint8_t  kind;
    uint16_t radio;                           // LIB_MODELS: the radio; LIB_RADIOS: also the id of the item
    uint16_t total, index;                    // index = offset + n; total = 0: no items (id is 0 too)
    uint16_t id;                              // id of the radio / model
    uint16_t vid, pid;                        // radio: the bound USB device (0xFFF0: not bound, 0xFFF1: waits for its USB device)
    char     name[LINK_PROFILE_NAME];
    uint8_t  active;
    uint8_t  out_sel;                         // model: its output (0 = device default, 1 CRSF, 2 PPM, 3 USB joystick)
    char     image[LINK_IMG_NAME];            // model: its picture ("": none)
};
enum ProfOp : uint8_t {
    LIB_LOAD_RADIO = 1, LIB_LOAD_MODEL, LIB_SAVE,
    LIB_NEW_RADIO,      // arg: 0 = USB (only added, not loaded; bound to the connected unknown device, or to the next one plugged in), 1 = built-in (own buttons / pots), 2 = manual (copy of the current one)
    LIB_NEW_MODEL,      // arg: 0 = empty (default), 1 = copy of the current one
    LIB_DEL_RADIO, LIB_DEL_MODEL, LIB_REN_RADIO, LIB_REN_MODEL,
    LIB_BIND_RADIO,     // binds it to the connected USB device, without one to the next unknown one (this one is loaded when it is plugged in)
    LIB_SET_IMAGE,      // the model's picture: name = the file name ("" = no picture)
};
struct WireProfCmd { uint8_t op; uint16_t radio, model; uint8_t arg; char name[LINK_IMG_NAME]; };   // name: a name (at most 15) or a picture file

struct WireCmd { uint8_t cmd; int32_t arg; };

// ── Diagnostics (mirror of the RP2040's UsbDiag + CRSF counters, for the Input Info screen) ──
enum DiagFlags : uint8_t { DG_XINPUT_OPEN = 1, DG_XINPUT_OUT = 2, DG_RAW_MODE = 4, DG_USED_RID = 8, DG_RID_FALLBACK = 16 };
enum CrsfDiagFlags : uint8_t { CD_ECHO_OK = 1, CD_SYNCED = 2, CD_FOUND = 4, CD_RX_INVERTED = 8 };
struct WireDiag {
    uint16_t mounts, hid_mounts, cdc_mounts, vid, pid, desc_len;
    uint32_t reports, xinput_rpts, xfer_fail, core1_stall, hid_stuck, report_age_ms, aborts, decode_ok, decode_fail;
    uint8_t  map_axes, map_btns, last_rpt_len, flags, hid_itf, ps_type, raw_len;
    uint8_t  raw[16];
    uint32_t crsf_rx_bytes, crsf_rx_frames, crsf_rx_bad;
    uint8_t  crsf_flags;
    char     module[24];
};

// ── ELRS parameter tree (mirror of the RP's LiveParam) ──
struct WireElrsParam {
    uint8_t  field_id, parent, type, hidden, decimals, cmd_status;
    int32_t  value, vmin, vmax, step;
    char     name[20];
    char     text[48];
};
struct WireElrsWrite { uint8_t field_id, kind; int32_t value; char str[48]; };  // kind: 0 value, 1 string, 2 command

#pragma pack(pop)

static_assert(sizeof(WireFast)     == 187, "WireFast");
static_assert(sizeof(WirePanelPin) == 9, "WirePanelPin");
static_assert(sizeof(WireSF)       == 16, "WireSF");
static_assert(sizeof(WireGlobal)   == 23, "WireGlobal");
static_assert(sizeof(WireSound)    == 70, "WireSound");
static_assert(sizeof(WireSlow)     <= ANYTX_LINK_MAX_PAYLOAD, "WireSlow");
static_assert(sizeof(WireElrsParam)<= ANYTX_LINK_MAX_PAYLOAD, "WireElrsParam");
static_assert(sizeof(WireDiag)     <= ANYTX_LINK_MAX_PAYLOAD, "WireDiag");

// ─── CRC16-CCITT-FALSE ───────────────────────────────────────────────────────
static inline uint16_t linkCrc16(const uint8_t* d, size_t n) {
    uint16_t crc = 0xFFFF;
    while (n--) {
        crc ^= (uint16_t)(*d++) << 8;
        for (uint8_t i = 0; i < 8; i++)
            crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
    }
    return crc;
}

// ─── Encoding ─────────────────────────────────────────────────────────────────
// out must be at least len + ANYTX_LINK_OVERHEAD bytes. Returns the length of the frame.
static inline size_t linkEncode(uint8_t* out, uint8_t type, uint8_t seq,
                                const void* payload, uint8_t len) {
    out[0] = ANYTX_LINK_SOF; out[1] = type; out[2] = seq; out[3] = len;
    if (len) memcpy(out + 4, payload, len);
    uint16_t crc = linkCrc16(out + 1, (size_t)len + 3);
    out[4 + len] = (uint8_t)crc;
    out[5 + len] = (uint8_t)(crc >> 8);
    return (size_t)len + ANYTX_LINK_OVERHEAD;
}

// ─── Decoding ───────────────────────────────────────────────────────────────
struct LinkFrame {
    uint8_t type, seq, len;
    uint8_t payload[ANYTX_LINK_MAX_PAYLOAD];
};

class LinkParser {
public:
    // Feeds one byte. true = a complete, valid frame is in frame().
    // There may be several frames in the buffer; the next push() brings the rest.
    bool push(uint8_t b) {
        _buf[_n++] = b;                  // _n never reaches the size of the buffer: see scan()
        return scan();
    }
    const LinkFrame& frame() const { return _f; }
    uint32_t good() const { return _good; }
    uint32_t bad()  const { return _bad; }

private:
    uint8_t   _buf[ANYTX_LINK_MAX_FRAME + 1];
    uint16_t  _n = 0;
    LinkFrame _f;
    uint32_t  _good = 0, _bad = 0;
    uint16_t  _due = 0;                  // lookahead() can find something at this many bytes at the earliest

    void drop(uint16_t k) {
        _due = 0;
        if (k >= _n) { _n = 0; return; }
        memmove(_buf, _buf + k, _n - k);
        _n -= k;
    }
    // Is there a complete, valid frame in the buffer (after the head)? If so, the head is dropped.
    // Called for every byte, so it remembers when a frame can end at the earliest and does not search again until then.
    bool lookahead() {
        if (_n < _due) return false;
        uint16_t due = (uint16_t)(_n + ANYTX_LINK_OVERHEAD);  // the frame of an SOF arriving after this, at the earliest
        for (uint16_t k = 1; k < _n; k++) {
            if (_buf[k] != ANYTX_LINK_SOF) continue;
            if (k + 4 > _n) { if (k + 4 < due) due = (uint16_t)(k + 4); continue; }      // its length is not known yet
            uint16_t total = (uint16_t)_buf[k + 3] + ANYTX_LINK_OVERHEAD;
            if ((uint32_t)k + total > _n) { if (k + total < due) due = (uint16_t)(k + total); continue; }   // not complete yet
            uint16_t crc = linkCrc16(_buf + k + 1, (size_t)_buf[k + 3] + 3);
            uint16_t rx  = (uint16_t)_buf[k + total - 2] | ((uint16_t)_buf[k + total - 1] << 8);
            if (crc == rx) { _bad++; drop(k); return true; }
        }
        _due = due;
        return false;
    }
    bool scan() {
        while (_n > 0) {
            if (_buf[0] != ANYTX_LINK_SOF) {
                // everything up to the next SOF is dropped
                uint16_t k = 1;
                while (k < _n && _buf[k] != ANYTX_LINK_SOF) k++;
                drop(k);
                continue;
            }
            if (_n < 4) return false;
            uint16_t total = (uint16_t)_buf[3] + ANYTX_LINK_OVERHEAD;
            if (_n < total) {
                // The header may be false (e.g. a 0xA5 from noise, with a large LEN). If a
                // complete, valid frame already stands at a later SOF, the false head
                // is dropped, so ACKs are not delayed until the next stream frame.
                if (lookahead()) continue;
                return false;
            }
            uint16_t crc = linkCrc16(_buf + 1, (size_t)_buf[3] + 3);
            uint16_t rx  = (uint16_t)_buf[total - 2] | ((uint16_t)_buf[total - 1] << 8);
            if (crc == rx) {
                _f.type = _buf[1]; _f.seq = _buf[2]; _f.len = _buf[3];
                memcpy(_f.payload, _buf + 4, _f.len);
                drop(total);
                _good++;
                return true;
            }
            _bad++;
            drop(1);                      // false SOF: resynchronise
        }
        return false;
    }
};
