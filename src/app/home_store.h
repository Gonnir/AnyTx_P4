#pragma once
// ═══════════════════════════════════════════════════════════════════════════════
//  Storing the home screen layout per profile (per model).
//
//    <root>/home.bin                 default layout: every profile without its own gets this
//    <root>/home/RRRRMMMM.bin        own layout of the model (RRRR radio, MMMM model id)
//
//  - A change made in the editor (pages, widgets, settings of buttons and axes) goes into the loaded profile's
//    own file: it is created on the first change (until then the default is used).
//  - The positions of the sliders / switches are saved only to where the layout came from (no own file is created).
//  - Without a profile everything goes into the default layout.
//  - "Save as default": the current layout becomes the default; "Use default": the profile's own file is deleted.
//  - When saving a new profile (Save as new) the new profile gets the current layout.
//  Writing: to a temporary file, then renamed (no half-written file remains even on a power cut).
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

    // The loaded profile (vid/pid; 0/0 = none). On a change the pending save goes to the old place, then it loads.
    // true: another layout was loaded (the UI should be rebuilt).
    bool select(uint16_t vid, uint16_t pid, uint32_t now) {
        bool have = vid || pid; uint32_t k = ((uint32_t)vid << 16) | pid;
        if (have == _haveKey && (!have || k == _key)) return false;
        flush();
        _haveKey = have; _key = k; _rev = home_file_rev().load();       // the file is being read now: an earlier external write is already in it
        if (have && _inherit && now - _inheritAt < 5000) {                                   // "Save as new": the new profile carries the current one on
            _inherit = false; _own = true; writeOwn(); return false;
        }
        _inherit = false;
        HomeLayout t;
        if (have && readFile(ownPath(_p, sizeof _p), t)) { _l = t; _own = true; return true; }
        _own = false;
        if (!readFile(defPath(_p, sizeof _p), t)) t = HomeLayout{};
        _l = t; return true;
    }

    // The files were rewritten from outside (web restore): the current profile's layout comes from the file again
    // (a local change not yet written is lost - the restore wins). true: the UI has to be rebuilt.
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

    // layoutEdit: something changed in the editor (the profile gets its own file); false: only a position (slider, switch).
    void changed(bool layoutEdit, uint32_t now) { _dirty = true; _dirtyLayout |= layoutEdit; _changedAt = now; }
    void poll(uint32_t now) { if (_dirty && now - _changedAt >= 1000) flush(); }
    void flush() {
        if (!_dirty) return;
        if (_haveKey && (_own || _dirtyLayout)) { _own = true; writeOwn(); }
        else writeFile(defPath(_p, sizeof _p), _l);
        _dirty = _dirtyLayout = false;
    }

    void saveAsDefault() { flush(); writeFile(defPath(_p, sizeof _p), _l); }
    // Dropping the profile's own layout: the default is loaded. true: the UI has to be rebuilt.
    bool useDefault() {
        _dirty = _dirtyLayout = false;
        if (_haveKey) remove(ownPath(_p, sizeof _p));
        _own = false;
        HomeLayout t; if (!readFile(defPath(_p, sizeof _p), t)) t = HomeLayout{};
        _l = t; return true;
    }
    // Layout of a model (even one not loaded): its own file if it has one, otherwise the default (what it would see when loaded)
    bool readFor(uint16_t radio, uint16_t model, HomeLayout& out) const {
        char p[128]; snprintf(p, sizeof p, "%s/home/%04X%04X.bin", _root, radio, model);
        if (readFile(p, out)) return true;
        return readFile(defPath(p, sizeof p), out);
    }
    void inheritNext(uint32_t now) { flush(); _inherit = true; _inheritAt = now; }   // the next (new, loaded within 5 s) profile gets the current one
    void forget(uint16_t vid, uint16_t pid) {                      // deleted profile: its own layout should go too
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
