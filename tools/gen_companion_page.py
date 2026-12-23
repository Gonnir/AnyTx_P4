#!/usr/bin/env python3
"""Creates the panel's embedded AnyTxCompanion page: gzip + C array (src/net/companion_page.h).

Usage (from the project folder):  python3 tools/gen_companion_page.py [web/AnyTxCompanion.html]
The source is the full, editable version of the page (web/AnyTxCompanion.html); the panel serves it with gzip.
The output is deterministic (fixed timestamp), so the git diff changes only on a real change.
"""
import gzip, sys, os, hashlib
here = os.path.dirname(os.path.abspath(__file__)); root = os.path.dirname(here)
src = sys.argv[1] if len(sys.argv) > 1 else os.path.join(root, "web", "AnyTxCompanion.html")
dst = os.path.join(root, "src", "net", "companion_page.h")
raw = open(src, "rb").read()
gz = gzip.compress(raw, 9, mtime=0)
with open(dst, "w") as f:
    f.write("// Generated: tools/gen_companion_page.py (from web/AnyTxCompanion.html). Do NOT edit by hand.\n#pragma once\n#include <stdint.h>\n#include <stddef.h>\n")
    f.write(f"// source {len(raw)} bytes, gzip {len(gz)} bytes, sha1 {hashlib.sha1(raw).hexdigest()[:12]}\n")
    f.write("static const uint8_t COMPANION_PAGE_GZ[] = {\n")
    for i in range(0, len(gz), 16):
        f.write("  " + ",".join("0x%02x" % b for b in gz[i:i+16]) + ",\n")
    f.write("};\nstatic const size_t COMPANION_PAGE_GZ_LEN = sizeof(COMPANION_PAGE_GZ);\n")
print(f"{src}: {len(raw)} -> gzip {len(gz)} bytes -> {dst}")
