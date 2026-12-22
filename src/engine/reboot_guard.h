#pragma once
#include <stdint.h>
#include "hal.h"

// ═══════════════════════════════════════════════════════════════════════════════
//  Újraindítás és safe mode
//
//  Az RP2040-en a watchdog scratch regiszterei, itt három RTC_NOINIT szó (hal_noinit_words()) őrzi az
//  állapotot: túléli a szoftveres, a watchdog- és a pánik-újraindítást, a tápelvételt nem.
//    w[0] = SAFE_MAGIC   -> a következő indítás USB host nélkül megy (egyszeri kérés, a kezelőfelületről)
//    w[1] = CRASH_TAG | n -> egymás utáni, NEM szándékos újraindítások (watchdog, pánik) száma
//    w[2] = INTENT_MAGIC -> a mostani újraindítás szándékos volt (nem számít összeomlásnak)
//  Három egymás utáni összeomlás után a rendszer magától safe mode-ban indul, így egy USB-eszköz, ami
//  újraindítási hurkot okoz, nem zárja ki a javítást. A számláló 10 s stabil futás után törlődik.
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

// Indításkor egyszer hívandó. Visszaadja, hogy ebben a munkamenetben safe mode legyen-e.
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

// 10 s stabil futás után: a számláló nullázódik.
inline void anytxBootStable() { hal_noinit_words()[1] = ANYTX_CRASH_TAG; }
