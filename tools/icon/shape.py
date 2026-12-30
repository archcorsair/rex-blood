# /// script
# dependencies = ["numpy", "pillow", "scipy", "shapely"]
# ///
"""The icon's shape as height fields: a drop of blood with a prompt clawed out of it, whose wedge has come loose.

shape.py NAME... writes NAME.npz for render.py. NAME is full, small or tiny: the last two are simpler, for sizes below
48 px and below 22 px. The canvas is 512 units wide with y down. $GRID is the number of points along it."""
import math, os, sys
import numpy as np
from PIL import Image, ImageDraw
from scipy.ndimage import gaussian_filter, map_coordinates
from scipy.spatial import cKDTree
from shapely import affinity
from shapely.geometry import Point, Polygon
from shapely.ops import unary_union

N = int(os.environ.get("GRID", "1400"))
yy, xx = np.mgrid[0:N, 0:N]
X, Y = (xx + .5) * 512 / N, (yy + .5) * 512 / N
WALL = 1.6   # how wide the slope from a cut's edge to its bottom is
DEEP = 52.   # how far down it goes
LIP = .52    # the height of a cut's edge, as a part of the full height

# drop: center and radius of the big circle. top, bottom: the outer tips of the two strokes of the ">". v, vi: its point,
# outside and inside. cursor: a Bezier outline or None. grow: makes the strokes thicker. move: shift and turn of the wedge.
# edge: the width of the rounded edge. glow: light on the walls of the cuts.
def scaled(k, x0, y0, x1, y1, points): return [(x1 + (x - x0) * k, y1 + (y - y0) * k) for x, y in points]
K0 = 141 / 135
full = lambda *points: scaled(K0, 258, 300, 260, 308, points)
CURSOR = [(250, 407), (253, 399), (257, 391), (262, 385), (296, 380), (330, 378), (360, 379), (336, 395), (298, 409), (250, 407)]
SHAPES = dict(
    full=dict(drop=(260, 308, 141), prompt=full((88, 184), (86, 438), (306, 308), (258, 309)), grow=1.4, edge=8, glow=.05,
              cursor=full((253, 402), (257, 391), (261, 381), (267, 372), (300, 365), (334, 363), (366, 365), (340, 385), (302, 403), (253, 402)),
              cursor_grow=0, move=(-11 * K0, 2 * K0, -3.2)),
    small=dict(drop=(262, 306, 142), prompt=[(76, 176), (74, 456), (318, 316), (256, 317)], grow=4.5, edge=6, glow=.20,
               cursor=[(x + 6, y - 3) for x, y in CURSOR], cursor_grow=6.5, move=(-15, 1, -3.)),
    tiny=dict(drop=(266, 312, 146), prompt=[(70, 170), (68, 470), (326, 318), (254, 319)], grow=6, edge=6, glow=.20,
              cursor=None, cursor_grow=0, move=(-18, 0, -2.)))


def circle(x, y, r): return Point(x, y).buffer(r, quad_segs=64)

def drop(cx, cy, r):
    """Blood's own drop: the hull of a circle and a small one above it."""
    return unary_union([circle(cx, cy, r), circle(cx, cy - 1.7247 * r, .1266 * r)]).convex_hull

def blade(*p, n=90):
    """The area inside a Bezier path: a start, then two control points and an end for every piece."""
    out = [p[0]]
    for i in range(1, len(p), 3):
        for k in range(1, n + 1):
            t = k / n; u = 1 - t
            out.append(tuple(u**3 * p[i - 1][j] + 3 * u * u * t * p[i][j] + 3 * u * t * t * p[i + 1][j] + t**3 * p[i + 2][j] for j in (0, 1)))
    return Polygon(out).buffer(0)

def grown(g, by): return g.buffer(by, join_style=2, mitre_limit=8) if by else g

def rounded(g, r): return g.buffer(-r, quad_segs=64).buffer(r, quad_segs=64)

def chevron(top, bottom, v, vi):
    """Two claw strokes that meet: thick at the point, drawn out to sharp tips."""
    return blade(top, (212, 228), (270, 262), v, (268, 366), (214, 402), bottom, (204, 382), (240, 350), vi, (242, 288), (208, 254), top)


def distance(g):
    """The distance to the outline, positive inside. Measured to the outline itself, so edges and highlights stay clean."""
    points = []
    for ring in [g.exterior, *g.interiors]:
        n = max(8, int(ring.length / .12)); t = np.linspace(0, ring.length, n, endpoint=False); c = np.array(ring.coords)
        along = np.r_[0, np.cumsum(np.hypot(*np.diff(c, axis=0).T))]
        points.append(np.stack([np.interp(t, along, c[:, 0]), np.interp(t, along, c[:, 1])], -1))
    d = cKDTree(np.concatenate(points)).query(np.stack([X, Y], -1).reshape(-1, 2), workers=-1)[0].reshape(N, N)
    im = Image.new("L", (N, N), 0); draw = ImageDraw.Draw(im); k = N / 512
    draw.polygon([(x * k - .5, y * k - .5) for x, y in g.exterior.coords], fill=255)
    for ring in g.interiors: draw.polygon([(x * k - .5, y * k - .5) for x, y in ring.coords], fill=0)
    return gaussian_filter(np.where(np.asarray(im) > 127, d, -d), .6 * N / 1024)

def round_over(s, width): return np.sqrt(np.clip(1 - (1 - np.clip(s / width, 0, 1))**2, 0, 1))

def body(cx, cy, r):
    """The whole drop, turned like on a lathe and flattened: the distance to its outline, and its height."""
    tip = .1266 * r; L = 1.7247 * r; b = (r - tip) / L; a = math.sqrt(1 - b * b); px = np.abs(X - cx); py = cy - Y; k = -b * px + a * py
    s = -np.where(k < 0, np.hypot(px, py) - r, np.where(k > a * L, np.hypot(px, py - L) - tip, px * a + py * b - r))
    q = py[:, 0]; low = r * b; high = L + tip * b
    w = np.where(q < low, np.sqrt(np.clip(r * r - q * q, 0, None)), np.where(q > high, np.sqrt(np.clip(tip * tip - (q - L)**2, 0, None)), r * a + (tip * a - r * a) * (q - low) / (high - low)))
    w = np.where(w > 0, gaussian_filter(w, 13 * N / 512), 0); z = np.sqrt(np.clip(w[:, None]**2 - (X - cx)**2, 0, None)) * .58
    e = np.sign(s) * 9 * round_over(np.abs(s), 10)
    return s, np.where(s > 0, gaussian_filter(np.maximum(z, e), 2.2), e)

def piece(s, z, edge):
    """A rounded edge, then a steep wall down into the dark."""
    z = np.maximum(z, 7) * .93 + 7
    return np.where(s > 0, z * (LIP + (1 - LIP) * round_over(s, edge)), z * LIP - (z * LIP + DEEP) * np.clip(-s / WALL, 0, 1)**1.15)

def moved(f, dx, dy, turn, px, py, outside):
    a = math.radians(turn); u = X - dx - px; v = Y - dy - py; k = N / 512
    x = px + u * math.cos(a) + v * math.sin(a); y = py - u * math.sin(a) + v * math.cos(a)
    return map_coordinates(f, [y * k - .5, x * k - .5], order=1, mode="constant", cval=outside)


def make(name):
    c = SHAPES[name]; cx, cy, r = c["drop"]
    cuts = [grown(chevron(*c["prompt"]), c["grow"])]
    if c["cursor"]: cuts.append(grown(blade(*c["cursor"]), c["cursor_grow"]))
    parts = sorted(drop(cx, cy, r).difference(unary_union(cuts)).geoms, key=lambda p: -p.area)
    rest = rounded(parts[0], 1.2); wedge = rounded([p for p in parts[1:] if p.centroid.x < cx and p.area > 800][0], 2.)
    s, z = body(cx, cy, r)
    s1 = distance(rest); z1 = piece(s1, np.where(s > -1, z, 0), c["edge"]); out = np.clip((-s - .5) / 7, 0, 1)
    z1 = np.where(s1 > 0, z1 * (1 - out) + (1 + 5 * round_over(s1, 5)) * out, z1)
    at = (*c["move"], wedge.centroid.x, wedge.centroid.y)
    s2 = moved(distance(wedge), *at, -400.); z2 = piece(s2, moved(z, *at, 0.), c["edge"])
    height = np.maximum(z1, z2); inside = np.maximum(s1, s2)
    height = np.where((inside <= 0) & (s < 1), np.minimum(height, -np.clip(-inside, 0, 6) * 14), height)
    depth = np.clip(-inside / WALL, 0, 1) * (s > 0) * (inside < 0)
    # Light that went into the drop gathers at its far side.
    far = np.hypot(X - (cx + r * .40), Y - (cy + r * .42)) / r
    rim = np.exp(-((s - 8) / 5)**2) * np.clip(((X - cx) * .62 + (Y - cy) * .78) / r, 0, 1)**1.5
    light = (.085 * np.exp(-(far / .52)**2) + .15 * rim) * np.clip(s1 / 3, 0, 1) * (s > 0)
    light += c["glow"] * np.clip(1 - depth * 1.12, 0, 1)**1.7 * np.clip(1 - inside / 2.2, 0, 1) * np.clip((s - 2) / 6, 0, 1)
    fields = dict(z=height, tile=-90 * np.clip((s - .5) / 5, 0, 1), hole=np.clip((s - .2) / 4, 0, 1), light=light,
                  dark=np.clip(depth * 1.1, 0, 1)**.7, matte=np.clip((15 - s1) / 5, 0, 1) * np.clip((s - 14) / 8, 0, 1) * (s1 > s2))
    np.savez(name + ".npz", **{k: v.astype("f4") for k, v in fields.items()})


if __name__ == "__main__":
    for name in sys.argv[1:]: make(name)
