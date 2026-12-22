#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  Model: az RP2040 állapotának és beállításainak tükre a panelen.
//  Arduino-független, hoston tesztelhető. A UI innen olvas; írni a LinkClient-en át.
// ═══════════════════════════════════════════════════════════════════════════════
#include "anytx_link.h"
#include <stdio.h>

#define MODEL_MAX_ELRS     48

struct Model {
    // ── élő állapot ──
    WireFast fast = {};
    WireSlow slow = {};
    bool     have_fast = false, have_slow = false;
    WireTelem telem = {};                // telemetria (MSG_TELEM, ~5 Hz)
    bool     have_telem = false;

    // ── kapcsolat ──
    uint32_t last_rx_ms   = 0;
    bool     linked       = false;   // 2 s-on belül érkezett keret az RP-től
    bool     hello_seen   = false;
    bool     proto_mismatch = false;
    bool     synced       = false;   // a teljes beállításkészlet betöltve
    uint16_t rp_fw = 0, rp_cfg_version = 0;
    uint32_t err_count    = 0;       // elveszett / elutasított kérések

    // ── beállítás-cache ──
    WireGlobal      global = {};
    WireSound       sound  = {};
    WireProfileMeta prof   = {};
    WireTimer       tm[LINK_MAX_TIMERS]   = {};
    WireSF          sf[LINK_MAX_SF]       = {};
    WireCal         cal[LINK_MAX_AXES]    = {};
    WirePanelPin    pio[LINK_PANEL_SLOTS] = {};      // a panel JP1-lábai (0..6) és az ADS1115 A0..A3 (7..10) és a bővítő potméterei (11..14) funkciója (globális)
    // a modell (EdgeTX-szerkezet, shared/model_def.h)
    WireName        in_name[NUM_INPUTS] = {};        // a bemenetek neve
    WireExpo        expo[EXPO_MAX] = {};             // a bemenetek sorai
    WireMixLine     mixl[MIXL_MAX] = {};             // a keverősorok
    WireOutput      out[NUM_OUTPUTS] = {};           // a kimenetek
    WireCurve       curve[CURVE_MAX] = {};           // CV1..CV16
    WireTrims       trims = {};                      // T1..T8
    WireGVar        gv[GVAR_MAX] = {};               // GV1..GV9
    WireLogic       ls[LS_MAX] = {};                 // logikai kapcsolók; az állapotuk: fast.ls_state
    WireTAlarm      talarm[TELEM_MAX_ALARMS] = {};   // telemetria-riasztások
    // a rádió (input-profil)
    WireControl     ctl[CTL_MAX] = {};               // a betanított vezérlők neve
    WireTrimBtns    tbtn = {};                       // a trimek gombjai
    uint16_t        sync_left = 0;                   // a szinkronból hátralévő kérések (a UI folyamatjelzéséhez)
    uint32_t rev = 0;                // minden cache-változáskor nő: a UI ebből tudja, mikor frissítsen

    // ── könyvtár (lapozva): [LIB_RADIOS] a rádiók, [LIB_MODELS] a lib_radio rádió modelljei ──
    WireLibItem   lib[2][LINK_LIB_PAGE] = {};
    uint8_t       lib_n[2] = {};                 // a lapon érkezett tételek
    uint16_t      lib_total[2] = {}, lib_off[2] = {};
    uint16_t      lib_radio = 0;
    bool          lib_have[2] = {};              // megjött-e a kért lap (az üres lap is)
    WireDiag      diag = {};
    bool          have_diag = false;
    WireElrsParam elrs[MODEL_MAX_ELRS] = {};
    bool          elrs_valid[MODEL_MAX_ELRS] = {};

    // ── segédek ──
    // A bemenet neve ("Ail"), vagy "I3", ha nincs
    const char* inputName(uint8_t i, char* b, int n) const {
        if (i >= NUM_INPUTS) { b[0] = 0; return b; }
        io_name(in_name[i].name, IO_NAME, b, n);
        if (!b[0]) snprintf(b, n, "I%d", i + 1);
        return b;
    }
    const char* outputName(uint8_t i, char* b, int n) const {
        if (i >= NUM_OUTPUTS) { b[0] = 0; return b; }
        io_name(out[i].name, IO_NAME, b, n);
        if (!b[0]) snprintf(b, n, "CH%d", i + 1);
        return b;
    }
    bool flag(uint8_t f) const { return have_slow && (slow.flags & f); }
    int  chPercent(uint8_t i) const {               // -100..+100, a kimenetről
        if (i >= LINK_NUM_CHANNELS) return 0;
        int d = ((int)fast.ch[i] - 992) * 100, v = (d + (d >= 0 ? 409 : -409)) / 819;   // kerekítve (a 6 állású kapcsoló +20%-a ne +19 legyen)
        return v < -100 ? -100 : (v > 100 ? 100 : v);
    }
};
