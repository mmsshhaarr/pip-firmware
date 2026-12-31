"""Фигурки для «Зомби-моста»: бойцы, зомби, боссы и оружие с прозрачным фоном.

    python sprites.py [--draft] [имя ...]   # → png/spr/<имя>.png
    python sprites.py --pack                # → main/icons/spr_bridge.c

Тела и материалы — из render.py. Кадры сжаты (squeeze), игра распаковывает их при запуске.
"""
import math, os, sys
import render as R
from render import *

OUT = os.path.join(R.HERE, "png/spr")
PI = math.pi


def look(h, lens=60, up=0.42, mid=0.44):
    """Камера чуть сверху; h — сколько высоты мира помещается в кадр."""
    d = h * lens / 36 * 1.02
    cam((0, -d * math.cos(up), h * mid + d * math.sin(up)), (0, 0, h * mid), lens)


def lights():
    world(0xB8D0F0, 0x8090A8, 0.9)
    light((-3, -5, 6), 520, 3, 0xFFF4E4, (0, 0, 1))
    light((4, 3, 5), 420, 3, 0xBFE0FF, (0, 0, 1))


def leg(s, x, ph, m, shoe, l=0.62, w=0.13, hip=0.75, out=0.0):
    """Нога: ph — фаза шага, вперёд — к зрителю (-Y)."""
    a = math.sin(ph) * 0.65
    k = max(0, math.cos(ph)) * 0.3
    knee = (s * x + s * out, -math.sin(a) * l * 0.55, hip - math.cos(a) * l * 0.55)
    foot = (s * x + s * out, knee[1] - math.sin(a - k * 1.6) * l * 0.55, max(0.1, knee[2] - math.cos(a) * l * 0.55 + k * 0.3))
    limb((s * x, 0, hip), knee, w, m)
    limb(knee, foot, w * 0.9, m)
    ball((foot[0], foot[1] - 0.05, foot[2] - 0.02), w * 1.25, shoe, (0.9, 1.4, 0.7))


def soldier(f):
    """Боец отряда со спины: бежит от зрителя и стреляет."""
    ph = f * PI / 2
    pants, boot, vest = mat(0x3A4660, 0.7), mat(0x2A2220, 0.5), mat(0x2C6CD8, 0.45)
    shirt, skin = mat(0xF08A2A, 0.6), mat(0xF2C0A0, 0.5)
    b = 0.05 * abs(math.sin(ph))
    leg(-1, 0.17, ph, pants, boot)
    leg(1, 0.17, ph + PI, pants, boot)
    with group((0, 0, b), (0.12, 0, 0.05 * math.sin(ph))):
        ball((0, 0, 1.0), 0.36, shirt, (1, 0.72, 1.15))
        box((0, -0.16, 1.03), (0.56, 0.3, 0.6), vest, 0.1)
        box((0, -0.36, 1.05), (0.4, 0.2, 0.42), mat(0xFFC62A, 0.5), 0.08)
        box((0, -0.47, 1.1), (0.3, 0.05, 0.1), mat(0xFFFFFF, 0.3, emit=0.8), 0.02)
        for s in (-1, 1):
            limb((s * 0.38, 0, 1.2), (s * 0.4, 0.2, 0.98), 0.12, shirt)
            limb((s * 0.4, 0.2, 0.98), (0.16 + s * 0.06, 0.48, 1.12), 0.1, skin)
        ball((0, 0.02, 1.62), 0.32, skin)
        ball((0, 0, 1.7), 0.35, mat(0xE8402A, 0.35, coat=0.6), (1, 1, 0.82))
        box((0, 0.32, 1.66), (0.44, 0.3, 0.06), mat(0xC02C1A, 0.4), 0.03)
        limb((0.18, 0.4, 1.16), (0.2, 1.1, 1.2), 0.07, mat(0x30343C, 0.3, metal=0.6))


def hero(sis, f):
    """Сестра или брат со спины: бежит впереди отряда с бластером."""
    ph = f * PI / 2
    a, b = math.sin(ph) * 0.45, abs(math.sin(ph)) * 0.05
    up = [max(0, math.cos(ph + i * PI)) * 0.22 for i in (0, 1)]
    legs = ((-0.02, -a, -0.45 + up[0]), (0.02, a, -0.45 + up[1]))
    if not sis:
        kid(False, (0, 0, 0.93 + b), (0.1, 0, PI + 0.06 * math.sin(ph)), 1.0, ((0.02, -0.62, -0.02),) * 2, legs)
        box((0, -0.36, 1.0), (0.4, 0.2, 0.44), mat(0xFFC62A, 0.5), 0.08)
        box((0, -0.47, 1.06), (0.28, 0.05, 0.1), mat(0xFFFFFF, 0.3, emit=0.8), 0.02)
    else:                                         # два светлых хвостика, чёрная кофта, розовый рюкзак
        hair, top = mat(0xEFCF82, 0.45, bump=0.2, bscale=5), mat(0x24242E, 0.6)
        pink, skin = mat(0xFF5AA0, 0.4, coat=0.4), mat(0xF7CDB4, 0.45, sss=0.15)
        with group((0, 0, 0.93 + b), (0.1, 0, 0.06 * math.sin(ph))):
            ball((0, 0.05, 1.0), 0.62, skin, (1, 0.93, 0.95))
            ball((0, -0.06, 1.1), 0.66, hair, (1.03, 0.95, 0.95))
            for s in (-1, 1):
                sw = 0.1 * math.sin(ph)
                torus((s * 0.6, -0.15, 1.22), 0.13, 0.07, pink, (0, 1.2, 0))
                tube([(s * 0.6, -0.15, 1.22), (s * 0.95, -0.25, 1.1 + sw), (s * 1.0, -0.3, 0.7 + sw), (s * 0.85, -0.3, 0.35)],
                     0.2, hair, [0.7, 1.1, 1, 0.25])
                limb((s * 0.32, 0, 0.25), (s * 0.3, 0.55, 0.23), 0.13, top)
                ball((s * 0.3, 0.62, 0.23), 0.14, skin)
            ball((0, 0, 0.05), 0.4, top, (0.95, 0.75, 1.15))
            box((0, -0.36, 0.1), (0.42, 0.22, 0.46), pink, 0.1)
            prism(starpts(0.13), 0.05, mat(0xFFE27A, 0.3, emit=0.6), (0, -0.48, 0.12), (PI / 2, 0, 0), 0)
            for i, s in enumerate((-1, 1)):
                p = Vector((s * 0.18, 0, -0.3))
                q = p - Vector((legs[i][0], legs[i][1], -legs[i][2]))
                limb(p, q, 0.15, mat(0x3A3A48, 0.7))
                ball(q + Vector((0, 0.07, -0.08)), 0.19, mat(0xFFFFFF, 0.3), (0.85, 1.25, 0.75))
    limb((0.42, 0.55, 1.2), (0.46, 1.25, 1.35), 0.12, mat(0x20C8F0, 0.25, coat=0.8))
    ball((0.46, 1.3, 1.36), 0.15, mat(0xFFD23A, 0.2, emit=1))


def zombie(kind, f):
    ph = f * PI / 2
    fat, run, arm = kind == "fat", kind == "run", kind == "arm"
    sk = mat({"walk": 0x86C25A, "run": 0xB0CC62, "fat": 0x6CB078, "arm": 0x86B884}[kind], 0.55, bump=0.15, bscale=6)
    cl = mat({"walk": 0x8A6AB8, "run": 0xD8503A, "fat": 0x3E88C8, "arm": 0x5A6270}[kind], 0.75)
    pn = mat({"walk": 0x4A5A7A, "run": 0x3A3A48, "fat": 0x6A4A38, "arm": 0x3A4250}[kind], 0.8)
    k = 1.45 if fat else 0.85 if run else 1.0
    amp = 1.0 if not run else 1.5
    leg(-1, 0.18 * k, ph * 1.0, pn, sk, w=0.13 * (1.2 if fat else 1))
    leg(1, 0.18 * k, ph + PI, pn, sk, w=0.13 * (1.2 if fat else 1))
    sway = 0.12 * math.sin(ph)
    with group((0, 0, 0.04 * abs(math.sin(ph))), (0.3 if run else 0.12, sway, 0)):
        ball((0, 0, 1.05), 0.38, cl, (k, 0.75 * k, 1.15))
        if fat:
            ball((0, -0.2, 0.9), 0.42, sk, (1.15, 0.9, 0.85))
        for i in range(3):
            box((-0.2 * k + i * 0.2 * k, -0.12, 0.7), (0.15, 0.3 * k, 0.2), cl, 0.03, (0, 0.2 * (i - 1), 0))
        for s in (-1, 1):                          # руки тянутся вперёд
            h = 1.15 + 0.16 * math.sin(ph * amp + s)
            limb((s * 0.4 * k, 0, 1.28), (s * 0.5 * k, -0.38, h + 0.05), 0.11 * (1.25 if fat else 1), cl)
            limb((s * 0.5 * k, -0.38, h + 0.05), (s * 0.42 * k, -0.8, h + 0.1), 0.1 * (1.25 if fat else 1), sk)
            ball((s * 0.42 * k, -0.86, h + 0.12), 0.14, sk)
        with group((0.03, -0.06, 1.7), (0.05, 0.22 * math.cos(ph) + 0.1, 0)):
            ball((0, 0, 0), 0.38, sk, (1, 0.95, 0.98))
            for s, r in ((-1, 0.14), (1, 0.105)):
                ball((s * 0.15, -0.32, 0.06), r, mat(0xFFF6C8, 0.2, emit=0.5), (1, 0.6, 1))
                ball((s * 0.15, -0.41, 0.05), r * 0.42, mat(0xD02818, 0.2), (1, 0.5, 1))
            box((0, -0.33, -0.17), (0.3, 0.1, 0.13), mat(0x3A1420, 0.6), 0.04)
            for x in (-0.08, 0.05):
                box((x, -0.39, -0.13), (0.06, 0.03, 0.06), mat(0xF4F0D8, 0.4), 0.01)
            if arm:
                ball((0, 0.03, 0.12), 0.42, mat(0xE8A020, 0.25, coat=0.8), (1, 1, 0.8))
                cyl((0, -0.03, 0.08), 0.48, 0.05, mat(0xE8A020, 0.25), 0.02)
            else:
                hr = mat({"walk": 0x3A2A20, "run": 0x202028, "fat": 0x7A4020}[kind], 0.8)
                for x, z in ((-0.2, 0.3), (0, 0.37), (0.2, 0.3)):
                    limb((x, 0, z), (x * 1.5, -0.05, z + 0.15), 0.05, hr)


def boss(kind, f):
    """f: 0, 1 — шаг, 2 — замах, 3 — удар."""
    ph = f * PI + 0.6 if f < 2 else 0.4
    sk = mat({"chef": 0x8CC060, "gym": 0x7CA87A, "snow": 0xE8F2FF}[kind], 0.55, bump=0.12, bscale=5)
    wh = mat(0xF4F4F0, 0.6)
    pn = mat({"chef": 0x4A5268, "gym": 0x8A2A5A, "snow": 0xD8E8FF}[kind], 0.7)
    leg(-1, 0.42, ph, pn, mat(0x3A2A24, 0.5), l=0.75, w=0.25, hip=0.85)
    leg(1, 0.42, ph + PI, pn, mat(0x3A2A24, 0.5), l=0.75, w=0.25, hip=0.85)
    lean = {0: 0.05, 1: 0.05, 2: -0.2, 3: 0.25}[f]
    with group((0, 0, 0), (lean, 0.05 * (1 if f == 0 else -1) * (f < 2), 0)):
        if kind == "chef":
            ball((0, 0, 1.45), 0.85, wh, (1.05, 0.85, 1.0))
            ball((0, -0.12, 1.3), 0.8, mat(0xD8332A, 0.6), (0.85, 0.88, 0.85))     # фартук
            for x, z in ((-0.3, 1.5), (0.25, 1.6), (0.05, 1.2), (-0.25, 1.05), (0.35, 1.2)):
                ball((x, -0.8, z), 0.07, wh, (1, 0.4, 1))
        elif kind == "gym":
            ball((0, 0, 1.3), 0.6, sk, (1.05, 0.8, 1.0))
            ball((0, 0, 1.75), 0.78, sk, (1.25, 0.8, 0.75))
            for s in (-1, 1):
                ball((s * 0.36, -0.42, 1.8), 0.36, sk, (1, 0.6, 0.8))
                limb((s * 0.35, -0.55, 1.35), (s * 0.4, -0.5, 2.15), 0.09, mat(0xFFD23A, 0.6))
        else:
            ball((0, 0, 1.35), 0.95, sk)
            for z in (1.1, 1.45, 1.75):
                ball((0, -0.93 + abs(z - 1.4) * 0.25, z), 0.09, mat(0x202028, 0.4))
            torus((0, 0, 2.1), 0.55, 0.15, mat(0xE0322A, 0.7), (0.1, 0, 0))
            limb((0.35, -0.5, 2.0), (0.45, -0.85, 1.5), 0.13, mat(0xE0322A, 0.7))
        # руки: левая помогает, в правой — оружие
        hand = {0: (1.15, -0.55, 1.35), 1: (1.15, -0.4, 1.5), 2: (0.95, 0.1, 2.9), 3: (0.6, -0.95, 1.6)}[f]
        a = {0: 0.5, 1: 0.7, 2: -0.5, 3: 1.5}[f]
        sl = wh if kind == "chef" else sk
        w = 0.24 if kind != "gym" else 0.3
        limb((0.8, 0, 1.95), hand, w, sl)
        ball(hand, 0.27, sk)
        lh = {0: (-1.2, -0.5, 1.3), 1: (-1.2, -0.35, 1.15), 2: (-1.2, -0.3, 1.9), 3: (-1.0, -0.9, 1.2)}[f]
        limb((-0.8, 0, 1.95), lh, w, sl)
        ball(lh, 0.27, sk)
        with group(hand, (a, 0.15, 0)):
            if kind == "chef":                     # огромная поварёшка
                limb((0, 0, -0.4), (0, 0, 1.2), 0.08, steel(0xC8D0DC, 0.2))
                ball((0, -0.1, 1.45), 0.4, steel(0xD8E0EC, 0.15), (1, 0.75, 0.9))
            elif kind == "gym":                    # штанга
                limb((0, 0, -0.6), (0, 0, 1.3), 0.07, steel())
                for z in (1.05, 1.3, -0.5):
                    cyl((0, 0, z), 0.45, 0.16, mat(0x2A2C34, 0.4), 0.04)
            else:                                  # ёлка
                limb((0, 0, -0.3), (0, 0, 0.3), 0.09, wood(0x8A5228, 0x6A3C1A))
                for i in range(3):
                    cyl((0, 0, 0.5 + i * 0.4), 0.5 - i * 0.12, 0.55, mat(0x2A9A48, 0.7, bump=0.4), 0.02, r2=0.05)
                for x, z, c in ((0.3, 0.45, 0xFFD23A), (-0.25, 0.7, 0xF03048), (0.1, 1.05, 0x3AA0FF)):
                    ball((x, -0.3, z), 0.08, mat(c, 0.1, coat=1))
        with group((0, -0.15, 2.45), (0, 0.08 * (1 if f == 0 else -1), 0)):
            ball((0, 0, 0), 0.52, sk, (1, 0.95, 0.95))
            for s, r in ((-1, 0.17), (1, 0.13)):
                ball((s * 0.2, -0.43, 0.08), r, mat(0xFFF0A0, 0.2, emit=1), (1, 0.6, 1))
                ball((s * 0.2, -0.54, 0.06), r * 0.42, mat(0xC01810, 0.2), (1, 0.5, 1))
                limb((s * 0.36, -0.46, 0.32), (s * 0.08, -0.52, 0.2), 0.045, mat(0x2A2018))
            box((0, -0.44, -0.2), (0.5, 0.14, 0.2), mat(0x3A1420, 0.6), 0.05)
            for x in (-0.17, -0.03, 0.13):
                box((x, -0.52, -0.14), (0.09, 0.04, 0.09), mat(0xF4F0D8, 0.4), 0.01)
            if kind == "chef":
                cyl((0, 0, 0.5), 0.42, 0.3, wh, 0.03)
                for i in range(6):
                    ball((0.3 * math.cos(i * PI / 3), 0.3 * math.sin(i * PI / 3), 0.75), 0.25, wh)
            elif kind == "gym":
                torus((0, 0, 0.18), 0.5, 0.09, mat(0xFF4A8A, 0.6))
            else:
                cyl((0, 0, 0.42), 0.5, 0.06, mat(0x22242C, 0.4), 0.02)
                cyl((0, 0, 0.68), 0.34, 0.5, mat(0x22242C, 0.4), 0.03)
                limb((0, -0.5, 0), (0.1, -0.95, -0.05), 0.09, mat(0xFF8A1E, 0.5))


def weapon(kind):
    dk, st = mat(0x2C303A, 0.35, metal=0.5), steel(0xC0CAD8, 0.2)
    with group((0, 0, 0.55), (0, -0.12, 0.3)):
        if kind == "shot":
            for z in (-0.06, 0.1):
                limb((-0.2, 0, z), (1.15, 0, z), 0.08, st)
            box((0.35, 0, -0.1), (0.55, 0.2, 0.18), wood(0xB06A30, 0x804818), 0.05)
            box((-0.75, 0, -0.12), (0.85, 0.18, 0.3), wood(0xB06A30, 0x804818), 0.08, (0, 0.2, 0))
        elif kind == "mini":
            for i in range(6):
                a = i * PI / 3
                limb((-0.1, 0.17 * math.cos(a), 0.17 * math.sin(a)), (1.2, 0.17 * math.cos(a), 0.17 * math.sin(a)), 0.065, st)
            for x in (0.35, 1.0):
                cyl((x, 0, 0), 0.28, 0.1, dk, 0.02, (0, PI / 2, 0))
            box((-0.5, 0, 0), (0.8, 0.5, 0.5), mat(0xF0A020, 0.35, coat=0.5), 0.1)
            box((-0.5, 0, -0.45), (0.4, 0.4, 0.45), mat(0x4A6A38, 0.5), 0.05)
        elif kind == "rocket":
            cyl((0, 0, 0.05), 0.22, 1.9, mat(0x4E8A44, 0.45), 0.03, (0, PI / 2, 0))
            cyl((-0.95, 0, 0.05), 0.3, 0.2, dk, 0.03, (0, PI / 2, 0))
            cyl((1.1, 0, 0.05), 0.26, 0.5, mat(0xE83A2A, 0.3, coat=0.6), 0.02, (0, PI / 2, 0), r2=0.03)
            box((-0.05, 0, -0.3), (0.16, 0.16, 0.4), dk, 0.04)
        else:                                      # лазер
            box((-0.3, 0, 0), (1.0, 0.36, 0.42), mat(0xF0F4FF, 0.2, coat=1), 0.12)
            for x in (0.35, 0.6, 0.85):
                torus((x, 0, 0), 0.2, 0.05, mat(0x20E0FF, 0.2, emit=3), (0, PI / 2, 0))
            limb((0.2, 0, 0), (1.15, 0, 0), 0.08, st)
            ball((1.2, 0, 0), 0.13, mat(0x60F0FF, emit=5))
            box((-0.35, 0, -0.35), (0.18, 0.16, 0.4), dk, 0.04)


def barrel():
    r = mat(0xE0301E, 0.35, coat=0.6)
    cyl((0, 0, 0.6), 0.42, 1.15, r, 0.04)
    for z in (0.12, 0.6, 1.08):
        torus((0, 0, z), 0.42, 0.05, steel(0x9098A8, 0.3))
    prism([(0, 0.24), (0.22, -0.14), (-0.22, -0.14)], 0.06, mat(0xFFD23A, 0.4, emit=0.4), (0, -0.44, 0.84), (PI / 2, 0, 0), 0)


# имя: (рисовалка, высота мира в кадре, размер кадра до обрезки)
S = {}
for i in range(4):
    S[f"h_sis{i}"] = (lambda i=i: hero(True, i), 3.3, 112)
    S[f"h_bro{i}"] = (lambda i=i: hero(False, i), 3.3, 112)
    S[f"soldier{i}"] = (lambda i=i: soldier(i), 2.3, 72)
    for k, h in (("walk", 86), ("run", 82), ("arm", 86), ("fat", 100)):
        S[f"z_{k}{i}"] = (lambda k=k, i=i: zombie(k, i), 2.6, h)
    for k in ("chef", "gym", "snow"):
        S[f"b_{k}{i}"] = (lambda k=k, i=i: boss(k, i), 5.7, 214)
for k in ("shot", "mini", "rocket", "laser"):
    S[f"w_{k}"] = (lambda k=k: weapon(k), 2.9, 92)
S["barrel"] = (barrel, 1.6, 64)


def shoot(name, draft):
    f, h, px = S[name]
    R.ROOT = None
    bpy.ops.wm.read_factory_settings(use_empty=True)
    s = bpy.context.scene
    s.render.engine = "CYCLES"
    s.cycles.device = "CPU"
    s.cycles.samples = 16 if draft else 40
    s.cycles.use_denoising = True
    s.cycles.max_bounces = 4
    s.render.film_transparent = True
    s.render.resolution_x = s.render.resolution_y = px * 2
    s.view_settings.view_transform = "Standard"
    lights()
    f()
    look(h, mid=(0.27 if name[-1] == "3" else 0.36) if name[0] == "b" and name != "barrel" else 0.44)
    s.render.image_settings.file_format = "PNG"
    s.render.image_settings.color_mode = "RGBA"
    s.render.filepath = os.path.join(OUT, name + ".png")
    bpy.ops.render.render(write_still=True)


def squeeze(d):
    """LZ: байт n < 128 — дальше n + 1 байт как есть; иначе повтор n - 125 байт с отступом из двух байт."""
    out, last, i, lit = bytearray(), {}, 0, bytearray()

    def flush():
        while lit:
            k = min(128, len(lit))
            out.append(k - 1)
            out.extend(lit[:k])
            del lit[:k]

    while i < len(d):
        best, at = 0, 0
        for j in last.get(d[i:i + 3], ())[-24:][::-1]:
            if i - j > 65535:
                break
            k = 3
            while k < 130 and i + k < len(d) and d[j + k] == d[i + k]:
                k += 1
            if k > best:
                best, at = k, i - j
        k = best if best >= 4 else 1
        if k > 1:
            flush()
            out.extend((k + 125, at & 255, at >> 8))
        else:
            lit.append(d[i])
        for j in range(i, i + k):
            last.setdefault(d[j:j + 3], []).append(j)
        i += k
    flush()
    return bytes(out)


def pack():
    """Кадр обрезается по фигуре; ox, oy — где у него середина низа (ступни)."""
    from PIL import Image
    from pack import c565, words
    names, blob, rows = sorted(S), b"", []
    ims = []
    for n in names:
        h = S[n][2]
        im = Image.open(f"{OUT}/{n}.png").convert("RGBA").resize((h, h), Image.LANCZOS)
        a = im.getchannel("A").point(lambda v: 255 if v > 110 else 0)
        b = a.getbbox()
        ims.append((n, im.crop(b), a.crop(b), h // 2 - b[0]))
    W, H = sum(i[1].width for i in ims), max(i[1].height for i in ims)
    sheet = Image.new("RGB", (W, H))
    x = 0
    for _, im, a, _ in ims:
        sheet.paste(im.convert("RGB"), (x, 0), a)
        x += im.width
    q = sheet.quantize(255, method=Image.Quantize.MEDIANCUT, kmeans=2, dither=Image.Dither.NONE)
    p = (q.getpalette() + [0] * 768)[:765]
    pal = b"\0\0" + b"".join(c565(*p[i:i + 3]).to_bytes(2, "little") for i in range(0, 765, 3))
    x = 0
    for n, im, a, ox in ims:
        c = q.crop((x, 0, x + im.width, im.height)).tobytes()
        px = bytes(v + 1 if m else 0 for v, m in zip(c, a.tobytes()))
        rows.append(f"    {{ {len(blob)}, {im.width}, {im.height}, {ox} }},   /* {n} */")
        blob += px
        x += im.width
    z = squeeze(blob)
    en = ", ".join("SPR_" + n.upper() for n in names)
    open(f"{R.HERE}/../../main/icons/spr_bridge.h", "w").write(f"""/* Собрано tools/icons/sprites.py --pack — руками не править */
#pragma once
#include <stdint.h>
enum {{ {en}, SPR_COUNT }};
typedef struct {{ uint32_t at; uint8_t w, h, ox; }} spr_t;      /* где в общем куске, размер, середина низа */
#define SPR_RAW {len(blob)}
#define SPR_ZIP {len(z)}
extern const spr_t spr_bridge[SPR_COUNT];
extern const uint32_t spr_bridge_pal[], spr_bridge_zip[];       /* палитра RGB565 (0 — прозрачный) и сжатые пиксели */
""")
    nl = "\n"
    open(f"{R.HERE}/../../main/icons/spr_bridge.c", "w").write(f"""/* Собрано tools/icons/sprites.py --pack — руками не править */
#include "spr_bridge.h"

const spr_t spr_bridge[SPR_COUNT] = {{
{nl.join(rows)}
}};
const uint32_t spr_bridge_pal[] = {{
{words(pal)}
}};
const uint32_t spr_bridge_zip[] = {{
{words(z)}
}};
""")
    print("raw", len(blob), "zip", len(z))


if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    args = sys.argv[1:]
    if "--pack" in args:
        pack()
    else:
        for n in [a for a in args if a[0] != "-"] or S:
            shoot(n, "--draft" in args)
