#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  A kezdőképernyő-elrendezés fájljai a companion (webes szerkesztő) mentéséhez / visszaállításához.
//  Ugyanazok a fájlok, amelyeket a panel felülete (app/home_store.h) használ:
//    <gyökér>/home.bin              alapelrendezés
//    <gyökér>/home/VVVVPPPP.bin     a profil saját elrendezése (ha van)
//  Íráskor / törléskor a home_file_rev() számláló nő: a panel ebből tudja, hogy újra kell töltenie.
// ═══════════════════════════════════════════════════════════════════════════════
#include <stdio.h>
#include <sys/stat.h>
#include "storage.h"
#include "../app/home_layout.h"

struct HomeFiles {
    static void rel(char* b, size_t n, bool def, uint16_t vid, uint16_t pid) {
        if (def) snprintf(b, n, "/home.bin"); else snprintf(b, n, "/home/%04X%04X.bin", vid, pid);
    }
    // A fájl nyers tartalma (legfeljebb max bájt); -1: nincs ilyen fájl.
    static long read(bool def, uint16_t vid, uint16_t pid, uint8_t* buf, size_t max) {
        char r[32]; rel(r, sizeof r, def, vid, pid); return fsReadFile(r, buf, max);
    }
    // Ellenőrzi (és a mai alakra hozza: régi v1/v2 fájl is jó), majd atomikusan kiírja.
    static bool write(bool def, uint16_t vid, uint16_t pid, const uint8_t* b, size_t n) {
        HomeLayout l;
        if (!home_from_bytes(b, n, l)) return false;
        char d[64]; fsPath(d, sizeof d, "/home"); mkdir(d, 0775);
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
