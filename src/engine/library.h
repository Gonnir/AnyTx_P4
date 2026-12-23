#pragma once
// Library of the radios (input profiles) and their models on the SD card (without a card: on the internal flash).
//   /r/RRRR/radio.bin   RadioFile   (RRRR: 0001..FFFE in hexadecimal)
//   /r/RRRR/MMMM.bin    ModelFile
// The number of items is limited only by the storage; listing is paged (offset + max).
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <dirent.h>
#include <sys/stat.h>
#include "config.h"
#include "storage.h"

#define LIB_DIR "/r"

struct LibItem {
    uint16_t id = 0;
    uint16_t vid = 0, pid = 0;          // for a radio: the bound device
    char     name[LIB_NAME] = {};
    uint8_t  out_sel = 0;               // for a model: the model's output (0 = device default)
    char     image[MODEL_IMG_NAME] = {}; // for a model: its picture
};

class Library {
public:
    bool begin() { _ok = fsMount(); if (_ok) mkdirRel(LIB_DIR); return _ok; }
    bool available() const { return _ok; }

    // ── listing ──
    // The radios ordered by id; max items from offset. total: the total count.
    int listRadios(LibItem* out, int max, int offset, int* total) {
        uint16_t ids[LIB_SCAN]; int n = scanIds(LIB_DIR, false, ids);
        if (total) *total = n;
        int k = 0;
        for (int i = offset; i < n && k < max; i++) {
            RadioHead h; char p[40]; radioPath(p, sizeof p, ids[i]);
            if (!readHead(p, &h, sizeof h) || h.magic != RADIO_MAGIC) continue;
            out[k].id = ids[i]; out[k].vid = h.vid; out[k].pid = h.pid; copyName(out[k].name, h.name); out[k].out_sel = 0; k++;
        }
        return k;
    }
    int listModels(uint16_t r, LibItem* out, int max, int offset, int* total) {
        char d[24]; dirPath(d, sizeof d, r);
        uint16_t ids[LIB_SCAN]; int n = scanIds(d, true, ids);
        if (total) *total = n;
        int k = 0;
        for (int i = offset; i < n && k < max; i++) {
            char p[40]; modelPath(p, sizeof p, r, ids[i]);
            uint8_t hb[IMG_OFS + MODEL_IMG_NAME]; ModelHead h;
            if (!readHead(p, hb, sizeof hb)) continue;
            memcpy(&h, hb, sizeof h); if (h.magic != MODEL_MAGIC) continue;
            out[k].id = ids[i]; out[k].vid = r; out[k].pid = ids[i]; copyName(out[k].name, h.name);
            memcpy(out[k].image, hb + IMG_OFS, MODEL_IMG_NAME); out[k].image[MODEL_IMG_NAME - 1] = 0;
            if (!img_name_ok(out[k].image, MODEL_IMG_NAME)) out[k].image[0] = 0;
            out[k].out_sel = modelOutSel(p); k++;
        }
        return k;
    }

    // ── radios ──
    bool loadRadio(uint16_t r, RadioData& rd, char* name, uint16_t* vid = nullptr, uint16_t* pid = nullptr, uint16_t* last_model = nullptr) {
        if (!_ok || !r) return false;
        char p[40]; radioPath(p, sizeof p, r);
        RadioFile* f = new RadioFile(); bool ok = false;
        long got = fsReadFile(p, f, sizeof *f);
        if (got >= (long)offsetof(RadioFile, rd) && f->magic == RADIO_MAGIC) {
            normRadioData(f->rd); rd = f->rd;
            if (name) copyName(name, f->name);
            if (vid) *vid = f->vid; if (pid) *pid = f->pid; if (last_model) *last_model = f->last_model;
            ok = true;
        }
        delete f; return ok;
    }
    bool saveRadio(uint16_t r, uint16_t vid, uint16_t pid, const char* name, uint16_t last_model, const RadioData& rd) {
        if (!_ok || !r) return false;
        char d[24]; dirPath(d, sizeof d, r); mkdirRel(d);
        RadioFile* f = new RadioFile(); f->magic = RADIO_MAGIC; f->vid = vid; f->pid = pid; setName(f->name, name); f->last_model = last_model; f->rd = rd;
        char p[40], t[40]; radioPath(p, sizeof p, r); snprintf(t, sizeof t, "%s/radio.tmp", d);
        bool ok = fsWriteFile(p, t, f, sizeof *f);
        delete f; return ok;
    }
    uint16_t newRadio(uint16_t vid, uint16_t pid, const char* name, const RadioData& rd) {
        uint16_t ids[LIB_SCAN]; int n = scanIds(LIB_DIR, false, ids);
        uint16_t r = n ? ids[n - 1] + 1 : 1; if (!r || r == 0xFFFF) return 0;
        return saveRadio(r, vid, pid, name, 0, rd) ? r : 0;
    }
    uint16_t findRadio(uint16_t vid, uint16_t pid) {          // the radio bound to the device (the first)
        uint16_t ids[LIB_SCAN]; int n = scanIds(LIB_DIR, false, ids);
        for (int i = 0; i < n; i++) {
            RadioHead h; char p[40]; radioPath(p, sizeof p, ids[i]);
            if (readHead(p, &h, sizeof h) && h.magic == RADIO_MAGIC && h.vid == vid && h.pid == pid) return ids[i];
        }
        return 0;
    }
    // The model's picture (patched in place in the file)
    bool setModelImage(uint16_t r, uint16_t m, const char* name) {
        char b[MODEL_IMG_NAME] = {}; if (name) strncpy(b, name, MODEL_IMG_NAME - 1);
        if (!img_name_ok(b, sizeof b)) return false;
        char p[40]; modelPath(p, sizeof p, r, m);
        return modelExists(r, m) && fsPatchFile(p, (long)IMG_OFS, b, sizeof b);
    }
    bool radioExists(uint16_t r) { char p[40]; radioPath(p, sizeof p, r); return r && fsExists(p); }
    bool renameRadio(uint16_t r, const char* name) {
        char p[40]; radioPath(p, sizeof p, r); char b[LIB_NAME]; setName(b, name);
        return radioExists(r) && fsPatchFile(p, (long)offsetof(RadioFile, name), b, sizeof b);
    }
    bool bindRadio(uint16_t r, uint16_t vid, uint16_t pid) {
        char p[40]; radioPath(p, sizeof p, r); uint16_t v[2] = { vid, pid };
        return radioExists(r) && fsPatchFile(p, (long)offsetof(RadioFile, vid), v, sizeof v);
    }
    bool setLastModel(uint16_t r, uint16_t m) {
        char p[40]; radioPath(p, sizeof p, r);
        return radioExists(r) && fsPatchFile(p, (long)offsetof(RadioFile, last_model), &m, sizeof m);
    }
    bool deleteRadio(uint16_t r) {                             // together with its models
        if (!radioExists(r)) return false;
        char d[24]; dirPath(d, sizeof d, r);
        uint16_t ids[LIB_SCAN]; int n = scanIds(d, true, ids);
        for (int i = 0; i < n; i++) { char p[40]; modelPath(p, sizeof p, r, ids[i]); fsRemove(p); }
        char p[40]; radioPath(p, sizeof p, r); fsRemove(p);
        char full[96]; fsPath(full, sizeof full, d); fsRun([&] { rmdir(full); });
        return true;
    }

    // ── models ──
    bool loadModel(uint16_t r, uint16_t m, ModelData& md, char* name) {
        if (!_ok || !r || !m) return false;
        char p[40]; modelPath(p, sizeof p, r, m);
        ModelFile* f = new ModelFile(); bool ok = false;
        long got = fsReadFile(p, f, sizeof *f);
        if (got >= (long)offsetof(ModelFile, md) && f->magic == MODEL_MAGIC) {
            normModelData(f->md); md = f->md; if (name) copyName(name, f->name); ok = true;
        }
        delete f; return ok;
    }
    bool saveModel(uint16_t r, uint16_t m, const char* name, const ModelData& md) {
        if (!_ok || !radioExists(r) || !m) return false;
        ModelFile* f = new ModelFile(); f->magic = MODEL_MAGIC; setName(f->name, name); f->md = md;
        char p[40], t[40], d[24]; modelPath(p, sizeof p, r, m); dirPath(d, sizeof d, r); snprintf(t, sizeof t, "%s/model.tmp", d);
        bool ok = fsWriteFile(p, t, f, sizeof *f);
        delete f; return ok;
    }
    uint16_t newModel(uint16_t r, const char* name, const ModelData& md) {
        char d[24]; dirPath(d, sizeof d, r);
        uint16_t ids[LIB_SCAN]; int n = scanIds(d, true, ids);
        uint16_t m = n ? ids[n - 1] + 1 : 1; if (!m || m == 0xFFFF) return 0;
        return saveModel(r, m, name, md) ? m : 0;
    }
    bool modelExists(uint16_t r, uint16_t m) { char p[40]; modelPath(p, sizeof p, r, m); return r && m && fsExists(p); }
    bool renameModel(uint16_t r, uint16_t m, const char* name) {
        char p[40]; modelPath(p, sizeof p, r, m); char b[LIB_NAME]; setName(b, name);
        return modelExists(r, m) && fsPatchFile(p, (long)offsetof(ModelFile, name), b, sizeof b);
    }
    bool setModelOut(uint16_t r, uint16_t m, uint8_t out_sel) {
        char p[40]; modelPath(p, sizeof p, r, m);
        return modelExists(r, m) && fsPatchFile(p, (long)(offsetof(ModelFile, md) + offsetof(ModelData, profile_out)), &out_sel, 1);
    }
    bool deleteModel(uint16_t r, uint16_t m) { char p[40]; modelPath(p, sizeof p, r, m); return modelExists(r, m) && fsRemove(p); }
    int  modelCount(uint16_t r) { char d[24]; dirPath(d, sizeof d, r); uint16_t ids[LIB_SCAN]; return scanIds(d, true, ids); }

    static const int LIB_SCAN = 512;   // this many items are seen in a folder (the list is paged)

private:
    bool _ok = false;
    struct RadioHead { uint32_t magic; uint16_t vid, pid; char name[LIB_NAME]; };
    struct ModelHead { uint32_t magic; char name[LIB_NAME]; };
    static constexpr size_t IMG_OFS = offsetof(ModelFile, md) + offsetof(ModelData, image);
    static void dirPath(char* b, size_t n, uint16_t r) { snprintf(b, n, LIB_DIR "/%04X", r); }
    static void radioPath(char* b, size_t n, uint16_t r) { snprintf(b, n, LIB_DIR "/%04X/radio.bin", r); }
    static void modelPath(char* b, size_t n, uint16_t r, uint16_t m) { snprintf(b, n, LIB_DIR "/%04X/%04X.bin", r, m); }
    static void copyName(char* out, const char* in) { memcpy(out, in, LIB_NAME); out[LIB_NAME - 1] = 0; }
    static void setName(char* out, const char* in) { memset(out, 0, LIB_NAME); if (in) strncpy(out, in, LIB_NAME - 1); }
    static void mkdirRel(const char* rel) { fsMkdir(rel); }
    bool readHead(const char* rel, void* h, size_t n) { return fsReadFile(rel, h, n) >= (long)n; }
    uint8_t modelOutSel(const char* rel) {
        char full[96]; fsPath(full, sizeof full, rel);
        uint8_t v = 0;
        fsRun([&] {
            FILE* f = fopen(full, "rb"); if (!f) return;
            if (fseek(f, (long)(offsetof(ModelFile, md) + offsetof(ModelData, profile_out)), SEEK_SET) == 0 && fread(&v, 1, 1, f) != 1) v = 0;
            fclose(f);
        });
        return v <= 3 ? v : 0;
    }
    // Items of the folder with 4-hex-digit names (models = true: "MMMM.bin" files, otherwise "RRRR" folders), in increasing order
    int scanIds(const char* rel, bool models, uint16_t* ids) {
        if (!_ok) return 0;
        int n = 0;
        fsRun([&] { n = scanDir(rel, models, ids); });
        return n;
    }
    static int scanDir(const char* rel, bool models, uint16_t* ids) {
        char full[96]; fsPath(full, sizeof full, rel);
        DIR* d = opendir(full); if (!d) return 0;
        int n = 0;
        while (struct dirent* e = readdir(d)) {
            const char* nm = e->d_name; size_t L = strlen(nm);
            if (models ? (L != 8 || strcmp(nm + 4, ".bin")) : L != 4) continue;
            char h[5]; memcpy(h, nm, 4); h[4] = 0; char* end; long v = strtol(h, &end, 16);
            if (*end || v <= 0 || v >= 0xFFFF || n >= LIB_SCAN) continue;
            ids[n++] = (uint16_t)v;
        }
        closedir(d);
        for (int i = 1; i < n; i++) for (int j = i; j > 0 && ids[j - 1] > ids[j]; j--) { uint16_t t = ids[j]; ids[j] = ids[j - 1]; ids[j - 1] = t; }
        return n;
    }
};
