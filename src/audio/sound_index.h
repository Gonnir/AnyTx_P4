#pragma once
// A hangkatalógus: sávszám (azonosító) -> fájl (a hangmappához képest) + opcionális leírás.
//
// Két SD-elrendezést ismer (lásd sound_catalog.h):
//  - EdgeTX hangcsomag: /SOUNDS/en/SYSTEM/... és /SOUNDS/en/...; a sávszámokat a beépített
//    táblázat adja (edgetx_en.h), a leírás a csomag szövege ("telemetry lost").
//  - régi, számozott fájlok a /sounds mappában (vagy a gyökérben): a fájlnév elején álló szám a
//    sáv azonosítója, így "0114_hello.wav", "114.wav" és "00114-anything.mp3" mind a 114-es sáv.
#include <stdint.h>
#include <string.h>
#include <ctype.h>

class SoundIndex {
public:
    enum { MAX = 800, NAME = 32 };
    void clear() { _n = 0; }
    // Régi elrendezés: true, ha a fájl bekerült (számmal kezdődik és támogatott kiterjesztésű)
    bool add(const char* filename) {
        const char* p = filename; uint32_t id = 0; int digits = 0;
        while (isdigit((unsigned char)*p) && digits < 5) { id = id * 10 + (uint32_t)(*p - '0'); p++; digits++; }
        if (!digits || id > 65535 || id == 0) return false;
        if (*p && *p != '.' && *p != '_' && *p != '-' && *p != ' ') return false;   // "12abc.wav" nem sáv
        if (!supported(filename)) return false;
        return addEntry((uint16_t)id, filename, nullptr);
    }
    // Közvetlen bejegyzés (EdgeTX): az első nyer (determinisztikus), a név a hangmappához képest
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
    const char* textAt(int i) const { return _text[i]; }      // nullptr: nincs leírás (a fájlnévből mutatjuk)
    // EdgeTX-csomagból épült-e (a hangmappa és a felirat ehhez igazodik)
    bool edgetx = false;
    static bool ieq(const char* a, const char* b) { while (*a && *b) { if (tolower((unsigned char)*a++) != tolower((unsigned char)*b++)) return false; } return !*a && !*b; }
private:
    uint16_t _id[MAX]; char _name[MAX][NAME]; const char* _text[MAX]; int _n = 0;
};
