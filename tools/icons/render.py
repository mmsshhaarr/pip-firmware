"""Объёмные значки игр: сцены собираются из простых тел и считаются в Blender (Cycles).

    pip install bpy pillow          # Python 3.13
    python render.py [--draft] [имя ...]    # → png/<имя>.png, 512x512
    python pack.py                          # → main/icons/*.c

Добавить значок: написать функцию-сцену с @scene и строку в pack.py.
Ось X — вправо, Z — вверх, камера смотрит вдоль +Y (лица повёрнуты к -Y).
"""
import math, os, random, sys
import bpy
from mathutils import Vector

HERE = os.path.dirname(os.path.abspath(__file__))
FONT = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"
SCENES = {}
D = bpy.data
ROOT = None                      # к чему прикреплять новые тела


def scene(f):
    SCENES[f.__name__] = f
    return f


# ---------- материалы ----------

def lin(hexcol):
    out = []
    for s in (16, 8, 0):
        c = ((hexcol >> s) & 255) / 255
        out.append(c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4)
    return (*out, 1)


def mat(c, rough=0.35, metal=0.0, emit=0.0, trans=0.0, coat=0.0, sss=0.0, bump=0.0, bscale=8.0, c2=None):
    m = D.materials.new("m")
    m.use_nodes = True
    n = m.node_tree.nodes
    b = n["Principled BSDF"]
    b.inputs["Base Color"].default_value = lin(c)
    b.inputs["Roughness"].default_value = rough
    b.inputs["Metallic"].default_value = metal
    b.inputs["Coat Weight"].default_value = coat
    b.inputs["Coat Roughness"].default_value = 0.05
    b.inputs["Transmission Weight"].default_value = trans
    if trans:
        b.inputs["IOR"].default_value = 1.25
    if sss:
        b.inputs["Subsurface Weight"].default_value = sss
        b.inputs["Subsurface Radius"].default_value = (0.3, 0.2, 0.1)
        b.inputs["Subsurface Scale"].default_value = 0.3
    if emit:
        b.inputs["Emission Color"].default_value = lin(c)
        b.inputs["Emission Strength"].default_value = emit
    if bump or c2 is not None:
        l = m.node_tree.links
        t = n.new("ShaderNodeTexNoise")
        t.inputs["Scale"].default_value = bscale
        t.inputs["Detail"].default_value = 6
        co = n.new("ShaderNodeTexCoord")
        l.new(co.outputs["Object"], t.inputs["Vector"])
        if bump:
            bn = n.new("ShaderNodeBump")
            bn.inputs["Strength"].default_value = bump
            l.new(t.outputs["Fac"], bn.inputs["Height"])
            l.new(bn.outputs["Normal"], b.inputs["Normal"])
        if c2 is not None:
            r = n.new("ShaderNodeValToRGB")
            r.color_ramp.elements[0].position = 0.38
            r.color_ramp.elements[1].position = 0.62
            r.color_ramp.elements[0].color = lin(c)
            r.color_ramp.elements[1].color = lin(c2)
            l.new(t.outputs["Fac"], r.inputs["Fac"])
            l.new(r.outputs["Color"], b.inputs["Base Color"])
    return m


def steel(c=0xD8DEE8, r=0.12):
    return mat(c, r, metal=1.0)


def wood(c, c2):
    m = mat(c, 0.45, c2=c2, bump=0.15, bscale=3, coat=0.3)
    n = m.node_tree
    mp = n.nodes.new("ShaderNodeMapping")
    mp.inputs["Scale"].default_value = (0.6, 5, 5)
    t = next(x for x in n.nodes if x.type == "TEX_NOISE")
    co = next(x for x in n.nodes if x.type == "TEX_COORD")
    n.links.new(co.outputs["Object"], mp.inputs["Vector"])
    n.links.new(mp.outputs["Vector"], t.inputs["Vector"])
    return m


# ---------- тела ----------

def done(o, m, smooth=True):
    if m is not None:
        o.data.materials.append(m)
    if smooth and o.type == "MESH":
        for p in o.data.polygons:
            p.use_smooth = True
    if ROOT is not None:
        o.parent = ROOT
    return o


def ball(p, r, m, s=(1, 1, 1), rot=(0, 0, 0)):
    bpy.ops.mesh.primitive_uv_sphere_add(segments=48, ring_count=24, radius=r, location=p, rotation=rot)
    o = bpy.context.object
    o.scale = s
    return done(o, m)


def bevel(o, w, seg=4):
    b = o.modifiers.new("b", "BEVEL")
    b.width = w
    b.segments = seg
    b.limit_method = "ANGLE"
    b.harden_normals = True
    return o


def box(p, s, m, bev=0.05, rot=(0, 0, 0)):
    bpy.ops.mesh.primitive_cube_add(size=1, location=p, rotation=rot)
    o = bpy.context.object
    o.data.transform(__import__("mathutils").Matrix.Diagonal((*s, 1)))
    done(o, m)
    return bevel(o, bev) if bev else o


def cyl(p, r, h, m, bev=0.03, rot=(0, 0, 0), r2=None):
    if r2 is None:
        bpy.ops.mesh.primitive_cylinder_add(vertices=64, radius=r, depth=h, location=p, rotation=rot)
    else:
        bpy.ops.mesh.primitive_cone_add(vertices=64, radius1=r, radius2=r2, depth=h, location=p, rotation=rot)
    o = done(bpy.context.object, m)
    return bevel(o, bev) if bev else o


def torus(p, r, w, m, rot=(0, 0, 0)):
    bpy.ops.mesh.primitive_torus_add(major_segments=72, minor_segments=20, major_radius=r, minor_radius=w,
                                     location=p, rotation=rot)
    return done(bpy.context.object, m)


def tube(pts, w, m, radii=None):
    c = D.curves.new("c", "CURVE")
    c.dimensions = "3D"
    c.bevel_depth = w
    c.bevel_resolution = 8
    c.use_fill_caps = True
    s = c.splines.new("NURBS" if len(pts) > 2 else "POLY")
    s.points.add(len(pts) - 1)
    for i, q in enumerate(pts):
        s.points[i].co = (*q, 1)
        s.points[i].radius = radii[i] if radii else 1
    if len(pts) > 2:
        s.use_endpoint_u = True
        s.order_u = 4 if len(pts) > 3 else 3
    s.resolution_u = 12
    o = D.objects.new("tube", c)
    bpy.context.collection.objects.link(o)
    return done(o, m)


def limb(a, b, w, m):
    """Палочка со скруглёнными концами."""
    tube([a, b], w, m)
    ball(a, w, m)
    ball(b, w, m)


def prism(pts, h, m, p=(0, 0, 0), rot=(0, 0, 0), bev=0.03):
    """Плоская фигура в осях XY толщиной h."""
    n = len(pts)
    v = [(x, y, -h / 2) for x, y in pts] + [(x, y, h / 2) for x, y in pts]
    f = [tuple(range(n))[::-1], tuple(range(n, 2 * n))] + [(i, (i + 1) % n, n + (i + 1) % n, n + i) for i in range(n)]
    me = D.meshes.new("p")
    me.from_pydata(v, [], f)
    o = D.objects.new("prism", me)
    bpy.context.collection.objects.link(o)
    o.location = p
    o.rotation_euler = rot
    done(o, m, smooth=False)
    return bevel(o, bev) if bev else o


def sector(r0, r1, a0, a1, h, m, p=(0, 0, 0), bev=0.04):
    k = max(4, int((a1 - a0) / 0.06))
    a = [a0 + (a1 - a0) * i / k for i in range(k + 1)]
    pts = [(r1 * math.cos(t), r1 * math.sin(t)) for t in a] + [(r0 * math.cos(t), r0 * math.sin(t)) for t in a[::-1]]
    return prism(pts, h, m, p, bev=bev)


def starpts(r, r2=0.45, n=5, rot=math.pi / 2):
    return [((r if i % 2 == 0 else r * r2) * math.cos(rot + i * math.pi / n),
             (r if i % 2 == 0 else r * r2) * math.sin(rot + i * math.pi / n)) for i in range(2 * n)]


def text(s, p, size, m, rot=(0, 0, 0), h=0.03):
    c = D.curves.new("t", "FONT")
    c.body = s
    c.size = size
    c.extrude = h
    c.align_x = "CENTER"
    c.align_y = "CENTER"
    c.font = D.fonts.load(FONT, check_existing=True)
    o = D.objects.new("text", c)
    bpy.context.collection.objects.link(o)
    o.location = p
    o.rotation_euler = rot
    return done(o, m)


class group:
    """Всё внутри with прикрепляется к одной точке: p — где, rot, scale."""
    def __init__(self, p=(0, 0, 0), rot=(0, 0, 0), scale=1):
        self.a = (p, rot, scale)

    def __enter__(self):
        global ROOT
        e = D.objects.new("g", None)
        bpy.context.collection.objects.link(e)
        e.location, e.rotation_euler, e.scale = self.a[0], self.a[1], (self.a[2],) * 3
        e.parent = ROOT
        self.prev, ROOT = ROOT, e
        return e

    def __exit__(self, *a):
        global ROOT
        ROOT = self.prev


# ---------- свет и камера ----------

def cam(p, at=(0, 0, 0), lens=50, fstop=None):
    c = D.cameras.new("c")
    c.lens = lens
    o = D.objects.new("c", c)
    bpy.context.collection.objects.link(o)
    o.location = p
    d = Vector(at) - Vector(p)
    o.rotation_euler = d.to_track_quat("-Z", "Y").to_euler()
    if fstop:
        c.dof.use_dof = True
        c.dof.focus_distance = d.length
        c.dof.aperture_fstop = fstop
    bpy.context.scene.camera = o


def light(p, power, size=2.0, c=0xFFFFFF, at=(0, 0, 0)):
    l = D.lights.new("l", "AREA")
    l.energy = power
    l.size = size
    l.color = lin(c)[:3]
    o = D.objects.new("l", l)
    bpy.context.collection.objects.link(o)
    o.location = p
    o.rotation_euler = (Vector(at) - Vector(p)).to_track_quat("-Z", "Y").to_euler()


def world(top, bottom, power=1.0):
    """Небо: снизу вверх по экрану от bottom к top; оно же мягко подсвечивает сцену."""
    w = D.worlds.new("w")
    bpy.context.scene.world = w
    w.use_nodes = True
    n, l = w.node_tree.nodes, w.node_tree.links
    co, sep, r = n.new("ShaderNodeTexCoord"), n.new("ShaderNodeSeparateXYZ"), n.new("ShaderNodeValToRGB")
    l.new(co.outputs["Generated"], sep.inputs[0])
    mr = n.new("ShaderNodeMapRange")
    mr.inputs["From Min"].default_value = -0.35
    mr.inputs["From Max"].default_value = 0.45
    l.new(sep.outputs["Z"], mr.inputs["Value"])
    l.new(mr.outputs[0], r.inputs["Fac"])
    r.color_ramp.elements[0].color = lin(bottom)
    r.color_ramp.elements[1].color = lin(top)
    b = n["Background"] if "Background" in n else n.new("ShaderNodeBackground")
    l.new(r.outputs["Color"], b.inputs["Color"])
    b.inputs["Strength"].default_value = power
    out = next((x for x in n if x.type == "OUTPUT_WORLD"), None) or n.new("ShaderNodeOutputWorld")
    l.new(b.outputs[0], out.inputs["Surface"])


def studio(k=1.0, at=(0, 0, 0)):
    light((-4, -5, 7), 700 * k, 3, 0xFFF4E4, at)
    light((5, -3, 3), 180 * k, 4, 0xCFE2FF, at)
    light((1, 6, 5), 350 * k, 3, 0xFFFFFF, at)


# ---------- персонажи и мелочи ----------

def eyes(p, dx, r, look=(0, 0), white=True, squash=1.15):
    w, k = mat(0xFFFFFF, 0.15, coat=1), mat(0x15151C, 0.1, coat=1)
    for s in (-1, 1):
        q = Vector(p) + Vector((s * dx, 0, 0))
        if white:
            ball(q, r, w, (1, 0.6, squash))
            ball(q + Vector((look[0] * r, -r * 0.42, look[1] * r)), r * 0.52, k, (1, 0.5, 1.1))
            ball(q + Vector((look[0] * r - r * 0.18, -r * 0.7, look[1] * r + r * 0.22)), r * 0.16, mat(0xFFFFFF, emit=1))
        else:
            ball(q, r, k, (1, 0.5, squash))
            ball(q + Vector((-r * 0.3, -r * 0.45, r * 0.4)), r * 0.32, mat(0xFFFFFF, emit=1))


def kid(sis, p, rot, scale, arms, legs):
    """Брат или сестра. arms/legs — концы рук и ног (левая, правая) от плеча/бедра."""
    skin = mat(0xF7CDB4, 0.45, sss=0.15)
    hair = mat(0xEFCF82 if sis else 0x8A5E36, 0.45, bump=0.25, bscale=5)
    top = mat(0x1C1C24 if sis else 0x2B4690, 0.6, bump=0.1, bscale=30)
    legm = mat(0x3A3A48 if sis else 0x4A6CB4, 0.7)
    shoe = mat(0x151518 if sis else 0xF4F4F4, 0.3)
    with group(p, rot, scale):
        ball((0, 0, 1.0), 0.62, skin, (1, 0.93, 0.95))
        ball((0, 0.13, 1.14), 0.66, hair, (1.03, 0.95, 0.93))
        if sis:                                   # длинные волосы и чёлка на пробор
            for s in (-1, 1):
                tube([(s * 0.1, -0.35, 1.68), (s * 0.55, -0.42, 1.4), (s * 0.68, -0.1, 0.85), (s * 0.62, 0.05, 0.3),
                      (s * 0.7, 0.15, -0.1)], 0.19, hair, [0.5, 1, 1.1, 1, 0.3])
            tube([(0, 0.35, 1.5), (0, 0.62, 0.9), (0, 0.55, 0.3), (0, 0.62, -0.2)], 0.42, hair, [1, 1, 1, 0.4])
        else:                                     # короткая чёлка набок
            for i in range(5):
                x = -0.42 + i * 0.2
                tube([(x - 0.05, -0.25, 1.62), (x, -0.55, 1.5), (x + 0.12, -0.6, 1.3)], 0.13, hair, [1, 1, 0.4])
            for s in (-1, 1):
                ball((s * 0.62, 0, 0.95), 0.13, skin)
        eyes((0, -0.54, 0.98), 0.23, 0.1, white=False, squash=1.35)
        tube([(-0.14, -0.575, 0.74), (0, -0.605, 0.67), (0.14, -0.575, 0.74)], 0.026, mat(0xB4474E))
        for s in (-1, 1):
            ball((s * 0.36, -0.47, 0.8), 0.09, mat(0xF39A94, 0.6), (1, 0.4, 0.7))
        ball((0, 0, 0.05), 0.4, top, (0.95, 0.75, 1.15))
        if sis:
            tube([(-0.2, -0.24, 0.35), (0, -0.36, 0.08), (0.2, -0.24, 0.35)], 0.03, mat(0xF0C040, 0.2, metal=1))
        else:
            torus((0, -0.03, 0.4), 0.2, 0.08, mat(0xF6F6F6, 0.6))
            tube([(0, -0.3, 0.3), (0, -0.33, -0.25)], 0.02, steel())
        for i, s in enumerate((-1, 1)):
            a, b = Vector((s * 0.32, 0, 0.25)), Vector((s * 0.32, 0, 0.25)) + Vector(arms[i])
            limb(a, a.lerp(b, 0.85), 0.13, top)
            ball(b, 0.14, skin)
            a, b = Vector((s * 0.18, 0, -0.3)), Vector((s * 0.18, 0, -0.3)) + Vector(legs[i])
            limb(a, b, 0.15, legm)
            ball(b + Vector((0, -0.07, -0.08)), 0.19, shoe, (0.85, 1.25, 0.75))


def cloud(p, s, m=None):
    m = m or mat(0xFFFFFF, 0.9, emit=0.25)
    for x, z, r in ((-0.9, 0, 0.5), (-0.35, 0.25, 0.65), (0.35, 0.15, 0.6), (0.9, -0.05, 0.42), (0, -0.1, 0.6)):
        ball((p[0] + x * s, p[1], p[2] + z * s), r * s, m)


def coin(p, r, rot=(math.pi / 2, 0, 0.35)):
    g = mat(0xFFC21A, 0.2, metal=0.85)
    with group(p, rot):
        cyl((0, 0, 0), r, r * 0.22, g, r * 0.05)
        torus((0, 0, r * 0.11), r * 0.86, r * 0.09, g)
        prism(starpts(r * 0.5), r * 0.1, mat(0xFFE27A, 0.2, metal=0.6), (0, 0, r * 0.13), bev=0)


def ground(c, c2, z=0.0, size=60, bump=0.3, bscale=3, rough=0.8):
    return box((0, 0, z - 0.5), (size, size, 1), mat(c, rough, c2=c2, bump=bump, bscale=bscale), 0)


def grass(n, area, z, cs=(0x58B84A, 0x3F9A3A, 0x7CD05A), h=0.28, avoid=None, seed=1):
    rnd = random.Random(seed)
    ms = [mat(c, 0.6) for c in cs]
    for _ in range(n):
        x, y = rnd.uniform(area[0], area[1]), rnd.uniform(area[2], area[3])
        if avoid and avoid(x, y):
            continue
        k = rnd.uniform(0.6, 1.2) * h
        tube([(x, y, z), (x + rnd.uniform(-.1, .1), y, z + k * .6), (x + rnd.uniform(-.25, .25) * k * 2, y, z + k)],
             0.03, rnd.choice(ms), [1.3, 1, 0.1])


def hills(z):
    """Холмы закрывают линию горизонта."""
    for x, y, r, c in ((-7, 20, 7, 0x8FD66A), (6, 24, 8, 0x7CC95C), (0, 32, 9, 0xA4DE86), (-14, 28, 8, 0x7CC95C), (15, 28, 8, 0x8FD66A)):
        ball((x, y, z - 0.35 * r), r, mat(c, 0.9, emit=0.25), (1.5, 0.6, 0.85))


def stars(n, dist=30, spread=14, seed=3):
    rnd = random.Random(seed)
    m = mat(0xFFFFFF, emit=4)
    for _ in range(n):
        ball((rnd.uniform(-spread, spread), dist, rnd.uniform(-spread, spread)), rnd.uniform(0.03, 0.12), m)


def rock(p, r, m, seed=0):
    bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=4, radius=r, location=p)
    o = bpy.context.object
    from mathutils import noise
    for v in o.data.vertices:
        q = v.co / r
        k = 1 + 0.35 * noise.noise(q * 1.3 + Vector((seed, 0, 0))) + 0.12 * noise.noise(q * 4 + Vector((0, seed, 0)))
        v.co *= k
    return done(o, m)


# ================= экран «Игры» =================

@scene
def arcade():
    """Джойстик и кнопки игрового автомата."""
    world(0x6A2BD0, 0x2A0E60, 0.7)
    studio(1.1)
    ground(0x4A1FA0, None, -0.6, bump=0)
    box((0, 0, -0.2), (3.9, 3.0, 0.8), mat(0x23202E, 0.35, coat=0.6), 0.25)
    box((0, 0, 0.17), (3.6, 2.7, 0.12), mat(0x7B3FF2, 0.55), 0.05)
    cyl((-0.75, 0.1, 0.28), 0.62, 0.14, mat(0x15151A, 0.4), 0.05)
    cyl((-0.75, 0.1, 0.4), 0.4, 0.2, mat(0x2A2A32, 0.5), 0.05, r2=0.16)
    tube([(-0.75, 0.1, 0.4), (-0.95, 0.1, 1.75)], 0.12, steel())
    ball((-1.0, 0.1, 2.0), 0.6, mat(0xF01E2E, 0.12, coat=1))
    for x, y, c in ((0.55, -0.55, 0xFFC400), (1.25, -0.15, 0x1FC8FF), (0.62, 0.45, 0x2FE066)):
        cyl((x, y, 0.27), 0.36, 0.12, mat(0x15151A, 0.3), 0.04)
        cyl((x, y, 0.4), 0.28, 0.24, mat(c, 0.15, coat=1, emit=0.5), 0.09)
    cam((0.6, -6.6, 5.2), (-0.1, 0, 0.72), 58)


@scene
def runner():
    """Брат прыгает через травяные блоки за монеткой."""
    world(0x2F8CF0, 0xBFE8FF, 1.0)
    studio(0.9, (0, 0, 1))
    dirt, gr = mat(0x9A5B2E, 0.9, c2=0x7C4522, bump=0.5, bscale=4), mat(0x55C83C, 0.7, bump=0.4, bscale=14)
    for x in (-2.6, -1.3, 0, 1.3, 2.6):
        if x == 1.3:
            continue
        box((x, 0, -1.65), (1.28, 1.6, 1.3), dirt, 0.08)
        box((x, 0, -0.93), (1.34, 1.66, 0.3), gr, 0.12)
    kid(False, (-0.45, -0.3, 0.45), (0.1, 0.12, 0.45), 0.95,
        [(-0.42, -0.1, -0.3), (0.35, -0.35, 0.6)], [(-0.2, 0.45, -0.35), (0.25, -0.45, -0.25)])
    q = mat(0xF7A51C, 0.3, coat=0.5)
    box((1.45, 0.1, 1.55), (1.0, 1.0, 1.0), q, 0.1, (0, 0, 0.3))
    text("?", (1.6, -0.44, 1.55), 0.85, mat(0xFFFFFF, 0.4), (math.pi / 2, 0, 0.3), 0.04)
    coin((1.45, -0.3, 0.25), 0.4)
    cloud((-2.6, 6, 3.0), 1.1)
    cloud((3.2, 7, 0.9), 1.0)
    cam((0.4, -9.5, 1.5), (0.22, 0, 0.28), 66)


@scene
def flight():
    """Брат и сестра летят между колоннами."""
    world(0x2C6CF0, 0xB6E4FF, 1.0)
    studio(0.9)
    g = mat(0x6A50F0, 0.3, coat=0.6)
    for x, z0 in ((2.15, 2.75), (2.15, -2.75)):
        box((x, 0.6, z0 - math.copysign(0.2, z0)), (1.25, 1.25, 3.6), g, 0.28)
    up = [(-0.5, -0.1, 0.55), (0.3, -0.1, 0.85)]
    back = [(-0.08, 0.1, -0.62), (0.05, 0.25, -0.58)]
    kid(True, (-0.55, -0.4, 0.55), (0.25, 0.75, 0.35), 0.95, up, back)
    kid(False, (-0.6, -0.2, -1.55), (0.25, 0.75, 0.35), 0.95, up, back)
    cloud((-2.2, 5, 2.6), 1.0)
    cloud((-1.7, 6, -2.8), 1.2)
    cam((0, -10.5, 0.2), (0.3, 0, -0.05), 62)


@scene
def patrol():
    """Кораблик со стреляющими пушками, астероиды."""
    world(0x140A40, 0x050414, 0.9)
    studio(1.0)
    stars(110)
    ball((7.5, 22, 7.5), 5, mat(0x7A3BD8, 0.8, c2=0xE0609A, bscale=0.35))
    w, t, d = mat(0xF2F5FA, 0.25, coat=0.6), mat(0x18B8A6, 0.3, coat=0.6), mat(0x39424E, 0.4, metal=0.6)
    with group((-0.15, 0, -0.35), (0.75, 0.35, -0.42), 1.0):
        ball((0, 0, 0), 0.5, w, (0.85, 3.0, 0.8))
        ball((0, 0.55, 0.26), 0.3, mat(0x1488FF, 0.05, coat=1, emit=0.4), (0.8, 1.7, 0.8))
        prism([(0.25, 0.4), (1.75, -0.55), (1.75, -1.0), (0.25, -0.75)], 0.16, t)
        prism([(-0.25, -0.75), (-1.75, -1.0), (-1.75, -0.55), (-0.25, 0.4)], 0.16, t)
        prism([(-0.75, -1.45), (0.75, -1.45), (0.3, -0.9), (-0.3, -0.9)], 0.12, t)
        for s in (-1, 1):
            limb((s * 1.72, -0.95, 0), (s * 1.72, 0.35, 0), 0.13, t)
            ball((s * 1.72, 1.6, 0), 0.09, mat(0xFFE640, emit=9), (1, 4, 1))
        cyl((0, -1.42, 0), 0.32, 0.35, d, 0.04, (math.pi / 2, 0, 0))
        ball((0, -1.95, 0), 0.27, mat(0xFF8A1E, emit=7), (1, 2.3, 1))
        ball((0, -1.8, 0), 0.17, mat(0xFFF2B0, emit=12), (1, 2, 1))
    r = mat(0x8D7A68, 0.95, c2=0x5E5046, bump=0.9, bscale=3)
    rock((-1.75, 1.5, 1.55), 0.72, r, 1)
    rock((2.1, 0.5, -1.55), 0.55, r, 5)
    cam((0, -10, 0), (0, 0, 0), 76)


@scene
def race():
    """Жёлтая гоночная машина в повороте."""
    world(0x5AB4FF, 0xD8F0FF, 1.0)
    studio(1.0)
    ground(0x4CAF3C, 0x3A9430, -0.03, bscale=1.2)
    prism([(x, y) for x, y in ((-2.3, -9), (2.3, -9), (2.3, 30), (-2.3, 30))], 0.06, mat(0x4A4D55, 0.85, bump=0.4, bscale=30), bev=0)
    for i in range(26):
        for s in (-1, 1):
            box((s * 2.45, -6 + i * 0.8, 0.05), (0.42, 0.8, 0.14), mat((0xE8222E, 0xFFFFFF)[i % 2], 0.5), 0.03)
    for i in range(8):
        box((0, -5 + i * 2.6, 0.035), (0.14, 1.3, 0.02), mat(0xFFFFFF, 0.6), 0)
    y, k = mat(0xFFC800, 0.18, coat=1), mat(0x17181C, 0.35)
    with group((0.05, -0.3, 0), (0, 0, 0.42), 1.12):
        box((0, 0, 0.42), (1.35, 3.1, 0.36), y, 0.16)
        ball((0, 1.35, 0.4), 0.6, y, (1.05, 0.85, 0.32))
        ball((0, -0.25, 0.62), 0.62, mat(0x101820, 0.04, coat=1), (0.9, 1.35, 0.72))
        ball((0, -0.35, 0.8), 0.5, y, (0.85, 1.05, 0.6))
        for s in (-0.22, 0.22):
            box((s, 1.0, 0.605), (0.16, 1.0, 0.03), k, 0.01)
            box((s, -1.2, 0.605), (0.16, 0.7, 0.03), k, 0.01)
        for sx in (-1, 1):
            for sy in (-0.98, 1.0):
                cyl((sx * 0.74, sy, 0.36), 0.37, 0.3, k, 0.07, (0, math.pi / 2, 0))
                cyl((sx * 0.8, sy, 0.36), 0.2, 0.24, steel(), 0.03, (0, math.pi / 2, 0))
            box((sx * 0.5, -1.45, 0.78), (0.08, 0.25, 0.4), k, 0.02)
            ball((sx * 0.44, 1.52, 0.5), 0.15, mat(0xFFFFFF, emit=2), (1, 0.7, 0.7))
        box((0, -1.5, 1.0), (1.6, 0.42, 0.08), mat(0xE8222E, 0.3, coat=1), 0.03)
    for x, yy in ((-4.6, 6), (4.8, 7.5), (-5.6, 11), (6.2, 13)):
        cyl((x, yy, 0.5), 0.2, 1, mat(0x6B4426), 0)
        ball((x, yy, 1.9), 1.2, mat(0x2E8B3A, 0.9, c2=0x4DB04C, bump=1, bscale=4))
    cam((-2.2, 6.6, 4.4), (0.02, 0.05, 0.42), 62)


@scene
def g2048():
    """Четыре плитки: 2, 0, 4, 8."""
    world(0xFFE0A8, 0xF2A33C, 0.8)
    studio(1.0)
    box((0, 0.55, 0), (30, 0.5, 30), mat(0xD98A1E, 0.6), 0)
    box((0, 0.2, 0), (4.1, 0.5, 4.1), mat(0x8A6A4A, 0.5), 0.4)
    for i, (t, c, k) in enumerate((("2", 0xFFF0D8, 0x7A5C40), ("0", 0xFFB057, 0xFFFFFF), ("4", 0xFF7043, 0xFFFFFF), ("8", 0xFFCB2E, 0xFFFFFF))):
        x, z = (-0.93, 0.93)[i % 2], (0.93, -0.93)[i // 2]
        box((x, -0.25, z), (1.68, 0.8, 1.68), mat(c, 0.25, coat=0.8), 0.24)
        text(t, (x, -0.66, z - 0.02), 1.5, mat(k, 0.4), (math.pi / 2, 0, 0), 0.05)
    cam((-1.5, -9.6, 1.8), (0, 0, 0), 70)


@scene
def maze():
    """Деревянный лабиринт со стальным шариком."""
    world(0xFFF0D8, 0xB88850, 0.6)
    studio(1.15)
    w, w2 = wood(0xD9A766, 0xC08A48), wood(0x8A5228, 0x6E3E1C)
    ground(0x5C3416, None, -1.0, bump=0)
    box((0, 0, -0.3), (5.6, 5.6, 0.5), w, 0.05)
    for a in range(4):
        with group((0, 0, 0), (0, 0, a * math.pi / 2)):
            box((0, 2.75, 0.12), (5.8, 0.34, 0.75), w2, 0.07)
    for x, y, sx, sy in ((-1.0, 1.1, 0.26, 3.0), (0.5, -1.3, 0.26, 2.7), (1.3, 0.9, 1.85, 0.26), (-1.75, -1.25, 1.75, 0.26)):
        box((x, y, 0.2), (sx, sy, 0.55), w2, 0.06)
    cyl((1.55, -1.3, -0.04), 0.5, 0.03, mat(0x0A0705, 1), 0)
    torus((1.55, -1.3, -0.03), 0.52, 0.06, mat(0x35D05A, 0.3, emit=0.6))
    cyl((-1.9, 1.7, -0.04), 0.42, 0.03, mat(0x0A0705, 1), 0)
    torus((-1.9, 1.7, -0.03), 0.44, 0.05, mat(0xE03030, 0.3, emit=0.4))
    ball((-0.3, -0.75, 0.42), 0.64, steel(0xF2F6FF, 0.04))
    cam((0.0, -5.2, 8.6), (0, -0.1, 0), 62)


@scene
def snake():
    """Змейка и яблоко."""
    world(0xC8F0B0, 0x4C9A3C, 0.8)
    studio(1.0)
    ground(0x79C84E, 0x5FB23E, 0, bscale=1.0)
    g = mat(0x1FA84A, 0.25, coat=0.8, c2=0xA8E03A, bscale=1.6)
    pts = [(2.2, 1.9, .25), (1.0, 2.3, .42), (-0.6, 1.9, .45), (-1.9, 1.3, .45), (-1.9, 0.1, .45), (-0.6, -0.1, .45),
           (0.7, 0.5, .45), (1.75, 0.3, .45), (1.8, -0.9, .45), (0.7, -1.3, .48), (-0.3, -1.2, .6), (-0.85, -1.25, .8)]
    tube(pts, 0.46, g, [0.12, .7, .95, 1, 1, 1, 1, 1, 1, 1, 1, 1])
    with group((-1.0, -1.35, 0.92), (0, 0, -0.45), 1.05):
        ball((0, 0, 0), 0.68, g, (1, 1.12, 0.8))
        eyes((0, -0.36, 0.42), 0.32, 0.25, (-0.05, -0.05))
        tube([(0, -0.7, -0.12), (0, -1.05, -0.15), (0.0, -1.2, -0.1)], 0.05, mat(0xE8203A))
        for s in (-1, 1):
            tube([(0, -1.18, -0.1), (s * 0.08, -1.3, -0.06), (s * 0.17, -1.42, 0)], 0.04, mat(0xE8203A))
    with group((1.15, -2.35, 0.55), (0.1, 0.12, 0)):
        for i in range(5):
            a = i * 2 * math.pi / 5
            ball((0.16 * math.cos(a), 0.16 * math.sin(a), 0), 0.5, APPLE(), (1, 1, 1.08))
        tube([(0, 0, 0.4), (0.03, 0, 0.7), (0.12, 0, 0.88)], 0.05, mat(0x5A3718))
        ball((0.32, 0, 0.78), 0.24, mat(0x3FBF3A, 0.4), (1, 0.45, 0.2), (0, -0.4, 0))
    cam((0, -7.4, 7.4), (0.02, -0.15, 0.3), 60)


def APPLE():
    return mat(0xE0141E, 0.12, coat=1)


@scene
def pong():
    """Ракетка и мячик над столом."""
    world(0x7FC4FF, 0x1C5CB8, 0.8)
    studio(1.0)
    ground(0x1266C8, None, -1.9, bump=0.05, rough=0.4)
    box((0, 0, -1.895), (0.22, 60, 0.03), mat(0xFFFFFF, 0.5), 0)
    with group((-0.35, 0, 0.25), (0.15, -0.55, 0.25)):
        cyl((0, -0.1, 0.35), 1.45, 0.12, mat(0xE01E2C, 0.55), 0.03, (math.pi / 2, 0, 0))
        cyl((0, 0, 0.35), 1.47, 0.12, wood(0xE0B070, 0xC89050), 0.02, (math.pi / 2, 0, 0))
        cyl((0, 0.1, 0.35), 1.45, 0.12, mat(0x15151A, 0.55), 0.03, (math.pi / 2, 0, 0))
        box((0, 0, -1.62), (0.5, 0.34, 1.35), wood(0xC8843E, 0x9A5A24), 0.13)
        prism([(-0.75, 0.5), (0.75, 0.5), (0.25, -0.35), (-0.25, -0.35)], 0.33, wood(0xE0B070, 0xC89050), (0, 0, -0.95), (math.pi / 2, 0, 0), 0.05)
    ball((1.35, -0.9, 0.95), 0.52, mat(0xFFFFFF, 0.4, sss=0.1))
    cam((0, -9.5, 1.6), (0.1, 0, 0.02), 76)


@scene
def reaction():
    """Секундомер с зелёным сигналом и молнией."""
    world(0xFFD9A0, 0xE07A10, 0.8)
    studio(1.0)
    box((0, 2.2, 0), (40, 0.5, 40), mat(0xF08A18, 0.6), 0)
    r = (math.pi / 2, 0, 0)
    with group((0, 0, -0.25), (0.05, 0.12, 0.28)):
        cyl((0, 0, 0), 1.85, 0.7, steel(0xE4E8F0, 0.18), 0.15, r)
        cyl((0, -0.32, 0), 1.6, 0.16, mat(0x12B84A, 0.3, emit=0.9), 0.02, r)
        for i in range(12):
            a = i * math.pi / 6
            box((1.36 * math.sin(a), -0.42, 1.36 * math.cos(a)), (0.1, 0.05, 0.3 if i % 3 == 0 else 0.18), mat(0xFFFFFF, emit=0.6), 0.01, (0, a, 0))
        prism([(0.35, 1.05), (-0.62, -0.12), (-0.08, -0.12), (-0.32, -1.05), (0.62, 0.2), (0.08, 0.2)], 0.2, mat(0xFFE21A, 0.25, emit=0.6), (0, -0.5, 0), r, 0.04)
        cyl((0, 0, 2.02), 0.24, 0.5, steel(0xC8CED8, 0.25), 0.04)
        cyl((0, 0, 2.38), 0.42, 0.42, mat(0xE8222E, 0.2, coat=1), 0.1)
        for s in (-1, 1):
            cyl((s * 1.42, 0, 1.42), 0.22, 0.45, steel(0xC8CED8, 0.25), 0.06, (0, s * math.pi / 4, 0))
    cam((0, -10, 0.8), (0.05, 0, 0.2), 67)


@scene
def simon():
    """Игрушка «Саймон»: горит синий сектор."""
    world(0x5A3A90, 0x20123C, 0.6)
    studio(0.8)
    ground(0x3A2368, None, -0.45, bump=0)
    cyl((0, 0, -0.1), 2.6, 0.7, mat(0x17171C, 0.35, coat=0.5), 0.2)
    for i, (c, e) in enumerate(((0xE8202A, .25), (0x18B84A, .25), (0xFFC814, .25), (0x2A8CFF, 5))):
        a = i * math.pi / 2 + 0.07
        sector(1.0, 2.35, a, a + math.pi / 2 - 0.14, 0.5, mat(c, 0.18, coat=1, emit=e), (0, 0, 0.3), 0.12)
    cyl((0, 0, 0.3), 0.85, 0.5, mat(0x23232B, 0.3, coat=0.5), 0.1)
    torus((0, 0, 0.55), 0.62, 0.05, steel())
    cyl((0, 0, 0.58), 0.3, 0.12, mat(0xFFFFFF, 0.3), 0.05)
    light((2, -2, 2.2), 45, 1.5, 0x3A90FF, (1.2, -1.2, 0))
    cam((0, -5.4, 8.4), (0, -0.02, 0), 62)


# ================= меню «Аркад» =================

def hen(p, s, face):
    w = mat(0xFBF7EE, 0.7, bump=0.4, bscale=9)
    red = mat(0xE02A2A, 0.4)
    with group(p, (0, 0, 0), s):
        f = face
        ball((0, 0, 0), 0.6, w, (1.15, 0.85, 0.9))
        ball((f * 0.5, 0, 0.6), 0.34, w)
        tube([(f * 0.3, 0, 0.1), (f * 0.45, 0, 0.35), (f * 0.5, 0, 0.6)], 0.33, w)
        for i in range(3):
            ball((-f * (0.65 + 0.1 * i), 0, 0.2 + i * 0.16), 0.22, w, (1.3, 0.5, 0.9))
            ball((f * (0.35 + 0.15 * i), 0, 0.96 - 0.03 * abs(i - 1)), 0.11, red, (1, 0.6, 1.3))
        ball((-f * 0.1, -0.45, 0.02), 0.36, w, (1.15, 0.4, 0.8))
        cyl((f * 0.9, 0, 0.56), 0.1, 0.28, mat(0xFFA01E, 0.4), 0, (0, f * math.pi / 2, 0), 0.0)
        ball((f * 0.8, -0.05, 0.38), 0.09, red, (0.8, 0.8, 1.4))
        ball((f * 0.62, -0.29, 0.66), 0.06, mat(0x101010, 0.1))


@scene
def eggs():
    """Волк с корзиной, куры и катящиеся яйца."""
    world(0x8CCBE8, 0xE8F2C8, 1.0)
    studio(1.0)
    ground(0x6FB648, 0x5AA038, -2.6, bscale=1)
    wd, sh = wood(0xA8703A, 0x865426), mat(0xFFF6E6, 0.35, sss=0.1)
    for s in (-1, 1):
        limb((s * 3.4, 0.6, 1.1), (s * 1.9, 0.4, 1.1), 0.12, wd)
        limb((s * 1.9, 0.4, 1.1), (s * 1.05, 0.0, 0.42), 0.12, wd)
        hen((s * 2.05, 0.4, 1.7), 0.8, -s)
    ball((1.5, 0.1, 1.08), 0.22, sh, (1, 1, 1.3), (0, 0.9, 0))
    ball((-1.25, 0.0, 0.88), 0.22, sh, (1, 1, 1.3), (0, 0.4, 0))
    f, f2, k = mat(0x6D7480, 0.85, bump=0.8, bscale=14), mat(0xC9CDD2, 0.85, bump=0.6, bscale=14), mat(0x15151A, 0.15, coat=1)
    with group((0, 0.35, -0.1)):
        ball((0, 0.2, -1.6), 0.85, f, (1, 0.8, 1.4))
        ball((0, 0, 0.35), 0.85, f, (1.08, 0.92, 0.95))
        for s in (-1, 1):
            cyl((s * 0.55, 0.1, 1.25), 0.34, 0.95, f, 0, (0, s * 0.22, 0), 0.03)
            cyl((s * 0.53, -0.1, 1.17), 0.2, 0.66, mat(0xD09090, 0.8), 0, (0, s * 0.22, 0), 0.02)
            ball((s * 0.68, -0.25, 0.02), 0.36, f2, (1, 0.8, 0.8))
            limb((s * 0.8, 0.1, -0.95), (s * 1.12, -0.75, -1.35), 0.2, f)
            ball((s * 1.1, -0.95, -1.35), 0.27, f)
            tube([(s * 0.12, -0.8, 0.83), (s * 0.35, -0.82, 0.98), (s * 0.55, -0.7, 0.96)], 0.06, mat(0x33363E, 0.8))
        ball((0, -0.75, 0.05), 0.46, f2, (1, 1.35, 0.72))
        ball((0, -1.38, 0.2), 0.17, k, (1.25, 0.9, 0.85))
        tube([(-0.36, -1.02, -0.08), (-0.18, -1.27, -0.2), (0, -1.33, -0.12), (0.18, -1.27, -0.2), (0.36, -1.02, -0.08)], 0.03, k)
        eyes((0, -0.72, 0.56), 0.27, 0.24, (0.3, 0.2))
    b1, b2 = mat(0xC98E46, 0.7), mat(0xA8702E, 0.7)
    for i in range(6):
        r = 0.98 - (5 - i) * 0.055
        torus((0, -0.95, -2.05 + i * 0.17), r, 0.1, (b1, b2)[i % 2])
        for j in range(18):
            a = j * math.pi / 9 + (i % 2) * math.pi / 18
            ball((r * 1.05 * math.cos(a), -0.95 + r * 1.05 * math.sin(a), -2.05 + i * 0.17), 0.12, (b2, b1)[i % 2], (1, 1, 0.8))
    cyl((0, -0.95, -1.75), 0.85, 0.7, b2)
    for x, y in ((-0.5, -1.2), (0.05, -1.4), (0.55, -1.15), (-0.25, -0.8), (0.3, -0.8)):
        ball((x, y, -1.18), 0.28, sh, (1, 1, 1.25), (0.3, x * 0.8, 0))
    hills(-2.6)
    cam((0, -11.5, 1.1), (0, 0, 0.05), 68)


@scene
def pinball():
    """Стол для пинбола: бамперы, флипперы, шарик."""
    world(0x4A2A90, 0x180830, 0.6)
    studio(0.75)
    ground(0x35108A, 0x4A1CB0, 0, bscale=0.5, bump=0, rough=0.15)
    for x, y, c in ((-1.25, 0.95, 0x25B4FF), (1.25, 0.95, 0xFFAE12), (0, 2.15, 0xFF2E78)):
        cyl((x, y, 0.2), 0.75, 0.4, mat(0xF4F4FA, 0.3), 0.05)
        torus((x, y, 0.42), 0.7, 0.13, mat(c, 0.2, coat=1, emit=1.6))
        cyl((x, y, 0.62), 0.62, 0.22, mat(c, 0.7, emit=0.2), 0.08)
        prism(starpts(0.42), 0.08, mat(0xFFFFFF, 0.9, emit=0.6), (x, y, 0.8), bev=0)
    for s in (-1, 1):
        a, b = Vector((s * 1.8, -1.35, 0.32)), Vector((s * 0.45, -2.0, 0.32))
        t0 = math.atan2(b.y - a.y, b.x - a.x)
        arc = lambda c, r, m: [(c.x + r * math.cos(t0 + m + k * math.pi / 12), c.y + r * math.sin(t0 + m + k * math.pi / 12)) for k in range(13)]
        prism(arc(b, 0.18, -math.pi / 2) + arc(a, 0.34, math.pi / 2), 0.36, mat(0xFF3560, 0.2, coat=1, emit=0.3), (0, 0, 0.32), bev=0.06)
        cyl(a + Vector((0, 0, 0.2)), 0.16, 0.12, steel(), 0.03)
        limb((s * 3.4, -0.45, 0.32), (s * 2.1, -1.1, 0.32), 0.14, mat(0x8A5CFF, 0.2, emit=1.2))
        prism([(s * 2.15, 0.35), (s * 2.95, -0.2), (s * 2.95, 0.95)][::s], 0.5, mat(0x24D860, 0.2, coat=1, emit=0.5), (0, 0, 0.25), bev=0.1)
    ball((0.15, -0.5, 0.42), 0.42, steel(0xF4F6FF, 0.03))
    for i in range(7):
        a = math.pi * (0.2 + 0.1 * i)
        ball((3.3 * math.cos(a), 0.4 + 3.0 * math.sin(a), 0.08), 0.13, mat((0xFFE040, 0xFF5AA0)[i % 2], emit=4))
    cam((0, -6.3, 8.2), (0, 0.0, 0), 54)


def slime(p, r, c, look):
    m = mat(c, 0.08, coat=1, sss=0.6, trans=0.25)
    with group(p):
        ball((0, 0, r * 0.72), r, m, (1.08, 1.0, 0.92))
        ball((0, 0, r * 0.22), r * 1.12, m, (1.08, 1.0, 0.3))
        eyes((0, -r * 0.88, r * 0.88), r * 0.34, r * 0.24, look)
        tube([(-r * .2, -r * .98, r * .5), (0, -r * 1.04, r * .4), (r * .2, -r * .98, r * .5)], r * 0.035, mat(0x123018))


@scene
def slimes():
    """Большой зелёный слизень и двое поменьше на лугу."""
    world(0x3C8CD8, 0xD0F0C8, 1.0)
    studio(1.0)
    ground(0x3E8A38, 0x55A843, 0, bscale=1)
    grass(420, (-5, 5, -2.8, 5), 0, h=0.35, avoid=lambda x, y: math.hypot(x, y) < 1.5 or math.hypot(x + 1.55, y + 1.35) < 0.75 or math.hypot(x - 1.5, y + 1.45) < 0.8)
    slime((0, 0, 0), 1.45, 0x35D84A, (0.1, -0.15))
    slime((-1.55, -1.35, 0), 0.6, 0x26B4FF, (0.3, 0.1))
    slime((1.5, -1.45, 0), 0.64, 0xA94DFF, (-0.3, 0.1))
    for x, y in ((-2.9, 0.6), (2.7, 0.7), (0.4, -2.3)):
        for i in range(6):
            a = i * math.pi / 3
            ball((x + 0.13 * math.cos(a), y - 0.05, 0.42 + 0.13 * math.sin(a)), 0.085, mat(0xFFFFFF, 0.6))
        ball((x, y - 0.1, 0.42), 0.08, mat(0xFFC81E))
    hills(0)
    cam((0, -9.5, 3.1), (0, 0, 0.9), 62)


@scene
def bricks():
    """Кольца кирпичей вокруг светящегося ядра, мяч и ракетка."""
    world(0x1A2C50, 0x060A16, 0.7)
    studio(0.9)
    ground(0x0C1730, 0x132244, -0.4, bump=0, rough=0.25)
    cs = (0x38C0FF, 0xA050FF, 0xFF3A58, 0xFFA01E)
    for j, n in enumerate((8, 12, 16)):
        r = 0.95 + j * 0.56
        for k in range(n):
            if (j, k) in ((2, 11), (2, 12), (1, 9), (2, 3)):
                continue
            a = 2 * math.pi * k / n + j * 0.2
            sector(r, r + 0.48, a + 0.03 / r, a + 2 * math.pi / n - 0.03 / r, 0.55,
                   mat(cs[(j + (k * 7) % 3) % 4], 0.25, coat=0.8, emit=0.12), (0, 0, 0), 0.06)
    ball((0, 0, 0.1), 0.6, mat(0x50E8FF, 0.1, emit=3))
    sector(3.0, 3.3, 3.95, 4.95, 0.5, mat(0xF4F8FF, 0.2, coat=1, emit=0.7), (0, 0, 0), 0.12)
    ball((0.35, -2.45, 0.1), 0.26, mat(0xFFFFFF, 0.1, coat=1, emit=1.2))
    for i in range(1, 4):
        ball((0.35 + 0.17 * i, -2.45 - 0.1 * i, 0.08), 0.2 - 0.045 * i, mat(0x9ADCFF, emit=1.5))
    cam((0, -5.4, 9.2), (0, -0.25, 0), 56)


@scene
def bubbles():
    """Гроздь блестящих шаров и пушка."""
    world(0x3C98F0, 0x0A2A66, 0.8)
    studio(1.0)
    box((0, 3, 0), (40, 0.5, 40), mat(0x1558B8, 0.6), 0)
    cs = (0xF02A48, 0x20B4FF, 0x2ED048, 0xFFBE14, 0xB04CFF)
    ms = [mat(c, 0.06, coat=1, sss=0.2) for c in cs]
    seq = [0, 1, 2, 3, 0, 1, 4, 2, 3, 4, 1, 0, 3, 2, 4, 1, 0, 2, 3]
    pts = [(q + r * 0.5, r * 0.866) for r in range(-2, 3) for q in range(-2, 3) if abs(q + r) <= 2]
    for i, (x, z) in enumerate(pts):
        if i in (0, 2):
            continue
        ball((x * 1.12, 0, 0.75 + z * 1.12), 0.56, ms[seq[i]])
    with group((0, -0.1, -2.75), (0, 0, 0)):
        cyl((0, 0, 0.35), 0.42, 1.2, steel(0x8FA8D8, 0.25), 0.05, r2=0.5)
        torus((0, 0, 0.95), 0.5, 0.1, steel(0xD8E4FF, 0.15))
        ball((0, 0, -0.45), 0.85, mat(0x2C4C90, 0.25, coat=0.8))
    ball((0, -0.1, -1.7), 0.5, ms[3])
    gl = mat(0xDDF2FF, 0.02, trans=1.0)
    for x, z, r in ((-2.6, -1.3, 0.3), (2.6, -1.6, 0.36), (2.9, 2.2, 0.22), (-2.7, 2.5, 0.26), (-1.6, -2.2, 0.18)):
        ball((x, -0.5, z), r, gl)
    cam((0, -11, 0.2), (0, 0, -0.35), 62)


@scene
def bombs():
    """Енот на крыше роняет бомбу, внизу ушат с водой."""
    world(0x3A3F98, 0x141A48, 0.8)
    studio(0.95)
    stars(50, 20, 9)
    ball((2.9, 14, 3.4), 1.0, mat(0xFFF2C0, emit=1.6))
    b, wi = mat(0x232A5C, 0.9), mat(0xFFD860, emit=2.2)
    rnd = random.Random(4)
    for i in range(9):
        x, h = -5.2 + i * 1.3, rnd.uniform(1.6, 3.2)
        box((x, 7, -3.9 + h / 2), (1.15, 1, h), b, 0.02)
        for r in range(int(h / 0.5)):
            for c in (-0.28, 0.28):
                if rnd.random() < 0.5:
                    box((x + c, 6.48, -4.0 + h - 0.35 - r * 0.5), (0.2, 0.05, 0.26), wi, 0)
    br = mat(0xB4573A, 0.8, bump=0.4, bscale=12)
    for i in range(8):
        box((-3.15 + i * 0.9, 0.3, 0.58), (0.86, 0.9, 0.36), br, 0.05)
    g, d, l = mat(0x8C94A2, 0.9, bump=0.7, bscale=12), mat(0x2A2C36, 0.85), mat(0xF0F2F4, 0.85)
    with group((0, 0.15, 1.75), (0, 0, 0), 1.15):
        ball((0, 0, 0), 0.85, g, (1.15, 0.9, 0.92))
        for s in (-1, 1):
            ball((s * 0.68, 0.05, 0.72), 0.3, g, (1, 0.6, 1))
            ball((s * 0.68, -0.1, 0.7), 0.18, d, (1, 0.5, 1))
            ball((s * 0.36, -0.6, 0.08), 0.34, d, (1.15, 0.6, 0.85), (0, s * 0.45, 0))
            ball((s * 0.4, -0.62, 0.42), 0.24, l, (1.2, 0.5, 0.45), (0, s * 0.3, 0))
            ball((s * 0.95, -0.55, -0.72), 0.22, d, (1, 1.1, 0.8))
        ball((0, -0.72, -0.22), 0.34, l, (1.1, 0.9, 0.75))
        ball((0, -1.03, -0.1), 0.12, mat(0x101014, 0.1, coat=1), (1.3, 0.8, 0.9))
        eyes((0, -0.8, 0.1), 0.34, 0.15, (0, -0.35))
    with group((0.1, -0.5, -0.55), (0, 0.4, 0)):
        ball((0, 0, 0), 0.56, mat(0x1C1E28, 0.15, coat=1))
        cyl((0, 0, 0.56), 0.18, 0.2, mat(0x50545F, 0.3, metal=0.8), 0.03)
        tube([(0, 0, 0.6), (0.05, 0, 0.85), (0.25, 0, 0.95)], 0.05, mat(0xD8C090, 0.8))
        ball((0.28, 0, 0.98), 0.13, mat(0xFFB020, emit=14))
    light((0.4, -1.4, 0.5), 25, 0.4, 0xFFA040, (0.1, -0.5, -0.5))
    cyl((0.1, -0.3, -2.35), 0.98, 1.0, mat(0xE0352E, 0.35, coat=0.6), 0.04, r2=1.3)
    torus((0.1, -0.3, -1.85), 1.28, 0.1, mat(0xFFFFFF, 0.3, coat=0.6))
    cyl((0.1, -0.3, -1.84), 1.24, 0.1, mat(0x2AA8F8, 0.05, coat=1, bump=0.3, bscale=3, emit=0.25), 0)
    box((0, 0, -3.4), (30, 9, 1), mat(0x2C3468, 0.9), 0)
    cam((0, -11, 1.6), (0.05, 0, 0.05), 62)


@scene
def moles():
    """Крот выглядывает из норы, над ним молоток."""
    world(0x6CC0FF, 0xD8F4C0, 1.0)
    studio(1.0)
    ground(0x62B83E, 0x4CA030, 0, bscale=1)
    dirt = mat(0x8A5630, 0.95, c2=0x6A3E20, bump=1, bscale=3)
    grass(330, (-4.5, 4.5, -3, 5), 0, h=0.3, avoid=lambda x, y: math.hypot(x + 0.2, y) < 2.0)
    for i in range(26):
        a = i * 2 * math.pi / 26
        rock((-0.2 + 1.55 * math.cos(a), 1.35 * math.sin(a), 0.08), 0.34 + 0.06 * (i % 3), dirt, i)
    f, pk = mat(0x6E4A34, 0.9, bump=0.7, bscale=16), mat(0xFF8FA0, 0.4, sss=0.2)
    with group((-0.2, 0, 0)):
        ball((0, 0, 0.55), 1.12, f, (1, 0.88, 1.5))
        ball((0, -0.78, 1.02), 0.5, mat(0xD9B08C, 0.8), (1.15, 0.8, 0.8))
        ball((0, -1.2, 1.2), 0.24, pk, (1.2, 0.8, 0.9))
        for s in (-0.115, 0.115):
            box((s, -1.12, 0.68), (0.2, 0.1, 0.3), mat(0xFFFFFF, 0.2), 0.03)
        eyes((0, -0.76, 1.58), 0.34, 0.23, (0.35, 0.4))
        for s in (-1, 1):
            ball((s * 0.98, -1.05, 0.5), 0.32, pk, (1, 0.7, 0.75))
            for j in (-1, 0, 1):
                ball((s * 0.98 + j * 0.17, -1.26, 0.38), 0.1, pk, (0.8, 1, 1.3))
            for z in (0.0, 0.14):
                tube([(s * 0.45, -1.1, 1.05 + z), (s * 1.05, -1.1, 1.12 + z * 2)], 0.015, mat(0x2A1A10))
    with group((1.55, -0.2, 2.95), (0, -0.62, 0.15)):
        tube([(0, 0, 0), (0, 0, -2.3)][::1], 0.13, wood(0xD8A060, 0xB87C3C))
        cyl((0, 0, 0), 0.6, 1.5, mat(0xE8262E, 0.25, coat=1), 0.1, (0, math.pi / 2, 0))
        for s in (-1, 1):
            torus((s * 0.62, 0, 0), 0.58, 0.09, mat(0xFFD23A, 0.25, coat=1), (0, math.pi / 2, 0))
    hills(0)
    cam((0, -9.8, 3.6), (0.2, 0, 1.45), 57)


@scene
def warp():
    """Воронка: кораблик на краю, из глубины лезут пришельцы."""
    world(0x2A0E60, 0x0A0420, 0.7)
    studio(0.7)
    n, v = 16, mat(0xA050FF, 0.2, emit=2.2)
    floor = mat(0x1A0838, 0.4)
    ring = lambda r, z: [Vector((r * math.cos(i * 2 * math.pi / n), r * math.sin(i * 2 * math.pi / n), z)) for i in range(n)]
    lv = [(3.05, 0), (2.25, -1.8), (1.55, -4.2), (0.95, -7.5), (0.45, -12)]
    for (r0, z0), (r1, z1) in zip(lv, lv[1:]):
        a, b = ring(r0, z0), ring(r1, z1)
        for i in range(n):
            limb(a[i], b[i], 0.028, v)
            me = D.meshes.new("f")
            me.from_pydata([p * 1 for p in (a[i], a[(i + 1) % n], b[(i + 1) % n], b[i])], [], [(0, 1, 2, 3)])
            o = D.objects.new("f", me)
            bpy.context.collection.objects.link(o)
            o.location = (0, 0, -0.03)
            done(o, floor, False)
    for r, z in lv:
        p = ring(r, z)
        for i in range(n):
            limb(p[i], p[(i + 1) % n], 0.05 if z == 0 else 0.03, v)
    ball((0, 0, -12), 0.5, mat(0xFFB0FF, emit=8))
    with group((0, -2.35, 0.5), (-0.1, 0, 0), 0.8):
        w, bl = mat(0xF4F6FC, 0.2, coat=0.8), mat(0x1E78FF, 0.2, coat=0.8)
        ball((0, 0, 0), 0.42, w, (0.9, 2.3, 0.7))
        ball((0, 0.25, 0.22), 0.24, mat(0x30C8FF, 0.05, coat=1, emit=0.6), (0.8, 1.5, 0.7))
        for s in (-1, 1):
            prism([(s * 0.25, 0.25), (s * 1.35, -0.45), (s * 1.35, -0.85), (s * 0.25, -0.6)][::s], 0.14, bl)
            ball((s * 0.2, -0.95, 0), 0.16, mat(0xFF9A2A, emit=8), (1, 1.6, 1))
    ball((0, -0.75, -0.6), 0.1, mat(0xFFF060, emit=10), (1, 3.5, 1), (-0.8, 0, 0))
    for x, y, z, r, c in ((-1.2, 1.35, -1.0, 0.52, 0x3DE04A), (1.35, 0.7, -1.5, 0.45, 0xFF4A60), (0.15, 1.1, -3.6, 0.36, 0xFFC020)):
        with group((x, y, z), (-0.95, 0, 0)):
            ball((0, 0, 0), r, mat(c, 0.2, coat=1, emit=0.25), (1.15, 1, 0.95))
            eyes((0, -r * 0.85, r * 0.15), r * 0.38, r * 0.3)
            for s in (-1, 1):
                limb((s * r * 0.4, 0, r * 0.8), (s * r * 0.65, 0, r * 1.45), r * 0.08, mat(c, 0.3))
                ball((s * r * 0.65, 0, r * 1.45), r * 0.17, mat(0xFFFFFF, emit=1))
    cam((0, -3.8, 8.9), (0, -0.25, 0), 51)


@scene
def rocks():
    """Бело-красная ракета среди каменных глыб и кристаллов."""
    world(0x182A60, 0x060A1C, 0.9)
    studio(1.0)
    stars(90)
    r = mat(0x94806C, 0.95, c2=0x64564A, bump=0.9, bscale=3)
    for i, (x, y, z, k) in enumerate(((-1.8, 0.6, 1.5, 1.05), (2.15, 1.2, 1.75, 0.7), (1.75, 0, -1.65, 0.95), (-2.35, 1.5, -1.3, 0.6))):
        rock((x, y, z), k, r, i * 3 + 1)
    cr = mat(0x2FF0DC, 0.08, coat=1, emit=0.7)
    for x, z, a in ((0.35, 2.05, 0.2), (-1.15, -2.1, -0.4), (2.5, 0.15, 0.6)):
        with group((x, -0.3, z), (0.2, a, 0), 0.85):
            bpy.ops.mesh.primitive_cone_add(vertices=6, radius1=0.26, radius2=0, depth=0.5, location=(0, 0, 0.25))
            done(bpy.context.object, cr, False)
            bpy.ops.mesh.primitive_cone_add(vertices=6, radius1=0, radius2=0.26, depth=0.3, location=(0, 0, -0.15))
            done(bpy.context.object, cr, False)
    w, rd = mat(0xF6F6FA, 0.2, coat=0.8), mat(0xEE2430, 0.2, coat=0.8)
    with group((-0.05, -0.4, -0.1), (0.1, 0.65, 0), 1.0):
        ball((0, 0, 0), 0.62, w, (1, 1, 1.85))
        with group((0, 0, 0.62)):
            cyl((0, 0, 0.42), 0.47, 0.75, rd, 0.02, r2=0.05)
        torus((0, 0, 0.55), 0.55, 0.05, rd)
        torus((0, -0.56, 0.12), 0.23, 0.07, rd, (math.pi / 2, 0, 0))
        ball((0, -0.52, 0.12), 0.22, mat(0x2A9CFF, 0.05, coat=1, emit=0.4), (1, 0.5, 1))
        for a in (0.3, 0.3 + 2.09, 0.3 + 4.19):
            with group((0, 0, 0), (0, 0, a)):
                prism([(0.4, -0.2), (1.05, -0.95), (1.0, -1.45), (0.35, -0.95)], 0.13, rd, rot=(math.pi / 2, 0, 0))
        cyl((0, 0, -1.1), 0.34, 0.25, mat(0x39424E, 0.4, metal=0.6), 0.03)
        ball((0, 0, -1.55), 0.3, mat(0xFF8A1E, emit=7), (1, 1, 1.9))
        ball((0, 0, -1.42), 0.18, mat(0xFFF2B0, emit=12), (1, 1, 1.6))
    cam((0, -11, 0), (0, 0, 0), 72)



@scene
def bun():
    """Колобок на лесной тропинке между живыми изгородями, за ним лиса и волк."""
    world(0x8CD0F0, 0xD8F0B8, 1.0)
    studio(1.0)
    ground(0xB8864E, 0x9C6C3A, 0, bscale=1.2, bump=0.4)
    hg = [mat(c, 0.85, c2=c2, bump=1, bscale=6) for c, c2 in ((0x2F8A34, 0x4CB040), (0x38963A, 0x58BC48))]
    rnd = random.Random(7)
    def hedge(x0, x1, y0, y1, h):
        box(((x0 + x1) / 2, (y0 + y1) / 2, h / 2), (x1 - x0, y1 - y0, h), hg[0], 0.15)
        for _ in range(int((x1 - x0) * (y1 - y0) * 7) + 4):
            rock((rnd.uniform(x0, x1), rnd.uniform(y0, y1), h * rnd.uniform(0.85, 1.0)), rnd.uniform(0.26, 0.4), hg[rnd.randrange(2)], rnd.random() * 9)
    hedge(-5.5, 5.5, 3.0, 4.2, 1.5)
    hedge(-5.5, -1.75, -3.6, -1.7, 0.7)
    hedge(1.75, 5.5, -3.6, -1.7, 0.7)
    for x, y in ((0, -2.35), (0, -3.1), (2.5, -0.35), (3.3, -0.35)):
        ball((x, y, 0.2), 0.16, mat(0xE8203A, 0.15, coat=1))
    bn = mat(0xF2B04A, 0.5, c2=0xE09030, bump=0.12, bscale=2, coat=0.35)
    with group((0.35, -0.75, 0.98), (0, 0.1, 0.12)):
        ball((0, 0, 0), 1.0, bn, (1, 0.97, 0.95))
        eyes((0, -0.86, 0.26), 0.32, 0.2, (0.15, 0))
        for s in (-1, 1):
            ball((s * 0.6, -0.72, -0.12), 0.18, mat(0xF0603C, 0.6), (1, 0.45, 0.75))
        tube([(-0.36, -0.9, -0.2), (0, -1.02, -0.42), (0.36, -0.9, -0.2)], 0.05, mat(0x8A2C1C))
    for x, y, c, l, k in ((-1.75, 0.75, 0xF0702A, 0xFFF4E8, 0.72), (1.75, 1.5, 0x737B88, 0xC9CDD2, 0.76)):
        f, f2, dk = mat(c, 0.85, bump=0.6, bscale=14), mat(l, 0.85), mat(0x15151A, 0.15, coat=1)
        with group((x, y, 0.85), (0, 0, -0.15 * x), k):
            ball((0, 0, 0.35), 0.85, f, (1.08, 0.92, 0.95))
            ball((0, 0.2, -0.7), 0.7, f)
            for s in (-1, 1):
                cyl((s * 0.55, 0.1, 1.25), 0.34, 0.85, f, 0, (0, s * 0.22, 0), 0.03)
                cyl((s * 0.53, -0.1, 1.17), 0.2, 0.6, mat(0x3A2A2A, 0.8), 0, (0, s * 0.22, 0), 0.02)
                ball((s * 0.58, -0.4, 0.05), 0.38, f2, (1, 0.8, 0.8))
                tube([(s * 0.12, -0.8, 0.83), (s * 0.35, -0.82, 0.98), (s * 0.55, -0.7, 0.96)], 0.06, dk)
            cyl((0, -1.05, 0.1), 0.42, 0.95, f2, 0, (math.pi / 2, 0, 0), 0.12)
            ball((0, -1.52, 0.12), 0.16, dk)
            eyes((0, -0.74, 0.56), 0.27, 0.22, (0.3 if x < 0 else -0.3, -0.2))
    cam((0, -9.2, 4.8), (0, 0, 0.85), 58)



@scene
def slice():
    """«Борщ»: разрезанные свёкла и капуста, картошка, помидор и злой перец."""
    world(0xBFF0EA, 0x50B8B0, 0.8)
    studio(1.0)
    for i in range(-5, 6):
        for j in range(-5, 6):
            box((i * 0.95, 3, j * 0.95), (0.95, 0.1, 0.95), mat((0x18A8A0, 0x7ADCD2, 0xE4FAF6)[(i % 2) + (j % 2)], 0.85), 0)
    q = (math.pi / 2, 0, 0)

    def half(r, skin, flesh, sx=1.0):             # половинка: срез смотрит в -Y
        bpy.ops.mesh.primitive_uv_sphere_add(segments=48, ring_count=24, radius=r)
        o = bpy.context.object
        for v in o.data.vertices:
            v.co.y = max(0, v.co.y)
        o.scale = (sx, 1, 1)
        done(o, skin)
        cyl((0, 0, 0), r * 0.98, 0.05, flesh, 0, q).scale = (sx, 1, 1)
    bs, bf, br = mat(0x7A1238, 0.5, bump=0.3, bscale=8), mat(0xC8185C, 0.25, coat=0.7), mat(0xF07AA8, 0.4)
    leaf, stem = mat(0x3FA83A, 0.5, bump=0.3), mat(0xC01850, 0.4)
    for p, rot, up in (((-1.45, 0, 1.3), (0, -0.5, 0.25), True), ((-0.1, 0.2, 0.2), (0, 2.5, -0.3), False)):
        with group(p, rot):
            half(1.0, bs, bf)
            for r in (0.32, 0.56, 0.78):
                torus((0, -0.03, 0), r, 0.025, br, q)
            if up:
                for k in (-0.35, 0, 0.35):
                    tube([(0, 0.1, 0.9), (k * 0.6, 0.1, 1.3), (k * 1.6, 0.1, 1.65)], 0.06, stem)
                    ball((k * 1.9, 0.1, 1.8), 0.3, leaf, (0.6, 0.25, 1.1), (0, k, 0))
            else:
                tube([(0, 0.1, -0.9), (0.03, 0.1, -1.25), (0.15, 0.1, -1.55)], 0.13, bs, [1.3, 0.6, 0.1])
    cg, cw = mat(0x7CC85A, 0.5, bump=0.4, bscale=4), mat(0xF2F8D8, 0.4)
    with group((1.75, 0.1, 1.25), (0, 0.4, -0.35)):
        half(1.15, cg, cw)
        for k in range(1, 6):
            for s in (-1, 1):
                r = 0.17 * k
                tube([(s * 0.06, -0.05, -0.75 + 0.1 * k), (s * r * 1.15, -0.05, -0.3), (s * r * 1.1, -0.05, 0.25), (s * 0.05, -0.05, 0.2 * k)], 0.03, mat(0x8CCB62, 0.5))
        box((0, -0.03, -0.75), (0.24, 0.06, 0.5), mat(0xDDEBB0, 0.5), 0.02)
    rock((-1.95, -0.3, -1.05), 0.72, mat(0xC89A5C, 0.8, c2=0xB08044, bump=0.2, bscale=3), 2)
    with group((1.95, -0.3, -0.85), (0.2, 0.3, 0)):
        ball((0, 0, 0), 0.72, mat(0xEE2A1C, 0.1, coat=1), (1, 1, 0.88))
        for i in range(5):
            a = i * 2 * math.pi / 5
            limb((0, 0, 0.64), (0.3 * math.cos(a), 0.3 * math.sin(a), 0.66), 0.045, leaf)
    with group((0.05, -0.8, -1.85), (0, 0.15, 0)):
        tube([(0, 0, 0.75), (0, 0, 0.3), (0.05, 0, -0.35), (0.45, 0, -0.95)], 0.52, mat(0xE01420, 0.1, coat=1), [0.9, 1.15, 0.8, 0.1])
        cyl((0, 0, 0.82), 0.4, 0.14, leaf, 0.05)
        tube([(0, 0, 0.85), (-0.05, 0, 1.1), (-0.22, 0, 1.25)], 0.09, leaf)
        ball((-0.25, 0, 1.42), 0.17, mat(0xFFA01E, emit=8), (0.8, 0.8, 1.5))
        eyes((0, -0.5, 0.32), 0.21, 0.17, (0, -0.1))
        for s in (-1, 1):
            limb((s * 0.06, -0.66, 0.45), (s * 0.4, -0.6, 0.64), 0.05, mat(0x3A060A))
        tube([(-0.2, -0.54, -0.1), (0, -0.56, 0.0), (0.2, -0.54, -0.1)], 0.035, mat(0x3A060A))
    cam((0, -11, 0), (0, 0, 0), 66)


@scene
def vortex():
    """Солнце в центре, вокруг светящиеся дуги с проходами и комета."""
    world(0x1C2468, 0x080A28, 0.6)
    studio(0.6)
    ground(0x141A58, 0x202878, -0.5, bump=0, rough=0.4, bscale=0.6)
    rnd = random.Random(3)
    for _ in range(50):
        ball((rnd.uniform(-5, 5), rnd.uniform(-5, 5), 0.02), rnd.uniform(0.02, 0.05), mat(0xFFFFFF, emit=3))
    y = mat(0xFFC21A, 0.35, emit=0.9)
    with group((0, 0, 0.35), (0.42, 0, 0)):       # лицо повёрнуто к камере
        ball((0, 0, 0), 0.95, y, (1, 1, 0.7))
        for i in range(12):
            a = i * math.pi / 6
            ball((1.12 * math.cos(a), 1.12 * math.sin(a), 0), 0.2, mat(0xFF9A1E, 0.3, emit=1), (1.5, 0.6, 0.6), (0, 0, a))
        k = mat(0x3A1C08, 0.2)
        for s in (-1, 1):
            ball((s * 0.32, 0.16, 0.6), 0.12, k, (0.85, 1.3, 0.6))
            ball((s * 0.36, 0.24, 0.68), 0.035, mat(0xFFFFFF, emit=2))
            ball((s * 0.56, -0.12, 0.5), 0.13, mat(0xFF7A4A, 0.6), (1, 0.7, 0.4))
        tube([(-0.32, -0.16, 0.62), (0, -0.44, 0.66), (0.32, -0.16, 0.62)], 0.045, k)
    for r, c, segs in ((1.85, 0xFF4FA0, ((0.3, 2.2), (2.9, 5.4))), (2.75, 0x30D8FF, ((-0.75, 0.75), (1.4, 3.3), (3.9, 5.0)))):
        for a0, a1 in segs:
            n = 14
            tube([(r * math.cos(a0 + (a1 - a0) * i / n), r * math.sin(a0 + (a1 - a0) * i / n), 0.2) for i in range(n + 1)], 0.17, mat(c, 0.2, coat=1, emit=1.6))
    for i in range(9):
        a = 1.05 + 0.085 * i
        ball((2.3 * math.cos(a), 2.3 * math.sin(a), 0.3), 0.24 * (1 - i / 10), mat((0xFFFFFF, 0xB8E4FF)[i > 0], emit=3 - 0.25 * i))
    cam((0, -4.2, 9.6), (0, -0.05, 0), 55)


@scene
def stack():
    """«Торт»: коржи с кремом, верхний сдвинут, вишенка."""
    world(0xFFD0E0, 0xF59AC0, 1.0)
    studio(1.0)
    box((0, 6, 0), (40, 0.4, 40), mat(0xF7A8C8, 0.8), 0)
    cyl((0, 0, -2.75), 2.35, 0.14, mat(0xFFFFFF, 0.15, coat=1), 0.05)
    cr = mat(0xFFF8EC, 0.4, sss=0.2)
    layers = (0x5A2E18, 0xF0587C, 0xF8DC9C, 0x5A2E18, 0xF0587C)
    for i, c in enumerate(layers):
        z, dx = -2.3 + i * 0.82, 0.0 if i < 4 else 0.62
        r = 1.72 - 0.05 * i
        cyl((dx, 0, z), r, 0.62, mat(c, 0.8, bump=0.6, bscale=12), 0.08)
        cyl((dx, 0, z + 0.39), r + 0.05, 0.24, cr, 0.11)
        for k in range(18):                       # потёки крема
            a = k * math.pi / 9
            h = 0.12 + 0.14 * ((k * 7 + i * 3) % 5) / 4
            ball((dx + (r + 0.0) * math.cos(a), (r + 0.0) * math.sin(a), z + 0.3), 0.15, cr, (1, 1, 1 + h * 4))
    for k in range(8):
        a = k * math.pi / 4
        cyl((0.62 + 1.12 * math.cos(a), 1.12 * math.sin(a), 1.66), 0.24, 0.34, cr, 0.03, r2=0.04)
    ball((0.62, -0.1, 1.92), 0.42, mat(0xD80E24, 0.05, coat=1))
    tube([(0.62, -0.1, 2.25), (0.7, -0.1, 2.6), (1.0, -0.1, 2.9)], 0.04, mat(0x4A7A20))
    cam((0, -10.5, 3.6), (0.12, 0, -0.08), 60)


@scene
def knives():
    """«Вилки»: головка сыра, в ней торчат вилки, на краю помидорка."""
    world(0x80A8F0, 0x2C50A8, 0.8)
    studio(1.0)
    box((0, 3, 0), (40, 0.5, 40), mat(0x3A62C0, 0.6), 0)
    q = (math.pi / 2, 0, 0)
    ch = mat(0xFFC93A, 0.4, coat=0.4, sss=0.15)
    o = cyl((0, 0, 0), 1.6, 0.9, ch, 0, q)
    rnd = random.Random(9)
    for x, z, r in ((-0.7, 0.6, 0.34), (0.5, 0.85, 0.24), (0.75, -0.1, 0.38), (-0.35, -0.45, 0.28), (0.25, -0.95, 0.26), (-1.05, -0.35, 0.2), (0.0, 0.25, 0.17), (-0.15, 1.15, 0.15), (1.15, 0.6, 0.16), (-0.75, -1.05, 0.17)):
        bpy.ops.mesh.primitive_uv_sphere_add(segments=32, ring_count=16, radius=r, location=(x, -0.45 - r * 0.25, z))
        h = bpy.context.object
        h.data.materials.append(mat(0xE09A18, 0.5))
        for p in h.data.polygons:
            p.use_smooth = True
        h.hide_render = True
        m = o.modifiers.new("h", "BOOLEAN")
        m.object, m.operation, m.solver = h, "DIFFERENCE", "EXACT"
    bevel(o, 0.05)
    st = mat(0xE8EEF8, 0.15, metal=0.6, coat=1)
    for a in (-2.6, -1.6, 0.45, 1.5, 2.75):
        with group((0, 0, 0), (0, a, 0)):
            for x in (-0.18, -0.06, 0.06, 0.18):
                limb((x, 0, 1.45), (x, 0, 2.0), 0.035, st)
            box((0, 0, 2.08), (0.44, 0.09, 0.26), st, 0.04)
            limb((0, 0, 2.2), (0, 0, 2.55), 0.065, st)
            box((0, 0, 2.85), (0.24, 0.18, 0.75), mat(0xE8364A, 0.25, coat=0.8), 0.08)
    with group((-0.95, -0.1, 1.72), (0.1, -0.5, 0)):
        ball((0, 0, 0), 0.42, mat(0xEE2018, 0.08, coat=1))
        for i in range(5):
            a = i * 2 * math.pi / 5
            limb((0, 0, 0.4), (0.24 * math.cos(a), 0.24 * math.sin(a), 0.4), 0.035, mat(0x3F9A34, 0.5))
        tube([(0, 0, 0.4), (0.02, 0, 0.55), (0.1, 0, 0.66)], 0.035, mat(0x3F9A34, 0.5))
    cam((0.6, -11, 1.0), (0, 0, 0.05), 59)



@scene
def hamster():
    """«Хомяки»: хомяк в шлеме летит из рогатки в крепость из дерева и льда."""
    world(0x4CA8F0, 0xD8F2FF, 1.0)
    studio(1.0)
    ground(0x74C64A, 0x5EB03A, -2.5, bscale=1)
    hills(-2.6)
    wd, ice = wood(0xC08848, 0x986430), mat(0xA8E4FF, 0.05, coat=1, trans=0.5, emit=0.12)
    for z, x, w, m in ((-1.75, 1.0, 0.32, wd), (-1.75, 2.5, 0.32, wd), (0.15, 1.15, 0.3, ice), (0.15, 2.35, 0.3, ice)):
        box((x, 0.6, z), (w, 0.7, 1.5), m, 0.04)
    box((1.75, 0.6, -0.82), (2.2, 0.8, 0.3), ice, 0.04)
    box((1.75, 0.6, 1.05), (1.8, 0.8, 0.28), wd, 0.04)
    for x, z, k in ((1.75, -1.95, 1.0), (1.75, -0.2, 0.85), (1.75, 1.6, 0.8)):
        with group((x, 0.45, z), scale=k):        # роботы
            box((0, 0, 0), (0.85, 0.7, 0.7), mat(0x9AA6B8, 0.3, metal=0.5), 0.12)
            box((0, -0.34, 0.02), (0.65, 0.06, 0.36), mat(0x18202C, 0.2), 0.05)
            for s in (-1, 1):
                ball((s * 0.16, -0.39, 0.03), 0.085, mat(0xFF3A30, emit=4))
            limb((0, 0, 0.35), (0, 0, 0.55), 0.035, steel())
            ball((0, 0, 0.6), 0.08, mat(0xFF3A30, emit=2))
    sw = wood(0x8A5228, 0x6A3C1A)                 # рогатка
    limb((-2.35, 0.3, -2.6), (-2.35, 0.3, -1.6), 0.15, sw)
    for s in (-1, 1):
        tube([(-2.35, 0.3, -1.6), (-2.35 + s * 0.3, 0.3, -1.35), (-2.35 + s * 0.42, 0.3, -0.8)], 0.13, sw)
    tube([(-2.77, 0.2, -0.85), (-2.35, 0.0, -1.05), (-1.93, 0.2, -0.85)], 0.05, mat(0xD82030, 0.5))
    f, wh = mat(0xE8A04A, 0.85, bump=0.6, bscale=14), mat(0xFFF4E4, 0.85, bump=0.4, bscale=14)
    with group((-0.85, -0.6, 0.6), (0.1, 0.45, 0.6), 1.12):
        ball((0, 0.25, -0.35), 0.72, f, (1, 1.0, 1.05))
        ball((0, -0.1, -0.4), 0.55, wh, (1, 0.9, 1))
        ball((0, -0.1, 0.45), 0.72, f, (1.08, 0.95, 0.92))
        for s in (-1, 1):
            ball((s * 0.36, -0.55, 0.22), 0.34, wh, (1, 0.8, 0.85))
            ball((s * 0.66, -0.05, 0.98), 0.2, f, (1, 0.5, 1))
            limb((s * 0.55, -0.1, -0.15), (s * 0.95, -0.45, 0.2), 0.12, f)
            ball((s * 0.35, 0.1, -1.1), 0.2, mat(0xFFB0A8, 0.5), (0.8, 1.3, 0.8))
        ball((0, -0.86, 0.36), 0.09, mat(0xFF7A8A, 0.3))
        box((0, -0.82, 0.08), (0.17, 0.06, 0.17), mat(0xFFFFFF, 0.2), 0.02)
        eyes((0, -0.76, 0.5), 0.27, 0.14, white=False)
        h = mat(0x2C6CF0, 0.12, coat=1)
        ball((0, 0.12, 0.86), 0.72, h, (1.04, 0.95, 0.68))
        torus((0, 0.12, 0.86), 0.74, 0.05, mat(0xFFFFFF, 0.3), (-0.12, 0, 0))
        prism(starpts(0.2), 0.05, mat(0xFFD23A, 0.3, emit=0.4), (0, -0.48, 1.13), (math.pi / 2 - 0.6, 0, 0), 0)
    for i in range(5):
        ball((-1.65 - 0.2 * i, 0, 0.0 - 0.22 * i), 0.13 - 0.018 * i, mat(0xFFFFFF, 0.9, emit=0.4))
    cam((0, -11.5, 0.7), (0.05, 0, -0.1), 66)


@scene
def roll():
    """«Катись!»: мячи и фрукты катятся по зелёному столу, впереди два мандарина вот-вот столкнутся."""
    world(0x7FE0C0, 0x1E7A5E, 0.9)
    studio(1.0)
    ground(0x2EA07C, 0x259070, -1.0, bump=0.1, bscale=6)
    wh, bk = mat(0xF8F8FC, 0.25, coat=0.6), mat(0x1C1E28, 0.3, coat=0.4)
    with group((-1.35, 2.2, 0.35), (0.5, 0.3, 0.2)):          # футбольный мяч
        ball((0, 0, 0), 1.35, wh)
        g = (1 + 5 ** 0.5) / 2
        for a in (-1, 1):
            for b in (-g, g):
                for v in ((0, a, b), (a, b, 0), (b, 0, a)):
                    q = Vector(v).normalized()
                    r = q.to_track_quat("Z", "Y").to_euler()
                    ball(q * 1.31, 0.42, bk, (1, 1, 0.18), r)
    gr, dk = mat(0x58C04C, 0.25, coat=0.8), mat(0x1C7030, 0.3, coat=0.6)
    with group((1.55, 2.6, 0.55), (0.3, 0.5, 0)):             # арбуз
        ball((0, 0, 0), 1.55, gr)
        for i in range(9):
            a = i * 2 * math.pi / 9
            tube([(1.53 * math.cos(t) * math.cos(a + 0.09 * (k % 2)), 1.53 * math.cos(t) * math.sin(a + 0.09 * (k % 2)), 1.53 * math.sin(t))
                  for k, t in enumerate([-1.35 + j * 0.27 for j in range(11)])], 0.13, dk, [0.3] + [1] * 9 + [0.3])
    o, leaf = mat(0xFF8A14, 0.4, bump=0.25, bscale=22, coat=0.4), mat(0x3FA83A, 0.4)
    for x, y, z in ((-0.62, -0.6, -0.32), (0.85, -0.75, -0.32)):
        ball((x, y, z), 0.68, o, (1, 1, 0.92))
        limb((x, y, z + 0.6), (x + 0.03, y, z + 0.72), 0.05, wood(0x6A4A20, 0x4A3010))
        ball((x + 0.2, y, z + 0.68), 0.2, leaf, (1.2, 0.6, 0.25), (0, 0.3, 0.3))
    ball((-2.0, -0.7, -0.62), 0.38, mat(0xE01838, 0.12, coat=1))
    ball((2.15, -0.4, -0.55), 0.45, mat(0xD6F03A, 0.8, bump=0.5, bscale=20))
    ball((-1.35, -1.9, -0.72), 0.28, mat(0x7ED040, 0.3, coat=0.6))
    ball((1.25, -2.0, -0.62), 0.38, wood(0xB07434, 0x80501E))
    for i in range(3):
        for z in (-0.55, -0.2, 0.15):
            limb((-1.55 - 0.1 * i, -0.45, z), (-1.75 - 0.25 * (z > -0.3), -0.45, z), 0.025, mat(0xFFFFFF, emit=0.8))
    cam((0, -8.6, 3.6), (0.05, 0.5, 0.0), 52)


@scene
def beads():
    """«Бусы»: нитка собирает красные бусины среди остальных."""
    world(0x6A4AB0, 0x2A1850, 0.9)
    studio(1.15)
    box((0, 0.7, 0), (30, 0.4, 30), mat(0x4A3488, 0.7), 0)
    cs = [mat(c, 0.12, coat=1) for c in (0xF02848, 0x2F8CFF, 0xFFC21A, 0x30C860)]
    path = [(-2, 1), (-1, 1), (0, 0), (1, 0), (1, -1), (2, -1)]
    pat = [1, 2, 3, 1, 3, 2, 1, 3, 2]
    k = 0
    pos = {}
    for c in range(-3, 4):
        for r in range(-3, 4):
            x, z = c * 1.04, (r + (c % 2) * 0.5) * 1.2
            on = (c, r) in ((-2, 1), (-1, 0), (0, 0), (1, -1), (2, -1), (2, 0))
            pos[c, r] = (x, -0.45 if on else 0.0, z)
            k += 1
            ball(pos[c, r], 0.55 if on else 0.48, cs[0] if on else cs[pat[(k * 4 + r) % 9]])
    st = mat(0xFFFFFF, 0.3, emit=1.2)
    order = [(-2, 1), (-1, 0), (0, 0), (1, -1), (2, -1), (2, 0)]
    for a, b in zip(order, order[1:]):
        limb(pos[a], pos[b], 0.12, st)
    for a in order:
        torus((pos[a][0], pos[a][1], pos[a][2]), 0.6, 0.06, st, (math.pi / 2, 0, 0))
    cam((0, -10.5, 0.3), (0, 0, 0.05), 66)


@scene
def flask():
    """«Колбочки»: одна колба льёт голубую жидкость в другую."""
    world(0x5CB4F0, 0x1C4A86, 0.9)
    studio(1.0)
    ground(0x2A5C9A, None, -2.0, bump=0)
    glass = mat(0xEAF6FF, 0.03, trans=1.0, coat=0.5)

    def tube_(layers, p, rot=0.0, cork=False):
        with group(p, (0, rot, 0)):
            z = -1.5
            for i, (c, h) in enumerate(layers):
                m = mat(c, 0.12, coat=1, emit=0.25)
                if i == 0:
                    ball((0, 0, z + 0.4), 0.4, m)
                    cyl((0, 0, z + 0.4 + (h - 0.4) / 2), 0.4, h - 0.4, m, 0)
                else:
                    cyl((0, 0, z + h / 2), 0.4, h, m, 0)
                z += h
            cyl((0, 0, 0.3), 0.47, 2.8, glass, 0)
            ball((0, 0, -1.1), 0.47, glass)
            torus((0, 0, 1.7), 0.5, 0.07, mat(0xF4FAFF, 0.1, coat=1))
            limb((-0.33, -0.42, -0.9), (-0.33, -0.42, 1.2), 0.028, mat(0xFFFFFF, emit=0.6))
            if cork:
                cyl((0, 0, 1.8), 0.44, 0.5, wood(0xC89058, 0xA87040), 0.08)

    R, G, Y, B, P = 0xF02848, 0x2FD060, 0xFFC81A, 0x18B4FF, 0xB050F8
    tube_([(Y, 0.75), (Y, 0.7), (Y, 0.7), (Y, 0.6)], (-1.75, 0.2, -0.4), cork=True)
    tube_([(R, 0.75), (P, 0.7), (G, 0.7)], (1.85, 0.3, -0.4))
    tube_([(B, 0.75), (B, 0.55)], (0.25, 0, -0.4))
    with group((-1.02, -0.25, 2.5), (0, math.pi / 2 + 0.12, 0)):   # льющая колба
        cyl((0, 0, 0.1), 0.42, 3.0, glass, 0)
        ball((0, 0, -1.4), 0.42, glass)
        torus((0, 0, 1.6), 0.45, 0.07, mat(0xF4FAFF, 0.1, coat=1))
        m = mat(B, 0.12, coat=1, emit=0.25)
        box((0.17, 0, 0.1), (0.4, 0.62, 3.0), m, 0.12)
    tube([(0.45, -0.25, 2.1), (0.62, -0.2, 1.8), (0.42, -0.1, 1.2), (0.27, 0, -0.55)], 0.1, mat(B, 0.1, coat=1, emit=0.4))
    cam((0, -10.8, 1.2), (0.0, 0, 0.55), 58)


@scene
def bridge():
    """«Зомби-мост»: сестра со спины, навстречу толпа и босс, над мостом щит +9."""
    import sprites as S
    R = S.R                      # фигуры те же, что в самой игре
    world(0x58A8F4, 0xFFD8A0, 1.0)
    studio(1.1, (0, 3, 1))
    ground(0x3AA0E0, None, -1.2, bump=0.3, rough=0.2)
    box((0, 12, -0.15), (7.4, 40, 0.3), mat(0x70747E, 0.85, bump=0.1, bscale=9), 0.02)
    for i in range(10):
        for x in (-1.75, 1.75):
            box((x, -4 + i * 2.6, 0.01), (0.14, 1.2, 0.03), mat(0xF4F4EC, 0.6), 0.01)
        for x in (-3.6, 3.6):
            box((x, -4 + i * 2.6, 0.45), (0.2, 0.2, 0.9), mat(0xFFB820, 0.4), 0.04)
    for x in (-3.6, 3.6):
        box((x, 12, 0.85), (0.16, 40, 0.16), mat(0xE8ECF4, 0.3), 0.04)
    box((0, 14, 0.3), (0.35, 30, 0.6), mat(0xD8DCE4, 0.5), 0.05)
    red = mat(0xE84A30, 0.4)
    for x in (-3.9, 3.9):
        box((x, 15, 4), (0.6, 0.6, 9), red, 0.08)
    box((0, 15, 7.6), (8.4, 0.5, 0.7), red, 0.08)
    with R.group((-1.0, -1.7, 0), (0, 0, 0), 1.0):
        S.hero(True, 1)
    for i, (x, y) in enumerate(((-2.35, -0.9), (0.45, -0.9))):
        with R.group((x, y, 0), (0, 0, 0), 0.8):
            S.soldier(i + 1)
    for i, (k, x, y) in enumerate((("walk", -2.3, 5.6), ("run", -1.0, 4.6), ("arm", -1.6, 7.4), ("walk", -0.7, 8.4), ("run", -2.6, 8.8))):
        with R.group((x, y, 0), (0, 0, 0), 1.0):
            S.zombie(k, i % 4)
    with R.group((2.0, 6.2, 0), (0, 0, -0.1), 1.25):
        S.boss("chef", 2)
    cam((0.3, -8.6, 4.3), (0.15, 3.0, 1.55), 44)


# ---------- запуск ----------

def render(name, draft):
    global ROOT
    ROOT = None
    bpy.ops.wm.read_factory_settings(use_empty=True)
    s = bpy.context.scene
    s.render.engine = "CYCLES"
    s.cycles.device = "CPU"
    s.cycles.samples = 24 if draft else 96
    s.cycles.use_denoising = True
    s.cycles.max_bounces = 6
    s.render.resolution_x = s.render.resolution_y = 256 if draft else 512
    s.view_settings.view_transform = "Standard"
    s.view_settings.look = "None"
    SCENES[name]()
    s.render.image_settings.file_format = "PNG"
    s.render.image_settings.color_mode = "RGB"
    s.render.filepath = os.path.join("/tmp/draft" if draft else os.path.join(HERE, "png"), name + ".png")
    bpy.ops.render.render(write_still=True)


if __name__ == "__main__":
    args = sys.argv[1:]
    draft = "--draft" in args
    for n in [a for a in args if a != "--draft"] or list(SCENES):
        render(n, draft)
