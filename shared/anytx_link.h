#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  AnyTx <-> Panel link protocol  (RP2040 Zero  <->  Guition JC3248W535 / ESP32-S3)
//
//  Ez a fájl MINDKÉT firmware közös, egyetlen igazságforrása. Nincs benne
//  Arduino-függőség, ezért RP2040-en, ESP32-en és hoston (teszt) is fordul.
//
//  Fizikai réteg:  UART1  GP8 (TX) / GP9 (RX)  <->  ESP UART RX/TX, 3.3 V,
//                  921600 8N1 (ha a vonal zajos: 460800).
//
//  Keret:   | 0xA5 | TYPE | SEQ | LEN | PAYLOAD[LEN] | CRC16 lo | CRC16 hi |
//           CRC16-CCITT-FALSE (poly 0x1021, init 0xFFFF) a TYPE..PAYLOAD végéig.
//           LEN <= 255. Hibás keret után a parser bájtonként újraszinkronizál,
//           akkor is, ha a 0xA5 a payload belsejében fordul elő.
//
//  Kézfogás: az RP indításkor kéretlen HELLO-t küld, és minden panel-HELLO-ra HELLO-val
//           válaszol; a panel addig küld HELLO-t (500 ms), amíg RP-HELLO-t nem lát.
//
//  Elv:     az RP2040 a hiteles (authoritative) fél. Az ESP csak kér és
//           megjelenít; az RP2040 sosem vár az ESP-re.
// ═══════════════════════════════════════════════════════════════════════════════
#include <stdint.h>
#include <stddef.h>
#include <string.h>

#define ANYTX_LINK_VERSION      17  // 17: RP2040 I/O-bővítő (15 panel-hely, 21 panelgomb, WireFast.iox); 16: váltható USB-port (WireGlobal.usb_port, WireSlow.usb_run); 15: a modell képe (WireSlow.model_img, WireLibItem.image, LIB_SET_IMAGE, WireProfCmd.name 48); 14: EdgeTX-modell (CS_EXPO, CS_INNAME, CS_OUTPUT, CS_CURVE, CS_TRIMS, CS_GVAR, 64 keverősor; a rádió: CS_CONTROL, CS_TRIMBTN; WireChannel és SF_DUAL_RATE kivéve, SF_ADJUST_GV), rádió / modell könyvtár (WireLibReq, WireLibItem); 13: szabad keverősorok (CS_MIXL), SF_SAY_VALUE; 12: logikai kapcsolók (CS_LOGIC, SRC_LOGIC, WireFast.ls_state); 11: szervó-végkitérés (WireChannel.lim_*, subtrim, slow_*), telemetria (MSG_TELEM); 10: 10: dual rate (WireChannel.dr_*, WireFast.dr_active, SF_DUAL_RATE); 9: a saját Bluetooth-kimenet kivéve (out 0..2, CMD 9 szabad); 8: Bluetooth kimenet (out 3, WireSlow.out_state, CMD_BT_FORGET); 7: 7: profilonkénti kimenet (WireProfileMeta.out_sel), WireSlow.out_mode = a futó kimenet; 6: ADS1115 (11 panel-hely, WireFast.ads_addr); 2: virtuális gombok (MSG_VIRT, SRC_VIRT, virtuális trim-gombok); 3: virtuális tengelyek (SRC_VAXIS); 4: 16 virtuális gomb; 5: panel I/O (SRC_PAXIS/PBTN, CS_PANELIO)
#define ANYTX_LINK_BAUD         921600
#define ANYTX_LINK_SOF          0xA5
#define ANYTX_LINK_MAX_PAYLOAD  255
#define ANYTX_LINK_OVERHEAD     6
#define ANYTX_LINK_MAX_FRAME    (ANYTX_LINK_MAX_PAYLOAD + ANYTX_LINK_OVERHEAD)

// A csatorna/timer/stb. méretek az AnyTx config.h-ból; ha ott változnak,
// a static_assert-ek lent jelzik, hogy a vezetékformátumot is bővíteni kell.
#define LINK_NUM_CHANNELS   16
#define LINK_MAX_AXES       16
#define LINK_MAX_SF         12
#define LINK_MAX_TIMERS     4
#define LINK_MAX_TRIGGERS   6
#define LINK_SOUND_EVENTS   13
#define LINK_PROFILE_NAME   16    // a rádió és a modell neve (lezáróval)
#define LINK_IMG_NAME       48    // a modell képének fájlneve az SD images mappájában (lezáróval)
#define LINK_TUNNEL_MAX     128   // egy MSG_TUNNEL keret legfeljebb ennyi bájtot visz

// ─── Üzenettípusok ───────────────────────────────────────────────────────────
enum LinkMsg : uint8_t {
    // munkamenet
    MSG_HELLO       = 0x01,   // mindkét irány: WireHello
    MSG_PING        = 0x02,   // ESP -> RP, 1 Hz heartbeat
    MSG_PONG        = 0x03,   // RP -> ESP
    MSG_ACK         = 0x04,   // WireAck
    MSG_NAK         = 0x05,   // WireAck (code = LinkErr)

    // RP -> ESP folyamok (kéretlen)
    MSG_FAST        = 0x10,   // WireFast, ~30-50 Hz
    MSG_SLOW        = 0x11,   // WireSlow, ~5 Hz és változáskor
    MSG_EVENT       = 0x12,   // WireEvent
    MSG_TELEM       = 0x14,   // RP -> ESP: WireTelem (shared/telem.h), ~5 Hz
    MSG_VIRT        = 0x13,   // UI -> motor: [maszk lo][maszk hi][8 × int8 tengely %] a virtuális gombok (bit i = Virt i+1, 16 db) és tengelyek (-100..100), nyugta nélkül, 250 ms-onként ismételve

    // beállítások (ESP kér, RP válaszol; a SET csak RAM-ba, a COMMIT flash-be)
    MSG_CFG_GET     = 0x20,   // [section][index]
    MSG_CFG_DATA    = 0x21,   // [section][index][wire struct]
    MSG_CFG_SET     = 0x22,   // [section][index][wire struct]  -> ACK/NAK
    MSG_CFG_COMMIT  = 0x23,   // [flags]  bit0: mentés a profilba is

    // könyvtár: rádiók (input-profilok) és modelljeik az SD-n, lapozva
    MSG_PROF_LIST   = 0x30,   // ESP kér: WireLibReq; RP: ACK, majd MSG_PROF_ITEM sorozat (legfeljebb LINK_LIB_PAGE, vagy egy üres, ha nincs)
    MSG_PROF_ITEM   = 0x31,   // WireLibItem
    MSG_PROF_CMD    = 0x32,   // WireProfCmd -> ACK/NAK

    // parancsok
    MSG_CMD         = 0x40,   // WireCmd -> ACK/NAK

    // ELRS modul paraméterfa (az RP2040 járja be, az ESP csak megjeleníti)
    MSG_ELRS_PARAM  = 0x50,   // RP -> ESP: WireElrsParam (változáskor)
    MSG_ELRS_REQ    = 0x51,   // ESP -> RP: [op]  0 = újrabejárás, 1 = állapot
    MSG_ELRS_WRITE  = 0x52,   // ESP -> RP: WireElrsWrite

    // diagnosztika (CMD_DIAG_STREAM 1 után az RP ~5 Hz-en küldi; 0-ra leáll)
    MSG_DIAG        = 0x60,   // RP -> ESP: WireDiag

    // tunnel: az AnyTxCompanion szöveges protokollja vezeték nélkül (a panel Wi-Fi-je <-> RP), nyers bájtfolyam
    MSG_TUNNEL      = 0x70,   // ESP -> RP: kérés (ACK; NAK/ERR_BUSY, ha az RP puffere tele). RP -> ESP: kéretlen. payload = bájtok
};

enum LinkErr : uint8_t {
    ERR_NONE = 0, ERR_UNKNOWN = 1, ERR_RANGE = 2, ERR_BUSY = 3,
    ERR_NOT_FOUND = 4, ERR_SIZE = 5, ERR_FLASH = 6, ERR_STATE = 7
};

enum CfgSection : uint8_t {
    CS_GLOBAL  = 1,   // index 0            WireGlobal
    CS_EXPO    = 2,   // index 0..63        WireExpo (shared/model_def.h): a bemenetek sorai
    CS_CAL     = 3,   // index 0..15        WireCal (a rádióé)
    CS_SF      = 4,   // index 0..11        WireSF
    CS_TIMER   = 5,   // index 0..3         WireTimer
    CS_SOUND   = 6,   // index 0            WireSound
    CS_PROFILE = 7,   // index 0            WireProfileMeta
    CS_PANELIO = 8,   // index 0..14        WirePanelPin (0..6: a lap lábai, 7..10: ADS1115 A0..A3, 11..14: az RP2040-bővítő GP26..29; globális)
    CS_TALARM  = 9,   // index 0..3         WireTAlarm (shared/telem.h): telemetria-riasztások, profilonként
    CS_LOGIC   = 10,  // index 0..15        WireLogic (shared/logic.h): logikai kapcsolók, profilonként
    CS_MIXL    = 11,  // index 0..63        WireMixLine (shared/model_def.h): a modell keverősorai
    CS_OUTPUT  = 12,  // index 0..15        WireOutput: a modell kimenetei CH1..CH16
    CS_CONTROL = 13,  // index 0..23        WireControl: a rádió betanított vezérlői
    CS_INNAME  = 14,  // index 0..15        WireName: a bemenetek neve
    CS_CURVE   = 15,  // index 0..15        WireCurve: CV1..CV16
    CS_TRIMS   = 16,  // index 0            WireTrims: a modell trimjei T1..T8 és a lépés
    CS_TRIMBTN = 17,  // index 0            WireTrimBtns: a rádió trimgombjai
    CS_GVAR    = 18,  // index 0..8         WireGVar: GV1..GV9
};

enum LinkEvent : uint8_t {
    EV_PLAY_TRACK  = 1,   // arg16 = sáv/hang azonosító (az ESP SD-kártyáján)
    EV_SET_VOLUME  = 2,   // arg16 = 0..30 (a régi DFPlayer-skála megtartva)
    EV_TOAST       = 3,   // arg16 = LinkToast
    EV_PROFILE     = 4,   // aktív profil váltott (részletek a SLOW-ban)
    EV_DEVICE      = 5,   // vezérlő csatlakozott / levált
    EV_MODULE      = 6,   // ELRS modul megtalálva / elveszett
    EV_REBOOTING   = 7,   // az RP 500 ms múlva újraindul
    EV_BEEP        = 8,   // arg16 = (LinkBeep << 8) | érték: a kijelző hanggenerátora csipog (src/audio/tone.h)
};

enum LinkToast : uint16_t {
    TOAST_SAVED = 1, TOAST_PROFILE_SAVED, TOAST_PROFILE_LOADED,
    TOAST_PROFILE_DELETED, TOAST_NO_PROFILE, TOAST_FLASH_ERROR
};

enum LinkCmd : uint8_t {
    CMD_REBOOT        = 1,
    CMD_REBOOT_SAFE   = 2,   // következő indítás USB host nélkül
    CMD_CAL_BYPASS    = 3,   // arg: 0/1 – nyers tengelyértékek a kalibráláshoz
    CMD_FS_CAPTURE    = 4,   // arg: 0..15 = egy csatorna, 0xFF = mind
    CMD_RESET_TIMERS  = 5,
    CMD_STREAM_RATE   = 6,   // arg: FAST Hz (5..100)
    CMD_FACTORY_RESET = 7,   // arg: 0xA5 megerősítés
    CMD_DIAG_STREAM   = 8,   // arg: 0/1 – MSG_DIAG folyam ki/be
    // 9: szabad (a régi Bluetooth-párosítás törlése)
};

// A mix-forrás és a Special Function trigger típusa (az RP SourceType-jával azonos számozás)
enum LinkSrc : uint8_t { SRC_NONE = 0, SRC_AXIS = 1, SRC_BUTTON = 2, SRC_CHANNEL = 3, SRC_VIRT = 4, SRC_VAXIS = 5, SRC_PAXIS = 6, SRC_PBTN = 7, SRC_LOGIC = 8 };   // SRC_PAXIS / SRC_PBTN: a panel JP1-ére kötött potméter / gomb (index = láb sorszáma)   // SRC_VAXIS: a kijelző virtuális tengelyei (VAxis1-8: csúszka / 6 állású kapcsoló)   // SRC_VIRT: a kijelző virtuális gombjai (Virt1-16)
#define LINK_MAX_VIRT   16
#define LINK_MAX_VAXIS  8
#define LINK_TRIM_VIRT0 0x40   // trim_up/trim_dn: 0x40..0x4F = Virt1..Virt16
#define LINK_TRIM_PANEL0 0x50  // trim_up/trim_dn: 0x50..0x64 = a panelre / a bővítőre kötött gombok
#define LINK_PANEL_PINS 7      // a JP1 szabad lábai: IO28, IO29, IO34 (digitális), IO49..52 (analóg is)
#include "board_pins.h"        // BOARD_PANEL_GPIO: a lap lábai a 7 helyen (src/hw/<lap>/board_pins.h)
static const int8_t LINK_PANEL_GPIO[LINK_PANEL_PINS] = BOARD_PANEL_GPIO;   // -1: ezen a lapon nincs
#define LINK_PANEL_ADS   4      // az I2C-re kötött ADS1115 négy bemenete (A0..A3), csak potméter
#define LINK_PANEL_IOX   4      // az RP2040 I/O-bővítő négy potmétere (GP26..GP29), csak potméter
#define LINK_PANEL_IOX0  (LINK_PANEL_PINS + LINK_PANEL_ADS)
#define LINK_PANEL_SLOTS (LINK_PANEL_IOX0 + LINK_PANEL_IOX)   // 0..6 lábak, 7..10 ADS A0..A3, 11..14 bővítő (= a SRC_PAXIS indexe)
#define LINK_PANEL_BTNS  (LINK_PANEL_PINS + 14)               // SRC_PBTN: 0..6 lábak, 7..20 a bővítő GP2..GP15 gombjai
static inline bool linkSlotIsAds(uint8_t s) { return s >= LINK_PANEL_PINS && s < LINK_PANEL_IOX0; }
static inline bool linkSlotIsIox(uint8_t s) { return s >= LINK_PANEL_IOX0 && s < LINK_PANEL_SLOTS; }
enum LinkPanelFunc : uint8_t { PF_OFF = 0, PF_BUTTON = 1, PF_AXIS = 2 };
enum LinkTarget : uint8_t { TGT_LOW = 0, TGT_MID = 1, TGT_HIGH = 2 };
enum LinkBtnMode : uint8_t { BTN_MOMENTARY = 0, BTN_STICKY = 1 };
#define LINK_TRIM_BTN_NONE 0xFF
// Special Function típusok (az RP SFType számozásával azonos; a mentett értékek miatt sosem rendezhető át)
enum LinkSf : uint8_t { SF_NONE = 0, SF_OVERRIDE = 1, SF_PLAY_SOUND, SF_TIMER_SET, SF_TIMER_START, SF_TIMER_STOP, SF_TIMER_RESET, SF_VOLUME, SF_TIMER_RUN, SF_SAY_VALUE, SF_ADJUST_GV };   // SF_ADJUST_GV: override_ch = GV, timer_idx = mód (0 érték, 1 forrás, 2 léptetés), sound_track = érték (int16), vol_min / vol_max = forrás   // SF_SAY_VALUE: override_ch = TS_* szenzor, timer_set_s = ismétlés (s, 0 = egyszer)
// EV_BEEP fajtái (a csipogás mintáját a kijelző oldala állítja elő; a beállítások ott szűrnek)
enum LinkBeep : uint8_t { BEEP_TRIM = 1, BEEP_TRIM_CENTER = 2, BEEP_TRIM_LIMIT = 3, BEEP_COUNTDOWN = 4, BEEP_ALERT = 5, BEEP_TEST = 6 };

enum LinkFlags : uint8_t {
    LF_CONNECTED = 1 << 0,   // van bemeneti eszköz
    LF_FAILSAFE  = 1 << 1,
    LF_TX_CUT    = 1 << 2,
    LF_THR_WARN  = 1 << 3,
    LF_MODULE    = 1 << 4,   // ELRS modul válaszol
    LF_LINK_OK   = 1 << 5,   // érvényes LINK_STATISTICS
    LF_SAFE_MODE = 1 << 6,
    LF_DIRTY     = 1 << 7,   // nem mentett módosítás van
};

// ─── Vezetékformátum (packed, little-endian) ─────────────────────────────────
#include "telem.h"
#include "logic.h"
#include "mixes.h"
#include "model_def.h"

#pragma pack(push, 1)

struct WireHello {
    uint8_t  proto;            // ANYTX_LINK_VERSION
    uint8_t  role;             // 0 = RP2040, 1 = panel
    uint16_t fw;               // firmware verzió (pl. 0x0100)
    uint16_t cfg_version;      // CONFIG_VERSION az RP-n, panelen 0
    uint32_t caps;             // jövőbeli képességbitek
    uint32_t boot_id;          // az RP minden indításkor új (véletlen) értéket választ:
                               // erről tudja a panel, hogy az RP újraindult és újra kell
                               // szinkronizálni. A panel HELLO-ra SOHA nem válaszol HELLO-val.
};

struct WireAck {
    uint8_t  of_type;          // melyik kérésre válaszol
    uint8_t  of_seq;
    uint8_t  code;             // LinkErr
};

struct WireFast {              // 187 bájt
    uint16_t ch[LINK_NUM_CHANNELS];     // CRSF egység 172..1811, override-ok után
    int16_t  axes[LINK_MAX_AXES];       // normalizált bemenet, -32768..32767
    uint32_t buttons;
    uint8_t  num_axes;
    uint8_t  num_buttons;
    // panel I/O (a beállító-képernyőhöz akkor is, ha a profil nem használja)
    int16_t  pio_raw[LINK_PANEL_SLOTS]; // ADC 0..4095 (ADS: 0..32767) vagy a láb szintje (0/1)
    int16_t  pio_val[LINK_PANEL_SLOTS]; // feldolgozott (kalibrált) érték, -32768..32767
    uint32_t pio_btn;                   // bit i = a panelgomb lenyomva (pergésmentesítve)
    uint8_t  pio_on;                    // az aktív profil használja-e
    uint8_t  ads_addr;                  // ADS1115: 0 = nincs használva, 1 = nem található, 0x48..0x4B = megvan ezen a címen
    uint8_t  iox;                       // RP2040-bővítő: 0 = az UART-ot a bemeneti mód használja, 1 = nem található, 2 = él
    uint16_t ls_state;                  // bit i = L(i+1) logikai kapcsoló be
    int16_t  inp[16];                   // a bemenetek értéke a trimmel (-1024..1024)
    uint8_t  iline[16];                 // bemenetenként az aktív sor sorszáma (0xFF: nincs)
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
    uint16_t    override_mask;               // bit i = i. csatornát override tartja
    uint16_t    radio, model;                // az aktív rádió és modell azonosítója (0 = nincs mentve)
    char        radio_name[LINK_PROFILE_NAME];
    char        prof_name[LINK_PROFILE_NAME];   // a modell neve
    WireLink    link;
    WireTimerRT timers[LINK_MAX_TIMERS];
    uint8_t     model_id;
    uint8_t     elrs_count;                  // bejárt ELRS mezők száma
    uint8_t     elrs_total;                  // várt összes (0 = nincs bejárás)
    uint8_t     usb_run;                     // UsbPort: a USB-port tényleges szerepe ebben a futásban
    char        model_img[LINK_IMG_NAME];    // a betöltött modell képe ("": nincs)
};

struct WireEvent { uint8_t ev; uint16_t arg; };

// ── Beállítások ──
struct WireCal { int16_t min, center, max; uint8_t deadband; };

struct WireSF {                              // 16 bájt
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

struct WireGlobal {                          // 23 bájt
    uint8_t  mode, out_mode;
    uint8_t  crsf_invert, crsf_half_duplex, crsf_single_pin, crsf_auto_pol;
    uint8_t  hid_port, force_raw_hid, stall_recovery;
    uint8_t  ppm_channels;  uint16_t ppm_frame_us, ppm_pulse_us;  uint8_t ppm_invert;
    uint8_t  thr_check, thr_ch;
    uint8_t  loss_action;   uint16_t loss_grace_ms;
    uint8_t  inact_enabled, inact_minutes;
    uint8_t  usb_port;                       // UsbPort: 0 = USB-vezérlő (host), 1 = PC; újraindítás után él
};

struct WireSoundTrig { uint8_t type, index; int16_t threshold; uint8_t rising; uint16_t track; };

struct WireSound {                           // 70 bájt
    uint8_t  enabled, volume;
    uint16_t event_track[LINK_SOUND_EVENTS];
    WireSoundTrig triggers[LINK_MAX_TRIGGERS];
};

struct WireProfileMeta { uint8_t model_id; uint16_t trim_sound_off; uint8_t panel_io; uint8_t out_sel; };   // out_sel: a profil kimenete (0 = készülék-alap, 1 CRSF, 2 PPM, 3 USB joystick)   // panel_io: a profil használja a panel lábait

// A panel egy JP1-lábának funkciója (CS_PANELIO, index = láb sorszáma)
struct WirePanelPin { uint8_t func, invert; int16_t min, center, max; uint8_t deadband; };

// ── Könyvtár ──
#define LINK_LIB_PAGE 8                       // egy kérésre legfeljebb ennyi tétel
enum LibKind : uint8_t { LIB_RADIOS = 0, LIB_MODELS = 1 };
struct WireLibReq  { uint8_t kind; uint16_t radio; uint16_t offset; };   // radio: LIB_MODELS-nél, melyik rádió modelljei
struct WireLibItem {
    uint8_t  kind;
    uint16_t radio;                           // LIB_MODELS: a rádió; LIB_RADIOS: a tétel azonosítója is
    uint16_t total, index;                    // index = offset + n; total = 0: nincs tétel (az id is 0)
    uint16_t id;                              // a rádió / modell azonosítója
    uint16_t vid, pid;                        // rádió: a kötött USB-eszköz (MANUAL_VID: nincs kötve)
    char     name[LINK_PROFILE_NAME];
    uint8_t  active;
    uint8_t  out_sel;                         // modell: a kimenete (0 = készülék-alap, 1 CRSF, 2 PPM, 3 USB joystick)
    char     image[LINK_IMG_NAME];            // modell: a képe ("": nincs)
};
enum ProfOp : uint8_t {
    LIB_LOAD_RADIO = 1, LIB_LOAD_MODEL, LIB_SAVE,
    LIB_NEW_RADIO,      // arg: 0 = a csatlakoztatott USB-eszközhöz kötve, 1 = beépített (saját gombok / potok), 2 = kézi (a mostani másolata)
    LIB_NEW_MODEL,      // arg: 0 = üres (alap), 1 = a mostani másolata
    LIB_DEL_RADIO, LIB_DEL_MODEL, LIB_REN_RADIO, LIB_REN_MODEL,
    LIB_BIND_RADIO,     // a csatlakoztatott USB-eszközhöz köti (bedugáskor ez töltődik be)
    LIB_SET_IMAGE,      // a modell képe: name = a fájlnév ("" = nincs kép)
};
struct WireProfCmd { uint8_t op; uint16_t radio, model; uint8_t arg; char name[LINK_IMG_NAME]; };   // name: név (legfeljebb 15) vagy képfájl

struct WireCmd { uint8_t cmd; int32_t arg; };

// ── Diagnosztika (az RP2040 UsbDiag + CRSF számlálóinak tükre, az Input Info képernyőhöz) ──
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

// ── ELRS paraméterfa (az RP LiveParam-jának tükre) ──
struct WireElrsParam {
    uint8_t  field_id, parent, type, hidden, decimals, cmd_status;
    int32_t  value, vmin, vmax, step;
    char     name[20];
    char     text[48];
};
struct WireElrsWrite { uint8_t field_id, kind; int32_t value; char str[48]; };  // kind: 0 érték, 1 string, 2 parancs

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

// ─── Kódolás ─────────────────────────────────────────────────────────────────
// out legalább len + ANYTX_LINK_OVERHEAD bájt. Visszaadja a keret hosszát.
static inline size_t linkEncode(uint8_t* out, uint8_t type, uint8_t seq,
                                const void* payload, uint8_t len) {
    out[0] = ANYTX_LINK_SOF; out[1] = type; out[2] = seq; out[3] = len;
    if (len) memcpy(out + 4, payload, len);
    uint16_t crc = linkCrc16(out + 1, (size_t)len + 3);
    out[4 + len] = (uint8_t)crc;
    out[5 + len] = (uint8_t)(crc >> 8);
    return (size_t)len + ANYTX_LINK_OVERHEAD;
}

// ─── Dekódolás ───────────────────────────────────────────────────────────────
struct LinkFrame {
    uint8_t type, seq, len;
    uint8_t payload[ANYTX_LINK_MAX_PAYLOAD];
};

class LinkParser {
public:
    // Egy bájt betáplálása. true = teljes, érvényes keret van a frame()-ben.
    // Több keret is lehet a pufferben; a következő push() meghozza a többit.
    bool push(uint8_t b) {
        _buf[_n++] = b;                  // _n sosem éri el a puffer méretét: lásd scan()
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
    uint16_t  _due = 0;                  // a lookahead() legközelebb ennyi bájtnál találhat valamit

    void drop(uint16_t k) {
        _due = 0;
        if (k >= _n) { _n = 0; return; }
        memmove(_buf, _buf + k, _n - k);
        _n -= k;
    }
    // Van-e a pufferben (a fej után) teljes, érvényes keret? Ha igen, a fejet eldobja.
    // Bájtonként hívódik, ezért megjegyzi, mikor érhet véget leghamarabb egy keret, és addig nem keres újra.
    bool lookahead() {
        if (_n < _due) return false;
        uint16_t due = (uint16_t)(_n + ANYTX_LINK_OVERHEAD);  // egy ezután érkező SOF kerete leghamarabb
        for (uint16_t k = 1; k < _n; k++) {
            if (_buf[k] != ANYTX_LINK_SOF) continue;
            if (k + 4 > _n) { if (k + 4 < due) due = (uint16_t)(k + 4); continue; }      // a hossza még nem ismert
            uint16_t total = (uint16_t)_buf[k + 3] + ANYTX_LINK_OVERHEAD;
            if ((uint32_t)k + total > _n) { if (k + total < due) due = (uint16_t)(k + total); continue; }   // még nem teljes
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
                // a következő SOF-ig eldobunk mindent
                uint16_t k = 1;
                while (k < _n && _buf[k] != ANYTX_LINK_SOF) k++;
                drop(k);
                continue;
            }
            if (_n < 4) return false;
            uint16_t total = (uint16_t)_buf[3] + ANYTX_LINK_OVERHEAD;
            if (_n < total) {
                // A fejléc lehet hamis (pl. egy 0xA5 zajból, nagy LEN-nel). Ha egy
                // későbbi SOF-nál már teljes, érvényes keret áll, a hamis fejet
                // eldobjuk, így az ACK-ok nem késnek a következő folyamkeretig.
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
            drop(1);                      // hamis SOF: újraszinkronizálás
        }
        return false;
    }
};
