// The pictures of the model picture widget: listing the folder, decompression (PNG: lodepng, JPEG: TJpgDec, both from LVGL) and proportional
// scaling down into an ARGB8888 draw buffer. See model_image.h.
#include "model_image.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <dirent.h>
#include <src/libs/tjpgd/tjpgd.h>

extern "C" unsigned lodepng_decode32(unsigned char** out, unsigned* w, unsigned* h, const unsigned char* in, size_t insize);

namespace ui {

static bool has_image_ext(const char* n) {
    const char* d = strrchr(n, '.'); if (!d) return false;
    char e[6] = {}; for (int i = 0; i < 5 && d[1 + i]; i++) e[i] = (char)tolower((unsigned char)d[1 + i]);
    if (strlen(d + 1) > 4) return false;
    return !strcmp(e, "png") || !strcmp(e, "jpg") || !strcmp(e, "jpeg");
}

int model_image_list(const char* dir, char (*names)[MODEL_IMAGE_NAME], int max) {
    if (!dir || !dir[0] || !names || max <= 0) return 0;
    DIR* d = opendir(dir); if (!d) return 0;
    int n = 0;
    while (struct dirent* e = readdir(d)) {
        const char* nm = e->d_name;
        if (nm[0] == '.' || strlen(nm) >= MODEL_IMAGE_NAME || !has_image_ext(nm)) continue;   // hidden, too long, not a picture
        bool ok = true; for (const char* c = nm; *c; c++) if ((unsigned char)*c < 32 || (unsigned char)*c > 126) ok = false;
        if (!ok) continue;                                     // name with accents: it would not be displayed well in the picker
        if (n < max) snprintf(names[n++], MODEL_IMAGE_NAME, "%s", nm);
        else break;
    }
    closedir(d);
    qsort(names, (size_t)n, MODEL_IMAGE_NAME, [](const void* a, const void* b) { return strcasecmp((const char*)a, (const char*)b); });
    return n;
}

// ── source picture: RGBA (PNG) or RGB (JPEG) ──────────────────────────────────
struct Src { const uint8_t* px = nullptr; int w = 0, h = 0, bpp = 4; };

static lv_draw_buf_t* fit(const Src& s, int boxW, int boxH) {
    if (boxW < 1 || boxH < 1 || s.w < 1 || s.h < 1) return nullptr;
    // proportional fit: the longer side (relative to the box) fills the box
    int tw, th;
    if ((long)s.w * boxH >= (long)s.h * boxW) { tw = boxW; th = (int)((long)s.h * boxW / s.w); }
    else                                      { th = boxH; tw = (int)((long)s.w * boxH / s.h); }
    if (tw < 1) tw = 1;
    if (th < 1) th = 1;
    lv_draw_buf_t* db = lv_draw_buf_create((uint32_t)tw, (uint32_t)th, LV_COLOR_FORMAT_ARGB8888, 0);
    if (!db) return nullptr;
    for (int y = 0; y < th; y++) {
        int y0 = (int)((long)y * s.h / th), y1 = (int)((long)(y + 1) * s.h / th); if (y1 <= y0) y1 = y0 + 1;
        uint8_t* row = db->data + (size_t)y * db->header.stride;
        for (int x = 0; x < tw; x++) {
            int x0 = (int)((long)x * s.w / tw), x1 = (int)((long)(x + 1) * s.w / tw); if (x1 <= x0) x1 = x0 + 1;
            // average of the source rectangle (scaling down), a single pixel when scaling up; the colour is weighted with alpha
            uint32_t r = 0, g = 0, b = 0, a = 0, cnt = 0;
            for (int yy = y0; yy < y1; yy++) {
                const uint8_t* p = s.px + ((size_t)yy * s.w + x0) * s.bpp;
                for (int xx = x0; xx < x1; xx++, p += s.bpp) {
                    uint32_t al = s.bpp == 4 ? p[3] : 255;
                    r += p[0] * al; g += p[1] * al; b += p[2] * al; a += al; cnt++;
                }
            }
            uint8_t* o = row + (size_t)x * 4;                     // LVGL ARGB8888 in memory: B, G, R, A
            if (a) { o[0] = (uint8_t)(b / a); o[1] = (uint8_t)(g / a); o[2] = (uint8_t)(r / a); }
            else   { o[0] = o[1] = o[2] = 0; }
            o[3] = (uint8_t)(a / cnt);
        }
    }
    return db;
}

// ── JPEG (TJpgDec) ──────────────────────────────────────────────────────────
struct JpgIo { const uint8_t* in; size_t n, pos; uint8_t* rgb; int w; };
static size_t jpg_in(JDEC* jd, uint8_t* buf, size_t len) {
    JpgIo* io = (JpgIo*)jd->device;
    size_t k = io->n - io->pos; if (len < k) k = len;
    if (buf) memcpy(buf, io->in + io->pos, k);
    io->pos += k; return k;
}
static int jpg_out(JDEC* jd, void* bitmap, JRECT* r) {
    JpgIo* io = (JpgIo*)jd->device;
    if (!io->rgb) return 1;
    int rw = r->right - r->left + 1;
    const uint8_t* src = (const uint8_t*)bitmap;                 // JD_FORMAT 0: RGB888
    for (int y = r->top; y <= r->bottom; y++, src += rw * 3)
        memcpy(io->rgb + ((size_t)y * io->w + r->left) * 3, src, (size_t)rw * 3);
    return 1;
}

lv_draw_buf_t* model_image_load(const char* path, int boxW, int boxH, char* err, size_t en) {
    auto fail = [&](const char* m) -> lv_draw_buf_t* { if (err && en) snprintf(err, en, "%s", m); return nullptr; };
    FILE* f = fopen(path, "rb");
    if (!f) return fail("cannot open the file");
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    if (sz < 16 || sz > MODEL_IMAGE_MAX_FILE) { fclose(f); return fail(sz < 16 ? "file too small" : "file too large (8 MB max)"); }
    uint8_t* data = (uint8_t*)lv_malloc((size_t)sz);
    if (!data) { fclose(f); return fail("out of memory"); }
    size_t got = fread(data, 1, (size_t)sz, f); fclose(f);
    if (got != (size_t)sz) { lv_free(data); return fail("read error"); }

    lv_draw_buf_t* out = nullptr;
    static const uint8_t PNG_SIG[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
    if (!memcmp(data, PNG_SIG, 8)) {
        // the size is checked from the header (IHDR) before decompressing the whole picture
        uint32_t w = (uint32_t)data[16] << 24 | data[17] << 16 | data[18] << 8 | data[19];
        uint32_t h = (uint32_t)data[20] << 24 | data[21] << 16 | data[22] << 8 | data[23];
        if (!w || !h || w > (uint32_t)MODEL_IMAGE_MAX_SIDE || h > (uint32_t)MODEL_IMAGE_MAX_SIDE) { lv_free(data); return fail("image too large (2048 x 2048 max)"); }
        // The lodepng built into LVGL (unlike the stock lodepng) returns an lv_draw_buf_t in "out",
        // with 4-byte pixels in RGBA order in it (the B/R swap would be done afterwards by LVGL's own PNG decoder).
        unsigned char* res = nullptr; unsigned iw = 0, ih = 0;
        unsigned e = lodepng_decode32(&res, &iw, &ih, data, (size_t)sz);
        lv_free(data);
        lv_draw_buf_t* db = (lv_draw_buf_t*)res;
        if (e || !db) { if (db) lv_draw_buf_destroy(db); return fail("cannot decode the PNG"); }
        if (db->header.stride != iw * 4) { lv_draw_buf_destroy(db); return fail("cannot decode the PNG"); }
        Src s; s.px = db->data; s.w = (int)iw; s.h = (int)ih; s.bpp = 4;
        out = fit(s, boxW, boxH);
        lv_draw_buf_destroy(db);
    } else if (data[0] == 0xFF && data[1] == 0xD8) {
        JpgIo io = { data, (size_t)sz, 0, nullptr, 0 };
        const size_t POOL = 8192;
        void* pool = lv_malloc(POOL);
        JDEC jd;
        JRESULT r = pool ? jd_prepare(&jd, jpg_in, pool, POOL, &io) : JDR_MEM1;
        if (r != JDR_OK) { lv_free(pool); lv_free(data); return fail(r == JDR_FMT3 ? "progressive JPEG is not supported" : "cannot decode the JPEG"); }
        if (jd.width > MODEL_IMAGE_MAX_SIDE || jd.height > MODEL_IMAGE_MAX_SIDE) { lv_free(pool); lv_free(data); return fail("image too large (2048 x 2048 max)"); }
        io.w = jd.width;
        io.rgb = (uint8_t*)lv_malloc((size_t)jd.width * jd.height * 3);
        if (!io.rgb) { lv_free(pool); lv_free(data); return fail("out of memory"); }
        r = jd_decomp(&jd, jpg_out, 0);
        lv_free(pool); lv_free(data);
        if (r != JDR_OK) { lv_free(io.rgb); return fail("cannot decode the JPEG"); }
        Src s; s.px = io.rgb; s.w = jd.width; s.h = jd.height; s.bpp = 3;
        out = fit(s, boxW, boxH);
        lv_free(io.rgb);
    } else {
        lv_free(data);
        return fail("not a PNG or JPEG file");
    }
    if (!out) return fail("out of memory");
    if (err && en) err[0] = 0;
    return out;
}

} // namespace ui
