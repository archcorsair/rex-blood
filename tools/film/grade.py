# /// script
# dependencies = ["numpy", "opencv-python-headless", "OpenEXR", "pillow"]
# ///
"""Grades the stage's linear frames, sets the words and encodes.

grade.py IN OUT [FRAMES] [--height N] [--grain X] [--sound FILE] [-- FFMPEG OPTIONS]. OUT is a folder for pictures, or a video's name."""
import cv2, glob, os, subprocess, sys
import numpy as np, OpenEXR
from multiprocessing import Pool
from PIL import Image, ImageDraw, ImageFont
ARGS = sys.argv[1:]; ENC = ARGS[ARGS.index('--') + 1:] if '--' in ARGS else []; ARGS = ARGS[:ARGS.index('--')] if '--' in ARGS else ARGS
def opt(k, d):
    if k not in ARGS: return d
    i = ARGS.index(k); v = ARGS[i + 1]; del ARGS[i:i + 2]; return type(d)(v)
HEIGHT, GRAIN, SOUND = opt('--height', 0), opt('--grain', 1.), opt('--sound', '')
IN, OUT = ARGS[:2]; cv2.setNumThreads(1)
F = '/usr/share/fonts/noto/NotoSans-%s.ttf'
TV = ['-vf', 'scale=out_color_matrix=bt709:out_range=tv,setparams=range=tv:color_primaries=bt709:color_trc=bt709:colorspace=bt709',
      '-colorspace', 'bt709', '-color_primaries', 'bt709', '-color_trc', 'bt709', '-color_range', 'tv']
# From frame, to frame, lines, x and y as parts of the picture (of the first baseline), size as a part of its height, light room
WORDS = [
    (278, 390, ['Each host and its sessions,', 'in one sidebar.'], .055, .49, .036, 'Regular', 1.),
    (986, 1040, ['Close the window.'], .172, .150, .036, 'Regular', 1.),
    (1134, 1200, ['The sessions keep running.'], .120, .925, .036, 'Regular', 1.),
    (1365, 1512, ['Rex Blood'], .512, .505, .082, 'Medium', 1.),
    (1365, 1512, ['An unofficial Linux client for Rex'], .514, .578, .036, 'Regular', .62),
]
def neutral(c):
    """The Khronos PBR neutral tone curve without its toe: colors stay as they are up to .82, then roll off."""
    start, de = .82, .03; peak = c.max(-1, keepdims=True)
    d = 1 - start; new = 1 - d * d / (peak + d - start); hi = c * new / np.maximum(peak, 1e-6); g = 1 - 1 / (de * (peak - new) + 1)
    return np.where(peak < start, c, hi * (1 - g) + new * g)
def srgb(c): c = np.clip(c, 0, 1); return np.where(c <= .0031308, c * 12.92, 1.055 * c ** (1 / 2.4) - .055)
def bloom(c, k):
    h, w = c.shape[:2]; p = c.max(-1, keepdims=True); hot = c * np.minimum(np.maximum(p - .85, 0), 6) / np.maximum(p, 1e-6); out = np.zeros_like(c); q = hot
    for i in range(6):
        q = cv2.resize(q, (max(2, w >> (i + 1)), max(2, h >> (i + 1))), interpolation=cv2.INTER_AREA); b = cv2.GaussianBlur(q, (0, 0), 2.2)
        out += cv2.resize(b, (w, h), interpolation=cv2.INTER_CUBIC) * (.30, .24, .18, .13, .09, .06)[i]
    return c + out * k
def gone(f):
    """The name goes before the icon does."""
    t = min(max((f - 1500) / 12, 0), 1); return 1 - t * t * t * (t * (t * 6 - 15) + 10) if f < 1512 else 1.
def light(p): return np.nan_to_num(np.asarray(OpenEXR.File(p).channels()['RGB'].pixels, 'f4'))
def graded(p):
    """A frame of the film, from 0 to 1, without grain."""
    f = int(os.path.basename(p)[:5]); c = light(p)
    c = c if 825 <= f < 900 else bloom(c, .50)
    if HEIGHT and HEIGHT != c.shape[0]: c = cv2.resize(np.minimum(c, 4), (round(HEIGHT * c.shape[1] / c.shape[0]), HEIGHT), interpolation=cv2.INTER_AREA)
    c = srgb(neutral(c)); h, w = c.shape[:2]; words = [x for x in WORDS if x[0] <= f < x[1]]
    if words:
        im = Image.new('L', (w * 2, h * 2), 0); d = ImageDraw.Draw(im)
        for a, b, lines, x, y, size, face, tone in words:
            font = ImageFont.truetype(F % face, round(size * h * 2))
            for i, s in enumerate(lines): d.text((x * w * 2, (y + i * size * 1.36) * h * 2), s, font=font, fill=round(255 * tone * gone(f)), anchor='ls')
        a = np.asarray(im.resize((w, h), Image.LANCZOS), 'f4')[..., None] / 255; c = c * (1 - a) + a * np.array([.925, .933, .95], 'f4')
    return f, c
def grained(f, c, bits):
    h, w = c.shape[:2]; r = np.random.default_rng(f); n = r.standard_normal((h, w), 'f4'); n = cv2.GaussianBlur(n, (0, 0), .55 * max(1, h / 1440)) * 1.6 * max(1, h / 1440)
    lum = c.mean(-1, keepdims=True); c = c + GRAIN * n[..., None] * (.0045 + .006 * lum * (1 - lum)); top = 2 ** bits - 1
    return np.clip(c * top + r.random((h, w, 1), 'f4'), 0, top).astype('u1' if bits == 8 else 'u2')
def picture(p):
    f, c = graded(p); cv2.imwrite(os.path.join(OUT, f'{f:05d}.png'), grained(f, c, 8)[..., ::-1], [cv2.IMWRITE_PNG_COMPRESSION, 1])
def raw(p): f, c = graded(p); return grained(f, c, 16).tobytes()
np.seterr(all='ignore')
if __name__ == '__main__':
    files = sorted(glob.glob(IN + '/*.exr')); video = OUT.endswith(('.mp4', '.webm', '.webp'))
    if len(ARGS) > 2:
        a, b = map(int, ARGS[2].split('-')); files = [x for x in files if a <= int(os.path.basename(x)[:5]) <= b]
    with Pool(min(12, os.cpu_count())) as pool:
        if video:
            _, c = graded(files[0]); size = f'{c.shape[1]}x{c.shape[0]}'
            to = subprocess.Popen(['ffmpeg', '-v', 'error', '-y', '-f', 'rawvideo', '-pix_fmt', 'rgb48le', '-s', size, '-r', '60', '-i', '-', *(['-i', SOUND] if SOUND else []),
                                   *([] if OUT.endswith('.webp') else TV), *ENC, OUT], stdin=subprocess.PIPE)
            for b in pool.imap(raw, files, chunksize=1): to.stdin.write(b)
            to.stdin.close(); to.wait()
        else: os.makedirs(OUT, exist_ok=True); pool.map(picture, files, chunksize=4)
    print(len(files), 'graded')
