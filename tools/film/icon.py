# The icon as an object of its own, run inside stage.py. Materials and lights are those of tools/icon/render.py.
IK = 3.2 / 4.48                                  # the tile is 4.48 units wide in the icon's own space
HUB = bpy.data.objects.new('hub', None); C.objects.link(HUB); HUB.rotation_euler = (math.pi / 2, 0, 0)
def hub_at(s): a = s['slab']; k = IK * a['w'] / 3.2; HUB.location = (a['x'], a['y'] - D / 2 - .002, a['z']); HUB.scale = (k, IK * a['h'] / 3.2, k * s.get('relief', 1.))
BURN = []                                        # the whole icon glows like the slab when it opens
ICONS = bpy.data.collections.new('icons')
SUN = [(0, 'ffc21f'), (.18, 'ff931f'), (.36, 'ff5a2a'), (.53, 'ea3a72'), (.70, 'c743c0'), (.86, '9a4cf0'), (1, '8659ff')]
def sunset_fields(xs, ys, N):
    M1 = np.array([[.4122214708, .5363325363, .0514459929], [.2119034982, .6806995451, .1073969566], [.0883024619, .2817188376, .6299787005]])
    M2 = np.array([[.2104542553, .7936177850, -.0040720468], [1.9779984951, -2.4285922050, .4505937099], [.0259040371, .7827717662, -.8086757660]])
    c = np.array([lin(h) for _, h in SUN]); lab = np.cbrt(c @ M1.T) @ M2.T; a = math.radians(30)
    along = lambda x, y: -x * math.sin(a) + y * math.cos(a); s, e = along(268, 70), along(190, 430)
    q = np.clip((along((xs + .5) * 512 / N, (ys + .5) * 512 / N) - s) / (e - s), 0, 1)
    m = np.stack([np.interp(q, [k for k, _ in SUN], lab[:, i]) for i in range(3)], -1); rgb = np.clip(((m @ np.linalg.inv(M2).T) ** 3) @ np.linalg.inv(M1).T, 0, 1)
    return dict(red=rgb[..., 0], green=rgb[..., 1], blue=rgb[..., 2])
def attr(t, name): n = node(t, 'ShaderNodeAttribute', attribute_name=name); return n.outputs['Fac']
def mixf(t, by, a, b, to):
    n = node(t, 'ShaderNodeMix', data_type='FLOAT'); t.links.new(attr(t, by), n.inputs['Factor']); n.inputs[2].default_value = a; n.inputs[3].default_value = b; t.links.new(n.outputs[0], to)
MT, tq, bq = material('tile'); bq.inputs['Roughness'].default_value = .42
tq.links.new(mixed(tq, attr(tq, 'hole'), (.0022, .0022, .0022), (0, 0, 0)), bq.inputs['Base Color']); mixf(tq, 'hole', .45, 0., bq.inputs['Specular IOR Level'])
def burning(t): v = value(t, 0.); BURN.append(v); return v
tq.links.new(scaled(tq, rgb(tq, tuple(2. * e for e in EMBER)), burning(tq)), bq.inputs['Emission Color']); bq.inputs['Emission Strength'].default_value = 1
MB, tb, bb = material('blood'); hue = node(tb, 'ShaderNodeCombineColor')
for i, k in enumerate(('red', 'green', 'blue')): tb.links.new(attr(tb, k), hue.inputs[i])
half = node(tb, 'ShaderNodeValue'); half.outputs[0].default_value = .94; deep = mixed(tb, half.outputs[0], hue.outputs[0], (.001, .0005, .001))
tb.links.new(mixed(tb, attr(tb, 'dark'), hue.outputs[0], deep), bb.inputs['Base Color'])
mixf(tb, 'matte', .16, .6, bb.inputs['Roughness']); mixf(tb, 'matte', 1., 0., bb.inputs['Coat Weight']); mixf(tb, 'matte', .5, .15, bb.inputs['Specular IOR Level'])
bb.inputs['Coat Roughness'].default_value = .02; bb.inputs['Coat IOR'].default_value = 1.45; bb.inputs['Subsurface Weight'].default_value = .06
bb.inputs['Subsurface Radius'].default_value = (.3, .3, .3); bb.inputs['Subsurface Scale'].default_value = .25 * IK
glow = mixed(tb, attr(tb, 'hot'), (1, .022, .016), (1, .42, .12)); own = scaled(tb, glow, maths(tb, 'ADD', maths(tb, 'MULTIPLY', attr(tb, 'light'), 1.1), maths(tb, 'MULTIPLY', attr(tb, 'hot'), 7.)))
tb.links.new(mixed(tb, burning(tb), own, tuple(2. * e for e in EMBER)), bb.inputs['Emission Color']); bb.inputs['Emission Strength'].default_value = 1
def icon_lamp(loc, to, w, h, energy, tint=(1, 1, 1), seen=False):
    l = bpy.data.lights.new('icon lamp', 'AREA'); l.shape = 'ELLIPSE' if seen else 'RECTANGLE'; l.size = w; l.size_y = h; l.energy = energy; l.color = tint
    o = bpy.data.objects.new('icon lamp', l); o.location = loc; o.visible_glossy = seen; o.visible_camera = False; C.objects.link(o); o.parent = HUB
    o.rotation_euler = (Vector(to) - Vector(loc)).to_track_quat('-Z', 'Y').to_euler(); o.light_linking.receiver_collection = ICONS; o['energy'] = energy; return o
LAMPS = [icon_lamp((-5, 5.75, 4), (0, .2, .3), 1.05, 3.2, 440, seen=True), icon_lamp((6.4, -.8, 1.1), (0, -.4, .3), 1.6, 9, 380, (1, .92, .9)),
         icon_lamp((0, -6, 2.6), (0, -.6, 0), 5, .7, 70, (.8, .75, 1)), icon_lamp((0, 1.5, 9), (0, 0, 0), 5, 5, 290)]
parts_, last_ = [], [None]
def surface(name, z, xs, ys, N, values, mat, keep=None):
    pts = np.stack([(xs + .5) * 5.12 / N - 2.56, 2.56 - (ys + .5) * 5.12 / N, z / 100], -1).reshape(-1, 3).astype('f4'); i = (ys[:-1, :-1] * N + xs[:-1, :-1]).ravel()
    quads = np.stack([i, i + N, i + N + 1, i + 1], -1)
    if keep is not None: quads = quads[keep.ravel()[quads].any(1)]
    mesh = bpy.data.meshes.new(name); mesh.vertices.add(len(pts)); mesh.vertices.foreach_set('co', pts.ravel()); mesh.loops.add(quads.size); mesh.loops.foreach_set('vertex_index', quads.ravel().astype('i4'))
    mesh.polygons.add(len(quads)); mesh.polygons.foreach_set('loop_start', np.arange(0, quads.size, 4, dtype='i4')); mesh.polygons.foreach_set('use_smooth', np.ones(len(quads), bool)); mesh.update(calc_edges=True)
    for k, v in values.items(): mesh.attributes.new(k, 'FLOAT', 'POINT').data.foreach_set('value', v.ravel().astype('f4'))
    mesh.materials.append(mat); o = bpy.data.objects.new(name, mesh); C.objects.link(o); ICONS.objects.link(o); o.parent = HUB; parts_.append(o)
def icon(s):
    f = s['icon']; on = f is not None
    for l in LAMPS: l.hide_render = not on
    if on:
        for v in BURN: v.node.outputs[0].default_value = s.get('burn', 0.)
        for l in LAMPS: l.data.energy = l['energy'] * (IK * s['slab']['w'] / 3.2) ** 2 * s.get('lit', 1.)
        have = sorted(int(x[:5]) for x in os.listdir('shapes') if x.endswith('.npz')); pick = max([x for x in have if x <= f] or have[:1])
        if last_[0] != pick:
            for o in parts_: bpy.data.meshes.remove(o.data)
            parts_.clear(); last_[0] = pick; data = {k: v.astype('f4') for k, v in np.load(f'shapes/{pick:05d}.npz').items()}; N = data['z'].shape[0]; ys, xs = np.mgrid[0:N, 0:N]
            px, py = np.abs((xs + .5) * 512 / N - 256) - 120, np.abs((ys + .5) * 512 / N - 256) - 120
            border = 104 - (np.hypot(np.maximum(px, 0), np.maximum(py, 0)) + np.minimum(np.maximum(px, py), 0))
            surface('tile', data['tile'] - 6 * np.minimum(np.clip(1 - border / 7, 0, None), 1.6) ** 2, xs, ys, N, dict(hole=data['hole']), MT, border > -.5)
            v = {k: data[k] for k in ('dark', 'light', 'matte', 'hot')}; v.update(sunset_fields(xs, ys, N)); surface('blood', data['z'], xs, ys, N, v, MB, data['z'] > -50)
    for o in parts_: o.hide_render = not on
