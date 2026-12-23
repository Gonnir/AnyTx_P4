# GIF demo of the menu transitions from the simulator's frames: ANYTX_FX_FRAMES=1 ./ui_sim 1 && python3 fx_gif.py
import glob, sys
import numpy as np
from PIL import Image
def load(p):
    a = np.fromfile(p, dtype=np.uint16).reshape(800, 480)
    r = ((a >> 11) & 31) * 255 // 31; g = ((a >> 5) & 63) * 255 // 63; b = (a & 31) * 255 // 31
    return Image.fromarray(np.dstack([r, g, b]).astype(np.uint8))
files = sorted(glob.glob('shots/fxf_*.raw'))
frames = [load(f).resize((360, 600), Image.LANCZOS) for f in files]
pal = frames[len(frames) // 2].quantize(colors=255, method=Image.Quantize.MEDIANCUT)
q = [f.quantize(palette=pal, dither=Image.Dither.NONE) for f in frames]
out = sys.argv[1] if len(sys.argv) > 1 else 'shots/menu_fx.gif'
q[0].save(out, save_all=True, append_images=q[1:], duration=20, loop=0, optimize=False)
slow = out.replace('.gif', '_slow.gif')
q[0].save(slow, save_all=True, append_images=q[1:], duration=80, loop=0, optimize=False)
print(len(frames), 'frames ->', out, slow)
