// Bools loaded from a file and the library (SD: radios and models): a byte other than 0/1 (e.g. 245 in an old save)
// becomes 0 and does not leak any further; bad items are deleted; the list can be paged; deleting a radio takes its models too.
// Build it with -O2 as well: the bug (the compiler assumes a bool is 0/1) shows only in optimised code.
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <unistd.h>
#include <sys/stat.h>
static std::string g_root;
const char* hal_fs_root() { return g_root.c_str(); }
bool hal_fs_mount() { return true; }
void hal_fs_run(void (*fn)(void*), void* a) { fn(a); }
#include "../src/engine/config.h"
#include "../src/engine/library.h"
static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
static unsigned raw(const bool& b) { unsigned char r; memcpy(&r, &b, 1); return r; }
static void poke(bool& b, unsigned char v) { memcpy(&b, &v, 1); }
__attribute__((noinline)) static int as_int(const bool* b) { return *b ? 1 : 0; }   // the way the companion writes it out

int main() {
    char tmpl[] = "anytx_bool_XXXXXX"; g_root = mkdtemp(tmpl);
    // 1) AppConfig: garbage in every bool
    AppConfig* c = new AppConfig();
    poke(c->rd.panel_io_on, 245); poke(c->crsf_invert, 47); poke(c->md.sf[2].fire_active, 9);
    poke(c->md.timers[1].enabled, 128); poke(c->pio[4].invert, 77); poke(c->ads[1].invert, 3); poke(c->sound.triggers[5].rising, 2);
    poke(c->md.timer_minute_call[2], 99); poke(c->thr_check, 254);
    int k = normConfigBools(*c);
    CHECK(k == 9);
    CHECK(raw(c->rd.panel_io_on) == 0 && raw(c->crsf_invert) == 0 && raw(c->md.sf[2].fire_active) == 0);
    CHECK(raw(c->md.timers[1].enabled) == 0 && raw(c->pio[4].invert) == 0 && raw(c->ads[1].invert) == 0 && raw(c->sound.triggers[5].rising) == 0);
    CHECK(raw(c->md.timer_minute_call[2]) == 0 && raw(c->thr_check) == 0);
    CHECK(as_int(&c->rd.panel_io_on) == 0);
    AppConfig* d = new AppConfig(); CHECK(normConfigBools(*d) == 0);                // does not change an intact setting
    CHECK(d->crsf_half_duplex && d->sound.enabled && d->md.timer_minute_call[0]);

    // 2) the library: saving and loading a radio + model, garbage in the file
    Library lib; CHECK(lib.begin() && lib.available());
    RadioData* rd = new RadioData(); rd->panel_io_on = true; io_set_name(rd->ctl[0].name, CTL_NAME, "Aileron"); rd->ctl[0].type = LSO_AXIS; rd->ctl[0].idx = 0; rd->ctl[0].trim = 1;
    rd->tbtn.up[0] = 4; rd->tbtn.dn[0] = TRIM_BTN_VIRT0 + 1;
    uint16_t r = lib.newRadio(0x045E, 0x028E, "PAD", *rd);
    CHECK(r == 1 && lib.radioExists(1) && lib.findRadio(0x045E, 0x028E) == 1 && lib.findRadio(1, 2) == 0);
    ModelData* md = new ModelData(); modelDefaults(*md, *d, false); md->trims.v[2] = -7; md->gv[0].value = 33;
    uint16_t m = lib.newModel(r, "QUAD", *md);
    CHECK(m == 1 && lib.modelExists(1, 1) && lib.modelCount(1) == 1);
    char nm[LIB_NAME]; uint16_t v = 0, p = 0, last = 9;
    RadioData* rb = new RadioData(); CHECK(lib.loadRadio(1, *rb, nm, &v, &p, &last));
    CHECK(!strcmp(nm, "PAD") && v == 0x045E && p == 0x028E && last == 0 && rb->panel_io_on && rb->ctl[0].trim == 1 && rb->tbtn.dn[0] == TRIM_BTN_VIRT0 + 1);
    ModelData* mb = new ModelData(); CHECK(lib.loadModel(1, 1, *mb, nm));
    CHECK(!strcmp(nm, "QUAD") && mb->trims.v[2] == -7 && mb->gv[0].value == 33 && mb->expo[1].weight == -100 && mb->mixl[4].flags == MIXL_STICKY);
    // garbage bools and bad items in the model file
    { char path[128]; snprintf(path, sizeof path, "%s/r/0001/0001.bin", g_root.c_str());
      FILE* f = fopen(path, "r+b"); CHECK(f != nullptr);
      if (f) { ModelFile* mf = new ModelFile(); size_t n = fread(mf, 1, sizeof *mf, f);
               poke(mf->md.timer_minute_call[0], 200); poke(mf->md.sf[0].fire_active, 7); mf->md.expo[0].chn = 99; mf->md.mixl[1].mltpx = 9; mf->md.curve[3].points = 40;
               fseek(f, 0, SEEK_SET); fwrite(mf, 1, n, f); fclose(f); delete mf; } }
    CHECK(lib.loadModel(1, 1, *mb, nm));
    CHECK(raw(mb->timer_minute_call[0]) == 0 && raw(mb->sf[0].fire_active) == 0 && mb->expo[0].src_type == LSO_NONE && mb->mixl[1].src_type == LSO_NONE && mb->curve[3].points == 5);
    // shorter (old / half-written) file: the missing part has default values, not those of the previous model
    { char path[128]; snprintf(path, sizeof path, "%s/r/0001/0001.bin", g_root.c_str());
      CHECK(truncate(path, (off_t)(offsetof(ModelFile, md) + offsetof(ModelData, curve))) == 0); }
    mb->gv[0].value = 99; CHECK(lib.loadModel(1, 1, *mb, nm)); CHECK(mb->gv[0].value == 0 && mb->mixl[0].src_type == LSO_INPUT);
    // renaming, output, last model, binding
    CHECK(lib.renameModel(1, 1, "QUAD X") && lib.setModelOut(1, 1, 3) && lib.setLastModel(1, 1) && lib.bindRadio(1, 0x1234, 0x5678));
    LibItem it[8]; int tot = 0;
    CHECK(lib.listModels(1, it, 8, 0, &tot) == 1 && tot == 1 && !strcmp(it[0].name, "QUAD X") && it[0].out_sel == 3);
    CHECK(lib.loadRadio(1, *rb, nm, &v, &p, &last) && v == 0x1234 && last == 1 && lib.findRadio(0x1234, 0x5678) == 1);
    // the model's picture: in place in the file, in the list too; a path is not allowed
    CHECK(lib.setModelImage(1, 1, "Quad X.png") && !lib.setModelImage(1, 1, "../a.png") && !lib.setModelImage(1, 1, ".hidden.png") && !lib.setModelImage(1, 9, "a.png"));
    CHECK(lib.listModels(1, it, 8, 0, &tot) == 1 && !strcmp(it[0].image, "Quad X.png"));
    CHECK(lib.loadModel(1, 1, *mb, nm) && !strcmp(mb->image, "Quad X.png") && mb->gv[0].value == 0);
    { ModelData x; strcpy(x.image, "a/b.png"); normModelData(x); CHECK(!x.image[0]); }
    // paging: 20 models, pages of 8
    for (int i = 0; i < 19; i++) { char n2[16]; snprintf(n2, sizeof n2, "M%02d", i); CHECK(lib.newModel(1, n2, *md) == i + 2); }
    CHECK(lib.listModels(1, it, 8, 0, &tot) == 8 && tot == 20 && it[0].id == 1 && it[7].id == 8);
    CHECK(lib.listModels(1, it, 8, 16, &tot) == 4 && it[3].id == 20 && !strcmp(it[3].name, "M18"));
    // a second radio, then deleting the first one with its models
    CHECK(lib.newRadio(MANUAL_VID, 0, "BUILT-IN", *rd) == 2);
    CHECK(lib.listRadios(it, 8, 0, &tot) == 2 && tot == 2 && !strcmp(it[1].name, "BUILT-IN") && it[1].vid == MANUAL_VID);
    CHECK(lib.deleteRadio(1) && !lib.radioExists(1) && !lib.modelExists(1, 5));
    { char dir[128]; snprintf(dir, sizeof dir, "%s/r/0001", g_root.c_str()); struct stat st; CHECK(stat(dir, &st) != 0); }
    CHECK(lib.listRadios(it, 8, 0, &tot) == 1 && it[0].id == 2 && lib.newRadio(MANUAL_VID, 0, "NEXT", *rd) == 3);
    // garbage in the radio file
    { char path[128]; snprintf(path, sizeof path, "%s/r/0002/radio.bin", g_root.c_str());
      FILE* f = fopen(path, "r+b"); if (f) { RadioFile* rf = new RadioFile(); size_t n = fread(rf, 1, sizeof *rf, f); poke(rf->rd.panel_io_on, 245); rf->rd.ctl[0].type = 77; rf->rd.tbtn.up[1] = 0x99;
               fseek(f, 0, SEEK_SET); fwrite(rf, 1, n, f); fclose(f); delete rf; } }
    CHECK(lib.loadRadio(2, *rb, nm) && raw(rb->panel_io_on) == 0 && rb->ctl[0].type == LSO_NONE && rb->tbtn.up[0] == TRIM_BTN_NONE);

    delete c; delete d; delete rd; delete rb; delete md; delete mb;
    if (system((std::string("rm -rf ") + g_root).c_str())) {}
    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
