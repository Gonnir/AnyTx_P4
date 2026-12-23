#pragma once
// The sound catalogue: track number (id) -> file (relative to the sound folder) + optional description.
//
// Knows two SD layouts (see sound_catalog.h):
//  - EdgeTX sound pack: /SOUNDS/en/SYSTEM/... and /SOUNDS/en/...; the track numbers come from the built-in
//    table (edgetx_en.h), the description is the text of the pack ("telemetry lost").
//  - old, numbered files in the /sounds folder (or the root): the number at the start of the file name is the
//    id of the track, so "0114_hello.wav", "114.wav" and "00114-anything.mp3" are all track 114.
#include <stdint.h>
#include <string.h>
#include <ctype.h>

class SoundIndex {
public:
    enum { MAX = 800, NAME = 32 };
    void clear() { _n = 0; }
    // Old layout: true if the file was added (starts with a number and has a supported extension)
    bool add(const char* filename) {
        const char* p = filename; uint32_t id = 0; int digits = 0;
        while (isdigit((unsigned char)*p) && digits < 5) { id = id * 10 + (uint32_t)(*p - '0'); p++; digits++; }
        if (!digits || id > 65535 || id == 0) return false;
        if (*p && *p != '.' && *p != '_' && *p != '-' && *p != ' ') return false;   // "12abc.wav" is not a track
        if (!supported(filename)) return false;
        return addEntry((uint16_t)id, filename, nullptr);
    }
    // Direct entry (EdgeTX): the first one wins (deterministic), the name is relative to the sound folder
    bool addEntry(uint16_t id, const char* name, const char* text) {
        if (_n >= MAX || !id || strlen(name) >= NAME || has(id)) return false;
        _id[_n] = id; strcpy(_name[_n], name); _text[_n] = text; _n++;
        return true;
    }
    static bool supported(const char* filename) {
        const char* dot = strrchr(filename, '.');
        return dot && (ieq(dot, ".wav") || ieq(dot, ".mp3"));
    }
    static bool isMp3(const char* filename) { const char* dot = strrchr(filename, '.'); return dot && ieq(dot, ".mp3"); }
    bool has(uint16_t id) const { for (int i = 0; i < _n; i++) if (_id[i] == id) return true; return false; }
    const char* find(uint16_t id) const { for (int i = 0; i < _n; i++) if (_id[i] == id) return _name[i]; return nullptr; }
    const char* text(uint16_t id) const { for (int i = 0; i < _n; i++) if (_id[i] == id) return _text[i]; return nullptr; }
    int count() const { return _n; }
    uint16_t idAt(int i) const { return _id[i]; }
    const char* nameAt(int i) const { return _name[i]; }
    const char* textAt(int i) const { return _text[i]; }      // nullptr: no description (shown from the file name)
    // whether it was built from an EdgeTX pack (the sound folder and the label follow this)
    bool edgetx = false;
    static bool ieq(const char* a, const char* b) { while (*a && *b) { if (tolower((unsigned char)*a++) != tolower((unsigned char)*b++)) return false; } return !*a && !*b; }
private:
    uint16_t _id[MAX]; char _name[MAX][NAME]; const char* _text[MAX]; int _n = 0;
};
