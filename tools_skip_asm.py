# PlatformIO extra script – az LVGL ARM (NEON/Helium) assembly fájljait kihagyja a buildből:
# a RISC-V / Xtensa assembler nem érti őket ("unknown opcode"), és a projekt nem használja őket.
# A GFX Library-ből (csak az S3-as lap használja) egyedül a QSPI-busz kell: a többi busz-meghajtó az új
# Arduino magon / IDF-en nem fordul le.
import glob
import os
Import("env")

def _skip(path):
    p = path.replace("\\", "/").lower()
    if p.endswith(".s") and ("/blend/neon/" in p or "/blend/helium/" in p or "/arm2d/" in p):
        return True
    return "gfx library" in p and "/databus/" in p and p.endswith(".cpp") and not p.endswith("/arduino_esp32qspi.cpp")

def skip_files(node):
    return None if _skip(node.get_path()) else node

env.AddBuildMiddleware(skip_files, "*")

libdeps = env.subst("$PROJECT_LIBDEPS_DIR")
for pattern in ("*.S", "*.cpp"):
    for f in glob.glob(os.path.join(libdeps, "**", pattern), recursive=True):
        if _skip(f):
            try:
                os.remove(f)
            except OSError:
                pass
