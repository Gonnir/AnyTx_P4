#!/usr/bin/env python3
"""The digit font of the large timer (space + - 0-9 :) in LVGL 9 format, 4 bpp.
   python3 tools/gen_digits_font.py <ttf> <name> <size px>      -> src/ui/fonts/<name>_<size>.c
The TTF is in the LVGL source: Montserrat-Bold.ttf (demos/multilang/assets/fonts), Montserrat-Medium.ttf (scripts/built_in_font)."""
import sys, os
from PIL import Image, ImageDraw, ImageFont
ttf, base, px = sys.argv[1], sys.argv[2], int(sys.argv[3])
name = f"{base}_{px}"; font = ImageFont.truetype(ttf, px); chars = " +-0123456789:"
data, dsc, top = [], ["{.bitmap_index = 0, .adv_w = 0, .box_w = 0, .box_h = 0, .ofs_x = 0, .ofs_y = 0}"], 0
for ch in chars:
    x0, y0, x1, y1 = font.getbbox(ch, anchor="ls"); w, h = (0, 0) if ch == " " else (x1 - x0, y1 - y0)
    dsc.append("{.bitmap_index = %d, .adv_w = %d, .box_w = %d, .box_h = %d, .ofs_x = %d, .ofs_y = %d}"
               % (len(data), round(font.getlength(ch) * 16), w, h, x0 if w else 0, -y1 if w else 0))
    if not w: continue
    top = max(top, -y0)
    im = Image.new("L", (w, h)); ImageDraw.Draw(im).text((-x0, -y0), ch, fill=255, font=font, anchor="ls")
    nib = [(v * 15 + 127) // 255 for v in im.tobytes()]
    if len(nib) & 1: nib.append(0)
    data += [nib[i] << 4 | nib[i + 1] for i in range(0, len(nib), 2)]
rows = "\n".join("    " + " ".join("0x%02x," % b for b in data[i:i + 24]) for i in range(0, len(data), 24))
out = os.path.join(os.path.dirname(__file__), "..", "src", "ui", "fonts", name + ".c")
open(out, "w", encoding="utf-8", newline="\n").write(f"""// Generated file: tools/gen_digits_font.py {os.path.basename(ttf)} {base} {px}  (Montserrat, SIL OFL)
#include "lvgl.h"
static const uint8_t glyph_bitmap[] = {{
{rows}
}};
static const lv_font_fmt_txt_glyph_dsc_t glyph_dsc[] = {{
    {(","+chr(10)+"    ").join(dsc)}
}};
static const uint16_t list_0[] = {{ 0x0, 0xb, 0xd }};
static const lv_font_fmt_txt_cmap_t cmaps[] = {{
    {{ .range_start = 32, .range_length = 14, .glyph_id_start = 1, .unicode_list = list_0, .glyph_id_ofs_list = NULL, .list_length = 3, .type = LV_FONT_FMT_TXT_CMAP_SPARSE_TINY }},
    {{ .range_start = 48, .range_length = 11, .glyph_id_start = 4, .unicode_list = NULL, .glyph_id_ofs_list = NULL, .list_length = 0, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY }}
}};
static const lv_font_fmt_txt_dsc_t font_dsc = {{
    .glyph_bitmap = glyph_bitmap, .glyph_dsc = glyph_dsc, .cmaps = cmaps, .kern_dsc = NULL, .kern_scale = 0,
    .cmap_num = 2, .bpp = 4, .kern_classes = 0, .bitmap_format = 0
}};
const lv_font_t {name} = {{
    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt, .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,
    .line_height = {top + 1}, .base_line = 1, .subpx = LV_FONT_SUBPX_NONE, .underline_position = -7, .underline_thickness = 4,
    .dsc = &font_dsc
}};
""")
print(name, len(data), "bytes, line height", top + 1)
