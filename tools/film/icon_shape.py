# /// script
# dependencies = ["numpy", "pillow", "scipy", "shapely"]
# ///
"""The icon's shape for every frame of its shot, from tools/icon/shape.py: the drop swells out of the tile, three claw strokes cut
the prompt into it, and the wedge comes loose. icon_shape.py OUT FRAMES writes OUT/FRAME.npz."""
import math, os, sys
os.environ.setdefault('GRID', '900')
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '../icon'))
import numpy as np
from shapely.geometry import Polygon, box
from shapely.ops import unary_union
from shape import *
import shape as K
C = SHAPES['full']; CX, CY, R0 = C['drop']
HITS = (1320, 1335, 1350); CUT = 5.
def ramp(f, a, b): return max(0., min(1., (f - a) / (b - a)))
def swell(f):
    """The drop's size: it rises, passes its size a little and settles."""
    x = max(0., (f - 1267) / 60); return 1 - math.exp(-5.6 * x) * math.cos(8.2 * x) if x > 0 else 0.
def part(g, a, b, t):
    """What a stroke from a to b has cut after a part t of its way."""
    if t <= 0: return None
    if t >= 1: return g
    d = np.subtract(b, a); L = math.hypot(*d); u = d / L; v = np.array([-u[1], u[0]]); p = np.array(a) - u * 40; q = np.array(a) + u * L * t
    c = g.intersection(Polygon([p + v * 400, q + v * 90, q + u * 26, q - v * 90, p - v * 400])); return c if not c.is_empty else None
def make(f, out):
    k = swell(f); r = R0 * max(.02, k); cx, cy = CX, CY + (1 - k) * 20
    top, bottom, v, vi = C['prompt']; whole = grown(chevron(*C['prompt']), C['grow'])
    mid = (v[1] + vi[1]) / 2 - .5; upper, lower = whole.intersection(box(0, 0, 512, mid + .6)), whole.intersection(box(0, mid - .6, 512, 512))
    dash = grown(blade(*C['cursor']), C['cursor_grow']); t = [ramp(f, h - 1, h - 1 + CUT) for h in HITS]
    cuts = [c for c in (part(upper, top, v, t[0]), part(lower, v, bottom, t[1]), part(dash, C['cursor'][0], (366, 365), t[2])) if c]
    base = drop(cx, cy, r); cutting = unary_union(cuts) if cuts else None
    left = base.difference(cutting) if cutting else base
    parts = sorted(getattr(left, 'geoms', [left]), key=lambda p: -p.area); rest = rounded(parts[0], 1.2) if cuts else parts[0]
    loose = [p for p in parts[1:] if p.centroid.x < cx and p.area > 800]
    s, z = body(cx, cy, r); s1 = distance(rest); z1 = piece(s1, np.where(s > -1, z, 0), C['edge']); o = np.clip((-s - .5) / 7, 0, 1)
    z1 = np.where(s1 > 0, z1 * (1 - o) + (1 + 5 * round_over(s1, 5)) * o, z1); s2 = np.full_like(s1, -400.); z2 = np.full_like(z1, -400.)
    if loose:
        wedge = rounded(loose[0], 2.); e = max(0., (f - HITS[1] - 3) / 12); e = 1 - math.exp(-4.5 * e) * math.cos(4 * e); m = C['move']
        w = (m[0] * e, m[1] * e, m[2] * e, wedge.centroid.x, wedge.centroid.y); s2 = moved(distance(wedge), *w, -400.); z2 = piece(s2, moved(z, *w, 0.), C['edge'])
    height = np.maximum(z1, z2); inside = np.maximum(s1, s2)
    if cuts: height = np.where((inside <= 0) & (s < 1), np.minimum(height, -np.clip(-inside, 0, 6) * 14), height)
    depth = np.clip(-inside / WALL, 0, 1) * (s > 0) * (inside < 0); far = np.hypot(X - (cx + r * .40), Y - (cy + r * .42)) / r
    rim = np.exp(-((s - 8) / 5)**2) * np.clip(((X - cx) * .62 + (Y - cy) * .78) / r, 0, 1)**1.5
    light = (.085 * np.exp(-(far / .52)**2) + .15 * rim) * np.clip(s1 / 3, 0, 1) * (s > 0)
    # A fresh cut glows and cools down.
    hot = np.zeros_like(s1); near = np.clip(1 - np.maximum(inside, 0) / 7, 0, 1)**2 * (s > 0)
    for h, g, a, b in ((HITS[0], upper, top, v), (HITS[1], lower, v, bottom), (HITS[2], dash, C['cursor'][0], (366, 365))):
        if f < h - 1: continue
        d = np.subtract(b, a); L = math.hypot(*d); along = ((X - a[0]) * d[0] + (Y - a[1]) * d[1]) / L / L; x0, y0, x1, y1 = g.bounds
        inbox = (X > x0 - 9) & (X < x1 + 9) & (Y > y0 - 9) & (Y < y1 + 9); born = h - 1 + CUT * np.clip(along, 0, 1)
        hot = np.maximum(hot, inbox * np.where(f >= born, np.exp(-(f - born) / 13.), 0.))
    light += C['glow'] * np.clip(1 - depth * 1.12, 0, 1)**1.7 * np.clip(1 - inside / 2.2, 0, 1) * np.clip((s - 2) / 6, 0, 1) * bool(cuts)
    fields = dict(z=height, tile=-90 * np.clip((s - .5) / 5, 0, 1) if cuts else np.zeros_like(s), hole=np.clip((s - .2) / 4, 0, 1), light=light, hot=hot * near * bool(cuts),
                  dark=np.clip(depth * 1.1, 0, 1)**.7, matte=np.clip((15 - s1) / 5, 0, 1) * np.clip((s - 14) / 8, 0, 1) * (s1 > s2) * bool(cuts))
    np.savez(f'{out}/{f:05d}.npz', **{a: b.astype('f2') for a, b in fields.items()})
if __name__ == '__main__':
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    for p in sys.argv[2].split(','):
        a, _, b = p.partition('-')
        for f in range(int(a), int(b or a) + 1): make(f, out)
