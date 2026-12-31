"""Modélise la salle et la table, précalcule l'éclairage, exporte vers le client.

Usage : blender -b -P scene.py -- <étape,...> [échantillons]
  étapes : table, room, chair, env, preview, mesh, blend  (défaut : tout sauf preview)

1 unité = ~11 cm. Le tapis est à z = 0, Y+ s'éloigne du joueur. Les matières sont
volontairement diffuses : l'éclairage Cycles est « cuit » dans les textures et les
reflets (vernis, laiton, verre) sont ajoutés en temps réel par les shaders.
"""
import math
import pathlib
import re
import struct
import sys
import time

import bmesh
import bpy
import numpy as np
from mathutils import Matrix, Vector

ART = pathlib.Path(__file__).resolve().parent
OUT = ART.parent / "assets"
argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
STEPS = argv[0].split(",") if argv else ["table", "room", "chair", "env", "mesh", "blend"]
SPP = int(argv[1]) if len(argv) > 1 else 512

R_FELT, R_RIM, RIM_Z = 4.42, 5.45, 0.10
FLOOR, CEIL, WX, WY = -6.8, 13.5, 17.0, 15.0
BAKE_RANGE, ENV_RANGE = 2.0, 8.0

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.render.engine = "CYCLES"
prefs = bpy.context.preferences.addons["cycles"].preferences
for kind in ("OPTIX", "CUDA", "HIP", "METAL", "ONEAPI"):
    try:
        prefs.compute_device_type = kind
        prefs.get_devices()
        if any(d.type == kind for d in prefs.devices):
            for d in prefs.devices:
                d.use = d.type == kind
            scene.cycles.device = "GPU"
            break
    except TypeError:
        continue
scene.view_settings.view_transform = "Standard"
scene.cycles.max_bounces = 8


def lin(h):
    h = h.lstrip("#")
    c = [int(h[i:i + 2], 16) / 255 for i in (0, 2, 4)]
    return [x / 12.92 if x <= 0.04045 else ((x + 0.055) / 1.055) ** 2.4 for x in c] + [1.0]


# ------------------------------------------------------------------ matières
class Nodes:
    """Petit utilitaire pour écrire des graphes de nœuds de façon lisible."""

    def __init__(self, name):
        self.m = bpy.data.materials.new(name)
        self.m.use_nodes = True
        self.t = self.m.node_tree
        self.t.nodes.clear()

    def n(self, kind, inputs=(), **props):
        node = self.t.nodes.new(kind)
        for k, v in props.items():
            setattr(node, k, v)
        for key, v in (inputs.items() if isinstance(inputs, dict) else enumerate(inputs)):
            if isinstance(v, bpy.types.NodeSocket):
                self.t.links.new(v, node.inputs[key])
            elif v is not None:
                node.inputs[key].default_value = v
        return node

    def math(self, op, a, b=None, c=None):
        return self.n("ShaderNodeMath", [a, b, c], operation=op).outputs[0]

    def mix(self, f, a, b, mode="MIX"):
        return self.n("ShaderNodeMixRGB", [f, a, b], blend_type=mode).outputs[0]

    def noise(self, vec, scale, detail=4, rough=0.55):
        return self.n("ShaderNodeTexNoise", {"Vector": vec, "Scale": scale, "Detail": detail,
                                             "Roughness": rough}).outputs[0]

    def ramp(self, f, stops):
        r = self.n("ShaderNodeValToRGB", [f])
        el = r.color_ramp.elements
        while len(el) < len(stops):
            el.new(0.5)
        for e, (p, c) in zip(el, stops):
            e.position, e.color = p, c
        return r.outputs[0]

    def pos(self):
        return self.n("ShaderNodeNewGeometry").outputs["Position"]

    def xyz(self, v):
        return self.n("ShaderNodeSeparateXYZ", [v]).outputs

    def vec(self, x, y, z):
        return self.n("ShaderNodeCombineXYZ", [x, y, z]).outputs[0]

    def diffuse(self, color):
        b = self.n("ShaderNodeBsdfDiffuse", [color])
        self.n("ShaderNodeOutputMaterial", [b.outputs[0]])
        return self.m

    def emit(self, color, strength):
        b = self.n("ShaderNodeEmission", [color, strength])
        self.n("ShaderNodeOutputMaterial", [b.outputs[0]])
        return self.m


def flat(name, color, var=0.12):
    g = Nodes(name)
    f = g.noise(g.pos(), 1.4)
    c = lin(color)
    return g.diffuse(g.ramp(f, [(0.3, [x * (1 - var) for x in c[:3]] + [1]),
                                (0.7, [min(1, x * (1 + var)) for x in c[:3]] + [1])]))


def wood_colors(g, f, dark, mid, light):
    return g.ramp(f, [(0.28, lin(dark)), (0.5, lin(mid)), (0.74, lin(light))])


def rim_wood():
    """Placage de noyer en 12 secteurs, fil du bois suivant la circonférence."""
    g = Nodes("varnish_rim")
    x, y, z = g.xyz(g.pos())
    r = g.math("SQRT", g.math("ADD", g.math("MULTIPLY", x, x), g.math("MULTIPLY", y, y)))
    a = g.math("MULTIPLY", g.math("ARCTAN2", y, x), 12 / (2 * math.pi))
    sect = g.math("FLOOR", a)
    fr = g.math("SUBTRACT", g.math("FRACT", a), 0.5)
    bow = g.math("MULTIPLY", g.math("MULTIPLY", fr, fr), 1.3)
    v = g.vec(g.math("MULTIPLY", g.math("ADD", r, bow), 5.0), g.math("MULTIPLY", a, 0.9),
              g.math("MULTIPLY", sect, 7.3))
    f = g.noise(v, 1.5, 6, 0.62)
    rings = g.math("SINE", g.math("ADD", g.math("MULTIPLY", g.math("ADD", r, bow), 30.0),
                                 g.math("MULTIPLY", f, 13.0)))
    f = g.math("ADD", f, g.math("MULTIPLY", rings, 0.085))
    c = wood_colors(g, f, "#381a0c", "#6d3a1b", "#a5652f")
    seam = g.math("GREATER_THAN", g.math("ABSOLUTE", fr), 0.4965)
    return g.diffuse(g.mix(seam, c, lin("#1c0d06")))


def wood(name, dark, mid, light, scale=1.0):
    g = Nodes(name)
    x, y, z = g.xyz(g.pos())
    v = g.vec(g.math("MULTIPLY", x, 3.2 * scale), g.math("MULTIPLY", y, 3.2 * scale), g.math("MULTIPLY", z, 0.28 * scale))
    return g.diffuse(wood_colors(g, g.noise(v, 1.6, 6, 0.6), dark, mid, light))


def marble_floor():
    g = Nodes("marble")
    x, y, z = g.xyz(g.pos())
    s = 2.6
    u, v = (g.math("DIVIDE", g.math("ADD", x, y), s * 1.4142), g.math("DIVIDE", g.math("SUBTRACT", x, y), s * 1.4142))
    odd = g.math("FLOORED_MODULO", g.math("ADD", g.math("FLOOR", u), g.math("FLOOR", v)), 2.0)
    veins = g.math("ABSOLUTE", g.math("SUBTRACT", g.noise(g.pos(), 0.55, 8, 0.68), 0.5))
    light = g.ramp(veins, [(0.0, lin("#a59884")), (0.05, lin("#d6c9b2")), (0.2, lin("#e2d6c0"))])
    dark = g.ramp(veins, [(0.0, lin("#4d5551")), (0.025, lin("#1b211f")), (0.2, lin("#121716"))])
    edge = g.math("MAXIMUM", g.math("ABSOLUTE", g.math("SUBTRACT", g.math("FRACT", u), 0.5)),
                  g.math("ABSOLUTE", g.math("SUBTRACT", g.math("FRACT", v), 0.5)))
    c = g.mix(g.math("GREATER_THAN", edge, 0.492), g.mix(odd, light, dark), lin("#2a2420"))
    return g.diffuse(c)


def wallpaper():
    """Papier peint bleu canard, motif déco très discret."""
    g = Nodes("wallpaper")
    x, y, z = g.xyz(g.pos())
    u = g.math("MULTIPLY", g.math("ADD", x, y), 0.9)
    v = g.math("MULTIPLY", z, 0.9)
    k = g.math("MULTIPLY", g.math("SINE", g.math("MULTIPLY", u, math.pi)), 0.28)
    line = g.math("ABSOLUTE", g.math("SUBTRACT", g.math("FRACT", g.math("ADD", v, k)), 0.5))
    m = g.ramp(line, [(0.0, [1, 1, 1, 1]), (0.045, [0, 0, 0, 1])])
    return g.diffuse(g.mix(g.math("MULTIPLY", m, 0.55), lin("#1f474a"), lin("#7a7850")))


def night_window():
    """Rue parisienne floue derrière la vitre : bleu nuit et halos de réverbères."""
    g = Nodes("window")
    p = g.pos()
    vor = g.n("ShaderNodeTexVoronoi", {"Vector": p, "Scale": 0.75})
    d, c = vor.outputs["Distance"], vor.outputs["Color"]
    r, gg, b = g.xyz(c)
    disc = g.math("MULTIPLY", g.math("LESS_THAN", d, g.math("MULTIPLY", r, 0.36)), g.math("GREATER_THAN", gg, 0.42))
    x, y, z = g.xyz(p)
    sky = g.ramp(g.math("MULTIPLY", g.math("ADD", z, 4.0), 0.07),
                 [(0.0, lin("#3a2a2c")), (0.35, lin("#1c2748")), (1.0, lin("#0e1838"))])
    glow = g.mix(b, lin("#ffb45e"), lin("#ffe2a6"))
    return g.emit(g.mix(g.math("MULTIPLY", disc, 0.75), sky, glow), 1.5)


M = {
    "felt": flat("felt", "#14543c", 0.05),
    "rim": rim_wood(),
    "walnut": wood("varnish_walnut", "#2a140a", "#4f2a15", "#7a4722"),
    "panel": wood("satin_panel", "#26130a", "#432313", "#62371c", 0.7),
    "chair": wood("varnish_chair", "#1d0e08", "#35190d", "#552c16"),
    "brass": flat("brass", "#c08d3c", 0.06),
    "leather": flat("leather", "#7a1f24", 0.10),
    "cane": flat("satin_cane", "#b98c55", 0.12),
    "marble": marble_floor(),
    "paper": wallpaper(),
    "plaster": flat("plaster", "#d8c8a8", 0.05),
    "mirror": flat("mirror", "#3b4a4c", 0.25),
    "window": night_window(),
    "globe": Nodes("glow_globe").emit(lin("#ffd79a"), 3.4),
    "shade": flat("enamel_shade", "#12382c", 0.05),
    "shade_in": flat("plaster_shade", "#f3e6c8", 0.02),
}


# ------------------------------------------------------------------ géométrie
def obj(name, verts, faces, mat, smooth=40, loc=(0, 0, 0), rot=0.0):
    me = bpy.data.meshes.new(name)
    me.from_pydata([tuple(v) for v in verts], [], faces)
    o = bpy.data.objects.new(name, me)
    o.location, o.rotation_euler = loc, (0, 0, rot)
    scene.collection.objects.link(o)
    me.materials.append(M[mat] if isinstance(mat, str) else mat)
    bm = bmesh.new()
    bm.from_mesh(me)
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-5)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    lim = math.radians(smooth)
    for f in bm.faces:
        f.smooth = True
    for e in bm.edges:
        e.smooth = len(e.link_faces) == 2 and e.calc_face_angle(0) < lim
    bm.to_mesh(me)
    bm.free()
    return o


def face_up(o):
    """Les surfaces ouvertes n'ont pas d'extérieur évident : on impose le dessus."""
    if sum(p.normal.z * p.area for p in o.data.polygons) < 0:
        o.data.flip_normals()
    return o


def cull(o, hidden):
    """Supprime les faces jamais visibles, pour réserver l'atlas au reste."""
    bm = bmesh.new()
    bm.from_mesh(o.data)
    bmesh.ops.delete(bm, geom=[f for f in bm.faces if hidden(f)], context="FACES")
    bm.to_mesh(o.data)
    bm.free()
    return o


def lathe(name, prof, mat, seg=96, **kw):
    v, f = [], []
    for i in range(seg):
        a = 2 * math.pi * i / seg
        v += [(r * math.cos(a), r * math.sin(a), z) for r, z in prof]
    n = len(prof)
    for i in range(seg):
        j = (i + 1) % seg
        for k in range(n - 1):
            q = [i * n + k, j * n + k, j * n + k + 1, i * n + k + 1]
            if prof[k][0] < 1e-6:
                q = [q[0], q[2], q[3]]
            elif prof[k + 1][0] < 1e-6:
                q = q[:3]
            f.append(q)
    return obj(name, v, f, mat, **kw)


def box(name, a, b, mat, bevel=0.0, **kw):
    x0, y0, z0 = a
    x1, y1, z1 = b
    v = [(x, y, z) for x in (x0, x1) for y in (y0, y1) for z in (z0, z1)]
    o = obj(name, v, [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)], mat, **kw)
    if bevel:
        bm = bmesh.new()
        bm.from_mesh(o.data)
        bmesh.ops.bevel(bm, geom=bm.edges, offset=bevel, segments=2, affect="EDGES", profile=0.6)
        for f in bm.faces:
            f.smooth = True
        for e in bm.edges:
            e.smooth = e.calc_face_angle(0) < math.radians(50)
        bm.to_mesh(o.data)
        bm.free()
    return o


def tube(name, pts, rad, mat, seg=10, closed=False, **kw):
    pts = [Vector(p) for p in pts]
    n = len(pts)
    rads = rad if isinstance(rad, (list, tuple)) else [rad] * n
    v, f = [], []
    up = None
    for i, p in enumerate(pts):
        t = ((pts[(i + 1) % n] - pts[i - 1]) if closed or 0 < i < n - 1
             else pts[1] - pts[0] if i == 0 else pts[-1] - pts[-2]).normalized()
        if up is None:
            up = Vector((0, 0, 1)) if abs(t.z) < 0.9 else Vector((1, 0, 0))
        side = t.cross(up).normalized()
        up = side.cross(t).normalized()
        for k in range(seg):
            a = 2 * math.pi * k / seg
            v.append(p + rads[i] * (math.cos(a) * side + math.sin(a) * up))
    for i in range(n if closed else n - 1):
        j = (i + 1) % n
        for k in range(seg):
            l = (k + 1) % seg
            f.append((i * seg + k, i * seg + l, j * seg + l, j * seg + k))
    if not closed:
        f += [tuple(range(seg)), tuple(range((n - 1) * seg, n * seg))]
    return obj(name, v, f, mat, **kw)


def bez(p0, p1, p2, p3, n=10):
    P = [Vector(p) for p in (p0, p1, p2, p3)]
    return [(1 - t) ** 3 * P[0] + 3 * (1 - t) ** 2 * t * P[1] + 3 * (1 - t) * t * t * P[2] + t ** 3 * P[3]
            for t in (i / n for i in range(n + 1))]


def join(objs, name):
    bpy.ops.object.select_all(action="DESELECT")
    for o in objs:
        o.select_set(True)
    bpy.context.view_layer.objects.active = objs[0]
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    if len(objs) > 1:
        bpy.ops.object.join()
    o = bpy.context.view_layer.objects.active
    o.name = name
    return o


def build_table():
    felt = face_up(lathe("felt", [(0, 0), (1.5, 0), (3, 0), (R_FELT, 0)], "felt", 96))
    zr = RIM_Z
    rim = lathe("rim", [(R_FELT + .10, -.02), (R_FELT + .10, zr - .05), (R_FELT + .115, zr - .015), (R_FELT + .15, zr),
                        (R_RIM - .12, zr), (R_RIM - .05, zr - .015), (R_RIM - .01, zr - .06), (R_RIM, zr - .13),
                        (R_RIM - .02, zr - .27), (R_RIM - .10, zr - .36), (R_RIM - .32, zr - .42), (R_RIM - .4, zr - .5),
                        (R_RIM - .42, zr - .95), (R_RIM - .5, zr - 1.0)], "rim", 128, smooth=55)
    brass = [lathe("inlay", [(R_FELT - .01, -.03), (R_FELT - .005, .03), (R_FELT + .015, .055), (R_FELT + .085, .055),
                             (R_FELT + .105, .03), (R_FELT + .11, -.03)], "brass", 128),
             lathe("inlay2", [(R_RIM - .335, zr + .001), (R_RIM - .335, zr + .004), (R_RIM - .295, zr + .004), (R_RIM - .295, zr + .001)], "brass", 128),
             lathe("band", [(R_RIM - .41, zr - .62), (R_RIM - .385, zr - .64), (R_RIM - .385, zr - .74), (R_RIM - .41, zr - .76)], "brass", 96)]
    foot = lathe("foot", [(0.55, -1.0), (0.62, -1.25), (0.42, -1.5), (0.36, -2.2), (0.55, -3.0), (0.74, -3.7), (0.62, -4.3),
                          (0.42, -4.7), (0.5, -5.1), (0.95, -5.5), (1.0, -5.7), (0.7, -5.8), (0.0, -5.8)], "walnut", 40)
    legs = []
    for i in range(4):
        a = math.pi / 4 + i * math.pi / 2
        c, s = math.cos(a), math.sin(a)
        pts = bez((0.5 * c, 0.5 * s, -5.1), (1.8 * c, 1.8 * s, -5.0), (2.2 * c, 2.2 * s, -6.5), (3.2 * c, 3.2 * s, FLOOR + .2), 12)
        legs.append(tube("leg", pts, [.32 - .012 * k for k in range(13)], "walnut", 10))
        legs.append(lathe("toe", [(0, FLOOR + .5), (.2, FLOOR + .46), (.3, FLOOR + .25), (.26, FLOOR), (0, FLOOR)], "brass", 14,
                          loc=(3.2 * c, 3.2 * s, 0)))
    return felt, join([rim] + brass + [foot] + legs, "table")


def build_chair():
    parts = []
    sz = -2.75
    parts.append(lathe("seat_ring", [(1.62, sz + .02), (1.72, sz + .14), (1.92, sz + .16), (2.04, sz + .05), (2.04, sz - .14), (1.92, sz - .25), (1.6, sz - .2)], "chair", 40))
    parts.append(face_up(lathe("seat", [(0, sz + .1), (1.0, sz + .09), (1.66, sz + .06)], "cane", 32)))
    for sx in (-1, 1):
        parts.append(tube("fleg", bez((1.35 * sx, -1.1, sz - .1), (1.5 * sx, -1.25, -4), (1.5 * sx, -1.35, -5.5), (1.75 * sx, -1.65, FLOOR), 8),
                          [.17, .17, .165, .16, .155, .15, .14, .13, .12], "chair", 9))
    left = bez((-1.6, 2.2, FLOOR), (-1.35, 1.6, -5), (-1.35, 1.45, -3.6), (-1.42, 1.62, sz), 8)
    up = bez((-1.42, 1.62, sz), (-1.6, 1.95, -.6), (-1.75, 2.45, 1.55), (0, 2.5, 1.6), 12)
    half = left + up[1:]
    parts.append(tube("hoop", half + [Vector((-p.x, p.y, p.z)) for p in half[-2::-1]], .15, "chair", 9))
    inn = bez((-.85, 1.75, sz), (-1.05, 2.0, -.8), (-1.1, 2.35, .75), (0, 2.4, .8), 12)
    parts.append(tube("hoop2", inn + [Vector((-p.x, p.y, p.z)) for p in inn[-2::-1]], .1, "chair", 8))
    parts.append(tube("stretch", [(1.35 * math.cos(a), 1.35 * math.sin(a), -4.75) for a in (i * math.pi / 14 for i in range(28))], .085, "chair", 7, closed=True))
    return join(parts, "chair")


def arch(cx, w, z0, z1, n=18):
    """Contour (x, z) d'une baie en plein cintre."""
    r = w / 2
    pts = [(cx - r, z0)] + [(cx - r * math.cos(math.pi * i / n), z1 - r + r * math.sin(math.pi * i / n)) for i in range(n + 1)] + [(cx + r, z0)]
    return pts


def build_room():
    P = []
    seg = lambda n, a, b: [a + (b - a) * i / n for i in range(n + 1)]
    P.append(cull(box("floor", (-WX, -WY, FLOOR - .2), (WX, WY, FLOOR), "marble"), lambda f: f.normal.z < .5))
    P.append(cull(box("ceil", (-WX, -WY, CEIL), (WX, WY, CEIL + .2), "plaster"), lambda f: f.normal.z > -.5))
    walls = [  # transformation (local x le long du mur, y vers la salle), demi-longueur
        (Matrix.Translation((0, WY, 0)) @ Matrix.Rotation(math.pi, 4, "Z"), WX, "back"),
        (Matrix.Translation((-WX, 0, 0)) @ Matrix.Rotation(-math.pi / 2, 4, "Z"), WY, "left"),
        (Matrix.Translation((WX, 0, 0)) @ Matrix.Rotation(math.pi / 2, 4, "Z"), WY, "right"),
        (Matrix.Translation((0, -WY, 0)), WX, "front")]
    for mtx, hl, side in walls:
        L = []
        L.append(box("wall", (-hl, -.2, 1.9), (hl, 0, CEIL), "paper"))
        L.append(box("wains", (-hl, -.2, FLOOR), (hl, .12, 1.9), "panel"))
        L.append(box("plinth", (-hl, 0, FLOOR), (hl, .32, FLOOR + .8), "panel", .08))
        L.append(box("cap", (-hl, 0, 1.75), (hl, .42, 2.05), "panel", .08))
        L.append(box("rail", (-hl, .05, 2.05), (hl, .2, 2.13), "brass"))
        L.append(box("cornice", (-hl, 0, CEIL - .9), (hl, .5, CEIL - .5), "plaster", .1))
        L.append(box("cornice2", (-hl, 0, CEIL - .5), (hl, .9, CEIL), "plaster", .1))
        n = 6
        for i in range(n):
            x0, x1 = -hl + 2 * hl * i / n + .5, -hl + 2 * hl * (i + 1) / n - .5
            for a, b in (((x0, .1, 1.1), (x1, .24, 1.25)), ((x0, .1, FLOOR + 1.2), (x1, .24, FLOOR + 1.35)),
                         ((x0, .1, FLOOR + 1.2), (x0 + .15, .24, 1.25)), ((x1 - .15, .1, FLOOR + 1.2), (x1, .24, 1.25))):
                L.append(box("mould", a, b, "panel"))
        # miroirs / fenêtres en plein cintre
        bays = [-10.6, 0, 10.6] if side in ("back", "front") else [-7.4, 7.4]
        for cx in bays:
            glass = "window" if side == "right" else "mirror"
            z0, z1, w = (2.6, 11.6, 6.4)
            c = arch(cx, w, z0, z1)
            v = [(x, .10, z) for x, z in c]
            L.append(obj("glass", v, [tuple(range(len(v)))], glass))
            L[-1].data.flip_normals() if L[-1].data.polygons[0].normal.y < 0 else None
            loop = [(x, .14, z) for x, z in c]
            L.append(tube("frame", loop + [loop[0]], .17, "brass", 8))
            if glass == "window":
                L.append(box("mull", (cx - .09, .08, z0), (cx + .09, .24, z1), "panel"))
                for zz in (5.3, 8.0):
                    L.append(box("mull", (cx - w / 2, .08, zz - .07), (cx + w / 2, .22, zz + .07), "panel"))
        # appliques à globes
        lamps = [-5.3, 5.3] if side in ("back", "front") else [0]
        for cx in lamps:
            L.append(lathe("plate", [(0, .16), (.42, .14), (.5, .06), (.5, 0)], "brass", 20))
            L[-1].data.transform(Matrix.Translation((cx, 0, 5.4)) @ Matrix.Rotation(-math.pi / 2, 4, "X"))
            for sx in (-1, 1):
                L.append(tube("arm", bez((cx, .1, 5.4), (cx + .2 * sx, 1.1, 4.9), (cx + .9 * sx, 1.3, 4.9), (cx + .95 * sx, 1.15, 5.7), 10), .075, "brass", 8))
                L.append(lathe("cup", [(0, 5.66), (.3, 5.72), (.36, 5.86), (.3, 5.9)], "brass", 16, loc=(cx + .95 * sx, 1.15, 0)))
                L.append(lathe("globe", [(.62 * math.sin(math.pi * k / 10), 6.42 - .62 * math.cos(math.pi * k / 10)) for k in range(11)],
                               "globe", 18, loc=(cx + .95 * sx, 1.15, 0)))
        for o in L:
            bpy.context.view_layer.update()
            if o.name.startswith(("wall", "wains")):
                cull(o, lambda f: f.normal.y < .5)
            elif o.name.startswith(("plinth", "cap", "rail", "cornice", "mould", "mull")):
                cull(o, lambda f: f.normal.y < -.9 or abs(f.normal.x) > .9 and f.calc_center_median().y < 0)
            o.matrix_world = mtx @ o.matrix_world
        P += L
    # banquette de cuir capitonné devant le mur du fond et le mur gauche
    def bench(mtx, half):
        L = [box("base", (-half, .3, FLOOR), (half, 3.6, FLOOR + 2.6), "panel", .05),
             box("cush", (-half, .8, FLOOR + 2.6), (half, 4.0, FLOOR + 4.1), "leather", .35),
             box("brail", (-half, .35, 1.0), (half, 1.0, 1.25), "panel", .06)]
        n = int(half * 2 / 1.15)
        w = 2 * half / n
        v, f = [], []
        cols = n * 6 + 1
        zs = [(FLOOR + 4.0, 1.75), (FLOOR + 4.6, 1.8), (-.6, 1.5), (.6, 1.2), (.95, .95), (1.02, .6)]
        for i in range(cols):
            x = -half + 2 * half * i / (cols - 1)
            puff = abs(math.sin(math.pi * i / 6)) ** .6 * .26
            v += [(x, y + puff, z) for z, y in zs]
        k = len(zs)
        for i in range(cols - 1):
            for j in range(k - 1):
                f.append((i * k + j, (i + 1) * k + j, (i + 1) * k + j + 1, i * k + j + 1))
        back = obj("tuft", v, f, "leather", 50)
        if sum(p.normal.y for p in back.data.polygons) < 0:
            back.data.flip_normals()
        L += [back, tube("bar", [(-half, .75, 1.55), (half, .75, 1.55)], .09, "brass", 8)]
        for i in range(5):
            x = -half * .92 + half * 1.84 * i / 4
            L.append(tube("post", [(x, .75, 1.2), (x, .75, 1.55)], .06, "brass", 6))
        for o in L:
            o.matrix_world = mtx @ o.matrix_world
        return L
    P += bench(walls[0][0], 15.5)
    P += bench(walls[1][0] , 11.0)
    return join(P, "room")


def build_lamp():
    z = 8.6
    parts = [lathe("shade", [(.28, z + 1.35), (.42, z + 1.28), (.62, z + 1.0), (1.2, z + .62), (1.75, z + .1), (1.95, z - .35)], "shade", 56, smooth=70),
             lathe("lip", [(1.93, z - .33), (1.99, z - .33), (2.0, z - .43), (1.93, z - .43), (1.93, z - .33)], "brass", 56),
             lathe("cap", [(0, z + 1.85), (.12, z + 1.8), (.16, z + 1.6), (.32, z + 1.5), (.36, z + 1.32), (.28, z + 1.28)], "brass", 24),
             tube("cord", [(0, 0, z + 1.8), (0, 0, CEIL)], .045, "brass", 6),
             lathe("rose", [(0, CEIL - .35), (.35, CEIL - .3), (.6, CEIL - .1), (.65, CEIL)], "brass", 24)]
    inner = lathe("inner", [(.2, z + 1.22), (.6, z + .92), (1.16, z + .56), (1.7, z + .06), (1.9, z - .36)], "shade_in", 56, smooth=70)
    if sum(p.normal.z for p in inner.data.polygons) > 0:
        inner.data.flip_normals()
    bulb = lathe("bulb", [(.55 * math.sin(math.pi * k / 10), z + .25 - .55 * math.cos(math.pi * k / 10)) for k in range(11)], "globe", 20)
    return parts + [inner, bulb]


def light(kind, loc, energy, color, size=0.3, rot=(0, 0, 0), **kw):
    l = bpy.data.lights.new("l", kind)
    l.energy, l.color = energy, color
    if kind == "AREA":
        l.shape, l.size = "DISK", size
    else:
        l.shadow_soft_size = size
    for k, v in kw.items():
        setattr(l, k, v)
    o = bpy.data.objects.new("light", l)
    o.location, o.rotation_euler = loc, rot
    scene.collection.objects.link(o)
    return o


# ------------------------------------------------------------------ accessoires (temps réel, non cuits)
def suit_shape(d):
    """Convertit un tracé SVG (M, C, L, A absolus) en suite de points."""
    tok = re.findall(r"[MCLAZ]|-?\d*\.?\d+", d)
    i, cur, pts = 0, None, []
    num = lambda: float(tok[i])
    while i < len(tok):
        if tok[i].isalpha():
            cmd = tok[i]
            i += 1
            if cmd == "Z":
                break
        n = {"M": 2, "L": 2, "C": 6, "A": 7}[cmd]
        a = [float(t) for t in tok[i:i + n]]
        i += n
        if cmd in "ML":
            pts.append(Vector(a))
        elif cmd == "C":
            pts += [Vector(p[:2]) for p in bez((*pts[-1], 0), (*a[:2], 0), (*a[2:4], 0), (*a[4:], 0), 10)[1:]]
        else:
            p0, p1, r = pts[-1], Vector(a[5:]), a[0]
            m, dv = (p0 + p1) / 2, p1 - p0
            h = math.sqrt(max(0, r * r - dv.length_squared / 4))
            nrm = Vector((-dv.y, dv.x)).normalized()
            c = m + nrm * h * (1 if (a[3] != a[4]) else -1)
            t0, t1 = math.atan2(*(p0 - c)[::-1]), math.atan2(*(p1 - c)[::-1])
            if a[4] and t1 < t0:
                t1 += 2 * math.pi
            if not a[4] and t1 > t0:
                t1 -= 2 * math.pi
            pts += [c + r * Vector((math.cos(t0 + (t1 - t0) * k / 14), math.sin(t0 + (t1 - t0) * k / 14))) for k in range(1, 15)]
        cur = cmd
    return pts


def relief(name, polys, depth, bevel, mat):
    cu = bpy.data.curves.new(name, "CURVE")
    cu.dimensions, cu.fill_mode = "2D", "BOTH"
    cu.extrude, cu.bevel_depth, cu.bevel_resolution = depth, bevel, 2
    for pts in polys:
        sp = cu.splines.new("POLY")
        sp.points.add(len(pts) - 1)
        for p, q in zip(sp.points, pts):
            p.co = (q[0], q[1], 0, 1)
        sp.use_cyclic_u = True
    o = bpy.data.objects.new(name, cu)
    scene.collection.objects.link(o)
    return o, mat


def to_mesh(o, mat, loc=(0, 0, 0), scale=1.0):
    bpy.ops.object.select_all(action="DESELECT")
    o.select_set(True)
    bpy.context.view_layer.objects.active = o
    bpy.ops.object.convert(target="MESH")
    o = bpy.context.view_layer.objects.active
    o.data.transform(Matrix.Translation(loc) @ Matrix.Scale(scale, 4))
    o.data.materials.clear()
    o.data.materials.append(mat)
    o.data.shade_smooth()
    o.data.set_sharp_from_angle(angle=math.radians(35))
    return o


def build_props():
    src = (ART / "cards.py").read_text()
    ns = {}
    exec(src[src.index("SUIT_PATH = {"):src.index("SUITS = [")], ns)
    enamel = {k: flat("enamel_" + k, c, 0) for k, c in dict(C="#14513c", D="#a83a22", H="#9c1c2c", S="#22315c").items()}
    props = []
    for s, d in ns["SUIT_PATH"].items():
        pts = [(p.x, -p.y) for p in suit_shape(d)]
        body = lathe("coin", [(0, 0), (.58, 0), (.62, .03), (.62, .11), (.585, .145), (.53, .145), (.51, .10)], "brass", 56, smooth=35)
        en = face_up(lathe("coin_e", [(0, .10), (.512, .10)], enamel[s], 56))
        o, _ = relief("suit", [pts], .03, .012, None)
        o = to_mesh(o, M["brass"], (0, 0, .125), 1.0)
        o.data.transform(Matrix.Diagonal((.68, .68, 1, 1)))
        props.append(join([body, en, o], "medal_" + s))
    body = lathe("btn", [(0, 0), (.36, 0), (.4, .03), (.4, .09), (.37, .12), (.32, .12), (.305, .09), (0, .09)], "brass", 48, smooth=35)
    cu = bpy.data.curves.new("t", "FONT")
    cu.font = bpy.data.fonts.load(str(OUT / "fonts/AbrilFatface-Regular.ttf"))
    cu.body, cu.size, cu.extrude, cu.bevel_depth, cu.align_x, cu.align_y = "D", .46, .02, .005, "CENTER", "CENTER"
    t = bpy.data.objects.new("t", cu)
    scene.collection.objects.link(t)
    props.append(join([body, to_mesh(t, enamel["S"], (0, 0, .1))], "dealer"))
    # verre ballon + cognac + dessous de verre
    glass = bpy.data.materials.new("glass")
    liquid = bpy.data.materials.new("liquid")
    prof = [(0, .03), (.34, .035), (.36, .06), (.12, .10), (.05, .16), (.045, .5), (.08, .58), (.26, .68), (.41, .88), (.44, 1.08), (.39, 1.32), (.33, 1.5), (.315, 1.51), (.375, 1.32), (.42, 1.08), (.39, .89), (.25, .71), (0, .64)]
    g = lathe("glass", prof, glass, 32, smooth=80)
    liq = lathe("liq", [(0, .655), (.24, .72), (.385, .89), (.40, .97), (0, .97)], liquid, 32, smooth=50)
    coast = lathe("coast", [(0, .03), (.5, .03), (.53, .02), (.53, 0), (0, 0)], M["leather"], 32)
    props += [join([coast, liq], "drink"), join([g], "glass")]
    return props


# ------------------------------------------------------------------ cuisson et export
def unwrap(o, margin):
    bpy.ops.object.select_all(action="DESELECT")
    o.select_set(True)
    bpy.context.view_layer.objects.active = o
    if not o.data.uv_layers:
        o.data.uv_layers.new(name="atlas")
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.uv.smart_project(angle_limit=math.radians(60), island_margin=margin, area_weight=0.2)
    bpy.ops.object.mode_set(mode="OBJECT")


def save_image(arr, path, rng, quality=93):
    """arr : (h, w, 3) linéaire -> 8 bits, encodé (v / rng)^(1/2.2)."""
    h, w, _ = arr.shape
    e = np.clip(arr / rng, 0, 1) ** (1 / 2.2)
    img = bpy.data.images.new("save", w, h, alpha=False)
    img.colorspace_settings.name = "Non-Color"
    img.pixels.foreach_set(np.concatenate([e, np.ones((h, w, 1))], 2).astype(np.float32).ravel())
    img.filepath_raw, img.file_format = str(path), "PNG" if path.suffix == ".png" else "JPEG"
    img.save(quality=quality)
    bpy.data.images.remove(img)


def bake(o, name, size, spp):
    t = time.time()
    img = bpy.data.images.new("bake_" + name, size, size, float_buffer=True, alpha=False)
    for slot in o.material_slots:
        nt = slot.material.node_tree
        for old in [n for n in nt.nodes if n.type == "TEX_IMAGE"]:
            nt.nodes.remove(old)
        n = nt.nodes.new("ShaderNodeTexImage")
        n.image = img
        nt.nodes.active = n
    bpy.ops.object.select_all(action="DESELECT")
    o.select_set(True)
    bpy.context.view_layer.objects.active = o
    scene.cycles.samples = spp
    scene.render.bake.margin = 6
    bpy.ops.object.bake(type="COMBINED", pass_filter={"EMIT", "DIRECT", "INDIRECT", "COLOR", "DIFFUSE"})
    a = np.empty(size * size * 4, np.float32)
    img.pixels.foreach_get(a)
    a = a.reshape(size, size, 4)[..., :3]
    save_image(a, OUT / f"textures/{name}.jpg", BAKE_RANGE)
    assert a.mean() > 1e-3, f"cuisson noire : {name}"
    print(f"[bake] {name} {size}px {time.time() - t:.1f}s moyenne={a.mean():.3f} max={a.max():.2f}", flush=True)


def export(objs, path):
    """Format BLM1 : maillages découpés par matière, repère Y-haut, indices 16 bits."""
    chunks = []
    for o in objs:
        me = o.data
        me.calc_loop_triangles()
        nt = len(me.loop_triangles)
        loops, vidx, mats = np.empty(nt * 3, np.int32), np.empty(len(me.loops), np.int32), np.empty(nt, np.int32)
        me.loop_triangles.foreach_get("loops", loops)
        me.loop_triangles.foreach_get("material_index", mats)
        me.loops.foreach_get("vertex_index", vidx)
        co, no = np.empty(len(me.vertices) * 3, np.float32), np.empty(len(me.loops) * 3, np.float32)
        me.vertices.foreach_get("co", co)
        me.corner_normals.foreach_get("vector", no)
        co, no = co.reshape(-1, 3), no.reshape(-1, 3)
        uv = np.zeros((len(me.loops), 2), np.float32)
        if me.uv_layers.active:
            buf = np.empty(len(me.loops) * 2, np.float32)
            me.uv_layers.active.data.foreach_get("uv", buf)
            uv = buf.reshape(-1, 2)
        groups = {}
        for i, slot in enumerate(o.material_slots):
            key = slot.material.name if o.name.startswith("medal") or o.name == "dealer" else slot.material.name.split("_")[0]
            groups.setdefault(key, []).append(i)
        for key, ids in groups.items():
            l = loops.reshape(-1, 3)[np.isin(mats, ids)].ravel()
            p, n = co[vidx[l]], no[l]
            data = np.column_stack([p[:, 0], p[:, 2], -p[:, 1], n[:, 0], n[:, 2], -n[:, 1], uv[l, 0], 1 - uv[l, 1]]).astype(np.float32)
            uq, inv = np.unique(np.round(data, 5), axis=0, return_inverse=True)
            assert len(uq) < 65536, (o.name, key, len(uq))
            chunks.append((f"{o.name}.{key}", uq.astype("<f4"), inv.ravel().astype("<u2")))
    with open(path, "wb") as fh:
        fh.write(b"BLM1" + struct.pack("<I", len(chunks)))
        for name, v, i in chunks:
            fh.write(name.encode().ljust(32, b"\0") + struct.pack("<II", len(v), len(i)) + v.tobytes() + i.tobytes())
    print("[mesh]", path.name, path.stat().st_size // 1024, "Ko,", sum(len(i) for _, _, i in chunks) // 3, "triangles")
    for name, v, i in chunks:
        print("   ", name, len(v), len(i) // 3)


def place_chairs(chair):
    out = []
    for a in (math.pi / 2, 0, -math.pi / 2):          # gauche, fond, droite
        c = chair if a == 0 else bpy.data.objects.new("chair_i", chair.data)
        if a:
            scene.collection.objects.link(c)
        d = 7.4
        c.location = (-math.sin(a) * d, math.cos(a) * d, 0)
        c.rotation_euler = (0, 0, a)
        out.append(c)
    return out


(OUT / "textures").mkdir(parents=True, exist_ok=True)
(OUT / "models").mkdir(exist_ok=True)
felt, table = build_table()
chair = build_chair()
room = build_room()
lamp = build_lamp()
room = join([room] + lamp, "room")
bpy.context.view_layer.update()
bpy.ops.object.select_all(action="DESELECT")
felt.data.uv_layers.new(name="atlas")
for l, u in zip(felt.data.loops, felt.data.uv_layers[0].data):
    p = felt.data.vertices[l.vertex_index].co
    u.uv = (.5 + p.x / (2 * R_FELT) * .98, .5 + p.y / (2 * R_FELT) * .98)
unwrap(table, 0.003)
unwrap(chair, 0.004)
unwrap(room, 0.0015)

warm = (1.0, .80, .55)
light("AREA", (0, 0, 8.25), 1150, (1.0, .86, .66), 2.2, spread=math.radians(112))
for x in (-5.3, 5.3):
    for y in (WY - 1.6, -WY + 1.6):
        light("POINT", (x, y, 6.0), 900, warm, .7)
for x in (-WX + 1.6, WX - 1.6):
    light("POINT", (x, 0, 6.0), 900, warm, .7)
light("AREA", (WX - .8, 7.4, 7), 420, (.45, .62, 1.0), 6, (0, math.pi / 2, 0))
light("AREA", (WX - .8, -7.4, 7), 420, (.45, .62, 1.0), 6, (0, math.pi / 2, 0))
w = bpy.data.worlds.new("w")
scene.world = w
w.use_nodes = True
w.node_tree.nodes["Background"].inputs[0].default_value = (.05, .045, .05, 1)

# Les globes et miroirs ne doivent pas masquer les lumières ponctuelles qu'ils contiennent.
chairs = place_chairs(chair)
props = build_props() if {"mesh", "blend", "preview"} & set(STEPS) else []
for i, p in enumerate(props):
    p.hide_render = True

if "table" in STEPS:
    bake(felt, "felt", 1024, SPP)
    bake(table, "table", 2048, SPP)
if "chair" in STEPS:
    bake(chair, "chair", 1024, SPP)
if "room" in STEPS:
    bake(room, "room", 2048, SPP)
if "env" in STEPS or "preview" in STEPS:
    cam = bpy.data.objects.new("cam", bpy.data.cameras.new("cam"))
    scene.collection.objects.link(cam)
    scene.camera = cam
    scene.cycles.use_denoising = True
    scene.render.image_settings.file_format = "OPEN_EXR"
if "env" in STEPS:
    t = time.time()
    cam.location, cam.rotation_euler = (0, 0, 1.0), (math.pi / 2, 0, 0)
    cam.data.type, cam.data.panorama_type = "PANO", "EQUIRECTANGULAR"
    for o in [felt, table]:
        o.hide_render = True
    scene.render.resolution_x, scene.render.resolution_y = 1024, 512
    scene.cycles.samples = 256
    tmp = pathlib.Path(bpy.app.tempdir) / "env.exr"
    scene.render.filepath = str(tmp)
    bpy.ops.render.render(write_still=True)
    im = bpy.data.images.load(str(tmp))
    a = np.empty(1024 * 512 * 4, np.float32)
    im.pixels.foreach_get(a)
    save_image(a.reshape(512, 1024, 4)[..., :3], OUT / "textures/env.png", ENV_RANGE)
    for o in [felt, table]:
        o.hide_render = False
    print(f"[env] {time.time() - t:.1f}s max={a.max():.1f}", flush=True)
if "preview" in STEPS:
    scene.render.image_settings.file_format = "PNG"
    cam.data.type = "PERSP"
    scene.render.resolution_x, scene.render.resolution_y = 1280, 720
    scene.cycles.samples = 48
    for i, (loc, tgt, fov) in enumerate([((0, -9.2, 6.6), (0, .6, -.4), 46), ((-7, -11, 3.4), (1, 3, 1.4), 58)]):
        cam.location, cam.data.angle = loc, math.radians(fov)
        cam.rotation_euler = (Vector(tgt) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()
        scene.render.filepath = f"{argv[2]}/preview{i}.png"
        bpy.ops.render.render(write_still=True)
if "mesh" in STEPS:
    export([felt, table, room], OUT / "models/salon.blm")
    chair.location, chair.rotation_euler = (0, 0, 0), (0, 0, 0)
    export([chair] + props, OUT / "models/props.blm")
if "blend" in STEPS:
    for i, p in enumerate(props):
        p.hide_render, p.location = False, (-2.2 + i * .75, -2.5, 0)
    chair.location = (0, 7.4, 0)
    for img in list(bpy.data.images):
        bpy.data.images.remove(img)
    scene.render.filepath = "//"  # aucun chemin propre à cette machine dans le fichier versionné
    bpy.ops.wm.save_as_mainfile(filepath=str(ART / "salon.blend"), compress=True)
