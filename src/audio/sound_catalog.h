#pragma once
// Building the catalogue from the EdgeTX sound pack (/SOUNDS/<language>/SYSTEM and
// /SOUNDS/<language> on the board's SD card). Portable: the caller supplies the file lists (ESP: readdir, host: the test), so the
// assignment can be checked on a PC with the file names of the real pack.
//
//   - every known file of the pack gets its track number from the built-in table (edgetx_en.h);
//   - own .wav/.mp3 files in the language folder (that are not in the pack) get a number between 2000 and 2999
//     computed from the file name, which stays the same after a restart.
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

// sys: files of the SYSTEM folder, root: files of the language folder (names only, without a path)
// Returns how many files of the pack it found.
inline int buildEdgeTx(SoundIndex& idx, const char* const* sys, int nsys, const char* const* root, int nroot) {
    idx.clear(); idx.edgetx = true;
    int found = 0;
    for (int i = 0; i < EDGETX_EN_COUNT; i++) {
        const EtxSound& e = EDGETX_EN[i];
        const bool inSys = !strncmp(e.file, "SYSTEM/", 7);
        const char* base = inSys ? e.file + 7 : e.file;
        if (inSys ? listed(base, sys, nsys) : listed(base, root, nroot)) { if (idx.addEntry(e.id, e.file, e.text)) found++; }
    }
    // own files: in name order, so that on a collision the same one always gets the same number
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
