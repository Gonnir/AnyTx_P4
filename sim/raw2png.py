# A szimulátor által mentett shots/*.raw (RGB565, 480x800 vagy 480x320; a méretből ismeri fel) képeket PNG-vé alakítja.
import glob, sys
import numpy as np
from PIL import Image
W = 480
d = sys.argv[1] if len(sys.argv) > 1 else 'shots'
for f in sorted(glob.glob(d + '/*.raw')):
    v = np.fromfile(f, dtype='<u2').reshape(-1, W).astype(np.uint32)
    r = (v >> 11) & 31; g = (v >> 5) & 63; b = v & 31
    rgb = np.dstack(((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2))).astype(np.uint8)
    Image.fromarray(rgb).save(f.replace('.raw', '.png'))
print('ok')
