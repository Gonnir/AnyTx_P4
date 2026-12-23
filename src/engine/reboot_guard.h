#pragma once
#include <stdint.h>
#include "hal.h"

// ═══════════════════════════════════════════════════════════════════════════════
//  Restart and safe mode
//
//  On the RP2040 the watchdog's scratch registers, here three RTC_NOINIT words (hal_noinit_words()) keep the
//  state: it survives a software, watchdog and panic restart, but not a power cut.
//    w[0] = SAFE_MAGIC   -> the next start is without the USB host (one-time request, from the user interface)
//    w[1] = CRASH_TAG | n -> number of consecutive restarts that were NOT deliberate (watchdog, panic)
//    w[2] = INTENT_MAGIC -> this restart was deliberate (does not count as a crash)
//  After three consecutive crashes the system starts in safe mode by itself, so a USB device that causes
//  a restart loop does not lock out the repair. The counter is cleared after 10 s of stable running.
// ═══════════════════════════════════════════════════════════════════════════════
#define ANYTX_SAFE_MAGIC    0x5AFE0001u
#define ANYTX_INTENT_MAGIC  0x1E7E0001u
#define ANYTX_CRASH_TAG     0xC0DE0000u
#define ANYTX_CRASH_LIMIT   3

inline void anytxRebootDeliberate() {
    hal_noinit_words()[2] = ANYTX_INTENT_MAGIC;
    hal_reboot();
}
inline void anytxRebootSafe() {
    hal_noinit_words()[0] = ANYTX_SAFE_MAGIC;
    anytxRebootDeliberate();
}

// To be called once at start-up. Returns whether this session should be in safe mode.
inline bool anytxBootSafeDecision(uint8_t* crashes_out = nullptr) {
    uint32_t* w = hal_noinit_words();
    bool crashed  = hal_boot_info().crashed;
    bool intended = (w[2] == ANYTX_INTENT_MAGIC);
    w[2] = 0;

    bool safe = false;
    if (w[0] == ANYTX_SAFE_MAGIC) { safe = true; w[0] = 0; }

    uint32_t crashes = 0;
    if (crashed && !intended) {
        uint32_t s1 = w[1];
        crashes = ((s1 & 0xFFFF0000u) == ANYTX_CRASH_TAG) ? (s1 & 0xFFFFu) + 1 : 1;
    }
    w[1] = ANYTX_CRASH_TAG | (crashes & 0xFFFFu);
    if (crashes >= ANYTX_CRASH_LIMIT) safe = true;
    if (crashes_out) *crashes_out = (uint8_t)(crashes > 255 ? 255 : crashes);
    return safe;
}

// After 10 s of stable running: the counter is cleared.
inline void anytxBootStable() { hal_noinit_words()[1] = ANYTX_CRASH_TAG; }
