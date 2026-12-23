#pragma once
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <dirent.h>
#include <unistd.h>
#include "hal.h"

// ═══════════════════════════════════════════════════════════════════════════════
//  Fájlrendszer
//
//  Minden tartós adat a LittleFS-partíción van (ESP32-n a "spiffs" címkéjű partíció, a
//  hal_fs_root() alá csatolva; hoston egy közönséges mappa):
//      /settings.bin      globális beállítások
//      /p/VVVVPPPP        egy fájl USB-vezérlőnként / slotonként
//  A partíció a firmware-frissítést túléli (csak az alkalmazás-partíció íródik).
//  A hozzáférés sima POSIX stdio-val megy, így ugyanaz a kód fut a lapon és a hoston.
// ═══════════════════════════════════════════════════════════════════════════════

#define FS_SETTINGS   "/settings.bin"
#define FS_SETTINGS_T "/settings.tmp"
#define FS_PROFILE_DIR "/p"

// A motor köréből minden kártyaművelet a háttértaszkon fut, közben a vezérlés tovább megy (hal_fs_run). Egymásba ágyazható.
template <typename F> inline void fsRun(F fn) { hal_fs_run([](void* p) { (*(F*)p)(); }, &fn); }
// Amíg él, a várakozás alatt a motor az utolsó csatornaértékeket küldi, nem kever: a rádió és a modell cseréje közben a beállítás vegyes.
inline int& fsHoldCount() { static int n = 0; return n; }
struct FsHold { FsHold() { fsHoldCount()++; } ~FsHold() { fsHoldCount()--; } FsHold(const FsHold&) = delete; };

inline void fsPath(char* out, size_t n, const char* rel) { snprintf(out, n, "%s%s", hal_fs_root(), rel); }

// Mounts once and remembers the result. Safe to call from anywhere.
inline bool fsMount() {
    static bool tried = false;
    static bool ok    = false;
    if (!tried) {
        tried = true;
        ok = hal_fs_mount();
        if (ok) { char p[64]; fsPath(p, sizeof p, FS_PROFILE_DIR); mkdir(p, 0777); }
    }
    return ok;
}

// A fájl tartalmát olvassa be (legfeljebb max bájtot). -1: nincs ilyen fájl.
inline long fsReadFile(const char* rel, void* buf, size_t max) {
    char p[64]; fsPath(p, sizeof p, rel);
    long got = -1;
    fsRun([&] {
        FILE* f = fopen(p, "rb");
        if (!f) return;
        got = (long)fread(buf, 1, max, f);
        fclose(f);
    });
    return got;
}

// Ideiglenes fájlba ír, majd átnevezi: egy megszakadt írás nem hagy félkész fájlt.
inline bool fsWriteFile(const char* rel, const char* tmp_rel, const void* data, size_t n) {
    char p[64], t[64]; fsPath(p, sizeof p, rel); fsPath(t, sizeof t, tmp_rel);
    bool ok = false;
    fsRun([&] {
        FILE* f = fopen(t, "wb");
        if (!f) return;
        size_t w = fwrite(data, 1, n, f);
        ok = (fflush(f) == 0) && (w == n);
        fclose(f);
        if (!ok) { unlink(t); return; }
        unlink(p);
        ok = rename(t, p) == 0;
    });
    return ok;
}

// Helyben felülír egy darabot (a profil átnevezése így nem változtatja meg a fájl hosszát).
inline bool fsPatchFile(const char* rel, long offset, const void* data, size_t n) {
    char p[64]; fsPath(p, sizeof p, rel);
    bool ok = false;
    fsRun([&] {
        FILE* f = fopen(p, "r+b");
        if (!f) return;
        ok = fseek(f, offset, SEEK_SET) == 0 && fwrite(data, 1, n, f) == n;
        ok = (fflush(f) == 0) && ok;
        fclose(f);
    });
    return ok;
}
inline bool fsRemove(const char* rel) { char p[64]; fsPath(p, sizeof p, rel); bool ok = false; fsRun([&] { ok = unlink(p) == 0; }); return ok; }
inline bool fsExists(const char* rel) { char p[64]; fsPath(p, sizeof p, rel); bool ok = false; fsRun([&] { struct stat st; ok = stat(p, &st) == 0; }); return ok; }
inline void fsMkdir(const char* rel) { char p[96]; fsPath(p, sizeof p, rel); fsRun([&] { mkdir(p, 0777); }); }

// ─── Version-tolerant record I/O ─────────────────────────────────────────────
//
//  Records are read as "however many bytes the file actually holds, up to the
//  size this firmware expects". Fields missing from an older file simply keep
//  their compile-time defaults, and trailing bytes from a newer file are
//  ignored.
//
//  THE RULE THAT MAKES THIS WORK: only ever APPEND fields to the persisted
//  structs. Never reorder or remove one, and never change the type of an
//  existing field.

template <typename T>
inline bool fsLoadRecord(const char* path, T& out, uint32_t magic) {
    if (!fsMount()) return false;
    T tmp{};                                   // start from the defaults
    long got = fsReadFile(path, &tmp, sizeof(T));
    if (got < (long)sizeof(uint32_t) || tmp.magic != magic) return false;
    out = tmp;                                 // older file: rest stays default
    return true;
}

template <typename T>
inline bool fsSaveRecord(const char* path, const char* tmp_path, const T& in) {
    if (!fsMount()) return false;
    return fsWriteFile(path, tmp_path, &in, sizeof(T));
}
