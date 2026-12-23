#pragma once
#include <stdint.h>

// ═══════════════════════════════════════════════════════════════════════════════
//  Sound output
//
//  Instead of the old DFPlayerVoice, the Engine "plays" sounds through this interface.
//  The sound is now played by the panel (ESP32-S3) from the SD card: LinkServer implements
//  this interface and sends EV_PLAY_TRACK / EV_SET_VOLUME events to the panel.
//  The track numbering is the same as with the DFPlayer (track 114 is 0114_hello.*).
// ═══════════════════════════════════════════════════════════════════════════════
struct VoiceSink {
    virtual void play(uint16_t track) = 0;     // 0 = not assigned, does nothing
    virtual void setVolume(uint8_t v) = 0;     // 0..30, the old DFPlayer scale
    virtual void setEnabled(bool en) = 0;
    virtual void beep(uint8_t kind, uint8_t param) { (void)kind; (void)param; }   // LinkBeep; the display's tone generator sounds
    virtual ~VoiceSink() {}
};
