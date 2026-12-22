#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  Model: az RP2040 állapotának és beállításainak tükre a panelen.
//  Arduino-független, hoston tesztelhető. A UI innen olvas; írni a LinkClient-en át.
// ═══════════════════════════════════════════════════════════════════════════════
#include "anytx_link.h"

#define MODEL_MAX_PROFILES 16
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
    WireChannel     ch[LINK_NUM_CHANNELS] = {};
    WirePanelPin    pio[LINK_PANEL_SLOTS] = {};
    WireMixLine     mixl[MIXL_MAX] = {};             // szabad keverősorok (profilonként)
    WireLogic       ls[LS_MAX] = {};                 // logikai kapcsolók (profilonként); az állapotuk: fast.ls_state
    WireTAlarm      talarm[TELEM_MAX_ALARMS] = {};   // telemetria-riasztások (profilonként)      // a panel JP1-lábai (0..6) és az ADS1115 A0..A3 (7..10) funkciója (globális)
    bool ok_global = false, ok_sound = false, ok_prof = false;
    uint8_t  ok_tm = 0;
    uint16_t ok_sf = 0, ok_cal = 0, ok_ch = 0;
    uint16_t ok_pio = 0;
    uint8_t  ok_talarm = 0;
    uint16_t ok_ls = 0, ok_mixl = 0;
    uint32_t rev = 0;                // minden cache-változáskor nő: a UI ebből tudja, mikor frissítsen

    // ── profilok / ELRS ──
    WireProfItem  prof_list[MODEL_MAX_PROFILES] = {};
    uint8_t       prof_count = 0;
    WireDiag      diag = {};
    bool          have_diag = false;
    WireElrsParam elrs[MODEL_MAX_ELRS] = {};
    bool          elrs_valid[MODEL_MAX_ELRS] = {};

    // ── segédek ──
    bool flag(uint8_t f) const { return have_slow && (slow.flags & f); }
    int  chPercent(uint8_t i) const {               // -100..+100, a kimenetről
        if (i >= LINK_NUM_CHANNELS) return 0;
        int d = ((int)fast.ch[i] - 992) * 100, v = (d + (d >= 0 ? 409 : -409)) / 819;   // kerekítve (a 6 állású kapcsoló +20%-a ne +19 legyen)
        return v < -100 ? -100 : (v > 100 ? 100 : v);
    }
};
