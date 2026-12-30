# /// script
# dependencies = ["numpy", "scipy"]
# ///
# The film's sound, made from nothing. sound.py OUT.wav
# 120 beats a minute: a beat is 30 frames. Everything is placed by the film's frames.
import sys, wave
import numpy as np
from scipy.signal import butter, sosfilt, fftconvolve
SR, FPS, END = 48000, 60, 1560
N = SR * END // FPS; rng = np.random.default_rng(4)
dry, wet = np.zeros((N + SR * 4, 2)), np.zeros((N + SR * 4, 2))
T = lambda d: np.arange(int(d * SR)) / SR
def filt(x, kind, f, order=2): return sosfilt(butter(order, np.array(f) / (SR / 2), kind, output='sos'), x)
def put(x, frame, gain=1., pan=0., send=.2, late=0.):
    """Adds a mono or stereo sound at a frame."""
    if x.ndim == 1: a = (pan + 1) * np.pi / 4; x = np.stack([x * np.cos(a), x * np.sin(a)], -1) * 1.2
    i = int((frame / FPS + late) * SR); j = max(0, -i); i = max(0, i); x = x[j:][:len(dry) - i]; dry[i:i + len(x)] += x * gain; wet[i:i + len(x)] += x * gain * send
def fade(x, a=.002, b=.01):
    n, m = int(a * SR), int(b * SR); x = x.copy(); x[:n] *= np.linspace(0, 1, n); x[-m:] *= np.linspace(1, 0, m); return x
noise = lambda d: rng.normal(0, 1, int(d * SR))
def modes(d, parts): t = T(d); return sum(g * np.sin(2 * np.pi * f * t + p) * np.exp(-t / k) for f, g, k, p in parts)
def key(big=False):
    """A key of a keyboard: the switch, the bottom of its travel and the board around it."""
    r = lambda a, b: rng.uniform(a, b); s = .72 if big else 1.
    click = filt(noise(.05), 'bandpass', [2600 * s * r(.9, 1.1), 7800 * s]) * np.exp(-T(.05) / .0035)
    thock = modes(.12, [(r(205, 250) * s, 1., .016, 0), (r(430, 520) * s, .6, .010, 1), (r(980, 1200) * s, .35, .006, 2)])
    up = np.zeros(int(.16 * SR)); q = filt(noise(.04), 'bandpass', [3400, 9000]) * np.exp(-T(.04) / .0022); k = int(r(.062, .085) * SR)
    up[:len(click)] += click * .55; up[:len(thock)] += thock * .5; up[k:k + len(q)] += q * .16; return fade(up)
def mouse():
    """A mouse button: the press, and its release a little later."""
    r = lambda a, b: rng.uniform(a, b); out = np.zeros(int(.2 * SR))
    for at, g, s in ((0., 1., 1.), (r(.095, .11), .5, 1.22)):
        x = filt(noise(.03), 'bandpass', [2200 * s, 8800]) * np.exp(-T(.03) / .0022) * .5 + modes(.03, [(r(1750, 1900) * s, .30, .0045, 0), (r(3300, 3600) * s, .16, .003, 1), (r(520, 580) * s, .42, .007, 2)]); i = int(at * SR); out[i:i + len(x)] += x * g
    return fade(out)
def thump(f0=120., f1=42., d=.9, k=.05, tail=.28):
    t = T(d); f = f1 + (f0 - f1) * np.exp(-t / k); x = np.sin(2 * np.pi * np.cumsum(f) / SR); return fade((x * .72 + np.tanh(x * 3.2 + .35) * .2 + filt(np.tanh(x * 5), 'bandpass', [150, 700]) * .5) * np.exp(-t / tail), .001, .05)
def air(d, peak, lo=300, hi=5200, up=2.2, down=3.):
    """Air moved by something: noise through a filter that opens until the peak and closes again."""
    n = int(d * SR); x = np.linspace(0, 1, n); e = np.where(x < peak, (x / peak) ** up, ((1 - x) / (1 - peak)) ** down); y = noise(d); bands = np.geomspace(lo, hi, 9); out = np.zeros(n)
    for a, b in zip(bands, bands[1:]):
        c = np.log(np.sqrt(a * b) / lo) / np.log(hi / lo); out += filt(y, 'bandpass', [a, b]) * np.exp(-((c - e) / .24) ** 2)
    return fade(out * e, .01, .02)
def note(f, d, a=.01, k=1., bright=1.):
    t = T(d); x = sum(g * np.sin(2 * np.pi * f * m * t * (1 + .0002 * m * m)) * np.exp(-t * (1 + m * .9) / k) for m, g in ((1, 1.), (2, .42 * bright), (3, .2 * bright), (4.02, .1 * bright), (5.4, .05 * bright)))
    return fade(x * np.minimum(1, t / a), .001, .05)
def pad(fs, d, a, b, cut):
    t = T(d); out = np.zeros((len(t), 2))
    for i, f in enumerate(fs):
        for c in (0, 1):
            for det in (-.0021, .0017, .0004): p = rng.uniform(0, 6.28); w = 2 * np.pi * f * (1 + det * (1 if c else -1)); out[:, c] += sum(np.sin(w * m * t + p * m) / m ** 1.25 for m in range(1, 9)) / len(fs) / 3
    e = np.minimum(1, t / a) * np.minimum(1, (d - t) / b); e = e * e * (3 - 2 * e); return np.stack([filt(out[:, c], 'lowpass', cut, 2) for c in (0, 1)], -1) * e[:, None]
def slash(f, d=.5):
    """A claw through glass: a short tear and the ring of what is left."""
    t = T(d); tear = air(.17, .22, 900, 11000, 1.2, 2.); x = np.zeros(len(t)); x[:len(tear)] += tear * 1.1
    ring = modes(d, [(f * r, g, k, p) for r, g, k, p in ((1, .32, .16, 0), (1.506, .22, .12, 1), (2.31, .17, .09, 2), (3.17, .11, .06, 3), (4.62, .06, .04, 4))]); x += ring * np.minimum(1, t / .002); return fade(x, .001, .05)
# D minor: D2 73.4, A2 110, D3 146.8, F3 174.6, A3 220, C4 261.6, D4 293.7, E4 329.6, F4 349.2, A4 440, C5 523.3, D5 587.3
D2, A2, D3, F3, A3, C4, D4, E4, F4, G4, A4, C5, D5, F5, A5 = 73.42, 110., 146.83, 174.61, 220., 261.63, 293.66, 329.63, 349.23, 392., 440., 523.25, 587.33, 698.46, 880.

# The room. The pointer comes to the icon and presses it.
hum = filt(noise(27.), 'lowpass', 160) * .5 + filt(noise(27.), 'bandpass', [300, 1100]) * .035; put(hum[:N], 0, .035, 0, .0)
def pressing(over, down, last, pan):
    """The pointer's way, that it is over the icon, the click, and what the click sets off."""
    d = (over + 12 - 8) / 60 if last < 200 else 1.5; put(air(d, .58, 200, 2000), over + 12 - d * 60, .075, pan, .35); put(note(A4, .5, .003, .16, .4), over + 3, .028, .05, .5)
    put(mouse(), down, .62, .05, .16); d = (last - down) / 60 + .1; put(air(d, .93, 260, 6500, 2.4, 1.), last - .93 * d * 60, .17, 0, .15)
put(pad((D2, A2, D3), 2.3, 1.5, .35, 420), 0, .15, 0, .3); pressing(78, 106, 119, .45)
# The window opens
def arrives(n, chord, d):
    put(thump(150, 36.7, 1.8, .07, .5), n - 1, .60, 0, .10); put(air(1.1, .20), n - 6, .34, .1, .35); put(pad(chord, d, .10, 2.0, 1000), n - 1, .20, 0, .35)
arrives(120, (D2, A2, D3, F3, A3), 9.)
for i, (f, n) in enumerate(((D4, 119), (A4, 120), (D5, 122))): put(note(f, 2.6, .004, .9, .7), n, .075, (-.4, .4, 0)[i], .6)
# A pulse under the work, on the beat
for b in range(270, 720, 30):
    k = (b - 270) // 30; put(thump(95, 49 if k % 8 < 4 else 43.65, .34, .02, .09), b, .20 if k % 2 == 0 else .12, 0, .03)
    if k % 2: put(filt(noise(.05), 'highpass', 6000) * np.exp(-T(.05) / .009), b, .035, .2, .2)
seq = (D3, A3, D4, F4, C4, A3, F4, E4)
for b in range(270, 720, 15): k = (b - 270) // 15; put(note(seq[k % 8] * (1 if k < 16 or k % 3 else 2), .5, .003, .22, .8), b, .034 + .022 * (b - 270) / 450, .45 * (-1) ** k, .45)
put(air(.36, .5, 300, 2600), 314, .05, -.3, .3)
put(pad((58.27, 116.54, D3, F3, A3), 5.6, .6, 1.2, 1100), 390, .17, 0, .35)
# Click, split, the test, the swap
put(mouse(), 419, .34, .3, .12); put(air(.42, .3, 400, 3800), 418, .13, .3, .3); put(note(D5, .8, .002, .3), 420, .05, .3, .5)
f = 450
for ch in 'pnpm test': put(key(), f, .20 * rng.uniform(.85, 1.1), .2 + rng.uniform(-.15, .15), .12); f += 6 if ch == 'm' else 5
put(key(True), 500, .32, .2, .15)
for n, p in ((540, A4), (555, C5), (585, D5), (705, F5)): put(note(p, .7, .002, .22, .5), n, .045, .3, .5)
put(mouse(), 600, .24, .2, .1); put(air(.95, .72, 260, 2600), 598, .13, .25, .3); put(mouse(), 660, .20, .2, .12); put(thump(170, 62, .3, .02, .07), 661, .32, .2, .1)
# The rooms
def room(n, chord, g, last=False):
    put(thump(130, 46, .5, .03, .4 if last else .13), n, .46 * g, 0, .06); put(filt(noise(.12), 'highpass', 3500) * np.exp(-T(.12) / .02), n, .06, 0, .3)
    for i, q in enumerate(chord): put(note(q, 2.2 if last else .7, .002, .7 if last else .28, 1.), n, .062 * g, (i - 1.5) * .3, .5)
room(720, (D3, A3, D4), .6); room(750, (F3, A3, C4, F4), 1.); room(780, (G4 / 2, 233.08, D4, G4), 1.); room(795, (A3, C4, E4, A4), 1.); room(810, (C4, E4, G4, C5), 1.05); room(825, (D4, F4 * 1.0595, A4, D5, F5 * 1.0595, A5), 1.25, True)
put(pad((D3, A3, D4, F4 * 1.0595, A4), 1.9, .03, .7, 2600), 825, .16, 0, .5)
# Closing it: everything stops. Then the same pointer, and the icon again.
put(pad((D2, A2, D3), 1.1, .2, .06, 500), 900, .17, 0, .2); put(mouse(), 965, .46, .5, .1)
put(air(.40, .93, 200, 6000, 3., 1.), 948, .20, .2, .05); put(thump(110, 40, .5, .03, .10), 969, .50, -.1, .05); put(fade(modes(.3, [(1180, .5, .03, 0), (740, .5, .04, 1)])), 978, .05, -.2, .5)
for i, q in enumerate((D3, A3, D4)): put(note(q, 1.6, .004, .5, .5), 986 + i * 3, .040, (i - 1) * .3, .6)
put(pad((D2, A2, D3), 2.1, 1.5, .3, 420), 988, .14, 0, .3); pressing(1072, 1096, 1109, .5)
# It is back, and done
arrives(1110, (58.27, 116.54, D3, F3, A3, C4), 5.)
for i, q in enumerate((D4, F4, A4, C5)): put(note(q, 2.6, .004, .9, .7), 1110 + i * 2, .065, (i - 1.5) * .3, .6)
for i, q in enumerate((A4, D5, F5)): put(note(q, 1.6, .002, .5, .6), 1200 + i * 5, .06, .3, .6)
# The icon: it swells, three cuts, the chord
put(air(.75, .55, 180, 2400), 1254, .20, 0, .3); put(pad((D2, A2, D3), 4., .8, .8, 480), 1260, .26, 0, .3)
t = T(1.2); f = 60 + 90 * (1 - np.exp(-t / .16)); put(fade(np.sin(2 * np.pi * np.cumsum(f) / SR) * np.exp(-t / .3), .02, .1), 1268, .34, -.2, .2)
put(air(1.2, .96, 200, 7000, 2.6, 1.), 1248, .13, 0, .3)
for n, q, p in ((1319, 1174.66, -.35), (1334, 1396.91, -.05), (1349, 1760., .1)): put(slash(q), n, .30, p, .5); put(thump(190, 52, .4, .02, .10), n, .44, p * .4, .08)
put(thump(120, 36.7, 2.2, .06, .7), 1365, .55, 0, .1); put(pad((D2, A2, D3, A3, D4, E4, A4), 2.6, .02, 1.5, 2200), 1365, .24, 0, .5)
for i, q in enumerate((D3, A3, D4, F4 * 1.0595, A4, D5)): put(note(q, 2.8, .003, 1.2, .8), 1365 + i, .055, (i - 2.5) * .2, .6)
# The icon goes back to the dock
put(air(.95, .60, 180, 2200), 1500, .11, -.1, .3); put(thump(150, 58, .2, .02, .06), 1542, .30, 0, .1)
for q, n in ((A4, 1506), (F4 * 1.0595, 1518), (D4, 1530)): put(note(q, 1., .004, .4, .5), n, .040, -.1, .5)

# One room for all of it
d = 2.4; t = T(d); ir = np.stack([filt(rng.normal(0, 1, len(t)), 'bandpass', [180, 6500]) * np.exp(-t / .42) * np.minimum(1, t / .012) for _ in (0, 1)], -1); ir /= np.sqrt((ir ** 2).sum(0))
mix = dry + np.stack([fftconvolve(wet[:, c], ir[:, c])[:len(dry)] for c in (0, 1)], -1) * .9
mix[:SR * 4] += 0; mix = mix[:N]; mix = np.stack([filt(mix[:, c], 'highpass', 28) for c in (0, 1)], -1)
# A gentle limiter, and no step where it loops
mix *= 1.28; level = np.abs(mix).max(1); w = int(.004 * SR); hold = np.maximum.reduceat(level, np.arange(0, N, w)); gain = np.minimum(1, .74 / np.maximum(np.maximum(hold, np.r_[hold[1:], 0]), 1e-6))
k = np.exp(-np.abs(np.arange(-12, 13)) / 5.); gain = np.convolve(np.pad(gain, 12, 'edge'), k / k.sum(), 'valid'); mix *= np.interp(np.arange(N), np.arange(len(gain)) * w, gain)[:, None]
mix = np.tanh(mix * 1.05) / np.tanh(1.05) * .86; n = int(.01 * SR); mix[:n] *= np.linspace(0, 1, n)[:, None]; m = int(.25 * SR); mix[-m:] *= np.linspace(1, 0, m)[:, None]
with wave.open(sys.argv[1], 'wb') as o: o.setnchannels(2); o.setsampwidth(2); o.setframerate(SR); o.writeframes((np.clip(mix, -1, 1) * 32000).astype('<i2').tobytes())
for a in range(0, END, 60): s = mix[a * SR // FPS:(a + 60) * SR // FPS]; print(f'{a:5d} rms {20 * np.log10(np.sqrt((s ** 2).mean()) + 1e-9):6.1f} dB  peak {20 * np.log10(np.abs(s).max() + 1e-9):6.1f}')
