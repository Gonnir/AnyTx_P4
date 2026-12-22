// SD-kártya: a csatolás a lapé (hw/<lap>/board.cpp), a hangfájlok keresése közös.
// Csatolási pont: /sdcard (a motor beállításai /sdcard/anytx alatt, a hangok /sdcard/SOUNDS/en (EdgeTX) vagy /sdcard/sounds alatt).
#include "log.h"
#include <Arduino.h>
#include <FS.h>
#include "board.h"
#include "sdcard.h"
#include "../audio/sound_catalog.h"
#include <dirent.h>
#include <sys/stat.h>
#include <string>
#include <vector>

static bool g_ok = false;

bool sd_begin() {
    g_ok = board_sd_mount();
    if (g_ok) Log.printf("SD: %llu MB card\n", (unsigned long long)(board_sd_bytes() / (1024 * 1024)));
    return g_ok;
}
bool sd_present() { return g_ok; }

// Egy mappa fájlneveinek listája (POSIX readdir a csatolási ponton: gyors, nem nyitja meg a fájlokat)
static int list_dir(const char* path, std::vector<std::string>& out) {
    out.clear();
    std::string full = std::string("/sdcard") + path;
    DIR* d = opendir(full.c_str()); if (!d) return -1;
    while (struct dirent* e = readdir(d)) {
        if (e->d_type == DT_DIR || e->d_name[0] == '.') continue;
        out.emplace_back(e->d_name);
    }
    closedir(d);
    return (int)out.size();
}
static bool is_dir(const char* path) { std::string full = std::string("/sdcard") + path; struct stat st; return !stat(full.c_str(), &st) && S_ISDIR(st.st_mode); }

// A hangok helye:
//  1. EdgeTX hangcsomag: /SOUNDS/en/SYSTEM (ha van "en", különben az első nyelv, amelyben van SYSTEM mappa)
//  2. régi elrendezés: számozott fájlok a /sounds mappában, vagy a gyökérben
void sd_scan(SoundIndex& idx, char* dirOut, size_t dirLen) {
    idx.clear(); idx.edgetx = false;
    char lang[48] = "";
    if (is_dir("/SOUNDS/en/SYSTEM")) snprintf(lang, sizeof lang, "/SOUNDS/en");
    else if (DIR* d = opendir("/sdcard/SOUNDS")) {
        while (struct dirent* e = readdir(d)) {
            if (e->d_type != DT_DIR || e->d_name[0] == '.') continue;
            char t[64]; snprintf(t, sizeof t, "/SOUNDS/%s/SYSTEM", e->d_name);
            if (is_dir(t)) { snprintf(lang, sizeof lang, "/SOUNDS/%s", e->d_name); break; }
        }
        closedir(d);
    }
    if (lang[0]) {
        std::vector<std::string> sys, root;
        char sp[64]; snprintf(sp, sizeof sp, "%s/SYSTEM", lang);
        uint32_t t0 = millis();
        list_dir(sp, sys); list_dir(lang, root);
        std::vector<const char*> a, b;
        for (auto& x : sys) a.push_back(x.c_str());
        for (auto& x : root) b.push_back(x.c_str());
        int n = sound_catalog::buildEdgeTx(idx, a.data(), (int)a.size(), b.data(), (int)b.size());
        snprintf(dirOut, dirLen, "%s", lang);
        Log.printf("SD: EdgeTX voice pack %s: %d of %d known sounds, %d own files (%lu ms)\n", lang, n, EDGETX_EN_COUNT,
                      idx.count() - n, (unsigned long)(millis() - t0));
        if (strcmp(lang, "/SOUNDS/en")) Log.println("SD: note - only the English pack's file names are mapped; other languages work where the file names match");
        return;
    }
    const char* dir = board_sd_fs().exists("/sounds") ? "/sounds" : "/";
    snprintf(dirOut, dirLen, "%s", dir);
    File root = board_sd_fs().open(dir);
    if (!root || !root.isDirectory()) return;
    for (File f = root.openNextFile(); f; f = root.openNextFile()) {
        if (!f.isDirectory()) idx.add(f.name());   // f.name() csak a fájlnév, útvonal nélkül
        f.close();
    }
    root.close();
}
