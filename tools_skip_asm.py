# PlatformIO extra script – leaves the ARM (NEON/Helium) assembly files of LVGL out of the build:
# the RISC-V / Xtensa assembler does not understand them ("unknown opcode"), and the project does not use them.
# Of the GFX Library (used only by the S3 board) only the QSPI bus is needed: the other bus drivers do not
# compile on the new Arduino core / IDF.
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
