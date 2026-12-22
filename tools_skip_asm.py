# PlatformIO extra script – az LVGL ARM (NEON/Helium) assembly fájljait kihagyja a buildből:
# a RISC-V assembler nem érti őket ("unknown opcode"), és a projekt nem használja őket.
import glob
import os
Import("env")

def _skip(path):
    p = path.replace("\\", "/").lower()
    return p.endswith(".s") and ("/blend/neon/" in p or "/blend/helium/" in p or "/arm2d/" in p)

def skip_files(node):
    return None if _skip(node.get_path()) else node

env.AddBuildMiddleware(skip_files, "*")

libdeps = env.subst("$PROJECT_LIBDEPS_DIR")
for f in glob.glob(os.path.join(libdeps, "**", "*.S"), recursive=True):
    if _skip(f):
        try:
            os.remove(f)
        except OSError:
            pass
