#pragma once
#include <stdint.h>

// ═══════════════════════════════════════════════════════════════════════════════
//  Hangkimenet
//
//  A régi DFPlayerVoice helyett az Engine ezen az interfészen át "játszik le" hangot.
//  A hangot már a panel (ESP32-S3) játssza SD-kártyáról: a LinkServer valósítja meg
//  ezt az interfészt, és EV_PLAY_TRACK / EV_SET_VOLUME eseményt küld a panelnek.
//  A sávszámozás ugyanaz, mint a DFPlayernél volt (a 114. sáv a 0114_hello.*).
// ═══════════════════════════════════════════════════════════════════════════════
struct VoiceSink {
    virtual void play(uint16_t track) = 0;     // 0 = nincs hozzárendelve, nem csinál semmit
    virtual void setVolume(uint8_t v) = 0;     // 0..30, a régi DFPlayer-skála
    virtual void setEnabled(bool en) = 0;
    virtual void beep(uint8_t kind, uint8_t param) { (void)kind; (void)param; }   // LinkBeep; a kijelző hanggenerátora szól
    virtual ~VoiceSink() {}
};
