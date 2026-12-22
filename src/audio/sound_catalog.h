#pragma once
// A katalógus felépítése az EdgeTX hangcsomagból (a lap SD-kártyáján /SOUNDS/<nyelv>/SYSTEM és
// /SOUNDS/<nyelv>). Hordozható: a fájllistákat a hívó adja (ESP: readdir, host: a teszt), így a
// hozzárendelés a gépen ellenőrizhető a valódi csomag fájlneveivel.
//
//   - a csomag minden ismert fájlja a beépített táblázat szerinti sávszámot kapja (edgetx_en.h);
//   - a nyelvi mappában lévő saját .wav/.mp3 fájlok (amelyek nincsenek a csomagban) 2000..2999
//     közötti, a fájlnévből számolt, újraindítás után is ugyanolyan számot kapnak.
#include "sound_index.h"
#include "edgetx_en.h"
#include <stdlib.h>
#include <strings.h>

namespace sound_catalog {

inline bool listed(const char* name, const char* const* list, int n) {
    for (int i = 0; i < n; i++) if (SoundIndex::ieq(list[i], name)) return true;
    return false;
}
inline uint32_t fnv(const char* s) {
    uint32_t h = 2166136261u;
    for (; *s; s++) { h ^= (uint8_t)tolower((unsigned char)*s); h *= 16777619u; }
    return h;
}

// sys: a SYSTEM mappa fájljai, root: a nyelvi mappa fájljai (csak nevek, útvonal nélkül)
// Visszaadja: hány csomag-fájlt talált.
inline int buildEdgeTx(SoundIndex& idx, const char* const* sys, int nsys, const char* const* root, int nroot) {
    idx.clear(); idx.edgetx = true;
    int found = 0;
    for (int i = 0; i < EDGETX_EN_COUNT; i++) {
        const EtxSound& e = EDGETX_EN[i];
        const bool inSys = !strncmp(e.file, "SYSTEM/", 7);
        const char* base = inSys ? e.file + 7 : e.file;
        if (inSys ? listed(base, sys, nsys) : listed(base, root, nroot)) { if (idx.addEntry(e.id, e.file, e.text)) found++; }
    }
    // saját fájlok: névsorban, hogy ütközéskor is mindig ugyanaz kapja ugyanazt a számot
    const char* own[SoundIndex::MAX]; int no = 0;
    for (int i = 0; i < nroot && no < SoundIndex::MAX; i++) {
        if (!SoundIndex::supported(root[i]) || strlen(root[i]) >= SoundIndex::NAME) continue;
        bool known = false;
        for (int k = 0; k < EDGETX_EN_COUNT && !known; k++) if (strncmp(EDGETX_EN[k].file, "SYSTEM/", 7) && SoundIndex::ieq(EDGETX_EN[k].file, root[i])) known = true;
        if (!known) own[no++] = root[i];
    }
    for (int i = 1; i < no; i++) for (int j = i; j > 0 && strcasecmp(own[j - 1], own[j]) > 0; j--) { const char* t = own[j]; own[j] = own[j - 1]; own[j - 1] = t; }
    for (int i = 0; i < no; i++) {
        uint32_t h = fnv(own[i]) % 1000u;
        for (int probe = 0; probe < 1000; probe++) {
            uint16_t id = (uint16_t)(2000 + (h + probe) % 1000u);
            if (!idx.has(id)) { idx.addEntry(id, own[i], nullptr); break; }
        }
    }
    return found;
}

} // namespace sound_catalog
