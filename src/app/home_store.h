#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  A kezdőképernyő-elrendezés tárolása profilonként (modellenként).
//
//    <gyökér>/home.bin                 alapelrendezés: ezt kapja minden profil, amelynek nincs sajátja
//    <gyökér>/home/RRRRMMMM.bin        a modell (RRRR rádió, MMMM modell azonosító) saját elrendezése
//
//  - A szerkesztőben tett változtatás (oldalak, widgetek, gombok, tengelyek beállítása) a betöltött profil
//    saját fájljába kerül: az első változtatáskor jön létre (addig az alapot használja).
//  - A csúszkák / kapcsolók állása csak oda mentődik, ahonnan az elrendezés jött (nem hoz létre saját fájlt).
//  - Profil nélkül minden az alapelrendezésbe megy.
//  - "Save as default": a mostani elrendezés lesz az alap; "Use default": a profil saját fájlja törlődik.
//  - Új profil mentésekor (Save as new) az új profil a mostani elrendezést kapja meg.
//  Írás: ideiglenes fájlba, majd átnevezés (áramszünetkor sem marad félbe írt fájl).
// ═══════════════════════════════════════════════════════════════════════════════
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "home_layout.h"

class HomeStore {
public:
    void begin(const char* root) {
        snprintf(_root, sizeof _root, "%s", root ? root : ".");
        char d[112]; snprintf(d, sizeof d, "%s/home", _root); mkdir(d, 0775);
        _key = 0; _haveKey = false; _own = false; _dirty = _dirtyLayout = false; _rev = home_file_rev().load();
        if (!readFile(defPath(_p, sizeof _p), _l)) _l = HomeLayout{};
    }

    HomeLayout& layout() { return _l; }
    bool  isProfile() const { return _haveKey; }
    bool  hasOwn() const { return _own; }
    uint32_t key() const { return _key; }

    // A betöltött profil (vid/pid; 0/0 = nincs). Változáskor a függő mentés a régi helyre megy, aztán betölt.
    // true: másik elrendezés lett betöltve (a felület épüljön újra).
    bool select(uint16_t vid, uint16_t pid, uint32_t now) {
        bool have = vid || pid; uint32_t k = ((uint32_t)vid << 16) | pid;
        if (have == _haveKey && (!have || k == _key)) return false;
        flush();
        _haveKey = have; _key = k; _rev = home_file_rev().load();       // a fájlt most olvassuk: a korábbi külső írás már benne van
        if (have && _inherit && now - _inheritAt < 5000) {                                   // "Save as new": az új profil a mostanit viszi tovább
            _inherit = false; _own = true; writeOwn(); return false;
        }
        _inherit = false;
        HomeLayout t;
        if (have && readFile(ownPath(_p, sizeof _p), t)) { _l = t; _own = true; return true; }
        _own = false;
        if (!readFile(defPath(_p, sizeof _p), t)) t = HomeLayout{};
        _l = t; return true;
    }

    // A fájlokat kívülről (webes visszaállítás) írták át: a mostani profil elrendezése újra a fájlból jön
    // (a még ki nem írt helyi változás elvész - a visszaállítás az erősebb). true: újra kell építeni a felületet.
    bool reloadIfChanged() {
        uint32_t r = home_file_rev().load();
        if (r == _rev) return false;
        _rev = r; _dirty = _dirtyLayout = false; _inherit = false;
        HomeLayout t;
        if (_haveKey && readFile(ownPath(_p, sizeof _p), t)) { _l = t; _own = true; return true; }
        _own = false;
        if (!readFile(defPath(_p, sizeof _p), t)) t = HomeLayout{};
        _l = t; return true;
    }

    // layoutEdit: a szerkesztőben változott valami (saját fájlt kap a profil); false: csak egy állás (csúszka, kapcsoló).
    void changed(bool layoutEdit, uint32_t now) { _dirty = true; _dirtyLayout |= layoutEdit; _changedAt = now; }
    void poll(uint32_t now) { if (_dirty && now - _changedAt >= 1000) flush(); }
    void flush() {
        if (!_dirty) return;
        if (_haveKey && (_own || _dirtyLayout)) { _own = true; writeOwn(); }
        else writeFile(defPath(_p, sizeof _p), _l);
        _dirty = _dirtyLayout = false;
    }

    void saveAsDefault() { flush(); writeFile(defPath(_p, sizeof _p), _l); }
    // A profil saját elrendezésének eldobása: az alap töltődik be. true: újra kell építeni a felületet.
    bool useDefault() {
        _dirty = _dirtyLayout = false;
        if (_haveKey) remove(ownPath(_p, sizeof _p));
        _own = false;
        HomeLayout t; if (!readFile(defPath(_p, sizeof _p), t)) t = HomeLayout{};
        _l = t; return true;
    }
    // Egy (akár nem betöltött) modell elrendezése: a saját fájlja, ha van, különben az alap (azt látná betöltéskor)
    bool readFor(uint16_t radio, uint16_t model, HomeLayout& out) const {
        char p[128]; snprintf(p, sizeof p, "%s/home/%04X%04X.bin", _root, radio, model);
        if (readFile(p, out)) return true;
        return readFile(defPath(p, sizeof p), out);
    }
    void inheritNext(uint32_t now) { flush(); _inherit = true; _inheritAt = now; }   // a következő (5 s-on belül betöltött, új) profil a mostanit kapja
    void forget(uint16_t vid, uint16_t pid) {                      // törölt profil: a saját elrendezése is menjen
        char p[128]; snprintf(p, sizeof p, "%s/home/%04X%04X.bin", _root, vid, pid); remove(p);
        if (_haveKey && _key == (((uint32_t)vid << 16) | pid)) _own = false;
    }

private:
    char* defPath(char* b, size_t n) const { snprintf(b, n, "%s/home.bin", _root); return b; }
    char* ownPath(char* b, size_t n) const { snprintf(b, n, "%s/home/%04X%04X.bin", _root, (unsigned)(_key >> 16), (unsigned)(_key & 0xFFFF)); return b; }
    void writeOwn() { char p[128]; writeFile(ownPath(p, sizeof p), _l); }
    static bool readFile(const char* path, HomeLayout& out) {
        FILE* f = fopen(path, "rb"); if (!f) return false;
        static uint8_t buf[sizeof(HomeLayout) + 64]; size_t n = fread(buf, 1, sizeof buf, f); fclose(f);
        return home_from_bytes(buf, n, out);
    }
    static void writeFile(const char* path, const HomeLayout& l) {
        char tmp[136]; snprintf(tmp, sizeof tmp, "%s.tmp", path);
        FILE* f = fopen(tmp, "wb"); if (!f) return;
        bool ok = fwrite(&l, 1, sizeof l, f) == sizeof l; ok = (fclose(f) == 0) && ok;
        if (ok) { remove(path); rename(tmp, path); } else remove(tmp);
    }

    char       _root[96] = ".";
    char       _p[128] = {};
    HomeLayout _l;
    uint32_t   _key = 0, _changedAt = 0, _inheritAt = 0, _rev = 0;
    bool       _haveKey = false, _own = false, _dirty = false, _dirtyLayout = false, _inherit = false;
};
