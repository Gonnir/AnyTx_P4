#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  Model: a mirror of the RP2040's state and settings on the panel.
//  Arduino-independent, testable on the host. The UI reads from here; it writes through LinkClient.
// ═══════════════════════════════════════════════════════════════════════════════
#include "anytx_link.h"
#include <stdio.h>

#define MODEL_MAX_ELRS     48

struct Model {
    // ── live state ──
    WireFast fast = {};
    WireSlow slow = {};
    bool     have_fast = false, have_slow = false;
    WireTelem telem = {};                // telemetry (MSG_TELEM, ~5 Hz)
    bool     have_telem = false;

    // ── connection ──
    uint32_t last_rx_ms   = 0;
    bool     linked       = false;   // a frame arrived from the RP within 2 s
    bool     hello_seen   = false;
    bool     proto_mismatch = false;
    bool     synced       = false;   // the complete set of settings is loaded
    uint16_t rp_fw = 0, rp_cfg_version = 0;
    uint32_t err_count    = 0;       // lost / rejected requests

    // ── settings cache ──
    WireGlobal      global = {};
    WireSound       sound  = {};
    WireProfileMeta prof   = {};
    WireTimer       tm[LINK_MAX_TIMERS]   = {};
    WireSF          sf[LINK_MAX_SF]       = {};
    WireCal         cal[LINK_MAX_AXES]    = {};
    WirePanelPin    pio[LINK_PANEL_SLOTS] = {};      // function of the panel's JP1 pins (0..6), the ADS1115 A0..A3 (7..10) and the expander's potentiometers (11..14) (global)
    // the model (EdgeTX structure, shared/model_def.h)
    WireName        in_name[NUM_INPUTS] = {};        // the names of the inputs
    WireExpo        expo[EXPO_MAX] = {};             // the lines of the inputs
    WireMixLine     mixl[MIXL_MAX] = {};             // the mix lines
    WireOutput      out[NUM_OUTPUTS] = {};           // the outputs
    WireCurve       curve[CURVE_MAX] = {};           // CV1..CV16
    WireTrims       trims = {};                      // T1..T8
    WireGVar        gv[GVAR_MAX] = {};               // GV1..GV9
    WireLogic       ls[LS_MAX] = {};                 // logic switches; their state: fast.ls_state
    WireTAlarm      talarm[TELEM_MAX_ALARMS] = {};   // telemetry alarms
    // the radio (input profile)
    WireControl     ctl[CTL_MAX] = {};               // names of the taught controls
    WireTrimBtns    tbtn = {};                       // the buttons of the trims
    uint16_t        sync_left = 0;                   // requests left in the synchronisation (for the UI's progress display)
    uint32_t rev = 0;                // increases on every cache change: this tells the UI when to refresh

    // ── library (paged): [LIB_RADIOS] the radios, [LIB_MODELS] the models of radio lib_radio ──
    WireLibItem   lib[2][LINK_LIB_PAGE] = {};
    uint8_t       lib_n[2] = {};                 // items received on the page
    uint16_t      lib_total[2] = {}, lib_off[2] = {};
    uint16_t      lib_radio = 0;
    bool          lib_have[2] = {};              // whether the requested page has arrived (an empty page too)
    WireDiag      diag = {};
    bool          have_diag = false;
    WireElrsParam elrs[MODEL_MAX_ELRS] = {};
    bool          elrs_valid[MODEL_MAX_ELRS] = {};

    // ── helpers ──
    // Name of the input ("Ail"), or "I3" if it has none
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
    int  chPercent(uint8_t i) const {               // -100..+100, from the output
        if (i >= LINK_NUM_CHANNELS) return 0;
        int d = ((int)fast.ch[i] - 992) * 100, v = (d + (d >= 0 ? 409 : -409)) / 819;   // rounded (the 6-position switch's +20% should not become +19)
        return v < -100 ? -100 : (v > 100 ? 100 : v);
    }
};
