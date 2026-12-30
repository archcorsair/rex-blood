"""Renders a shape from shape.py in Blender: blender -b --factory-startup -P render.py -- NAME.npz COLOR OUT.png SIZE SAMPLES
COLOR is sunset or crimson."""
import bpy, math, sys
import numpy as np
from mathutils import Vector

source, color, out, size, samples = sys.argv[sys.argv.index("--") + 1:][:5]
# side, top: the light from the side and from above. scatter: how much light goes through the blood.
LOOK = dict(sunset=dict(side=380, top=290, scatter=.06), crimson=dict(side=150, top=165, scatter=.35))[color]
CRIMSON = (.40, .0022, .011)
# Gold at the upper right to violet at the lower left, mixed in OKLab.
SUNSET = [(0, "ffc21f"), (.18, "ff931f"), (.36, "ff5a2a"), (.53, "ea3a72"), (.70, "c743c0"), (.86, "9a4cf0"), (1, "8659ff")]
sunset = color == "sunset"

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
data = np.load(source)
N = data["z"].shape[0]
ys, xs = np.mgrid[0:N, 0:N]


def surface(name, z, values, keep=None):
    """A mesh from a height field, with more fields as attributes of its points."""
    points = np.stack([(xs + .5) * 5.12 / N - 2.56, 2.56 - (ys + .5) * 5.12 / N, z / 100], -1).reshape(-1, 3).astype("f4")
    i = (ys[:-1, :-1] * N + xs[:-1, :-1]).ravel()
    quads = np.stack([i, i + N, i + N + 1, i + 1], -1)
    if keep is not None: quads = quads[keep.ravel()[quads].any(1)]
    mesh = bpy.data.meshes.new(name)
    mesh.vertices.add(len(points)); mesh.vertices.foreach_set("co", points.ravel())
    mesh.loops.add(quads.size); mesh.loops.foreach_set("vertex_index", quads.ravel().astype("i4"))
    mesh.polygons.add(len(quads)); mesh.polygons.foreach_set("loop_start", np.arange(0, quads.size, 4, dtype="i4"))
    mesh.polygons.foreach_set("use_smooth", np.ones(len(quads), bool)); mesh.update(calc_edges=True)
    for k, v in values.items(): mesh.attributes.new(k, "FLOAT", "POINT").data.foreach_set("value", v.ravel().astype("f4"))
    scene.collection.objects.link(bpy.data.objects.new(name, mesh))
    m = bpy.data.materials.new(name); m.use_nodes = True; mesh.materials.append(m)
    return m.node_tree, m.node_tree.nodes["Principled BSDF"].inputs

def attribute(tree, name):
    n = tree.nodes.new("ShaderNodeAttribute"); n.attribute_name = name
    return n.outputs["Fac"]

def blend(tree, by, a, b, to=None):
    """Mixes two values, colors or outputs of nodes by an attribute."""
    colors = not all(isinstance(v, (int, float)) for v in (a, b))
    n = tree.nodes.new("ShaderNodeMix"); n.data_type = "RGBA" if colors else "FLOAT"
    if isinstance(by, str): tree.links.new(attribute(tree, by), n.inputs["Factor"])
    else: n.inputs["Factor"].default_value = by
    for v, i in ((a, 6 if colors else 2), (b, 7 if colors else 3)):
        if isinstance(v, bpy.types.NodeSocket): tree.links.new(v, n.inputs[i])
        else: n.inputs[i].default_value = v
    result = n.outputs[2 if colors else 0]
    if to: tree.links.new(result, to)
    return result

def sunset_fields():
    M1 = np.array([[.4122214708, .5363325363, .0514459929], [.2119034982, .6806995451, .1073969566], [.0883024619, .2817188376, .6299787005]])
    M2 = np.array([[.2104542553, .7936177850, -.0040720468], [1.9779984951, -2.4285922050, .4505937099], [.0259040371, .7827717662, -.8086757660]])
    c = np.array([[int(h[i:i + 2], 16) / 255 for i in (0, 2, 4)] for _, h in SUNSET])
    lab = np.cbrt(np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055)**2.4) @ M1.T) @ M2.T
    a = math.radians(30); along = lambda x, y: -x * math.sin(a) + y * math.cos(a)
    start, end = along(268, 70), along(190, 430)
    t = np.clip((along((xs + .5) * 512 / N, (ys + .5) * 512 / N) - start) / (end - start), 0, 1)
    mixed = np.stack([np.interp(t, [s for s, _ in SUNSET], lab[:, i]) for i in range(3)], -1)
    rgb = np.clip(((mixed @ np.linalg.inv(M2).T)**3) @ np.linalg.inv(M1).T, 0, 1)
    return dict(red=rgb[..., 0], green=rgb[..., 1], blue=rgb[..., 2])


# The black tile, with a rolled edge. It is dull and black where the drop lies in it.
px, py = np.abs((xs + .5) * 512 / N - 256) - 120, np.abs((ys + .5) * 512 / N - 256) - 120
border = 104 - (np.hypot(np.maximum(px, 0), np.maximum(py, 0)) + np.minimum(np.maximum(px, py), 0))
tree, tile = surface("tile", data["tile"] - 6 * np.minimum(np.clip(1 - border / 7, 0, None), 1.6)**2, dict(hole=data["hole"]))
tile["Roughness"].default_value = .42
blend(tree, "hole", (.0022, .0022, .0022, 1), (0, 0, 0, 1), tile["Base Color"])
blend(tree, "hole", .45, 0., tile["Specular IOR Level"])

# The blood.
fields = {k: data[k] for k in ("dark", "light", "matte")}
if sunset: fields.update(sunset_fields())
tree, blood = surface("blood", data["z"], fields, keep=data["z"] > -50)
if sunset:
    n = tree.nodes.new("ShaderNodeCombineColor")
    for i, k in enumerate(("red", "green", "blue")): tree.links.new(attribute(tree, k), n.inputs[i])
    hue, deep = n.outputs[0], blend(tree, .94, n.outputs[0], (.001, .0005, .001, 1))
else: hue, deep = (*CRIMSON, 1), (.0015, .0003, .0004, 1)
blend(tree, "dark", hue, deep, blood["Base Color"])
blend(tree, "matte", .16, .6, blood["Roughness"])
blend(tree, "matte", 1., 0., blood["Coat Weight"])
blend(tree, "matte", .5, .15, blood["Specular IOR Level"])
blood["Coat Roughness"].default_value = .02
blood["Coat IOR"].default_value = 1.45
blood["Subsurface Weight"].default_value = LOOK["scatter"]
blood["Subsurface Radius"].default_value = (.3, .3, .3) if sunset else (1, .05, .04)
blood["Subsurface Scale"].default_value = .25
blood["Emission Color"].default_value = (1, .022, .016, 1)
n = tree.nodes.new("ShaderNodeMath"); n.operation = "MULTIPLY"; n.inputs[1].default_value = 1.1
tree.links.new(attribute(tree, "light"), n.inputs[0]); tree.links.new(n.outputs[0], blood["Emission Strength"])


def lamp(at, to, w, h, energy, tint=(1, 1, 1), seen=False):
    l = bpy.data.lights.new("lamp", "AREA"); l.shape = "ELLIPSE" if seen else "RECTANGLE"; l.size = w; l.size_y = h; l.energy = energy; l.color = tint
    o = bpy.data.objects.new("lamp", l); o.location = at; o.visible_glossy = seen; scene.collection.objects.link(o)
    o.rotation_euler = (Vector(to) - Vector(at)).to_track_quat("-Z", "Y").to_euler()

lamp((-5, 5.75, 4), (0, .2, .3), 1.05, 3.2, 440, seen=True)  # the highlight on the drop
lamp((6.4, -.8, 1.1), (0, -.4, .3), 1.6, 9, LOOK["side"], (1, .92, .9) if sunset else (1, .72, .68))
lamp((0, -6, 2.6), (0, -.6, 0), 5, .7, 70, (.8, .75, 1) if sunset else (1, .45, .4))
lamp((0, 1.5, 9), (0, 0, 0), 5, 5, LOOK["top"])
world = bpy.data.worlds.new("world"); scene.world = world; world.use_nodes = True
world.node_tree.nodes["Background"].inputs[0].default_value = (.01, .01, .012, 1)
camera = bpy.data.cameras.new("camera"); camera.type = "ORTHO"; camera.ortho_scale = 5.12
scene.camera = bpy.data.objects.new("camera", camera); scene.camera.location = (0, 0, 12); scene.collection.objects.link(scene.camera)

scene.render.engine = "CYCLES"; scene.cycles.samples = int(samples); scene.cycles.use_denoising = True
try:  # a graphics card, if there is one
    p = bpy.context.preferences.addons["cycles"].preferences
    for kind in ("OPTIX", "CUDA", "HIP", "ONEAPI", "METAL"):
        try: p.compute_device_type = kind; p.get_devices()
        except Exception: continue
        if any(d.type != "CPU" for d in p.devices): break
    for d in p.devices: d.use = d.type != "CPU"
    if any(d.use for d in p.devices): scene.cycles.device = "GPU"
except Exception as e: print("no graphics card:", e)
scene.view_settings.view_transform = "Standard"
scene.render.resolution_x = scene.render.resolution_y = int(size)
scene.render.image_settings.file_format = "PNG"; scene.render.filepath = out
bpy.ops.render.render(write_still=True)
