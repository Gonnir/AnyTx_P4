#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  Files of the home screen layout for the companion's (web editor's) backup / restore.
//  The same files that the panel's UI (app/home_store.h) uses:
//    <root>/home.bin              default layout
//    <root>/home/VVVVPPPP.bin     the profile's own layout (if it has one)
//  On writing / deleting, the counter home_file_rev() increases: this tells the panel that it has to reload.
// ═══════════════════════════════════════════════════════════════════════════════
#include <stdio.h>
#include <sys/stat.h>
#include "storage.h"
#include "../app/home_layout.h"

struct HomeFiles {
    static void rel(char* b, size_t n, bool def, uint16_t vid, uint16_t pid) {
        if (def) snprintf(b, n, "/home.bin"); else snprintf(b, n, "/home/%04X%04X.bin", vid, pid);
    }
    // The raw contents of the file (at most max bytes); -1: no such file.
    static long read(bool def, uint16_t vid, uint16_t pid, uint8_t* buf, size_t max) {
        char r[32]; rel(r, sizeof r, def, vid, pid); return fsReadFile(r, buf, max);
    }
    // Checks it (and converts it to the current form: an old v1/v2 file is fine too), then writes it atomically.
    static bool write(bool def, uint16_t vid, uint16_t pid, const uint8_t* b, size_t n) {
        HomeLayout l;
        if (!home_from_bytes(b, n, l)) return false;
        fsMkdir("/home");
        char r[32]; rel(r, sizeof r, def, vid, pid);
        bool ok = fsWriteFile(r, "/home/tmp", &l, sizeof l);
        if (ok) home_file_rev()++;
        return ok;
    }
    static void remove(uint16_t vid, uint16_t pid) {
        char r[32]; rel(r, sizeof r, false, vid, pid);
        if (fsRemove(r)) home_file_rev()++;
    }
};
