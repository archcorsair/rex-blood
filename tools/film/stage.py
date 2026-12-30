# The film's stage. blender -b --factory-startup -P stage.py -- OUT FRAMES [--res 50] [--spp 64] [--ui DIR]
# FRAMES: 0-119,300 or every:30. Writes OUT/00000.exr, linear light. One unit is 100 points of the app's window.
# Runs in the folder with the app's frames and the icon's shapes.
import bpy, math, os, sys, time
import numpy as np
from mathutils import Vector
A = sys.argv[sys.argv.index('--') + 1:]
OUT, WHICH = A[0], A[1]
opt = lambda k, d: type(d)(A[A.index(k) + 1]) if k in A else d
RES, SPP, UI = opt('--res', 50), opt('--spp', 64), opt('--ui', 'ui')
HERE = os.path.dirname(os.path.abspath(__file__)); os.makedirs(OUT, exist_ok=True)
END = 1560
def frames():
    if WHICH.startswith('every:'): return list(range(0, END, int(WHICH[6:])))
    out = []
    for p in WHICH.split(','):
        a, _, b = p.partition('-'); out += range(int(a), int(b or a) + 1)
    return out

# ---- time
clamp = lambda x, a=0., b=1.: max(a, min(b, x))
def ramp(f, a, b): return clamp((f - a) / (b - a))
def smooth(t): return t * t * t * (t * (t * 6 - 15) + 10)
def spring(f, at, rate=.33):
    """From 0 at a frame to 1, without passing it."""
    x = max(0., (f - at) * rate); return 1 - (1 + x) * math.exp(-x)
def mix(a, b, t): return tuple(p + (q - p) * t for p, q in zip(a, b)) if isinstance(a, tuple) else a + (b - a) * t
def lin(h):
    c = [int(h[i:i + 2], 16) / 255 for i in (0, 2, 4)]
    return tuple(x / 12.92 if x <= .04045 else ((x + .055) / 1.055) ** 2.4 for x in c)

# ---- the world: the window's middle is above the middle of the floor
W, H, R = 12.8, 7.2, .12
ZC = 4.15
EMBER = lin('ff5a2a')
def at(px, py): return ((px - 640) / 100, 0., ZC - (py - 360) / 100)
TILE, ROUND = .95, .2322                 # an icon in the dock, and an icon's corners as a part of its size
DOCK_Z, BACK, STEP = .86, .12, 1.22      # the dock's icons: how high, how far behind the window, and how far apart
def cam(target, yaw, pitch, width, lens, ap=.0, focus=None):
    """Looks at a point, turned by degrees, with so many units across the frame there. ap is the lens opening's radius."""
    return dict(t=target, yaw=yaw, pitch=pitch, w=width, lens=lens, ap=ap, focus=focus or target)
def between(a, b, t):
    c = {k: mix(a[k], b[k], t) for k in ('t', 'yaw', 'pitch', 'lens', 'ap', 'focus')}
    c['w'] = math.exp(mix(math.log(a['w']), math.log(b['w']), t)); return c
def slab(x, z, w, h, r, heat=0., ui=1., y=0.): return dict(x=x, y=y, z=z, w=w, h=h, r=r, heat=heat, edge=heat, ui=ui)
IDLE, DOCKPEAK = .05, .5                 # our icon's edge glows a little by itself, and the wall is darker behind the dock
def docked(over=0., held=0.): k = TILE * (1 + .07 * over - .10 * held); return dict(slab(0., DOCK_Z, k, k, k * ROUND, 0., 0., BACK - .10 * over + .06 * held), edge=IDLE * (1 + 1.5 * over))
WINDOW = slab(0., ZC, W, H, R)
def morph(a, b, t): return {k: mix(a[k], b[k], t) for k in a}

def cool(f, at): return math.exp(-max(0., f - at) / 3.) * (1 - smooth(ramp(f, at + 6, at + 15)))
def cool_edge(f, at): return math.exp(-max(0., f - at) / 11.) * (1 - smooth(ramp(f, at + 25, at + 55)))
THEMES = [(750, '282828', 'fe8019'), (780, '002b36', '2aa198'), (795, '282a36', 'ff79c6'), (810, '2e3440', '81a1c1'), (825, 'light', '')]
NIGHT = dict(room=(.0125, .0145, .0195), floor=(.012, .013, .016), rough=.3, spill=5., strip=1.)
HOME = 1504                                     # the icon goes back to the dock

HERO = cam((0., 0., ZC - .38), -17., 4., 17., 85., .10, at(700, 330))
FRONT = cam((0., 0., ZC - .42), 0., 2.5, 16.8, 85., .05)
RUN = lambda f: cam(at(985, 160), -13., 3., 6.5 - .0014 * f, 105., .085, at(900, 150))
def dock(u): return cam((mix(.10, .0, u), 0., mix(.80, .84, u)), mix(-27., -15., u), mix(7., 5., u), mix(5.7, 4.1, u), 100., .07, (0., -.05, DOCK_Z))
FIRST = lambda f: dock(smooth(ramp(f, -40, 130)))
AGAIN = lambda f: dock(mix(.35, 1., smooth(ramp(f, 990, 1112))))

def way(f, a, b, p, q, bend=0.):
    """A hand moves the pointer from p to q, a little off the straight line."""
    t = smooth(ramp(f, a, b)); u = 4 * t * (1 - t) * bend; x, y, z = mix(p, q, t); return x + u * (q[2] - p[2]), y, z - u * (q[0] - p[0])
OVER = -.46                             # the pointer is in front of the drop
ON_ICON = (.19, OVER, DOCK_Z - .13)
def click(s, f, over, down):
    """The pointer is over the icon, and presses it. What it opens starts 13 frames later."""
    held = smooth(ramp(f, down - 4, down)) * (1 - smooth(ramp(f, down + 4, down + 9))); s['held'] = held
    s['slab'] = docked(smooth(ramp(f, over, over + 12)), held); hot = smooth(ramp(f, down + 5, down + 13))
    s['icon'] = 1442; s['burn'] = hot; s['relief'] = 1 - .97 * hot; s['slab'].update(heat=hot, edge=max(s['slab']['edge'], hot)); s['lit'] = 1 - hot

def opening(s, f, start, before, end):
    """The icon becomes the window. start is the shot's first frame, before the camera until then."""
    s['slab'] = morph(docked(1.), WINDOW, spring(f, start - 1, .30)); s['slab'].update(heat=cool(f, start + 2), edge=cool_edge(f, start + 2), ui=smooth(ramp(f, start + 1, start + 10)))
    s['dock'] = 1 - smooth(ramp(f, start - 2, start + 16)); s['ptr'] = ON_ICON; s['held'] = 0.; s['size'] = 0.
    s['cam'] = between(before, end, spring(f, start - 1.5, .21)); s['sweep'] = smooth(ramp(f, start + 20, start + 150))

def state(f, shot):
    """Everything about a frame. f may lie a little outside the shot, for motion blur."""
    s = dict(NIGHT); s['ui'] = int(clamp(f, 118, 1289)); s['icon'] = None; s['peak'] = 1.2; s['dock'] = 0.
    if shot == 'dock':
        s['cam'] = FIRST(f); s['dock'] = 1.; s['peak'] = DOCKPEAK; click(s, f, 78, 106)
        s['ptr'] = way(f, 0, 88, (3.6, OVER, .42), ON_ICON, .03); s['size'] = .36
    elif shot == 'open':
        opening(s, f, 120, FIRST(119), dict(HERO, w=HERO['w'] - .004 * (f - 120))); s['peak'] = mix(DOCKPEAK, 2.4, smooth(ramp(f, 122, 150)))
    elif shot == 'hosts':
        y = mix(190., 455., smooth(ramp(f, 314, 338)))
        s['cam'] = cam(at(100, y), -20., 2., 6.6 - .0008 * (f - 270), 100., .19, at(110, y)); s['slab'] = WINDOW; s['peak'] = 2.4
    elif shot == 'split':
        t = smooth(ramp(f, 434, 457)); s['slab'] = WINDOW
        s['cam'] = between(cam(at(975, 222), -13., 3., 9.2 - .001 * (f - 390), 90., .07, at(985, 200)), cam(at(1010, 456), -13., 3., 6.4 - .0011 * (f - 460), 90., .10, at(960, 460)), t)
    elif shot == 'swap':
        t = smooth(ramp(f, 602, 668)); s['slab'] = WINDOW
        s['cam'] = cam(at(955, mix(385., 330., t)), mix(16., 8., t), 3., 9.2, 85., .09, at(1000, mix(385., 330., t))); s['peak'] = 1.8
    elif shot == 'themes':
        s['cam'] = dict(FRONT, w=16.9 - .007 * (f - 720), yaw=-9., pitch=3.); s['slab'] = WINDOW; s['peak'] = 2.4
        for a, c, l in THEMES:
            if f >= a: s['theme'] = c; s['glow'] = l
    elif shot == 'run':
        s['cam'] = RUN(f - 900); s['slab'] = WINDOW
    elif shot == 'gone':
        # The window goes back into its icon in the dock. The same pointer goes there, and opens it again.
        t = spring(f, 966, .36); hot = smooth(ramp(f, 967, 978)); s['dock'] = smooth(ramp(f, 966, 988))
        if f < 1070:
            cooled = smooth(ramp(f, 984, 1010)); s['slab'] = morph(WINDOW, docked(), t); s['slab'].update(heat=hot * (1 - cooled), edge=max(IDLE * cooled, hot * (1 - cooled)), ui=1 - hot); s['lit'] = cooled
            x = max(0., (f - 984) / 9); s['burn'] = 1 - cooled; s['relief'] = max(.03, 1 - math.exp(-x) * math.cos(1.5 * x)); s['icon'] = 1442 if f >= 984 else None
        else: click(s, f, 1072, 1096)
        s['cam'] = between(FRONT, AGAIN(f), spring(f, 966, .15)); s['peak'] = mix(2.4, DOCKPEAK, smooth(ramp(f, 966, 1000)))
        s['ptr'] = None if f < 967 else (at(1257, 24)[0], -.14, at(1257, 24)[2]) if f < 1000 else way(f, 1008, 1084, (3.2, OVER, 2.7), ON_ICON, -.10); s['size'] = .19 if f < 1000 else .36
    elif shot == 'back':
        opening(s, f, 1110, AGAIN(1109), dict(FRONT, w=16.8 - .006 * (f - 1110))); s['peak'] = mix(DOCKPEAK, 2.4, smooth(ramp(f, 1112, 1140)))
    elif shot == 'done':
        s['cam'] = RUN(f - 1200); s['slab'] = WINDOW
    elif shot == 'icon':
        tile = slab(-2.6, 2.55, 3.2, 3.2, 3.2 * ROUND, 0., 0.); t = spring(f, 1259, .27); s['slab'] = morph(WINDOW, tile, t); s['slab']['ui'] = 1 - smooth(ramp(f, 1259.5, 1267.5))
        s['icon'] = f if f >= 1268 else None; s['lit'] = smooth(ramp(f, 1264, 1290))
        b = cam((-.62, 0., 2.42), 0., 6., 10.8 - .0022 * (min(f, 1512) - 1260), 70., .03, (-2.6, -.2, 2.55)); s['cam'] = between(FRONT, b, spring(f, 1259, .13))
        s['behind'] = mix((0., 0., ZC), (-1.4, 0., 2.9), t); s['wide'] = 1.; s['peak'] = mix(2.4, 1.7, t)
        # The icon goes back to its place in the dock, which is the first frame.
        if f >= HOME:
            u = smooth(ramp(f, HOME, 1546)); s['slab'] = morph(tile, docked(), u)
            s['slab'].update(x=mix(tile['x'], 0., smooth(ramp(f, HOME, 1536))), z=mix(tile['z'], DOCK_Z, smooth(ramp(f, HOME + 8, 1546))), y=mix(-.12, BACK, smooth(ramp(f, 1533, 1545))) * min(1., (f - HOME) / 12) + .04 * smooth(ramp(f, 1541, 1546)) * (1 - smooth(ramp(f, 1546, 1552)))); s['dock'] = smooth(ramp(f, HOME + 6, 1540)); s['cam'] = between(s['cam'], FIRST(f - END), smooth(ramp(f, HOME, 1558)))
            s['behind'] = mix(s['behind'], LOW, u); s['wide'] = 1 - u; s['peak'] = mix(1.7, DOCKPEAK, u)
    return s

LOW = (.2, 0., 1.3)                             # where the room's light is, behind the dock
SHOTS = [(0, 'dock'), (120, 'open'), (270, 'hosts'), (390, 'split'), (570, 'swap'), (720, 'themes'), (900, 'run'), (960, 'gone'), (1110, 'back'), (1200, 'done'), (1260, 'icon'), (END, '')]
def shot_at(f): return [n for a, n in SHOTS if f >= a][-1]

# ---- Blender
bpy.ops.wm.read_factory_settings(use_empty=True)
S = bpy.context.scene; C = S.collection
P = bpy.context.preferences; P.edit.keyframe_new_interpolation_type = 'LINEAR'
p = P.addons['cycles'].preferences; p.compute_device_type = 'OPTIX'; p.get_devices()
for d in p.devices: d.use = d.type == 'OPTIX'
S.render.engine = 'CYCLES'; cy = S.cycles; cy.device = 'GPU'; cy.samples = SPP; cy.use_adaptive_sampling = True; cy.adaptive_threshold = .008; cy.adaptive_min_samples = min(64, SPP)
cy.use_denoising = True; cy.denoiser = 'OPENIMAGEDENOISE'; cy.denoising_prefilter = 'ACCURATE'; cy.denoising_input_passes = 'RGB_ALBEDO_NORMAL'
try: cy.denoising_use_gpu = True
except Exception: pass
cy.max_bounces = 5; cy.sample_clamp_indirect = 6; cy.blur_glossy = .3
S.render.resolution_x, S.render.resolution_y, S.render.resolution_percentage = 2560, 1440, RES
S.render.use_persistent_data = True; S.render.use_motion_blur = True; S.render.motion_blur_shutter = .5
S.view_settings.view_transform = 'Raw'
im = S.render.image_settings; im.file_format = 'OPEN_EXR'; im.color_mode = 'RGB'; im.color_depth = '16'; im.exr_codec = 'DWAA'

def material(name):
    m = bpy.data.materials.new(name); m.use_nodes = True; t = m.node_tree; return m, t, t.nodes['Principled BSDF']
def node(t, kind, **kw):
    n = t.nodes.new(kind)
    for k, v in kw.items(): setattr(n, k, v)
    return n
def value(t, v): n = node(t, 'ShaderNodeValue'); n.outputs[0].default_value = v; return n.outputs[0]
def maths(t, op, a, b=0.):
    n = node(t, 'ShaderNodeMath', operation=op)
    for i, x in enumerate((a, b)):
        if isinstance(x, bpy.types.NodeSocket): t.links.new(x, n.inputs[i])
        else: n.inputs[i].default_value = x
    return n.outputs[0]
def mixed(t, by, a, b):
    n = node(t, 'ShaderNodeMix', data_type='RGBA'); t.links.new(by, n.inputs['Factor'])
    for x, i in ((a, 6), (b, 7)):
        if isinstance(x, bpy.types.NodeSocket): t.links.new(x, n.inputs[i])
        else: n.inputs[i].default_value = (*x, 1)
    return n.outputs[2]

# The slab: a rounded rectangle whose points are sums of its width, height and corners, so each can be a shape key.
D, B, ARC = .2, .045, 14
rings = [(B, -D / 2)] + [(B * (1 - math.sin(a)), -D / 2 + B * (1 - math.cos(a))) for a in (math.radians(x) for x in (22.5, 45, 67.5, 90))]
rings += [(i, -y) for i, y in reversed(rings)]
turn = [(sx, sz, math.radians(q + 90 * k / ARC)) for sx, sz, q in ((1, 1, 0), (-1, 1, 90), (-1, -1, 180), (1, -1, 270)) for k in range(ARC + 1)]
n = len(turn); base, kw, kh, kr = [], [], [], []
for inset, y in rings:
    for sx, sz, a in turn:
        c, z = math.cos(a), math.sin(a)
        base.append((-c * inset, y, -z * inset)); kw.append((sx / 2, 0, 0)); kh.append((0, 0, sz / 2)); kr.append((c - sx, 0, z - sz))
faces = [tuple(range(n))] + [(j * n + i, (j + 1) * n + i, (j + 1) * n + (i + 1) % n, j * n + (i + 1) % n) for j in range(len(rings) - 1) for i in range(n)] + [tuple(range((len(rings) - 1) * n, len(rings) * n))[::-1]]
me = bpy.data.meshes.new('slab'); me.from_pydata(base, [], [f[::-1] for f in faces]); me.update()
for i, pl in enumerate(me.polygons): pl.material_index = 0 if i == 0 else 1; pl.use_smooth = 0 < i < len(me.polygons) - 1
SL = bpy.data.objects.new('slab', me); C.objects.link(SL); SL.shape_key_add(name='base')
SCALE = dict(w=20., h=20., r=2.)
for k, d in (('w', kw), ('h', kh), ('r', kr)):
    key = SL.shape_key_add(name=k)
    key.data.foreach_set('co', (np.array(base) + np.array(d) * SCALE[k]).ravel()); key.slider_max = 1
m, t, b = material('face'); me.materials.append(m)
co = node(t, 'ShaderNodeTexCoord').outputs['Object']; sep = node(t, 'ShaderNodeSeparateXYZ'); t.links.new(co, sep.inputs[0])
FW, FH = value(t, W), value(t, H); uv = node(t, 'ShaderNodeCombineXYZ')
t.links.new(maths(t, 'ADD', maths(t, 'DIVIDE', sep.outputs[0], FW), .5), uv.inputs[0]); t.links.new(maths(t, 'ADD', maths(t, 'DIVIDE', sep.outputs[2], FH), .5), uv.inputs[1])
TEX = node(t, 'ShaderNodeTexImage', extension='EXTEND', interpolation='Linear'); t.links.new(uv.outputs[0], TEX.inputs[0])
def scaled(t, c, k):
    n = node(t, 'ShaderNodeVectorMath', operation='SCALE'); t.links.new(c, n.inputs[0]); t.links.new(k, n.inputs['Scale']); return n.outputs[0]
def rgb(t, c=(0, 0, 0)): n = node(t, 'ShaderNodeRGB'); n.outputs[0].default_value = (*c, 1); return n.outputs[0]
def by_ray(t, seen, cast):
    r = node(t, 'ShaderNodeLightPath').outputs['Is Camera Ray']; return maths(t, 'ADD', maths(t, 'MULTIPLY', r, seen), maths(t, 'MULTIPLY', maths(t, 'SUBTRACT', 1., r), cast))
SHOW, SPILL, HOT, CAST = value(t, 1.), value(t, 4.), rgb(t), value(t, 8.)
total = node(t, 'ShaderNodeVectorMath', operation='ADD'); t.links.new(scaled(t, TEX.outputs[0], maths(t, 'MULTIPLY', SHOW, by_ray(t, 1., SPILL))), total.inputs[0]); t.links.new(scaled(t, HOT, by_ray(t, 1., CAST)), total.inputs[1])
t.links.new(total.outputs[0], b.inputs['Emission Color']); b.inputs['Emission Strength'].default_value = 1
b.inputs['Base Color'].default_value = (.004, .004, .005, 1); b.inputs['Roughness'].default_value = .7; b.inputs['Specular IOR Level'].default_value = .15; SHEEN = b.inputs['Specular IOR Level']
m, t2, b2 = material('edge'); me.materials.append(m)
HOT2 = rgb(t2); t2.links.new(scaled(t2, HOT2, by_ray(t2, .8, 8.)), b2.inputs['Emission Color']); b2.inputs['Emission Strength'].default_value = 1
EDGE = b2.inputs['Base Color']; EDGE.default_value = (.045, .047, .052, 1); b2.inputs['Metallic'].default_value = 1.; b2.inputs['Roughness'].default_value = .40

# The floor
bpy.ops.mesh.primitive_plane_add(size=600); FL = bpy.context.object
m, tf, bf = material('floor'); FL.data.materials.append(m)
g = node(tf, 'ShaderNodeTexNoise'); g.inputs['Scale'].default_value = 28; g.inputs['Detail'].default_value = 6; tc = node(tf, 'ShaderNodeTexCoord'); tf.links.new(tc.outputs['Object'], g.inputs['Vector'])
bu = node(tf, 'ShaderNodeBump'); bu.inputs['Strength'].default_value = .10; bu.inputs['Distance'].default_value = .02; tf.links.new(g.outputs['Fac'], bu.inputs['Height']); tf.links.new(bu.outputs[0], bf.inputs['Normal'])
def pool(t, x, z):
    """The wall's light at a place: brightest behind the window and falling off."""
    dx = maths(t, 'DIVIDE', maths(t, 'SUBTRACT', x, PX), PW); dz = maths(t, 'DIVIDE', maths(t, 'SUBTRACT', z, PZ), PH)
    q = maths(t, 'ADD', maths(t, 'MULTIPLY', dx, dx), maths(t, 'MULTIPLY', dz, dz)); g = maths(t, 'POWER', 2.71828, maths(t, 'MULTIPLY', maths(t, 'MULTIPLY', q, q), -1.))
    n = node(t, 'ShaderNodeVectorMath', operation='ADD'); t.links.new(scaled(t, LAMP, maths(t, 'MULTIPLY', g, PEAK)), n.inputs[0]); t.links.new(scaled(t, tint, BASE), n.inputs[1]); return n.outputs[0]
rooms = []
def room(t, x, z):
    global PX, PZ, PW, PH, PEAK, BASE, LAMP, tint
    PX, PZ, PW, PH, PEAK, BASE = (value(t, v) for v in (0., 4., 9., 5., 1., 0.)); tint, LAMP = rgb(t), rgb(t); rooms.append((PX, PZ, PW, PH, PEAK, BASE, tint, LAMP)); return pool(t, x, z)
WALL_Y = 14.
geo = node(tf, 'ShaderNodeNewGeometry').outputs['Position']; pos = node(tf, 'ShaderNodeSeparateXYZ'); tf.links.new(geo, pos.inputs[0])
far = node(tf, 'ShaderNodeMapRange', interpolation_type='SMOOTHERSTEP'); tf.links.new(pos.outputs[1], far.inputs['Value']); far.inputs['From Min'].default_value = 1.; far.inputs['From Max'].default_value = WALL_Y
em = node(tf, 'ShaderNodeEmission'); tf.links.new(room(tf, pos.outputs[0], maths(tf, 'MULTIPLY', maths(tf, 'SUBTRACT', pos.outputs[1], WALL_Y), .35)), em.inputs[0])
mx = node(tf, 'ShaderNodeMixShader'); tf.links.new(far.outputs[0], mx.inputs[0]); tf.links.new(bf.outputs[0], mx.inputs[1]); tf.links.new(em.outputs[0], mx.inputs[2]); tf.links.new(mx.outputs[0], tf.nodes['Material Output'].inputs[0])
bpy.ops.mesh.primitive_plane_add(size=400, location=(0, WALL_Y, 0), rotation=(math.pi / 2, 0, 0)); WA = bpy.context.object
m, tw, bw = material('wall'); WA.data.materials.append(m); geo = node(tw, 'ShaderNodeNewGeometry').outputs['Position']; pos = node(tw, 'ShaderNodeSeparateXYZ'); tw.links.new(geo, pos.inputs[0])
em = node(tw, 'ShaderNodeEmission'); tw.links.new(room(tw, pos.outputs[0], pos.outputs[2]), em.inputs[0]); tw.links.new(em.outputs[0], tw.nodes['Material Output'].inputs[0])
world = bpy.data.worlds.new('w'); S.world = world; world.use_nodes = True; BG = world.node_tree.nodes['Background']

def lamp(loc, to, w, h, energy, tint=(1, 1, 1), only=None, seen=True):
    l = bpy.data.lights.new('lamp', 'AREA'); l.shape = 'RECTANGLE'; l.size = w; l.size_y = h; l.energy = energy; l.color = tint
    o = bpy.data.objects.new('lamp', l); C.objects.link(o); o.location = loc; o.rotation_euler = (Vector(to) - Vector(loc)).to_track_quat('-Z', 'Y').to_euler(); o.visible_camera = False; o.visible_glossy = seen
    if only is not None: o.light_linking.receiver_collection = only
    return o
SLABS = bpy.data.collections.new('slabs'); SLABS.objects.link(SL)
STRIP = lamp((0, 5.5, 13.5), (0, 0, 7), 16, 2.5, 420, (.86, .92, 1), SLABS)
SIDES = [lamp((x, 3.5, 5), (0, 0, 4), 1., 7, 90, (.86, .92, 1), SLABS) for x in (-15, 15)]

# The dock: a bar, and icons of nothing in particular beside ours. It comes out of the floor.
def paint(name, c, rough=.45, shine=.4, light=0.):
    m, t, b = material(name); b.inputs['Base Color'].default_value = (*c, 1); b.inputs['Roughness'].default_value = rough; b.inputs['Specular IOR Level'].default_value = shine
    if light: b.inputs['Emission Color'].default_value = (*c, 1); b.inputs['Emission Strength'].default_value = light
    return m
def solid(name, verts, faces, mat, parent, at=(0, 0, 0), lit=True):
    q = bpy.data.meshes.new(name); q.from_pydata(verts, [], faces); q.update(); q.materials.append(mat)
    o = bpy.data.objects.new(name, q); C.objects.link(o); o.parent = parent; o.location = at
    if lit: SLABS.objects.link(o)
    return o
def plate(name, w, h, r, d, mat, parent, at=(0, 0, 0), edge=.03):
    """A rounded rectangle like the slab, of any size and thickness."""
    v = [(sx * w / 2 + (math.cos(a) - sx) * r - math.cos(a) * i * edge / B, y * d / D, sz * h / 2 + (math.sin(a) - sz) * r - math.sin(a) * i * edge / B) for i, y in rings for sx, sz, a in turn]
    o = solid(name, v, [f[::-1] for f in faces], mat, parent, at); o.data.polygons.foreach_set('use_smooth', [0 < i < len(faces) - 1 for i in range(len(faces))]); return o
def wire(name, pts, thick, mat, parent, closed=False):
    cu = bpy.data.curves.new(name, 'CURVE'); cu.dimensions = '3D'; cu.bevel_depth = thick; cu.bevel_resolution = 4; cu.use_fill_caps = True; q = cu.splines.new('POLY'); q.points.add(len(pts) - 1); q.use_cyclic_u = closed
    for a, (x, z) in zip(q.points, pts): a.co = (x, 0, z, 1)
    cu.materials.append(mat); o = bpy.data.objects.new(name, cu); C.objects.link(o); SLABS.objects.link(o); o.parent = parent; return o
DOCK = bpy.data.objects.new('dock', None); C.objects.link(DOCK)
plate('bar', 4 * STEP + TILE + .42, TILE + .42, .40, .10, paint('bar', (.050, .054, .064), .34, .4), DOCK, (0, BACK + .16, DOCK_Z))
GLYPH = paint('glyph', (.52, .55, .60), .5, .3)
def neighbor(i, c):
    e = bpy.data.objects.new('neighbor', None); C.objects.link(e); e.parent = DOCK; e.location = (i * STEP, BACK, DOCK_Z)
    plate('tile', TILE, TILE, TILE * ROUND, .2, paint('tile', c, .42), e); g = bpy.data.objects.new('glyph', None); C.objects.link(g); g.parent = e; g.location = (0, -.10, 0); return g
circle = lambda rx, ry, a=0, b=360, m=48: [(rx * math.cos(math.radians(a + (b - a) * k / m)), ry * math.sin(math.radians(a + (b - a) * k / m))) for k in range(m + (b - a < 360))]
g = neighbor(-2, (.045, .085, .16)); plate('tab', .26, .16, .04, .05, GLYPH, g, (-.13, 0, .17), .01); plate('folder', .56, .38, .05, .07, GLYPH, g, (0, -.01, -.03), .012)
g = neighbor(-1, (.040, .120, .110)); wire('g', circle(.27, .27), .019, GLYPH, g, True); wire('g', circle(.12, .27), .015, GLYPH, g, True); wire('g', [(-.27, 0), (.27, 0)], .015, GLYPH, g); wire('g', [(-.235, .135), (.235, .135)], .012, GLYPH, g); wire('g', [(-.235, -.135), (.235, -.135)], .012, GLYPH, g)
g = neighbor(1, (.170, .120, .045))
for k, w in enumerate((.50, .42, .50, .28)): plate('line', w, .055, .027, .05, GLYPH, g, ((w - .50) / 2, 0, .20 - .133 * k), .01)
g = neighbor(2, (.100, .105, .125))
for k, x in enumerate((.12, -.10, .05)): z = .18 - .18 * k; plate('line', .54, .035, .017, .04, GLYPH, g, (0, 0, z), .008); plate('knob', .13, .13, .064, .09, GLYPH, g, (x, -.01, z), .02)

BESIDE = bpy.data.collections.new('beside')
for o in DOCK.children_recursive:
    if o.type != 'EMPTY': BESIDE.objects.link(o)
FILL = lamp((-3, -7, 6), (0, 0, DOCK_Z), 6, 3, 300, (.92, .95, 1), BESIDE, seen=False)

# The pointer, as app/demo/film.blood draws it: dark with a white border. Its tip is at its place.
ARROW = [(0, 0), (0, -16.8), (3.9, -13.2), (6.4, -19), (9, -17.9), (6.5, -12.2), (11.8, -12.2)]
def wider(p, by):
    out = []
    for i in range(len(p)):
        a, b, c = (np.array(p[(i + k) % len(p)], float) for k in (-1, 0, 1)); u, v = (b - a) / np.linalg.norm(b - a), (c - b) / np.linalg.norm(c - b); m, q = np.array((-u[1], u[0])), np.array((-v[1], v[0])); s = m + q
        out.append(tuple(b - s * by / max(.35, (1 + m @ q))))
    return out
def cut_out(name, p, y, d, mat, parent):
    k = len(p); o = solid(name, [(x / 19, y, z / 19) for x, z in p] + [(x / 19, y + d, z / 19) for x, z in p], [tuple(range(k)), tuple(range(2 * k - 1, k - 1, -1))] + [(i, i + k, (i + 1) % k + k, (i + 1) % k) for i in range(k)], mat, parent, lit=False)
    e = o.modifiers.new('round', 'BEVEL'); e.width = .018; e.segments = 3; e.limit_method = 'ANGLE'; return o
PTR = bpy.data.objects.new('pointer', None); C.objects.link(PTR)
POINTER = [cut_out('border', wider(ARROW, 1.35), 0., .05, paint('border', (.92, .93, .95), .5, 0., .95), PTR), cut_out('arrow', ARROW, -.012, .03, paint('arrow', (.010, .011, .014), .5, .1, .3), PTR)]

for o in POINTER: o.visible_glossy = False
CA = bpy.data.objects.new('cam', bpy.data.cameras.new('cam')); C.objects.link(CA); S.camera = CA; CA.data.dof.use_dof = True; CA.data.clip_end = 2000; CA.rotation_mode = 'QUATERNION'
CA.data.dof.aperture_blades = 0
def pose(c):
    y, q = math.radians(c['yaw']), math.radians(c['pitch']); d = c['w'] * c['lens'] / 36; T = Vector(c['t'])
    loc = T + d * Vector((math.sin(y) * math.cos(q), -math.cos(y) * math.cos(q), math.sin(q)))
    view = (T - loc).normalized(); return loc, view.to_track_quat('-Z', 'Y'), max(.1, (Vector(c['focus']) - loc).dot(view))

exec(open(os.path.join(HERE, 'icon.py')).read())

picture = [None]
def show(n):
    path = os.path.abspath(os.path.join(UI, f'f{n:05d}.png'))
    if not os.path.exists(path):
        have = sorted(int(x[1:6]) for x in os.listdir(UI) if x.endswith('.png')); path = os.path.abspath(os.path.join(UI, f'f{min(have, key=lambda h: abs(h - n)):05d}.png'))
    if picture[0] and picture[0].filepath == path: return
    old = picture[0]; picture[0] = bpy.data.images.load(path); TEX.image = picture[0]
    if old: bpy.data.images.remove(old)

def light_room(s, f, shot):
    c = s.get('theme'); base = 0.; dim = s.get('dim', 1.); peak = s.get('peak', 1.) * dim
    if c == 'light': s.update(room=(.93, .94, .955), floor=(.50, .505, .52), rough=.42, spill=.6, strip=.25); edge = (.62, .63, .65); base, peak = .40, .22
    elif c: k = lin(c); s.update(room=tuple(x * .9 + .002 for x in k), floor=tuple(x * .6 for x in k), rough=.3, spill=4., strip=.9); edge = tuple(.05 + x * .6 for x in k); base, peak = .45, 1.25; s['lamp'] = tuple(.13 * x + .3 * y for x, y in zip(lin(s['glow']), k))
    else: edge = (.20, .207, .225)
    BG.inputs[0].default_value = (*(x * base for x in s['room']), 1); BG.inputs[1].default_value = 1
    bf.inputs['Base Color'].default_value = (*s['floor'], 1); bf.inputs['Roughness'].default_value = s['rough']; EDGE.default_value = (*edge, 1)
    # The pool of light sits behind the window as the camera sees it.
    loc, _, _ = pose(s['cam']); k = clamp((s['slab']['w'] - TILE) / (W - TILE)); wide = s.get('wide', k); T = Vector(s.get('behind') or mix(LOW, (0., 0., ZC), k)); q = (WALL_Y - loc.y) / (T.y - loc.y); hit = loc + (T - loc) * q
    for r in rooms:
        for sock, v in zip(r[:6], (hit.x, max(1.5, hit.z), 14. if c == 'light' else mix(4.5, 12., wide), 9. if c == 'light' else mix(2.5, 7., wide), peak, base)): sock.default_value = v
        r[6].default_value = (*s['room'], 1); r[7].default_value = (*(s.get('lamp') or s['room']), 1)
    SHEEN.default_value = 0. if c == 'light' else .15
    STRIP.data.energy = 900 * s['strip'] * dim; sweep = s.get('sweep'); STRIP.data.size = 16 if sweep is None else 7; STRIP.location.x = 0. if sweep is None else mix(-13., 13., sweep)
    for o in SIDES: o.data.energy = 240 * s['strip'] * dim

done = 0; began = time.time()
todo = [f for f in frames() if not os.path.exists(os.path.join(OUT, f'{f:05d}.exr')) or '--again' in A]
for f in todo:
    shot = shot_at(f); s = state(f, shot)
    for o in (CA, CA.data, SL, SL.data.shape_keys, HUB, DOCK, PTR): o.animation_data_clear()
    for g in (f - 1, f, f + 1):
        q = state(g, shot); loc, rot, far = pose(q['cam']); CA.location, CA.rotation_quaternion = loc, rot; CA.data.lens = q['cam']['lens']
        for k in ('location', 'rotation_quaternion'): CA.keyframe_insert(k, frame=g)
        CA.data.keyframe_insert('lens', frame=g)
        a = q['slab']; SL.location = (a['x'], a['y'], a['z']); SL.keyframe_insert('location', frame=g)
        for k in 'whr': kb = SL.data.shape_keys.key_blocks[k]; kb.value = a[k] / SCALE[k]; kb.keyframe_insert('value', frame=g)
        DOCK.location = (0, 0, -1.8 * (1 - q['dock'])); DOCK.keyframe_insert('location', frame=g); hub_at(q)
        for k in ('location', 'scale'): HUB.keyframe_insert(k, frame=g)
        PTR.location = q.get('ptr') or s.get('ptr') or (0, 0, -9); PTR.scale = (max(1e-4, q.get('size', 0.) * (1 - .07 * q.get('held', 0.))),) * 3
        for k in ('location', 'scale'): PTR.keyframe_insert(k, frame=g)
    loc, rot, far = pose(s['cam']); CA.data.dof.focus_distance = far; CA.data.dof.aperture_fstop = s['cam']['lens'] / 1000 / (2 * max(1e-5, s['cam']['ap']))
    a = s['slab']; warm = lambda h: (*(2. * e * h ** p for e, p in zip(EMBER, (1., 1.6, 2.2))), 1)
    FW.default_value, FH.default_value = a['w'], a['h']; HOT.default_value, HOT2.default_value = warm(a['heat']), warm(a['edge']); SHOW.default_value = a['ui']
    SPILL.default_value = s['spill']; light_room(s, f, shot); show(s['ui'])
    for o in DOCK.children_recursive: o.hide_render = s['dock'] <= 0
    for o in POINTER: o.hide_render = not s.get('ptr') or s['size'] < .01
    icon(s)
    S.frame_set(f); S.render.filepath = os.path.join(OUT, f'{f:05d}.exr'); bpy.ops.render.render(write_still=True); done += 1
    if done % 20 == 0 or f == todo[-1]: print(f'AT {f} {done}/{len(todo)} {(time.time() - began) / done:.2f}s a frame', flush=True)
