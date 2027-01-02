# /// script
# dependencies = ["numpy", "pillow"]
# ///
"""export.py FULL SMALL TINY FOLDER NAME: writes the installed sizes from three 1024 px pictures. Below 48 px the tile is
scaled so that its edges land on whole pixels."""
import os, sys
import numpy as np
from PIL import Image

def scaled(im, w):
    """Scales in linear light, with the color weighted by the alpha."""
    a = np.asarray(im.convert("RGBA")).astype("f8") / 255
    a[..., :3] = np.where(a[..., :3] <= .04045, a[..., :3] / 12.92, ((a[..., :3] + .055) / 1.055)**2.4) * a[..., 3:]
    how = Image.LANCZOS if w >= 48 else Image.HAMMING
    b = np.stack([np.asarray(Image.fromarray(a[..., i].astype("f4"), "F").resize((w, w), how)) for i in range(4)], -1)
    alpha = np.clip(b[..., 3:], 0, 1); rgb = np.clip(np.where(alpha > 1e-4, b[..., :3] / np.maximum(alpha, 1e-4), 0), 0, 1)
    rgb = np.where(rgb <= .0031308, rgb * 12.92, 1.055 * rgb**(1 / 2.4) - .055)
    return Image.fromarray((np.concatenate([rgb, alpha], -1) * 255 + .5).astype("u1"), "RGBA")

if __name__ == "__main__":
    full, small, tiny, folder, name = sys.argv[1:]
    for size, art, tile in [(s, full, None) for s in (512, 256, 128, 64, 48)] + [(32, small, None), (24, small, 22), (22, small, 20), (16, tiny, 14)]:
        im = Image.open(art)
        if tile:
            side = round(896 * size / tile); m = (1024 - side) // 2
            im = im.crop((m, m, m + side, m + side))
        to = f"{folder}/hicolor/{size}x{size}/apps"
        os.makedirs(to, exist_ok=True)
        scaled(im, size).save(f"{to}/{name}.png", optimize=True)
