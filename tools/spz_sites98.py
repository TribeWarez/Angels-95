#!/usr/bin/env python3
"""Silent Pines '98 sites: buildings and props as textured models (collision stays in invisible brushes).

  * brushes_to_model(): turns the brushes a site function just wrote into ONE textured model and re-flags those
    brushes `flags=16` (collision only, never drawn) - the building keeps its exact collision, but what the player
    sees is a mesh with painted '98 materials and extra detail that has no collision cost.
  * Choir Hall decor: keep tower, crenellations, lancet and rose windows, pointed door arch, buttress pinnacles.
  * Greyhorn outpost: ruined tech bunkers either side of the cave trench, a broken gateway, pylons and rubble.
  * Cascade: a waterfall ribbon laid over the terrain profile, with a pool and spray.

Imported by gen_silentpines_zone.py after spz_art98 (uses its helpers): init(M, SP, A98), make_textures().
"""
import math, os, re
import numpy as np
from PIL import Image, ImageDraw

M = SP = A = None
V = lambda x, y, z: np.array([x, y, z], dtype=float)

def init(m, sp, a98):
    global M, SP, A
    M, SP, A = m, sp, a98
    M.MATS.update({
        "k98stone": ("spz98_ashlar_256.png", (1, 1, 1, 1), "OPAQUE", False),
        "k98iron": ("spz98_iron_256.png", (1, 1, 1, 1), "OPAQUE", False),
        "k98slate": ("spz98_slate_128.png", (1, 1, 1, 1), "OPAQUE", False),
        "k98window": ("spz98_lancet_128.png", (1, 1, 1, 1), "OPAQUE", False),
        "t98conc": ("spz98_concrete_256.png", (1, 1, 1, 1), "OPAQUE", False),
        "t98metal": ("spz98_metal_128.png", (1, 1, 1, 1), "OPAQUE", False),
        "t98glow": ("spz98_techglow_128.png", (1, 1, 1, 1), "OPAQUE", False),
        "t98door": ("spz98_blastdoor_256.png", (1, 1, 1, 1), "OPAQUE", False),
        "k98moss": ("spz98_rockmoss_256.png", (1, 1, 1, 1), "OPAQUE", False),
        "n98rune": ("spz98_rune_256.png", (1, 1, 1, 1), "MASK", False),
    })
    if hasattr(M, "GLOW"): M.GLOW.update({"t98glow": 0.8, "n98rune": 1.1})  # runes and tech panels light up

# =================================================================================================================
# TEXTURES
# =================================================================================================================
_u8 = lambda rgb: (np.clip(rgb, 0, 1) * 255 + 0.5).astype(np.uint8)

def tex_ashlar98(n=256, seed=1101, rows=8):
    """Dressed castle stone: courses of blocks with a baked top-left bevel, dark mortar, chips, moss low down
    and rain streaks running down from the joints."""
    rng = np.random.RandomState(seed)
    X, Y = M.grid(n, n)
    rgb = np.zeros((n, n, 3)); bev = np.zeros((n, n)); mort = np.zeros((n, n), bool); tone = np.zeros((n, n))
    rh = n // rows
    for r in range(rows):
        y0 = r * rh; x = -rng.randint(0, n // 3)
        while x < n:
            w = rng.randint(n // 6, n // 3)
            ys, xs = slice(y0, y0 + rh), np.arange(x, x + w) % n
            t = rng.uniform(-0.12, 0.12)
            for xi in xs: tone[ys, xi] = t
            yy, xx = np.mgrid[0:rh, 0:w]
            fx, fy = xx / max(w - 1, 1), yy / max(rh - 1, 1)
            b = np.where(fy < 0.12, 0.6, 0) + np.where(fx < 0.06, 0.35, 0) - np.where(fy > 0.86, 0.6, 0) - np.where(fx > 0.94, 0.4, 0)
            for k, xi in enumerate(xs): bev[ys, xi] = b[:, k]
            mort[y0:y0 + 2, :] = True
            for xi in (x % n, (x + 1) % n): mort[ys, xi] = True
            x += w
    t = 0.52 + tone + 0.08 * bev + 0.3 * (M.fbm_at(X, Y, 16, 16, 3, seed) - 0.5) + 0.25 * (M.fbm_at(X, Y, 3, 3, 2, seed + 1) - 0.5)
    rgb = M.colorize(t, [(0, (62, 58, 54)), (0.4, (112, 104, 92)), (0.7, (150, 140, 122)), (1, (190, 180, 160))])
    chips = M.fbm_at(X, Y, 24, 24, 2, seed + 2) > 0.72
    rgb = np.where(chips[..., None], rgb * 0.7, rgb)
    rgb = np.where(mort[..., None], np.array([40, 38, 36]) / 255.0, rgb)
    streak = M.smoothstep(0.55, 0.8, M.fbm_at(X, Y, 20, 2, 2, seed + 3)) * 0.25
    rgb = rgb * (1 - streak[..., None])
    moss = (M.smoothstep(0.62, 0.78, M.fbm_at(X, Y, 6, 6, 3, seed + 4) + 0.25 * Y) * (~mort))[..., None]
    return _u8(rgb * (1 - moss * 0.8) + np.array([60, 92, 40]) / 255.0 * moss * 0.8)

def tex_iron98(n=256, seed=1102):
    """Riveted plates, rusting at the seams."""
    X, Y = M.grid(n, n)
    t = 0.45 + 0.3 * (M.fbm_at(X, Y, 8, 8, 3, seed) - 0.5)
    rgb = M.colorize(t, [(0, (30, 30, 34)), (0.5, (60, 60, 66)), (1, (104, 102, 104))])
    px, py = (X * 2) % 1.0, (Y * 3) % 1.0
    seam = (np.minimum(px, 1 - px) < 0.02) | (np.minimum(py, 1 - py) < 0.02)
    rivet = (np.hypot((px * 8) % 1 - 0.5, (np.minimum(py, 1 - py) * 40) - 1.2) < 0.32) & (np.minimum(py, 1 - py) < 0.06)
    rust = M.smoothstep(0.5, 0.75, M.fbm_at(X, Y, 10, 10, 3, seed + 1) + 0.4 * seam)
    rgb = rgb * (1 - rust[..., None] * 0.7) + np.array([120, 60, 30]) / 255.0 * rust[..., None] * 0.7
    rgb = np.where(seam[..., None], rgb * 0.45, rgb)
    rgb = np.where(rivet[..., None], rgb * 1.6, rgb)
    return _u8(rgb)

def tex_slate98(n=128, seed=1103):
    X, Y = M.grid(n, n)
    row = np.floor(Y * 8); off = (row % 2) * 0.5
    px = (X * 6 + off) % 1.0; py = (Y * 8) % 1.0
    t = 0.45 + 0.25 * (M.fbm_at(X, Y, 12, 12, 2, seed) - 0.5) + 0.2 * py
    rgb = M.colorize(t, [(0, (28, 32, 42)), (0.5, (58, 64, 78)), (1, (100, 108, 120))])
    edge = (py > 0.9) | (np.minimum(px, 1 - px) < 0.04)
    return _u8(np.where(edge[..., None], rgb * 0.45, rgb))

def tex_lancet98(n=128, seed=1104):
    """Stained glass lit from inside: purple and teal panes in dark lead came."""
    rng = np.random.RandomState(seed)
    X, Y = M.grid(n, n)
    cell = (np.floor(X * 4) + 7 * np.floor(Y * 6)).astype(int)
    pal = np.array([(150, 90, 230), (90, 200, 220), (200, 150, 255), (70, 120, 220), (240, 200, 120)]) / 255.0
    rgb = pal[cell % len(pal)] * (0.8 + 0.4 * M.fbm_at(X, Y, 8, 8, 2, seed))[..., None]
    lead = (np.minimum((X * 4) % 1, 1 - (X * 4) % 1) < 0.06) | (np.minimum((Y * 6) % 1, 1 - (Y * 6) % 1) < 0.05)
    return _u8(np.where(lead[..., None], np.array([20, 18, 26]) / 255.0, rgb))

def tex_concrete98(n=256, seed=1111):
    """Stained grey concrete panels: seams, bolt heads, rust runs and water stains, cracked corners."""
    X, Y = M.grid(n, n)
    t = 0.55 + 0.22 * (M.fbm_at(X, Y, 6, 6, 3, seed) - 0.5) + 0.16 * (M.fbm_at(X, Y, 40, 40, 2, seed + 1) - 0.5)
    rgb = M.colorize(t, [(0, (70, 74, 78)), (0.5, (124, 128, 128)), (1, (176, 178, 172))])
    px, py = (X * 2) % 1.0, (Y * 2) % 1.0
    seam = (np.minimum(px, 1 - px) < 0.012) | (np.minimum(py, 1 - py) < 0.012)
    lip = (py < 0.03) & ~seam
    bolt = (np.hypot((px - 0.06) * 20, (py - 0.06) * 20) < 0.5) | (np.hypot((px - 0.94) * 20, (py - 0.06) * 20) < 0.5)
    stain = M.smoothstep(0.5, 0.85, M.fbm_at(X, Y, 14, 2, 3, seed + 2)) * M.smoothstep(0.0, 0.6, py)
    rust = M.smoothstep(0.62, 0.8, M.fbm_at(X, Y, 30, 3, 2, seed + 3)) * (np.minimum(px, 1 - px) < 0.12)
    rgb = rgb * (1 - 0.35 * stain[..., None])
    rgb = rgb * (1 - rust[..., None] * 0.6) + np.array([110, 62, 34]) / 255.0 * rust[..., None] * 0.6
    crack = (M.fbm_at(X, Y, 10, 10, 4, seed + 4) > 0.69) & (M.fbm_at(X, Y, 3, 3, 2, seed + 5) > 0.55)
    rgb = np.where(crack[..., None], rgb * 0.5, rgb)
    rgb = np.where(seam[..., None], rgb * 0.4, rgb)
    rgb = np.where(lip[..., None], rgb * 1.15, rgb)
    rgb = np.where(bolt[..., None], np.array([60, 58, 56]) / 255.0, rgb)
    return _u8(rgb)

def tex_metal98(n=128, seed=1112):
    X, Y = M.grid(n, n)
    t = 0.45 + 0.25 * (M.fbm_at(X, Y, 3, 24, 3, seed) - 0.5)
    rgb = M.colorize(t, [(0, (34, 38, 44)), (0.5, (70, 76, 84)), (1, (126, 132, 138))])
    scratch = M.fbm_at(X, Y, 60, 4, 1, seed + 1) > 0.7
    return _u8(np.where(scratch[..., None], rgb * 1.35, rgb))

def tex_techglow98(n=128, seed=1113):
    """Dark housing with glowing cyan read-outs and a light strip - bright enough to read as lit after the shader."""
    rng = np.random.RandomState(seed)
    X, Y = M.grid(n, n)
    rgb = M.colorize(0.4 + 0.3 * (M.fbm_at(X, Y, 6, 6, 2, seed) - 0.5), [(0, (18, 22, 28)), (1, (52, 60, 70))])
    img = Image.fromarray(_u8(rgb)); d = ImageDraw.Draw(img)
    d.rectangle([4, 54, n - 5, 73], fill=(120, 250, 255))                 # light strip
    d.rectangle([4, 58, n - 5, 69], fill=(230, 255, 255))
    for k in range(4):                                                    # screens
        x0 = 8 + k * 30; d.rectangle([x0, 10, x0 + 22, 42], fill=(20, 90, 110))
        for j in range(5):
            w = rng.randint(6, 20); d.rectangle([x0 + 2, 13 + j * 6, x0 + 2 + w, 15 + j * 6], fill=(110, 240, 250))
    for k in range(8):
        x0 = 6 + k * 15; d.ellipse([x0, 90, x0 + 7, 97], fill=(255, 190, 80) if k % 3 == 0 else (90, 230, 255))
    return np.array(img)

def tex_blastdoor98(n=256, seed=1114):
    """Sealed blast door: two leaves with hazard chevrons at the meeting edge and a dead status lamp."""
    X, Y = M.grid(n, n)
    base = M.colorize(0.45 + 0.3 * (M.fbm_at(X, Y, 8, 8, 3, seed) - 0.5), [(0, (44, 48, 54)), (0.5, (84, 90, 96)), (1, (130, 134, 136))])
    img = Image.fromarray(_u8(base)); d = ImageDraw.Draw(img)
    for x in range(0, n, 32):
        d.line([(x, 0), (x, n)], fill=(30, 32, 36), width=2)
    for k in range(-8, 12):                                               # chevrons
        y = k * 24
        d.polygon([(n / 2 - 14, y), (n / 2 + 14, y), (n / 2 + 14, y + 12), (n / 2 - 14, y + 12)], fill=(200, 160, 40) if k % 2 else (30, 30, 30))
    d.line([(n / 2, 0), (n / 2, n)], fill=(10, 10, 12), width=3)
    d.rectangle([0, n - 20, n, n], fill=(36, 38, 40))
    d.ellipse([n / 2 - 10, 16, n / 2 + 10, 36], fill=(255, 120, 60))
    a = np.array(img).astype(float) / 255.0
    rust = M.smoothstep(0.6, 0.8, M.fbm_at(X, Y, 10, 10, 3, seed + 1))[..., None]
    return _u8(a * (1 - rust * 0.6) + np.array([110, 60, 32]) / 255.0 * rust * 0.6)

def tex_rune98(n=256):
    """2 x 2 atlas of carved, glowing runes on a transparent ground (cut-out: the stone shows round each stroke)."""
    S = 4; rim = (24, 104, 102)
    runes = ((((64, 14), (64, 114)), ((64, 30), (98, 54), (64, 76)), ((30, 98), (64, 76))),
             (((38, 14), (38, 114)), ((90, 14), (90, 114)), ((38, 40), (90, 84)), ((90, 40), (38, 84))),
             (((64, 14), (100, 56), (64, 98), (28, 56), (64, 14)), ((64, 98), (64, 114)), ((50, 56), (78, 56))),
             (((64, 14), (64, 114)), ((64, 14), (32, 44)), ((64, 14), (96, 44)), ((64, 62), (36, 88)), ((64, 62), (92, 88))))
    img = Image.new("RGBA", (n * S, n * S), rim + (0,)); d = ImageDraw.Draw(img)
    for w, col in ((17, rim), (10, (70, 214, 200)), (4, (205, 255, 246))):
        for k, strokes in enumerate(runes):
            ox, oy = (k % 2) * 128, (k // 2) * 128
            for s in strokes:
                pts = [((x + ox) * S, (y + oy) * S) for x, y in s]
                d.line(pts, fill=col + (255,), width=w * S)
                for x, y in pts: d.ellipse([x - w * S / 2, y - w * S / 2, x + w * S / 2, y + w * S / 2], fill=col + (255,))
    return np.array(img.resize((n, n), Image.LANCZOS))

TEXTURES = {"spz98_rune_256.png": tex_rune98, "spz98_ashlar_256.png": tex_ashlar98, "spz98_iron_256.png": tex_iron98, "spz98_slate_128.png": tex_slate98,
            "spz98_lancet_128.png": tex_lancet98, "spz98_concrete_256.png": tex_concrete98,
            "spz98_metal_128.png": tex_metal98, "spz98_techglow_128.png": tex_techglow98,
            "spz98_blastdoor_256.png": tex_blastdoor98}
GAMMA = {"spz98_rune_256.png": 1.0, "spz98_lancet_128.png": 1.0, "spz98_techglow_128.png": 1.0}      # glowing: keep them bright

def make_textures():
    for fn, f in TEXTURES.items():
        M.save_png(os.path.join(SP.TEXDIR, fn), A._precomp(f(), GAMMA.get(fn, A.GAMMA_DEFAULT)))

# =================================================================================================================
# GEOMETRY
# =================================================================================================================
def cube(mb, mat, x0, y0, z0, x1, y1, z1, yaw=0.0, pivot=(0.0, 0.0)):
    """Box from corner to corner (optionally turned by yaw degrees about pivot), outward faces."""
    c = np.array([(x0, y0, z0), (x1, y0, z0), (x1, y1, z0), (x0, y1, z0), (x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)], float)
    if yaw:
        a = math.radians(yaw); px, py = pivot
        dx, dy = c[:, 0] - px, c[:, 1] - py
        c[:, 0], c[:, 1] = px + dx * math.cos(a) - dy * math.sin(a), py + dx * math.sin(a) + dy * math.cos(a)
    for f in ((0, 3, 2, 1), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)):
        mb.quad(mat, c[f[0]], c[f[1]], c[f[2]], c[f[3]])

def prism(mb, mat, base, apex):
    """Pyramid on a quad base (list of 4 corners, CCW from above) up to apex."""
    for i in range(4):
        mb.tri(mat, np.array(base[i], float), np.array(base[(i + 1) % 4], float), np.array(apex, float))

def pointed_arch(mb, mat, cx, y, z0, w, h, inward=-1.0):
    """Flat lancet panel (rectangle + pointed head) on the plane y, facing -y (inward=-1) or +y."""
    hw = w / 2; zs = z0 + h - w * 0.9
    pts = [V(cx - hw, y, z0), V(cx + hw, y, z0), V(cx + hw, y, zs)]
    for k in range(1, 6):
        t = k / 6.0; a = math.pi * t
        pts.append(V(cx + hw * math.cos(a) ** 1, y, zs + (z0 + h - zs) * math.sin(a) ** 0.7))
    pts.append(V(cx - hw, y, zs))
    c = sum(pts) / len(pts)
    P, N, U = mb._s(mat)
    for i in range(len(pts)):
        a_, b_ = pts[i], pts[(i + 1) % len(pts)]
        tri = (c, a_, b_) if inward < 0 else (c, b_, a_)     # MB convention: CCW seen from the face's side
        for p in tri:
            P.append(p); N.append(V(0, inward, 0)); U.append(((p[0] - cx) / w + 0.5, 1 - (p[2] - z0) / h))

def brushes_to_model(lines, start, name, origin, texmap, uvs=0.14):
    """Box brushes written into `lines` since `start` become one model (returned) and turn into collision proxies."""
    mb = M.MB(name); ox, oy, oz = origin
    for i in range(start, len(lines)):
        ln = lines[i]
        if not ln.startswith("add box") or "flags=16" in ln: continue
        f = ln.split()
        cx, cy, cz, w, h, d, rot = map(float, f[2:9])
        m = re.search(r"texPath=\S*/([^/\s]+)", ln)
        mat = texmap.get(m.group(1) if m else "", "k98stone")
        cube(mb, mat, cx - w / 2 - ox, cy - d / 2 - oy, cz - h / 2 - oz, cx + w / 2 - ox, cy + d / 2 - oy, cz + h / 2 - oz,
             yaw=-rot, pivot=(cx - ox, cy - oy))
        lines[i] = re.sub(r" flags=\d+", "", ln) + " flags=16"
    A.project_uv(mb, [m for m in mb.sub], uvs, origin=(0.0, 0.0, 0.0))
    return mb

# ---- Choir Hall --------------------------------------------------------------------------------------------------
def choir_decor(mb, cx, fy, zf, back, rng):
    """Gothic detail for the Choir Hall model (coordinates relative to the hall origin (cx, *, 0) - pass cx=0)."""
    door = (cx - 5.0, cx + 5.0)
    # crenellated parapet on the cornice
    for x in np.arange(cx - 10.5, cx + 10.6, 2.0):
        cube(mb, "k98stone", x - 0.55, fy - 1.0, zf + 12.5, x + 0.55, fy + 0.2, zf + 13.9)
    for y in np.arange(fy + 1.0, fy + 6.0, 2.0):
        for x in (cx - 10.4, cx + 10.4):
            cube(mb, "k98stone", x - 0.6, y - 0.55, zf + 12.5, x + 0.6, y + 0.55, zf + 13.9)
    # pointed door arch: jambs outside the opening and a stepped arch moulding on the lintel
    for s, xd in ((-1, door[0]), (1, door[1])):
        cube(mb, "k98stone", xd + s * 0.1, fy - 0.7, zf, xd + s * 1.0, fy + 0.1, zf + 8.2)
    for k in range(7):
        t0, t1 = k / 7.0, (k + 1) / 7.0
        for s in (-1, 1):
            xa = cx + s * 5.5 * math.cos(t0 * math.pi / 2); xb = cx + s * 5.5 * math.cos(t1 * math.pi / 2)
            za = zf + 8.0 + 2.6 * math.sin(t0 * math.pi / 2); zb = zf + 8.0 + 2.6 * math.sin(t1 * math.pi / 2)
            cube(mb, "k98stone", min(xa, xb) - 0.25, fy - 0.75, min(za, zb) - 0.3, max(xa, xb) + 0.25, fy - 0.05, max(za, zb) + 0.3)
    pointed_arch(mb, "k98window", cx, fy - 0.07, zf + 8.25, 3.0, 2.5)          # tympanum glass
    # lancet windows on the piers and a rose window up on the cornice face
    for x in (cx - 7.0, cx + 7.0):
        cube(mb, "k98stone", x - 1.25, fy - 0.45, zf + 2.6, x + 1.25, fy + 0.05, zf + 2.9)   # sill
        pointed_arch(mb, "k98window", x, fy - 0.06, zf + 2.9, 1.8, 5.2)
    P, N, U = mb._s("k98window")
    for k in range(16):                                                          # rose window disc
        a0, a1 = 2 * math.pi * k / 16, 2 * math.pi * (k + 1) / 16
        for p, uv in ((V(cx, fy - 1.06, zf + 11.7), (0.5, 0.5)),
                      (V(cx + math.cos(a0) * 0.6, fy - 1.06, zf + 11.7 + math.sin(a0) * 0.6), (0.5 + 0.5 * math.cos(a0), 0.5 + 0.5 * math.sin(a0))),
                      (V(cx + math.cos(a1) * 0.6, fy - 1.06, zf + 11.7 + math.sin(a1) * 0.6), (0.5 + 0.5 * math.cos(a1), 0.5 + 0.5 * math.sin(a1)))):
            P.append(p); N.append(V(0, -1, 0)); U.append(uv)
    # buttress set-offs and pinnacles
    for x0, x1 in ((cx - 14, cx - 9), (cx + 9, cx + 14)):
        xm = (x0 + x1) / 2
        cube(mb, "k98stone", x0 - 0.3, fy - 2.4, zf + 4.0, x1 + 0.3, fy - 1.6, zf + 4.6)
        prism(mb, "k98slate", [(x0, fy - 2, zf + 9), (x1, fy - 2, zf + 9), (x1, fy + 6, zf + 9), (x0, fy + 6, zf + 9)], (xm, fy + 2, zf + 10.5))
        cube(mb, "k98stone", xm - 0.6, fy - 1.4, zf + 9.0, xm + 0.6, fy - 0.2, zf + 12.0)
        prism(mb, "k98slate", [(xm - 0.8, fy - 1.6, zf + 12), (xm + 0.8, fy - 1.6, zf + 12), (xm + 0.8, fy, zf + 12), (xm - 0.8, fy, zf + 12)],
              (xm, fy - 0.8, zf + 15.0))
    # keep tower rising from the antechamber roof (the painting's square tower), slate spire behind the parapet
    tx0, tx1, ty0, ty1 = cx - 11.0, cx - 1.0, back - 12.0, back - 2.0
    zt0, zt1 = zf + 11.0, zf + 31.0
    cube(mb, "k98stone", tx0, ty0, zt0, tx1, ty1, zt1)
    cube(mb, "k98stone", tx0 - 0.7, ty0 - 0.7, zt1, tx1 + 0.7, ty1 + 0.7, zt1 + 1.0)                    # corbel course
    for x in np.arange(tx0 - 0.2, tx1 + 0.3, 1.9):
        for y in (ty0 - 0.4, ty1 + 0.4):
            cube(mb, "k98stone", x - 0.5, y - 0.45, zt1 + 1.0, x + 0.5, y + 0.45, zt1 + 2.4)
    for y in np.arange(ty0 + 1.7, ty1 - 1.0, 1.9):
        for x in (tx0 - 0.4, tx1 + 0.4):
            cube(mb, "k98stone", x - 0.45, y - 0.5, zt1 + 1.0, x + 0.45, y + 0.5, zt1 + 2.4)
    for x, y in ((tx0, ty0), (tx1, ty0), (tx1, ty1), (tx0, ty1)):                                    # corner pilasters
        cube(mb, "k98stone", x - 0.6, y - 0.6, zt0, x + 0.6, y + 0.6, zt1 + 0.2)
    xm, ym = (tx0 + tx1) / 2, (ty0 + ty1) / 2
    prism(mb, "k98slate", [(tx0 + 1.2, ty0 + 1.2, zt1 + 1.0), (tx1 - 1.2, ty0 + 1.2, zt1 + 1.0), (tx1 - 1.2, ty1 - 1.2, zt1 + 1.0),
                          (tx0 + 1.2, ty1 - 1.2, zt1 + 1.0)], (xm, ym, zt1 + 11.0))
    for zz in (zt0 + 6.0, zt0 + 13.0):                                                               # lancets on the tower
        pointed_arch(mb, "k98window", xm, ty0 - 0.05, zz, 1.6, 4.0)
        pointed_arch(mb, "k98window", xm, ty1 + 0.05, zz, 1.6, 4.0, inward=1.0)
    return (tx0, ty0, tx1, ty1, zt0, zt1 + 2.4)

# ---- Greyhorn outpost -------------------------------------------------------------------------------------------
def build_bunker(name, w=16.0, d=12.0, h=8.0, seed=1, broken=1):
    """Ruined tech bunker, front (blast door) facing +x, origin at the front-centre of its floor.  Solid: the
    collision is one proxy box (x -d..0, y -w/2..w/2, z 0..h)."""
    rng = np.random.RandomState(seed); mb = M.MB(name)
    hw = w / 2
    cube(mb, "t98conc", -d, -hw, -2.0, 0.0, hw, h)                                       # main block (foot buried)
    cube(mb, "t98conc", -d + 0.8, -hw + 0.8, h, -0.8, hw - 0.8, h + 0.9)                 # roof slab, set back
    cube(mb, "t98conc", -0.2, -hw - 0.4, -2.0, 0.9, hw + 0.4, 1.2)                       # plinth
    cube(mb, "t98metal", 0.0, -hw - 0.3, h - 1.4, 0.6, hw + 0.3, h - 0.9)                # cornice band
    cube(mb, "t98glow", 0.02, -hw + 1.0, h - 2.2, 0.32, hw - 1.0, h - 1.6)               # light strip
    # blast door in a heavy frame, read-out panel beside it
    cube(mb, "t98metal", 0.0, -2.9, 1.2, 0.8, 2.9, 6.0)
    mb.quad("t98door", V(0.82, -2.3, 1.25), V(0.82, 2.3, 1.25), V(0.82, 2.3, 5.4), V(0.82, -2.3, 5.4), (0, 1), (1, 0))
    cube(mb, "t98glow", 0.0, 3.4, 2.4, 0.4, 5.0, 4.6)
    # roof clutter: vents, a dish, an antenna mast with cross bars
    for k in range(3):
        x = -rng.uniform(2.5, d - 2.5); y = rng.uniform(-hw + 2, hw - 2)
        cube(mb, "t98metal", x - 0.8, y - 0.8, h + 0.9, x + 0.8, y + 0.8, h + 2.0)
        cube(mb, "t98glow", x - 0.82, y - 0.5, h + 1.3, x - 0.78, y + 0.5, h + 1.6)
    mx, my = -d + 2.2, hw - 2.2
    A.trunk(mb, "t98metal", [V(mx, my, h + 0.9), V(mx, my, h + 9.0)], [0.18, 0.12], sides=6, vrep=0.5)
    for zz in (h + 4.0, h + 6.5):
        cube(mb, "t98metal", mx - 1.4, my - 0.06, zz, mx + 1.4, my + 0.06, zz + 0.12)
    cube(mb, "t98glow", mx - 0.15, my - 0.15, h + 9.0, mx + 0.15, my + 0.15, h + 9.4)
    if broken:                                                                            # torn corner: rubble + rebar
        sy = broken
        for k in range(6):
            x = rng.uniform(-d, -d + 4); y = sy * rng.uniform(hw - 3, hw + 2)
            cube(mb, "t98conc", x - 1.0, y - 0.8, h - rng.uniform(1, 3), x + 1.0, y + 0.8, h + 0.2 - rng.uniform(0, 1.5),
                 yaw=rng.uniform(0, 90), pivot=(x, y))
        for k in range(5):
            x = rng.uniform(-d + 0.5, -d + 3.5); y = sy * (hw - rng.uniform(0, 2))
            A.trunk(mb, "t98metal", [V(x, y, h - 0.5), V(x + rng.uniform(-1, 1), y + sy * rng.uniform(0, 1.2), h + rng.uniform(1, 2.6))],
                    [0.06, 0.05], sides=4, vrep=1.0)
    for k in range(5):                                                                    # concrete chunks at the foot
        x = rng.uniform(0.8, 3.5); y = rng.uniform(-hw, hw)
        if abs(y) < 3.2: continue
        cube(mb, "t98conc", x - 0.6, y - 0.5, -0.3, x + 0.6, y + 0.5, rng.uniform(0.4, 1.0), yaw=rng.uniform(0, 90), pivot=(x, y))
    A.project_uv(mb, ["t98conc", "t98metal"], 0.125)
    return mb

def build_gateway(name, span=17.0, h=12.0):
    """Broken checkpoint gate over the trench: two pylons and a beam with a light bar; a sign hangs off one chain."""
    mb = M.MB(name); hs = span / 2
    for s in (-1, 1):
        y = s * hs
        cube(mb, "t98conc", -1.6, y - 1.6, -2.0, 1.6, y + 1.6, h)
        cube(mb, "t98metal", -1.8, y - 1.8, h - 3.0, 1.8, y + 1.8, h - 2.4)
        cube(mb, "t98glow", 1.62, y - 0.4, 1.0, 1.75, y + 0.4, h - 3.5)
    cube(mb, "t98conc", -1.2, -hs - 1.6, h, 1.2, hs + 1.6, h + 2.2)
    cube(mb, "t98glow", -0.6, -hs + 1.6, h - 0.2, 0.6, hs - 1.6, h)
    cube(mb, "t98metal", 1.25, -3.6, h - 3.4, 1.4, 0.6, h - 1.0, yaw=0)                 # sign, hanging askew
    mb.quad("t98door", V(1.42, -3.6, h - 3.4), V(1.42, 0.6, h - 3.4), V(1.42, 0.6, h - 1.0), V(1.42, -3.6, h - 1.0), (0, 0.15), (1, 0.0))
    A.project_uv(mb, ["t98conc", "t98metal"], 0.125)
    return mb

def build_pylon(name, h=14.0):
    """Leaning power pylon: lattice of metal struts with a dead lamp."""
    mb = M.MB(name)
    for sx, sy in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
        A.trunk(mb, "t98metal", [V(sx * 1.6, sy * 1.6, -0.5), V(sx * 0.4, sy * 0.4, h)], [0.16, 0.1], sides=4, vrep=0.4)
    for z in np.arange(2.0, h, 3.0):
        f = 1.6 - 1.2 * z / h
        for (ax, ay), (bx, by) in (((-1, -1), (1, -1)), ((1, -1), (1, 1)), ((1, 1), (-1, 1)), ((-1, 1), (-1, -1))):
            A.trunk(mb, "t98metal", [V(ax * f, ay * f, z), V(bx * f, by * f, z + 1.5)], [0.07, 0.07], sides=4)
    cube(mb, "t98metal", -2.4, -0.2, h - 0.2, 2.4, 0.2, h + 0.3)
    cube(mb, "t98glow", -0.4, -0.4, h + 0.3, 0.4, 0.4, h + 1.0)
    return mb

def build_cascade(name, profile, w=6.0):
    """Waterfall ribbon over a terrain profile [(x, y, z)], 0.6 above it, widening at the foot; three slightly
    offset sheets so it reads as falling water, plus a foam pool at the bottom."""
    mb = M.MB(name)
    pts = [np.array(p, float) for p in profile]
    vacc = [0.0]
    for i in range(1, len(pts)): vacc.append(vacc[-1] + np.linalg.norm(pts[i] - pts[i - 1]))
    for layer, (lift, ww, voff) in enumerate(((0.6, w, 0.0), (1.0, w * 0.75, 0.37), (1.4, w * 0.45, 0.71))):
        for i in range(len(pts) - 1):
            a, b = pts[i], pts[i + 1]
            d = b - a; side = np.cross(d, V(0, 0, 1)); side /= np.linalg.norm(side) + 1e-9
            wa = ww * (0.7 + 0.5 * i / len(pts)) / 2; wb = ww * (0.7 + 0.5 * (i + 1) / len(pts)) / 2
            up = V(0, 0, lift)
            nrm = np.cross(side, d); nrm /= np.linalg.norm(nrm) + 1e-9
            if nrm[2] < 0: nrm = -nrm
            A._quad_n(mb, "w98fall", a + up - side * wa, a + up + side * wa, b + up + side * wb, b + up - side * wb, nrm,
                      (0, vacc[i] / 8.0 + voff), (1, vacc[i + 1] / 8.0 + voff))
    foot = pts[-1]
    P, N, U = mb._s("w98fall")
    for k in range(14):                                                    # pool / foam disc
        a0, a1 = 2 * math.pi * k / 14, 2 * math.pi * (k + 1) / 14
        r = w * 1.2
        for p, uv in ((foot + V(0, 0, 0.35), (0.5, 0.5)), (foot + V(math.cos(a0) * r, math.sin(a0) * r, 0.25), (0.5 + 0.5 * math.cos(a0), 0.5 + 0.5 * math.sin(a0))),
                      (foot + V(math.cos(a1) * r, math.sin(a1) * r, 0.25), (0.5 + 0.5 * math.cos(a1), 0.5 + 0.5 * math.sin(a1)))):
            P.append(p); N.append(V(0, 0, 1)); U.append(uv)
    return mb

# ---- Pandora Grove gateway ---------------------------------------------------------------------------------------
def mossy_block(mb, x0, y0, z0, x1, y1, z1, rng, jit=0.12, yaw=0.0, pivot=(0.0, 0.0)):
    """Weathered stone block: ashlar sides, mossy top, slightly skewed corners."""
    j = lambda: rng.uniform(-jit, jit)
    cube(mb, "k98stone", x0 + j(), y0 + j(), z0, x1 + j(), y1 + j(), z1 + j(), yaw=yaw, pivot=pivot)
    cube(mb, "k98moss", x0 - 0.05, y0 - 0.05, z1 - 0.02, x1 + 0.05, y1 + 0.05, z1 + 0.12, yaw=yaw, pivot=pivot)

def build_ruin_pillar98(name, seed, h=6.0, w=1.4, broken=True):
    """Stacked, offset drums of mossy masonry; a broken top or a capital."""
    mb = M.MB(name); rng = np.random.RandomState(seed); z = 0.0
    cube(mb, "k98stone", -w * 0.75, -w * 0.75, -1.0, w * 0.75, w * 0.75, 0.5)            # plinth (buried foot)
    n = int(h / 1.1)
    for k in range(n):
        if broken and k == n - 1 and rng.rand() < 0.7: break
        dz = 1.1; ww = w * (1 - 0.03 * k); ox, oy = rng.uniform(-0.08, 0.08), rng.uniform(-0.08, 0.08)
        mossy_block(mb, -ww / 2 + ox, -ww / 2 + oy, 0.5 + z, ww / 2 + ox, ww / 2 + oy, 0.5 + z + dz - 0.04, rng, yaw=rng.uniform(-6, 6))
        z += dz
    if not broken:
        cube(mb, "k98stone", -w * 0.7, -w * 0.7, 0.5 + z, w * 0.7, w * 0.7, 0.5 + z + 0.5)
        cube(mb, "k98moss", -w * 0.72, -w * 0.72, 0.5 + z + 0.5, w * 0.72, w * 0.72, 0.5 + z + 0.62)
    A.project_uv(mb, ["k98stone", "k98moss"], 0.22)
    return mb, 0.5 + z

def build_stone_arch98(name, seed, span=8.0, h=6.5, w=1.2, depth=1.4, broken=False):
    """Round stone arch on two piers, local x across, the opening along local y. Voussoirs follow the curve; a
    broken arch loses its keystone side."""
    mb = M.MB(name); rng = np.random.RandomState(seed)
    hs = span / 2
    for sx in (-1, 1):
        z = -1.0
        while z < h - hs:
            dz = rng.uniform(0.8, 1.1)
            px0, px1 = (hs, hs + w) if sx > 0 else (-hs - w, -hs)            # piers stand outside the opening
            mossy_block(mb, px0, -depth / 2, z, px1, depth / 2, min(z + dz, h - hs), rng)
            z += dz
    segs = 9
    for k in range(segs):
        if broken and k >= segs - 3: break
        a0, a1 = math.pi * k / segs, math.pi * (k + 1) / segs
        am = (a0 + a1) / 2; r0, r1 = hs, hs + w
        cx, cz = math.cos(am) * (r0 + r1) / 2, (h - hs) + math.sin(am) * (r0 + r1) / 2
        L_ = (r0 + r1) / 2 * (a1 - a0) * 1.02
        # an axis-aligned block turned about local y by the voussoir angle (cube() turns about z, so build in xz)
        blk = M.MB("tmp")
        cube(blk, "k98stone", -L_ / 2, -depth / 2, -w / 2, L_ / 2, depth / 2, w / 2)
        cube(blk, "k98moss", -L_ / 2 - 0.03, -depth / 2 - 0.03, w / 2 - 0.02, L_ / 2 + 0.03, depth / 2 + 0.03, w / 2 + 0.1)
        th = am - math.pi / 2; c, s_ = math.cos(th), math.sin(th)
        for mat, (P, N, U) in blk.sub.items():
            P2, N2, U2 = mb._s(mat)
            for p_ in P:
                x, y, z = p_; P2.append(V(cx + x * c - z * s_, y, cz + x * s_ + z * c))
            for n_ in N:
                x, y, z = n_; N2.append(V(x * c - z * s_, y, x * s_ + z * c))
            U2.extend(U)
    A.project_uv(mb, ["k98stone", "k98moss"], 0.22)
    return mb

def rune_plate(mb, x0, y0, z0, x1, y1, z1, k):
    """One glyph of the rune atlas (cell k) on the +-y faces of a thin plate; its rims sample the transparent corner."""
    cube(mb, "n98rune", x0, y0, z0, x1, y1, z1)
    P, N, U = mb.sub["n98rune"]
    cu, cv = (k % 2) * 0.5, (k // 2) * 0.5
    for t in range(len(P) - 36, len(P), 3):
        n = np.cross(P[t + 1] - P[t], P[t + 2] - P[t])
        for j in range(t, t + 3):
            if abs(n[1]) > max(abs(n[0]), abs(n[2])):
                s = (P[j][0] - x0) / (x1 - x0)
                U[j] = (cu + 0.5 * (s if n[1] < 0 else 1.0 - s), cv + 0.5 * (z1 - P[j][2]) / (z1 - z0))
            else: U[j] = (0.002, 0.002)

def build_trilithon_portal98(name, seed, width=7.0, h=9.0):
    """The Pandora portal gate: two leaning standing stones with glowing rune strips and a heavy lintel; the swirl
    surface itself is a translucent brush placed in the opening.  Opening: local x across, faces local +-y."""
    mb = M.MB(name); rng = np.random.RandomState(seed)
    for sx in (-1, 1):
        sx0, sx1 = (width / 2, width / 2 + 1.6) if sx > 0 else (-width / 2 - 1.6, -width / 2)   # stone outside the opening
        cube(mb, "k98stone", sx0, -1.0, -1.5, sx1, 1.0, h, yaw=sx * 2.0, pivot=((sx0 + sx1) / 2, 0.0))
        for k in range(4):                                             # rune strips on both faces
            z = 1.5 + k * 1.8
            for fy in (-1.06, 1.0):
                rune_plate(mb, sx0 + 0.35, fy, z, sx1 - 0.35, fy + 0.06, z + 0.9, k)
        cube(mb, "k98moss", sx0 - 0.05, -1.05, h - 0.1, sx1 + 0.05, 1.05, h + 0.12)
    cube(mb, "k98stone", -width / 2 - 2.2, -1.2, h, width / 2 + 2.2, 1.2, h + 1.8)
    cube(mb, "k98moss", -width / 2 - 2.25, -1.25, h + 1.78, width / 2 + 2.25, 1.25, h + 1.95)
    for k in range(5):                                                 # fallen rubble at the foot
        x = rng.uniform(-width, width); y = rng.choice([-1, 1]) * rng.uniform(1.5, 3.5)
        mossy_block(mb, x - 0.6, y - 0.5, -0.4, x + 0.6, y + 0.5, rng.uniform(0.3, 0.9), rng, yaw=rng.uniform(0, 90), pivot=(x, y))
    A.project_uv(mb, ["k98stone", "k98moss"], 0.22)
    return mb
