#pragma once
#include <string.h>
#include <Arduino.h>
#include "logic.h"     // LS_MAX, WireLogic (shared/logic.h; a telem.h-t is behúzza)
#include "mixes.h"     // MIXL_MAX, WireMixLine (keverősorok)
#include "model_def.h" // az EdgeTX-ét követő modell: bemenet-sorok, keverők, kimenetek, görbék, trimek, GV-k

// ═══════════════════════════════════════════════════════════════════════════════
//  AnyTx – global configuration
// ═══════════════════════════════════════════════════════════════════════════════

// A lábak (PIN_CRSF_*, PIN_AUX_RX, PIN_PPM_IN, PIN_LED, a panel I/O lábai) laponként: src/hw/<lap>/board_pins.h
#include "board_pins.h"
#define LED_BRIGHT      30

// A panelen szóló hangok sávszáma: a kimondott szám N sávja SPOKEN_NUMBER_BASE + N
// (perc-bemondás). Ugyanaz a szabály, mint a régi DFPlayer SD-kártyán.
#define SPOKEN_NUMBER_BASE 1


// ─── GENERIC INPUT MODEL ─────────────────────────────────────────────────────
// Every input source (gamepad, EdgeTX radio, SBUS, PPM, CRSF) is normalised
// into the same shape: N analog axes + a 32-bit button mask.  This makes the
// channel-learning UI identical in every device mode.
#define MAX_INPUT_AXES     16
#define MAX_INPUT_BUTTONS  32

// ─── CRSF ────────────────────────────────────────────────────────────────────
#define CRSF_NUM_CHANNELS   16
#define CRSF_BAUDRATE       420000
#define CRSF_CHANNEL_MIN    172
#define CRSF_CHANNEL_MID    992
#define CRSF_CHANNEL_MAX    1811

// ─── SBUS ────────────────────────────────────────────────────────────────────
#define SBUS_BAUDRATE       100000
#define SBUS_FRAME_LEN      25
#define SBUS_HEADER         0x0F
#define SBUS_FOOTER         0x00
#define SBUS_FLAG_FAILSAFE  (1 << 3)
#define SBUS_FLAG_LOST      (1 << 2)

// ─── PPM ─────────────────────────────────────────────────────────────────────
#define PPM_MAX_CH      16
#define PPM_SYNC_US     3500u
#define PPM_MIN_US       700u
#define PPM_MAX_US      2300u

// ─── POT/BUTTON UART ─────────────────────────────────────────────────────────
// Matches the "rp2040_zero_pot_button_uart_binary" sender: a self-describing
// binary packet (pot/button counts are in the packet itself), little-endian
// uint16 pot values, packed button bits, 8-bit sum checksum. See README.txt.
#define POT_BTN_BAUDRATE    115200
#define POT_BTN_SYNC1       0xAA
#define POT_BTN_SYNC2       0x55

// ─── PPM OUTPUT (trainer port) ───────────────────────────────────────────────
#define PPM_OUT_MAX_CH  16
#define PIN_PPM_OUT     PIN_CRSF_TX     // shares the CRSF TX pin, as on the RP2040

// What comes out of PIN_CRSF_TX.
enum class OutputMode : uint8_t {
    CRSF = 0,   // ExpressLRS / CRSF module
    PPM,        // PPM sum signal for another radio's trainer port
    USB_JOY,    // USB HID joystick on the high-speed USB-C port: a PC sees a game controller
                // (the port is then a USB device, so USB controllers cannot be used as input)
    // 3 volt a saját Bluetooth-kimenet (kivéve: az ELRS-modul "BLE Joystick" módja ugyanezt tudja); régi mentésben CRSF lesz
};

static inline const char* outputModeName(OutputMode m) {
    return m == OutputMode::CRSF ? "CRSF" : m == OutputMode::PPM ? "PPM" : "USB joystick";
}

// USB joystick: CH1-8 -> X, Y, Z, Rx, Ry, Rz, Slider, Dial (16 bit); CH9-16 -> buttons 1-8 when above
// +50%, buttons 9-16 when below -50% (a 3-position switch gives two buttons). The report is 20 bytes.
struct JoyReport { int16_t axis[8]; uint32_t buttons; } __attribute__((packed));
static inline void joyFromChannels(const uint16_t* ch, JoyReport& r) {
    for (int i = 0; i < 8; i++) {
        int32_t v = ((int32_t)ch[i] - 992) * 32767 / 819;
        r.axis[i] = (int16_t)(v > 32767 ? 32767 : v < -32767 ? -32767 : v);
    }
    r.buttons = 0;
    for (int i = 0; i < 8; i++) {
        if (ch[8 + i] > 992 + 410) r.buttons |= 1u << i;
        if (ch[8 + i] < 992 - 410) r.buttons |= 1u << (8 + i);
    }
}

struct PPMConfig {
    uint8_t  channels = 8;        // 2..16
    uint16_t frame_us = 22500;    // whole frame length
    uint16_t pulse_us = 300;      // width of each separator pulse
    bool     invert   = false;    // false = positive pulses, true = negative
};

// A vezérlő-USB-port: HOST = USB-vezérlő (gamepad, EdgeTX-rádió, CRSF-CDC) a bemenet; PC = a port a számítógépé.
enum class UsbPort : uint8_t { HOST = 0, PC = 1 };

// ─── DEVICE MODES ────────────────────────────────────────────────────────────
enum class DeviceMode : uint8_t {
    USB_INPUT = 0,     // Any USB controller: gamepad, Xbox, EdgeTX radio, T8L
    SBUS_INPUT,        // SBUS receiver on PIN_AUX_RX
    PPM_INPUT,         // PPM stream on PIN_PPM_IN
    ELRS_REPEATER,     // CRSF RC-channels frames on PIN_AUX_RX (a second UART,
                        // separate from the CRSF link on GP0/GP1). Works with
                        // an ELRS receiver, but any sender that emits valid
                        // CRSF frames - including a second microcontroller -
                        // is read exactly the same way.
    POT_BTN_UART,       // Self-describing binary pot/button packet on
                        // PIN_AUX_RX - see README.txt for the exact format.
    _COUNT
};

static inline const char* deviceModeName(DeviceMode m) {
    switch (m) {
        case DeviceMode::USB_INPUT:     return "USB Input";
        case DeviceMode::SBUS_INPUT:    return "SBUS In";
        case DeviceMode::PPM_INPUT:     return "PPM In";
        case DeviceMode::ELRS_REPEATER: return "CRSF Aux In";
        case DeviceMode::POT_BTN_UART:  return "Pot/Btn UART";
        default:                        return "?";
    }
}

// ─── DETECTED INPUT SOURCE (runtime, not saved) ──────────────────────────────
enum class InputSource : uint8_t {
    NONE = 0,
    HID_GAMEPAD,     // generic HID (incl. EdgeTX radios, T8L joystick mode)
    XINPUT,          // Xbox 360 / XInput vendor class
    XBOX_GIP,        // Xbox One / Series
    CDC_CRSF,        // USB CDC CRSF (T8L serial mode)
    SBUS,
    PPM,
    ELRS_RX,
    POT_BTN,         // rp2040_zero_pot_button_uart_binary sender (or compatible)
};

static inline const char* inputSourceName(InputSource s) {
    switch (s) {
        case InputSource::HID_GAMEPAD: return "HID";
        case InputSource::XINPUT:      return "XBox";
        case InputSource::XBOX_GIP:    return "XB1";
        case InputSource::CDC_CRSF:    return "CRSF";
        case InputSource::SBUS:        return "SBUS";
        case InputSource::PPM:         return "PPM";
        case InputSource::ELRS_RX:     return "RX";
        case InputSource::POT_BTN:     return "Pot/Bt";
        default:                       return "--";
    }
}

// ─── FORRÁSOK ─────────────────────────────────────────────────────────────────
// A bemenetek, keverősorok, speciális funkciók és hang-triggerek forrásai (a model_def.h LsOp számozásával egyezik).
// CHANNEL is only ever used as a Special Function trigger (a channel's output
// value, trig_index = 0-based channel, trig_threshold = percent -100..100).
// VIRT: a kijelző virtuális gombjai (Virt1..Virt8), keverő-forrásként, trim-gombként és triggerként. Hozzáfűzve.
// VAXIS: a kijelző virtuális tengelyei (csúszka vagy 6 állású kapcsoló), csak keverő-forrásként. Hozzáfűzve.
// PAXIS / PBTN: a panel JP1 tüskesorára közvetlenül kötött potméter / gomb (index = a láb sorszáma,
// PANEL_IO_GPIO[]); csak akkor élnek, ha a betöltött profilban be van kapcsolva (panel_io_on). Hozzáfűzve.
enum class SourceType : uint8_t { NONE = 0, AXIS, BUTTON, CHANNEL, VIRT, VAXIS, PAXIS, PBTN, LOGIC };   // LOGIC: logikai kapcsoló (shared/logic.h)
#define MAX_VIRT_BUTTONS 16
#define MAX_VIRT_AXES    8

// ─── PANEL I/O: a JP1 szabad lábai, egy láb = egy gomb vagy egy tengely ──────────
// Sorrend = a forrás indexe (ne rendezd át: a mentett profilok erre hivatkoznak). Az első három csak
// digitális, az IO49-52 analóg is (ADC2, 12 bit). Gomb: GND-re húz (belső felhúzó); "invert" = 3V3-ra húz.
#define PANEL_IO_PINS 7
static const int8_t PANEL_IO_GPIO[PANEL_IO_PINS] = BOARD_PANEL_GPIO;
// A 7 láb után az I2C-re (JP1 SDA/SCL) kötött ADS1115 négy bemenete jön (A0..A3), csak potméterként:
// a "hely" (slot) 0..6 = JP1-láb, 7..10 = ADS A0..A3. A PAXIS forrás indexe a hely, a PBTN-é csak 0..6.
#define PANEL_ADS_CH  4
// Végül az RP2040 I/O-bővítő (shared/iox.h): négy potmétere a 11..14. hely, 14 gombja a PBTN 7..20. indexe (GP2..GP15).
#define PANEL_IOX_CH  4
#define PANEL_IOX_BTN 14
#define PANEL_IOX0    (PANEL_IO_PINS + PANEL_ADS_CH)          // a bővítő első potméterének helye
#define PANEL_SLOTS   (PANEL_IOX0 + PANEL_IOX_CH)
#define PANEL_BTNS    (PANEL_IO_PINS + PANEL_IOX_BTN)          // PBTN: 0..6 a lap lábai, 7..20 a bővítő gombjai
#define ADS_RAW_MAX   32767     // ADS1115 egyvégű mérés, ±4,096 V tartomány: 3,3 V ~ 26400
static inline bool panelSlotIsAds(uint8_t slot) { return slot >= PANEL_IO_PINS && slot < PANEL_IOX0; }
static inline bool panelSlotIsIox(uint8_t slot) { return slot >= PANEL_IOX0 && slot < PANEL_SLOTS; }
static inline bool panelPinAnalog(uint8_t slot) { return slot >= 3 && slot < PANEL_SLOTS; }
static inline bool panelSlotCanButton(uint8_t slot) { return slot < PANEL_IO_PINS; }
static inline int32_t panelRawMax(uint8_t slot) { return slot >= PANEL_IO_PINS ? ADS_RAW_MAX : 4095; }
enum class PanelFunc : uint8_t { OFF = 0, BUTTON, AXIS };
struct PanelPinCfg {
    PanelFunc func     = PanelFunc::OFF;
    bool      invert   = false;     // gomb: aktív magas; tengely: fordított irány
    int16_t   min      = 100;       // tengely: nyers ADC (0..4095) a két végállásban és középen
    int16_t   center   = 2048;
    int16_t   max      = 3995;
    uint8_t   deadband = 0;         // % a közép körül, 0..25
};
// Az ADS1115 csatornái: ugyanaz a szerkezet, 16 bites nyers tartománnyal (0..32767)
struct AdsPinCfg : PanelPinCfg { AdsPinCfg() { min = 200; center = 13200; max = 26200; } };
struct IoxPinCfg : PanelPinCfg { IoxPinCfg() { min = 800; center = 16380; max = 31960; } };      // a bővítő potméterei: 0..32760
static inline void panelDefaultCal(PanelPinCfg& p, uint8_t slot) {
    if (panelSlotIsIox(slot)) { p.min = 800; p.center = 16380; p.max = 31960; return; }
    if (panelSlotIsAds(slot)) { p.min = 200; p.center = 13200; p.max = 26200; } else { p.min = 100; p.center = 2048; p.max = 3995; }
}

static inline bool trimCodeValid(uint8_t b) {
    return b == TRIM_BTN_NONE || b < 32 || (b >= TRIM_BTN_VIRT0 && b < TRIM_BTN_VIRT0 + MAX_VIRT_BUTTONS) ||
           (b >= TRIM_BTN_PANEL0 && b < TRIM_BTN_PANEL0 + PANEL_BTNS);
}
// PAXIS: bármelyik hely (láb, ADS-csatorna, bővítő); PBTN: a 7 láb és a bővítő 14 gombja
static inline bool panelSrcIndexOk(SourceType t, uint8_t index) {
    if (t == SourceType::PAXIS) return index < PANEL_SLOTS;
    if (t == SourceType::PBTN)  return index < PANEL_BTNS;
    return true;
}

enum class FailsafeMode : uint8_t {
    HOLD = 0,   // freeze at the last good value
    VALUE       // jump to a preset position
};

static inline const char* failsafeModeName(FailsafeMode m) {
    return (m == FailsafeMode::HOLD) ? "Hold" : "Value";
}

// What the whole link does when the input goes away.
//
//   CHANNELS  keep streaming CRSF using each channel's failsafe setting.
//             The receiver still sees a good link, so the flight controller's
//             own failsafe will NOT fire.
//   CUT_TX    stop sending RC frames altogether, exactly like switching a
//             normal radio off. The receiver detects signal loss and applies
//             whatever failsafe it is configured for (usually disarm).
enum class LinkLossAction : uint8_t { CHANNELS = 0, CUT_TX };

static inline const char* linkLossName(LinkLossAction a) {
    return (a == LinkLossAction::CHANNELS) ? "Channels" : "Cut TX";
}

// ─── AXIS CALIBRATION ────────────────────────────────────────────────────────
// Sticks rarely reach the extremes their HID descriptor claims, and pots drift
// off centre with age. Calibration records the travel actually achievable and
// rescales to full range; deadband ignores jitter around the centre.
struct AxisCal {
    int16_t min      = -32768;
    int16_t center   = 0;
    int16_t max      =  32767;
    uint8_t deadband = 0;        // percent of full travel, 0..25
};

// ─── ELRS SETTINGS ───────────────────────────────────────────────────────────
struct ELRSConfig {
    uint8_t rate_idx   = 5;   // 250 Hz
    uint8_t power_idx  = 1;   // 25 mW
    uint8_t ratio_idx  = 3;   // 1:16
    uint8_t dynpwr_idx = 0;   // Off
};

// ─── VOICE EVENTS ────────────────────────────────────────────────────────────
// Every event AnyTx can announce, in a fixed order shared between the
// config struct, the defaults below and the menu that edits them.
enum SoundEvent : uint8_t {
    SE_STARTUP = 0, SE_LINK_UP, SE_LINK_LOST, SE_THR_WARN,
    SE_SIG_LOW, SE_SIG_CRIT, SE_TRIM_MAX, SE_TRIM_MIN,
    SE_TRIM_CENTER, SE_INACTIVITY,
    SE_MIN_CALL,     // timer minute call: the "minute" word (count is 1)
    SE_MINS_CALL,    // timer minute call: the "minutes" word (count != 1)
    SE_TIMER_OVER,   // a countdown timer reaching zero
    SOUND_EVENT_COUNT
};

// Track numbers are exactly the OpenI6X SD-card convention: the Nth file by
// copy order, 1-based, matching the numeric prefix in the filename. Every
// one of these defaults to a real file in OpenI6X's stock English voice
// pack - confirmed against the actual file listing, not guessed - so none
// of them need a custom-recorded clip out of the box. Every default below
// is editable at runtime from Menu > Sound Setup > Events; this is only
// the starting point new settings are pre-populated with. See sound.h and
// README.txt.
static const char* const SOUND_EVENT_LABEL[SOUND_EVENT_COUNT] = {
    "Startup", "Link up", "Link lost", "Thr warn",
    "Sig low", "Sig crit", "Trim max", "Trim min",
    "Trim ctr", "Inactive", "Minute", "Minutes", "Timer over",
};
static const uint16_t SOUND_EVENT_DEFAULT[SOUND_EVENT_COUNT] = {
    114,   // Startup     - "hello"
    115,   // Link up     - "telemok"
    116,   // Link lost   - "telemko"
    117,   // Thr warn    - "thralert"
    118,   // Sig low     - "siglow"
    119,   // Sig crit    - "sigcrt"
    120,   // Trim max    - "maxtrim"
    121,   // Trim min    - "mintrim"
    122,   // Trim center - "midtrim"
    123,   // Inactive    - "inactiv"
    111,   // Minute      - "minute" (singular)
    112,   // Minutes     - "minutes" (plural)
    113,   // Timer over  - "timovr1"
};

// Fires on any channel's trim reaching +100/-100/0, from any cause -
// the trim buttons or manually editing Trim in the menu. Which channel
// isn't announced, only that it happened, same as a real radio's trim
// beep. See UIEngine::update()'s trim-watching block.
//
// Fires once after no button press or stick/axis movement for the
// configured number of minutes, then again every further interval of the
// same length for as long as nothing moves - a real radio's inactivity
// alarm, not just a one-shot reminder.
struct InactivityConfig {
    bool    enabled = false;
    uint8_t minutes = 5;   // 1..99
};

// A sound that plays when a mix source (a controller button, or an axis
// crossing a threshold) fires, independent of anything the channel it might
// also be mixed into does. Track 0 means the slot is unassigned.
#define MAX_SOUND_TRIGGERS 6

struct SoundTrigger {
    SourceType type      = SourceType::NONE;
    uint8_t    index     = 0;
    int16_t    threshold = 0;      // AXIS only: raw crossing point, -32768..32767
    bool       rising    = true;   // AXIS only: fires crossing upward (true) or downward
    uint16_t   track     = 0;      // 0 = unassigned
};

struct SoundConfig {
    bool         enabled = true;
    uint8_t      volume  = 20;    // DFPlayer's native range is 0..30
    uint16_t     event_track[SOUND_EVENT_COUNT] = {
        114, 115, 116, 117, 118, 119, 120, 121, 122, 123, 111, 112, 113
    };
    SoundTrigger triggers[MAX_SOUND_TRIGGERS];
};

// ─── TIMERS ───────────────────────────────────────────────────────────────────
// Plain timer objects - just what kind they are and, for a countdown, what
// they start at. They don't have a trigger of their own; they're controlled
// by Special Function rows below (Start/Stop/Reset/Set Timer), the same way
// EdgeTX splits "Timers" from "Special Functions" into two lists. Any timer
// that exists shows up on the main Status screen (UP/DOWN cycle between the
// channel bars and each defined timer there).
enum class TimerKind : uint8_t { COUNTDOWN = 0, COUNTUP = 1 };

#define MAX_TIMERS 4

struct TimerDef {
    bool      enabled = false;   // false = empty slot
    TimerKind kind     = TimerKind::COUNTDOWN;
    uint16_t  start_s  = 300;    // countdown only, up to 99:59 (5999s)
};

// ─── SPECIAL FUNCTIONS ────────────────────────────────────────────────────────
// An EdgeTX-style flat list. Each row reads as one sentence:
//     Trigger, Active|Inactive, Function, value(s)
// e.g. "Button 1, Active, Play Sound, 217" or "Button 2, Inactive, Reset
// Timer, 1". Creating an item means picking an empty slot ("+ Add New" on
// the list finds one for you); deleting resets it back to SpecialFunction{}.
//
// "Active" / "Inactive" is which state of the trigger fires this row - a
// button is Active while held, Inactive while released; an axis is Active
// on whichever side of its threshold trig_rising points at, Inactive on the
// other. The same physical switch can drive two different rows, one firing
// on each state, exactly like "button 1 active -> play 217" paired with
// "button 1 inactive -> play 220" for an armed/disarmed pair of call-outs.
//
// Override Channel applies continuously for as long as the row's condition
// holds, same as EdgeTX. Every other function type fires once, the moment
// the condition starts holding (a press-and-hold doesn't repeat it).
enum class SFType : uint8_t {
    NONE = 0,
    OVERRIDE_CHANNEL,   // forces a channel's output while the condition holds
    PLAY_SOUND,         // plays a track once
    TIMER_SET,          // sets a timer's current value directly (does not
                         // touch its configured Timers-list starting value)
    TIMER_START,
    TIMER_STOP,
    TIMER_RESET,        // back to its configured start (0 for count-up)
    VOLUME,             // continuously ties voice volume to an axis position
    TIMER_RUN,          // level-based: the timer runs while the condition holds,
                         // stops when it doesn't (appended - values are persisted)
    SAY_VALUE,          // a telemetria-szenzor értékét felolvassa (EdgeTX-hangcsomag): override_ch = szenzor (TS_*),
                         // timer_set_s = ismétlés másodpercben, amíg a feltétel áll (0 = egyszer, az élre)
    ADJUST_GV,          // EdgeTX "Adjust GV": override_ch = GV (0..8), timer_idx = mód (0 érték, 1 forrásból, 2 léptetés),
                         // sound_track = az érték / a lépés (int16), vol_min / vol_max = a forrás (LsOp típus, index)
    _COUNT
};

static inline const char* sfTypeName(SFType t) {
    switch (t) {
        case SFType::OVERRIDE_CHANNEL: return "Override Ch";
        case SFType::PLAY_SOUND:       return "Play Sound";
        case SFType::TIMER_SET:        return "Set Timer";
        case SFType::TIMER_START:      return "Start Timer";
        case SFType::TIMER_STOP:       return "Stop Timer";
        case SFType::TIMER_RESET:      return "Reset Timer";
        case SFType::VOLUME:           return "Volume";
        case SFType::TIMER_RUN:        return "Run Timer";
        case SFType::SAY_VALUE:        return "Say value";
        case SFType::ADJUST_GV:        return "Adjust GV";
        default:                       return "(pick one)";
    }
}

#define MAX_SPECIAL_FUNCS 12

struct SpecialFunction {
    SFType     type          = SFType::NONE;   // NONE = empty slot

    SourceType trig_type      = SourceType::NONE;
    uint8_t    trig_index     = 0;
    int16_t    trig_threshold = 0;    // AXIS only
    bool       trig_rising    = true; // AXIS only: which side of the threshold is "Active"
    bool       fire_active    = true; // fires when the trigger is Active (true) or Inactive (false)

    uint8_t    override_ch   = 0;     // OVERRIDE_CHANNEL: 0-based channel
    int8_t     override_pct  = 0;     // OVERRIDE_CHANNEL: -100..100
    uint16_t   sound_track   = 0;     // PLAY_SOUND: track number, 0 = unassigned
    uint8_t    timer_idx     = 0;     // TIMER_*: which timers[] slot, 0-based
    uint16_t   timer_set_s   = 330;   // TIMER_SET: value to assign, seconds
    uint8_t    vol_min       = 0;     // VOLUME: volume at the trigger axis's minimum, 0..30
    uint8_t    vol_max       = 30;    // VOLUME: volume at the trigger axis's maximum, 0..30
};

// ─── A MODELL ─────────────────────────────────────────────────────────────────
// Minden, ami a modellel (profillal) együtt mentődik és töltődik: a három réteg (model_def.h), a betanított
// vezérlők, a kalibráció, a speciális funkciók, időzítők, telemetria-riasztások és logikai kapcsolók.
// Az aktív modell az AppConfig.md; a profilfájl (DeviceProfile) ugyanezt tárolja a VID/PID kulcs mellett.
// A rádió (input-profil): a hardver. Egy USB-eszközhöz köthető (VID/PID); alatta tetszőleges számú modell.
struct RadioData {
    WireControl     ctl[CTL_MAX];                 // a betanított vezérlők neve
    WireTrimBtns    tbtn;                         // a T1..T8 trimek gombjai
    AxisCal         cal[MAX_INPUT_AXES];          // a tengelyek kalibrációja
    bool            panel_io_on = false;          // a panelre kötött gombok / tengelyek használata
    RadioData() { for (auto& c : ctl) c = WireControl{}; tbtn = trimbtns_default(); }
};
struct ModelData {
    char            image[MODEL_IMG_NAME] = {};    // a modell képe az SD images mappájában ("" = nincs); elöl: a könyvtár-lista olvassa
    WireName        in_name[NUM_INPUTS];          // a bemenetek neve
    WireExpo        expo[EXPO_MAX];               // a bemenetek sorai (EdgeTX Inputs)
    WireMixLine     mixl[MIXL_MAX];               // a keverősorok (EdgeTX Mixes)
    WireOutput      out[NUM_OUTPUTS];             // a kimenetek (EdgeTX Outputs)
    WireCurve       curve[CURVE_MAX];             // CV1..CV16
    WireTrims       trims;                        // T1..T8
    WireGVar        gv[GVAR_MAX];                 // GV1..GV9
    uint8_t         model_id = 0;                 // ELRS Model Match (0 = ki)
    SpecialFunction sf[MAX_SPECIAL_FUNCS];
    TimerDef        timers[MAX_TIMERS];
    bool            timer_minute_call[MAX_TIMERS] = { true, true, true, true };
    uint16_t        trim_sound_off = 0;           // bit i = a T(i+1) trim nem szól a végeken / középen
    uint8_t         profile_out = 0;              // 0 = a készülék alapja (out_mode), 1 CRSF, 2 PPM, 3 USB joystick
    WireTAlarm      talarm[TELEM_MAX_ALARMS] = {};
    WireLogic       ls[LS_MAX] = {};
    ModelData() {
        for (auto& n : in_name) n = WireName{};
        for (auto& e : expo) e = WireExpo{};
        for (auto& x : mixl) x = WireMixLine{};
        for (auto& o : out) o = output_default();
        for (auto& c : curve) c = curve_default();
        trims = WireTrims{}; trims.step = 1;
        for (auto& g : gv) g = gvar_default();
    }
};

// ─── PERSISTED CONFIG ────────────────────────────────────────────────────────
//  Settings live in /settings.bin on the flash filesystem (size-tolerant load, see storage.h). The three-layer
//  model (2026-12) changed the layout: the magic was bumped, so older files are ignored and defaults load.
#define CONFIG_MAGIC   0xC0FFEE80
#define CONFIG_VERSION 28   // +1: grew SoundConfig.event_track[] from 10 to
                             // 13 entries (added Minute/Minutes/Timer over,
                             // now editable from Sound Setup > Events instead
                             // of being hardcoded track numbers) - like v25's
                             // resize, this shifts everything after it in
                             // AppConfig, so Functions/Timers/Model ID saved
                             // before this version may load scrambled and
                             // need re-entering.
                             // v26: appended AppConfig.timer_minute_call[] -
                             // pure append, old files simply default every
                             // timer's minute call to on.
                             // v25: appended AppConfig.inactivity. Also shrank
                             // SoundConfig.event_track[] from 11 to 10 entries
                             // (reworked which events exist) - like the v22
                             // SpecialFunction change, this shifts everything
                             // after it in AppConfig, so Functions/Timers/
                             // Model ID saved before this version may load
                             // scrambled and need re-entering.

struct AppConfig {
    uint32_t      magic;
    uint8_t       version;
    DeviceMode    mode;
    RadioData     rd;                // az aktív rádió (input-profil): vezérlők, kalibráció
    ModelData     md;                // az aktív modell
    ELRSConfig    elrs;

    // ── CRSF line settings ──────────────────────────────────────────────────
    // invert:      S.Port-style inverted TTL (true) vs plain UART (false).
    // half_duplex: single-wire JR modules share one line for TX and RX, so the
    //              TX pin must be released to high-Z between frames, otherwise
    //              we hold the line and the module can never answer.
    // CRSF to an ExpressLRS module is plain 420k UART, idle high - not the
    // inverted S.Port signalling some other links use.
    bool crsf_invert      = false;
    bool crsf_half_duplex = true;

    // ── Output selection ────────────────────────────────────────────────────
    OutputMode out_mode = OutputMode::CRSF;
    PPMConfig  ppm;

    // True single-pin operation: transmit and receive both on GP0, leaving GP1
    // unused. Implies half duplex.
    // Two pins joined on the board, one wire to the module. This uses the
    // hardware UART to receive, which is the dependable path; single-pin
    // relies on a PIO receiver and has proved fragile.
    bool crsf_single_pin = false;

    // Search both polarities at startup until telemetry decodes.
    bool crsf_auto_pol   = true;

    // Which controller port to read on an adapter that presents more than one.
    // 0 is the first, which is what a single controller normally lands on.
    uint8_t hid_port = 0;

    // ── Per-axis calibration ────────────────────────────────────────────────

    // ── Startup throttle safety ─────────────────────────────────────────────
    // Refuse to output anything but minimum on the throttle channel until it
    // has been seen at idle at least once. Stops a resting gamepad trigger
    // from spinning a motor the instant the board powers up.
    bool    thr_check = true;
    uint8_t thr_ch    = 2;       // 0-based, so CH3 by default

    // ── Behaviour when the input disconnects ────────────────────────────────
    // Force raw byte mode for HID devices instead of trusting the report
    // descriptor. Useful for joysticks whose descriptor is unusual.
    bool force_raw_hid = false;

    // Abort and re-issue a HID transfer after a period of silence. Recovers a
    // hung endpoint on some sticks, but upsets others badly enough that they
    // stop reporting entirely, so it is off unless asked for.
    bool stall_recovery = false;

    LinkLossAction loss_action = LinkLossAction::CUT_TX;
    uint16_t       loss_grace_ms = 1000;   // ignore brief dropouts

    SoundConfig sound;


    // ELRS Model ID - see the "MODEL MATCH" note near DeviceProfile below.
    // 0 means "not set" (matches ELRS's own default/disabled state).

    InactivityConfig inactivity;

    // Per-timer "minute call": announce each whole minute - elapsed for a
    // count-up timer, remaining for a countdown - with the same spoken-number
    // + "minute(s)" tracks the rest of this firmware already uses (OpenI6X
    // numbering), same idea as EdgeTX's own per-timer "Minute call" option.
    // A new, parallel trailing array rather than a field added to TimerDef:
    // TimerDef sits inside timers[MAX_TIMERS] above, so growing it would
    // shift model_id/inactivity to new offsets and scramble them in a file
    // saved by older firmware - see the ONLY EVER APPEND rule above.
    // On by default, matching the count-up minute call this firmware already
    // played unconditionally before this became switchable. NOTE: this
    // initializer has one `true` per MAX_TIMERS slot (currently 4) - add or
    // remove entries if MAX_TIMERS above ever changes.

    // The profile that was active when settings were last written, so it can
    // be loaded again after a power cycle (see AnyTx.ino setup()). Appended.
    uint16_t last_radio = 0;           // a legutóbb használt rádió és modell a könyvtárban (0 = nincs)
    uint16_t last_model = 0;

    // Bit i set = channel i's trim does NOT play its max/min/centre sound
    // (Channels > CHn > Trim > Sound). 0 = every channel plays them.
    // A bitmask rather than a field in ChannelConfig so the saved layout of
    // the 16-channel array doesn't move.

    // A panel JP1 lábainak funkciója (a bekötés a lapé, ezért globális) és az, hogy az aktív profil
    // használja-e őket (ez a rádióé, lásd RadioData.panel_io_on).
    PanelPinCfg pio[PANEL_IO_PINS];

    // Az I2C-re kötött ADS1115 négy bemenete (a cím automatikusan: 0x48..0x4B közül az első). Hozzáfűzve.
    AdsPinCfg   ads[PANEL_ADS_CH];

    // Kié a USB-port (UsbPort). Csak induláskor vált; a USB joystick kimenet, a safe mode és a BOOT gomb felülírja. Hozzáfűzve.
    uint8_t     usb_port = (uint8_t)UsbPort::HOST;

    // Az RP2040 I/O-bővítő négy potmétere (GP26..GP29). A gombjait nem kell beállítani. Hozzáfűzve; az igazítás miatt a régi,
    // rövidebb fájl végi kitöltő bájtok nem lóghatnak bele.
    alignas(4) IoxPinCfg iox[PANEL_IOX_CH];

};
// ── bool-mezők a fájlból ─────────────────────────────────────────────────────
// A beállítás- és profilfájlok nyers bájtként (memcpy) töltődnek be. Ha egy bool helyén 0/1-től eltérő bájt áll
// (régi fájl, sérülés), az definiálatlan viselkedés: a fordító feltételezi, hogy bool csak 0 vagy 1, ezért pl. a
// "(uint8_t)b > 1" ellenőrzést kidobja, a "b ? 1 : 0" pedig a nyers bájtot adja (így került "pio=245" egy mentésbe).
// Ezért a nyers bájtot memcpy-vel vizsgáljuk: ami nem 0 vagy 1, az 0 (kikapcsolt) lesz.
static inline bool normBool(bool& b) {
    unsigned char r; memcpy(&r, &b, 1);
    if (r <= 1) return false;
    r = 0; memcpy(&b, &r, 1); return true;
}
static inline int normSfBools(SpecialFunction* sf, size_t n) { int k = 0; for (size_t i = 0; i < n; i++) { k += normBool(sf[i].trig_rising); k += normBool(sf[i].fire_active); } return k; }
static inline int normTimerBools(TimerDef* t, size_t n) { int k = 0; for (size_t i = 0; i < n; i++) k += normBool(t[i].enabled); return k; }
static inline int normBoolArr(bool* b, size_t n) { int k = 0; for (size_t i = 0; i < n; i++) k += normBool(b[i]); return k; }
// A modell bool-jai és rétegei: ami érvénytelen, alapértékre áll. Visszaadja, hány bool-t kellett javítani.
static inline int normModelData(ModelData& m) {
    int k = normSfBools(m.sf, MAX_SPECIAL_FUNCS) + normTimerBools(m.timers, MAX_TIMERS) + normBoolArr(m.timer_minute_call, MAX_TIMERS);
    if (!img_name_ok(m.image, sizeof m.image)) memset(m.image, 0, sizeof m.image);
    m.image[sizeof m.image - 1] = 0;
    for (auto& n : m.in_name) if (!name_ok(n.name, IO_NAME)) n = WireName{};
    for (auto& e : m.expo) if (!expo_valid(e) || e.src_type == LSO_NONE) e = WireExpo{};
    for (auto& x : m.mixl) if (!mixl_valid(x) || x.src_type == LSO_NONE) x = WireMixLine{};
    for (auto& c : m.curve) if (!curve_valid(c)) c = curve_default();
    if (!trims_valid(m.trims)) { m.trims = WireTrims{}; m.trims.step = 1; }
    for (auto& g : m.gv) if (!gvar_valid(g)) g = gvar_default();
    for (auto& o : m.out) if (!output_valid(o)) o = output_default();
    for (auto& a : m.talarm) if (!talarm_valid(a)) a = WireTAlarm{};
    for (auto& l : m.ls) if (!ls_valid(l)) l = WireLogic{};
    if (m.profile_out > 3) m.profile_out = 0;
    return k;
}
static inline int normRadioData(RadioData& r) {
    for (auto& c : r.ctl) if (!control_valid(c) || c.type == LSO_NONE) c = WireControl{};
    if (!trimbtns_valid(r.tbtn)) r.tbtn = trimbtns_default();
    for (auto& a : r.cal) if (a.deadband > 25) a.deadband = 0;
    return normBool(r.panel_io_on);
}
// Az AppConfig minden bool-ja (a beágyazottak is). Visszaadja, hányat kellett javítani.
static inline int normConfigBools(AppConfig& c) {
    int k = 0;
    k += normBool(c.ppm.invert); k += normBool(c.inactivity.enabled); k += normBool(c.sound.enabled);
    for (auto& t : c.sound.triggers) k += normBool(t.rising);
    k += normModelData(c.md); k += normRadioData(c.rd);
    k += normBool(c.crsf_invert); k += normBool(c.crsf_half_duplex); k += normBool(c.crsf_single_pin); k += normBool(c.crsf_auto_pol);
    k += normBool(c.thr_check); k += normBool(c.force_raw_hid); k += normBool(c.stall_recovery);
    for (auto& p : c.pio) k += normBool(p.invert);
    for (auto& p : c.ads) k += normBool(p.invert);
    return k;
}

static inline OutputMode effectiveOut(const AppConfig& c) {
    return (c.md.profile_out >= 1 && c.md.profile_out <= 3) ? (OutputMode)(c.md.profile_out - 1) : c.out_mode;
}
// A panel egy "helyének" beállítása (0..6 JP1-láb, 7..10 ADS A0..A3)
static inline PanelPinCfg&       panelSlotCfg(AppConfig& c, uint8_t s)       { if (s < PANEL_IO_PINS) return c.pio[s]; if (s < PANEL_IOX0) return c.ads[s - PANEL_IO_PINS]; return c.iox[s - PANEL_IOX0]; }
static inline const PanelPinCfg& panelSlotCfg(const AppConfig& c, uint8_t s) { return panelSlotCfg(const_cast<AppConfig&>(c), s); }

// A kezdő modell. Beépített rádiónál a panel potjai (ha be vannak állítva), különben a virtuális tengelyek adják
// a négy botot. USB-kontrollernél négy bot (Ail, Ele fordítva, Thr, Rud) a CH1-4-re és az első gomb élesítő
// kapcsolónak a CH5-re; a többi bemeneti módban 1:1 átvezetés (tengely i -> bemenet i -> CH i).
static inline void modelDefaults(ModelData& md, const AppConfig& cfg, bool builtin) {
    md = ModelData();
    static const char* const NM[4] = { "Ail", "Ele", "Thr", "Rud" };
    // EdgeTX-alap: I1..I4 a négy bot a saját trimjével (T1..T4), CH1..CH4 = I1..I4 (AETR)
    auto stick = [&](uint8_t i, uint8_t t, uint8_t idx, bool inv) {
        io_set_name(md.in_name[i].name, IO_NAME, NM[i]);
        md.expo[i] = WireExpo{ i, t, idx, (int8_t)(inv ? -100 : 100), 0, { CURVE_EXPO, 0 }, 0, 0, 0, (uint8_t)(i + 1) };
        md.mixl[i] = WireMixLine{ i, LSO_INPUT, i, 100, 0, { CURVE_DIFF, 0 }, 0, 0, 0, MLTPX_ADD, 0, 0, 0, 0 };
        io_set_name(md.out[i].name, IO_NAME, NM[i]);
    };
    auto arm = [&](uint8_t t, uint8_t idx) {           // CH5: élesítés, váltó-gombbal
        md.mixl[4] = WireMixLine{ 4, t, idx, 100, 0, { CURVE_DIFF, 0 }, 0, 0, MIXL_STICKY, MLTPX_ADD, 0, 0, 0, 0 };
        io_set_name(md.out[4].name, IO_NAME, "Arm");
    };
    if (builtin) {                                       // a rádió saját potjai, különben a virtuális tengelyek
        uint8_t k = 0;
        for (uint8_t s = 0; s < PANEL_SLOTS && k < 4; s++) if (panelSlotCfg(cfg, s).func == PanelFunc::AXIS) { stick(k, LSO_PAXIS, s, false); k++; }
        for (uint8_t v = 0; k < 4; v++, k++) stick(k, LSO_VAXIS, v, false);
        uint8_t b = 0;
        for (uint8_t s = 0; s < PANEL_IO_PINS; s++) if (cfg.pio[s].func == PanelFunc::BUTTON) { b = s + 1; break; }
        if (b) arm(LSO_PBTN, (uint8_t)(b - 1)); else arm(LSO_VIRT, 0);
    } else if (cfg.mode == DeviceMode::USB_INPUT) {      // gamepad: Ail = 0, Ele = 1 (fordítva), Thr = 3, Rud = 2; az első gomb élesít
        const uint8_t ax[4] = { 0, 1, 3, 2 };
        for (uint8_t i = 0; i < 4; i++) stick(i, LSO_AXIS, ax[i], i == 1);
        arm(LSO_BUTTON, 0);
    } else {                                             // SBUS / PPM / ELRS-vevő / UART: 1:1 átvezetés
        for (uint8_t i = 0; i < NUM_INPUTS; i++) {
            char n[IO_NAME + 1]; snprintf(n, sizeof n, "In%d", i + 1); io_set_name(md.in_name[i].name, IO_NAME, n);
            md.expo[i] = WireExpo{ i, LSO_AXIS, i, 100, 0, { CURVE_EXPO, 0 }, 0, 0, 0, 0 };
            md.mixl[i] = WireMixLine{ i, LSO_INPUT, i, 100, 0, { CURVE_DIFF, 0 }, 0, 0, 0, MLTPX_ADD, 0, 0, 0, 0 };
        }
    }
}

// ─── PER-DEVICE PROFILE ──────────────────────────────────────────────────────
// Channel mixes are saved per USB device (keyed by VID/PID) in LittleFS, so
// each controller keeps its own mapping and is restored automatically when
// plugged back in.
// Same append-only rule as above; this should not need bumping again either.
#define PROFILE_NAME_LEN LIB_NAME

// ─── MODEL MATCH ──────────────────────────────────────────────────────────────
// ExpressLRS TX modules use a small Model ID (0-255, 0 = unset) both to pick
// which stored RF parameters to use and, if the module's own "Model Match"
// option is separately turned on, to refuse to connect to a receiver bound
// for a different model - the same mechanism EdgeTX uses (Model Setup >
// Receiver number). It travels to the module as a CRSF PARAMETER_WRITE
// frame with field id 0, inferred from ExpressLRS's own source (CRSF.h
// keeps a dedicated `modelId` alongside its normal per-field parameter
// data) and from an EdgeTX bugfix ("send modelID after module reset")
// whose description confirms field 0 is how a handset communicates it -
// not from an official written spec, since one doesn't seem to exist for
// this specific frame. AnyTx sends it whenever it changes and again every
// time the module is (re)detected, matching that same EdgeTX fix's reasoning
// (a module that reset comes back assuming Model ID 0 until told otherwise).
// The "Model Match" enable/disable toggle itself is an ordinary parameter in
// the module's own live tree - see Menu > ELRS Setup, not this project.
// ─── A KÖNYVTÁR (SD-kártya, lásd library.h) ───────────────────────────────────
//   /r/RRRR/radio.bin   RadioFile: a rádió (input-profil), RRRR = hexa azonosító
//   /r/RRRR/MMMM.bin    ModelFile: a rádió egy modellje
#define LIB_NAME   16                  // név (lezáróval együtt)
#define RADIO_MAGIC 0x52414431u         // "RAD1"
#define MODEL_MAGIC 0x4D4F4432u         // "MOD2" (a képpel)
#define MANUAL_VID  0xFFF0              // a rádió nincs USB-eszközhöz kötve
struct RadioFile {
    uint32_t  magic;
    uint16_t  vid, pid;                 // a kötött USB-eszköz (MANUAL_VID: kézi)
    char      name[LIB_NAME];
    uint16_t  last_model;               // a rádió legutóbb használt modellje
    RadioData rd;
};
struct ModelFile {
    uint32_t  magic;
    char      name[LIB_NAME];
    ModelData md;
};

