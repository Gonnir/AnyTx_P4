#!/usr/bin/env python3
"""A panel beágyazott AnyTxCompanion-oldalának előállítása: gzip + C tömb (src/net/companion_page.h).

Használat (a panel/ mappából):  python3 tools/gen_companion_page.py [web/AnyTxCompanion.html]
A forrás az oldal teljes, szerkeszthető változata (panel/web/AnyTxCompanion.html); a panel gzip-pel szolgálja ki.
A kimenet determinisztikus (rögzített időbélyeg), így a git-diff csak valódi változásnál változik.
"""
import gzip, sys, os, hashlib
here = os.path.dirname(os.path.abspath(__file__)); root = os.path.dirname(here)
src = sys.argv[1] if len(sys.argv) > 1 else os.path.join(root, "web", "AnyTxCompanion.html")
dst = os.path.join(root, "src", "net", "companion_page.h")
raw = open(src, "rb").read()
gz = gzip.compress(raw, 9, mtime=0)
with open(dst, "w") as f:
    f.write("// Generálva: tools/gen_companion_page.py (a web/AnyTxCompanion.html-ből). NE szerkeszd kézzel.\n#pragma once\n#include <stdint.h>\n#include <stddef.h>\n")
    f.write(f"// forrás {len(raw)} bájt, gzip {len(gz)} bájt, sha1 {hashlib.sha1(raw).hexdigest()[:12]}\n")
    f.write("static const uint8_t COMPANION_PAGE_GZ[] = {\n")
    for i in range(0, len(gz), 16):
        f.write("  " + ",".join("0x%02x" % b for b in gz[i:i+16]) + ",\n")
    f.write("};\nstatic const size_t COMPANION_PAGE_GZ_LEN = sizeof(COMPANION_PAGE_GZ);\n")
print(f"{src}: {len(raw)} -> gzip {len(gz)} bytes -> {dst}")
