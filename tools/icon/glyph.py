# /// script
# dependencies = ["numpy", "pillow", "scipy", "shapely"]
# ///
"""glyph.py PICTURE OUT SIZE LIGHT: cuts the drop out of a 1024 px picture of the shape "tiny", without its tile, for the
tray. The cuts are holes, and the drop stands in the middle of a square that is as high as it is. LIGHT makes it brighter."""
import os, sys
os.environ["GRID"] = "64"  # Only the outlines are needed.
import numpy as np
from PIL import Image, ImageDraw
from shapely import affinity
from shapely.ops import unary_union
from export import scaled
from shape import SHAPES, chevron, drop, grown, rounded

picture, out, size, light = sys.argv[1], sys.argv[2], int(sys.argv[3]), float(sys.argv[4])
c = SHAPES["tiny"]; cx, cy, r = c["drop"]
parts = sorted(drop(cx, cy, r).difference(grown(chevron(*c["prompt"]), c["grow"])).geoms, key=lambda p: -p.area)
wedge = rounded([p for p in parts[1:] if p.centroid.x < cx and p.area > 800][0], 2.)
dx, dy, turn = c["move"]
wedge = affinity.translate(affinity.rotate(wedge, turn, origin="centroid"), dx, dy)
# A little inside the edge, where the tile's black doesn't show yet.
shape = unary_union([rounded(parts[0], 1.2), wedge]).buffer(-1.2)

K = 8
mask = Image.new("L", (512 * K, 512 * K), 0); draw = ImageDraw.Draw(mask)
for g in getattr(shape, "geoms", [shape]):
    draw.polygon([(x * K, y * K) for x, y in g.exterior.coords], fill=255)
    for ring in g.interiors: draw.polygon([(x * K, y * K) for x, y in ring.coords], fill=0)
im = Image.fromarray((np.clip((np.asarray(Image.open(picture).convert("RGB")) / 255)**2.2 * light, 0, 1)**(1 / 2.2) * 255 + .5).astype("u1")).convert("RGBA")
im.putalpha(mask.resize(im.size, Image.BOX))
x0, y0, x1, y1 = (v * im.width / 512 for v in shape.bounds)
side = y1 - y0; left = (x0 + x1 - side) / 2
scaled(im.transform((1024, 1024), Image.EXTENT, (left, y0, left + side, y0 + side), Image.BICUBIC), size).save(out, optimize=True)
