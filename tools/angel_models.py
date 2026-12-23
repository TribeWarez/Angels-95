#!/usr/bin/env python3
"""Angelic character / statue meshes for Angels95 - shared by the player-model generator and the Moonlit_Hill extension.

Styled after the game logo: a soft white-lilac, robed, winged figure with a glow around it.  Everything is
low-poly, flat-shaded and PS1-textured like the rest of the project.

All builders take `M`, the module (or namespace) that owns the mesh library (MB, V, tube, frustum_ring, write_glb,
MATS, TEXSRC, ...) - tools/gen_moonlit_hill.py - so the two generators share one GLB writer and one set of materials.

Authoring space: Z-up, +y is the FRONT of the figure, feet at z=0, about 1.8 tall (metres).  write_glb swaps
(x,y,z)->(x,z,y), so in the GLB the figure is Y-up and faces +Z (the glTF convention).
"""
import math
import numpy as np

# colours are 0..255 RGB.  cloth/feather have a light + shadow tone, trim is the metal/gold, glow is the emissive tint.
PALETTES = {
    "seraph":      dict(cloth=((126, 118, 156), (36, 30, 62)), trim=((214, 168, 70), (92, 60, 22)), feather=((160, 150, 190), (32, 26, 56)),
                        skin=(182, 166, 180), hair=((160, 126, 70), (62, 44, 32)), glow=(255, 214, 120)),
    "dissociate":  dict(cloth=((80, 56, 136), (18, 10, 46)), trim=((84, 214, 232), (20, 70, 102)), feather=((128, 100, 200), (22, 14, 58)),
                        skin=(140, 132, 180), hair=((68, 176, 198), (20, 56, 90)), glow=(120, 236, 255)),
    "reincarnate": dict(cloth=((68, 64, 76), (14, 12, 20)), trim=((218, 92, 30), (86, 26, 10)), feather=((118, 110, 122), (18, 16, 24)),
                        skin=(172, 150, 148), hair=((50, 44, 56), (18, 14, 22)), glow=(255, 128, 48)),
    "sentinel":    dict(cloth=((76, 84, 122), (16, 18, 38)), trim=((156, 138, 100), (48, 40, 34)), feather=((136, 148, 188), (28, 34, 64)),
                        skin=(172, 152, 148), hair=((108, 92, 66), (44, 36, 30)), glow=(110, 190, 255)),
    "marble":      dict(cloth=((116, 120, 142), (40, 42, 60)), trim=((150, 136, 96), (58, 50, 34)), feather=((128, 134, 156), (38, 42, 66)),
                        skin=(130, 134, 152), hair=((100, 104, 124), (38, 40, 56)), glow=(170, 192, 255)),
}
MAT_KINDS = ("cloth", "robe", "feather", "skin", "face", "trim", "hair", "glow")   # robe = the skirt (hidden under worn leg armour), face = head

# ------------------------------------------------------------------------------------------------ textures
def _vn(n, g, seed):
    r = np.random.RandomState(seed); lat = r.rand(g + 1, g + 1); lat[g, :] = lat[0, :]; lat[:, g] = lat[:, 0]
    xs = np.linspace(0, g, n, endpoint=False); xi = xs.astype(int); f = xs - xi; f = f * f * (3 - 2 * f)
    a = lat[np.ix_(xi, xi)]; b = lat[np.ix_(xi, xi + 1)]; c = lat[np.ix_(xi + 1, xi)]; d = lat[np.ix_(xi + 1, xi + 1)]
    fx = f[:, None]; fy = f[None, :]
    return (a * (1 - fx) + c * fx) * (1 - fy) + (b * (1 - fx) + d * fx) * fy

_BAY = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]) / 16.0 - 0.5

def _fin(rgb, bits=5):
    n = rgb.shape[0]; lv = (1 << bits) - 1
    d = np.tile(_BAY, (n // 4 + 1, n // 4 + 1))[:n, :n, None] / lv
    return (np.clip(np.round(np.clip(rgb + d * 0.8, 0, 1) * lv) / lv, 0, 1) * 255).astype(np.uint8)

def _c(t): return np.array(t, float) / 255.0

def _mixc(a, b, t): return a[None, None, :] * (1 - t[..., None]) + b[None, None, :] * t[..., None]

def make_texture(kind, pal_name, seed=1, n=64):
    kind = {"robe": "cloth", "face": "skin"}.get(kind, kind)                               # the statues share cloth / skin
    p = PALETTES[pal_name]; X, Y = np.meshgrid(np.arange(n), np.arange(n), indexing="ij")     # X = row (v), Y = col (u)
    u = Y / (n - 1.0); v = 1.0 - X / (n - 1.0)                                                  # v=1 at the top of the image (image row 0)
    f = _vn(n, 4, seed) * 0.6 + _vn(n, 8, seed + 3) * 0.4
    if kind == "cloth":
        lo, hi = _c(p["cloth"][1]), _c(p["cloth"][0])
        folds = 0.5 + 0.5 * np.sin(u * 2 * math.pi * 5 + f * 3.0)
        t = np.clip(0.25 + 0.55 * folds * (0.6 + 0.4 * (1 - v)) + 0.25 * (f - 0.5), 0, 1)
        rgb = _mixc(lo, hi, t)
        band = (v < 0.16)                                                                      # hem trim
        tl, th = _c(p["trim"][1]), _c(p["trim"][0])
        tt = np.clip(0.5 + 0.5 * np.sin(u * 2 * math.pi * 10) * 0.6 + 0.2 * (f - 0.5), 0, 1)
        rgb = np.where(band[..., None], _mixc(tl, th, tt), rgb)
        edge = (np.abs(v - 0.16) < 0.018) | (np.abs(v - 0.02) < 0.012); rgb[edge] = th * 0.9
        diam = (np.abs(((u * 8) % 1.0) - 0.5) + np.abs(((v - 0.08) * 8) % 1.0 - 0.5) < 0.28) & band; rgb[diam] = np.clip(rgb[diam] * 1.25, 0, 1)
    elif kind == "feather":
        lo, hi = _c(p["feather"][1]), _c(p["feather"][0])
        barb = 0.5 + 0.5 * np.sin((np.abs(u - 0.5) * 18 + v * 22) * 1.0)
        t = np.clip(0.15 + 0.5 * v + 0.25 * barb * (1 - v * 0.5) + 0.15 * (f - 0.5), 0, 1)              # light at the base, shadowed towards the tip
        rgb = _mixc(hi, lo, t * 0.9)
        shaft = np.abs(u - 0.5) < 0.04; rgb[shaft] = np.clip(rgb[shaft] * 1.1 + 0.05, 0, 1)
        tip = v > 0.9; rgb[tip] = rgb[tip] * 0.8 + _c(p["glow"])[None, :] * 0.2
    elif kind == "skin":
        rgb = np.broadcast_to(_c(p["skin"]), (n, n, 3)).copy() * (0.88 + 0.2 * f[..., None])
        rgb[(v > 0.4) & (v < 0.5) & (np.abs(u - 0.3) < 0.1)] *= 0.96
    elif kind == "hair":
        lo, hi = _c(p["hair"][1]), _c(p["hair"][0]); streak = _vn(n, 12, seed + 7)
        rgb = _mixc(lo, hi, np.clip(0.2 + 0.8 * (0.5 + 0.5 * np.sin(u * 2 * math.pi * 7 + streak * 4)), 0, 1))
    elif kind == "trim":
        lo, hi = _c(p["trim"][1]), _c(p["trim"][0])
        t = np.clip(0.55 + 0.35 * (f - 0.5) * 2 + 0.25 * np.sin(v * 2 * math.pi * 3), 0, 1)
        rgb = _mixc(lo, hi, t)
        line = (np.abs(v - 0.5) < 0.03) | (np.abs(u - 0.5) < 0.03); rgb[line] *= 0.7
        glyph = (np.abs(u - 0.5) + np.abs(v - 0.5) < 0.18) & (np.abs(u - 0.5) + np.abs(v - 0.5) > 0.1); rgb[glyph] = np.clip(rgb[glyph] * 1.35, 0, 1)
    else:                                                                                       # glow: radial, near-white core
        g = _c(p["glow"]); d = np.hypot(u - 0.5, v - 0.5) * 2
        k = np.clip(1.0 - d, 0, 1) ** 0.7
        rgb = g[None, None, :] * (0.55 + 0.45 * k[..., None]) + (1 - g[None, None, :]) * 0.5 * (k[..., None] ** 2)
    if pal_name == "marble" and kind in ("cloth", "feather", "skin", "hair"):
        vein = np.abs(np.sin((u * 3 + v * 2 + _vn(n, 4, seed + 9) * 3) * math.pi)) < 0.07
        rgb[vein] *= 0.82
    return _fin(rgb)

def register_materials(M, variant, tex_dir, seed=1):
    """Writes the 6 textures of `variant` into tex_dir and registers materials `<variant>_<kind>` on M.MATS / M.TEXSRC."""
    import os
    from PIL import Image
    os.makedirs(tex_dir, exist_ok=True)
    AT = None
    if variant != "marble":                                  # player angels: the hi-res set in tools/angel_textures.py
        import importlib.util, sys
        AT = sys.modules.get("angel_textures")
        if AT is None:
            sp = importlib.util.spec_from_file_location("angel_textures", os.path.join(os.path.dirname(os.path.abspath(__file__)), "angel_textures.py"))
            AT = importlib.util.module_from_spec(sp); sp.loader.exec_module(AT); sys.modules["angel_textures"] = AT
        if variant not in AT.SPEC: AT = None
    for i, kind in enumerate(MAT_KINDS):
        fn = "angel_%s_%s.png" % (variant, kind)
        legacy_i = ("cloth", "feather", "skin", "trim", "hair", "glow").index({"robe": "cloth", "face": "skin"}.get(kind, kind))
        if AT is not None: img = AT.make(kind, variant, seed + legacy_i * 11)
        else: img = make_texture(kind, variant, seed + legacy_i * 11, 64 if kind in ("cloth", "robe", "feather") else 32)
        Image.fromarray(img).save(os.path.join(tex_dir, fn))
        two_sided = kind in ("cloth", "robe", "feather")
        M.MATS["%s_%s" % (variant, kind)] = (fn, (1, 1, 1, 1), "OPAQUE", two_sided)
        M.TEXSRC[fn] = tex_dir
        M.TEX_BYTES.pop(fn, None)

# ------------------------------------------------------------------------------------------------ geometry helpers
def _norm(a):
    a = np.array(a, float); return a / (np.linalg.norm(a) + 1e-12)

def tri2(M, mb, mat, a, b, c, ua, ub, uc):
    mb.tri(mat, a, b, c, ua, ub, uc); mb.tri(mat, a, c, b, ua, uc, ub)              # both windings: independent of the loader's culling

def feather(M, mb, mat, base, d, length, width, up, curl=0.0):
    """Paddle-shaped, two-sided feather: narrow root, widest at ~65 %, rounded tip."""
    d = _norm(d); side = _norm(np.cross(d, up)); base = np.array(base, float)
    c = _norm(up) * curl * length
    a1, a2 = base + d * length * 0.30 + side * width * 0.75, base + d * length * 0.30 - side * width * 0.75
    b1, b2 = base + d * length * 0.66 + side * width + c * 0.4, base + d * length * 0.66 - side * width + c * 0.4
    c1, c2 = base + d * length * 0.92 + side * width * 0.45 + c * 0.8, base + d * length * 0.92 - side * width * 0.45 + c * 0.8
    tip = base + d * length + c
    def quad2(p, q, r, s, v0, v1):
        tri2(M, mb, mat, p, q, r, (0.0, v0), (1.0, v0), (1.0, v1)); tri2(M, mb, mat, p, r, s, (0.0, v0), (1.0, v1), (0.0, v1))
    tri2(M, mb, mat, base, a1, a2, (0.5, 0.0), (0.0, 0.3), (1.0, 0.3))
    quad2(a1, b1, b2, a2, 0.3, 0.66)
    quad2(b1, c1, c2, b2, 0.66, 0.92)
    tri2(M, mb, mat, c1, tip, c2, (0.0, 0.92), (0.5, 1.0), (1.0, 0.92))

def sphere(M, mb, mat, c, r, seg=8, rings=5, sc=(1, 1, 1)):
    c = np.array(c, float); sc = np.array(sc, float)
    def P(i, j):
        th = math.pi * i / rings; ph = 2 * math.pi * j / seg
        return c + sc * np.array([r * math.sin(th) * math.cos(ph), r * math.sin(th) * math.sin(ph), r * math.cos(th)])
    for i in range(rings):
        for j in range(seg):
            a, b, c2, d = P(i, j), P(i, j + 1), P(i + 1, j + 1), P(i + 1, j)
            if i == 0: mb.tri(mat, a, d, c2, (j / seg, 0), (j / seg, 1), ((j + 1) / seg, 1))
            elif i == rings - 1: mb.tri(mat, a, d, b, (j / seg, 0), (j / seg, 1), ((j + 1) / seg, 0))
            else: mb.quad(mat, a, d, c2, b, (j / seg, i / rings), ((j + 1) / seg, (i + 1) / rings))

def wing(M, mb, v, side, root, rng, pair=0, scale=1.0, rows=3, per_row=9, torn=0.0, skeletal=False, tilt=0.0, fold=0.0):
    """One wing: a leading-edge bone and rows of feathers fanned like a hand-fan from the shoulder blade.
    pair: 0 main/up, 1 lower/down, 2 small forward-covering pair.  fold: 0 spread .. 1 folded against the back."""
    mat_f = "%s_feather" % v; mat_b = "%s_trim" % v
    root = np.array(root, float)
    up = np.array([0.0, 0.0, 1.0])
    phi_hi, phi_lo = {0: (62, 2), 1: (10, -64), 2: (46, -10)}[pair]
    phi_hi -= 38 * fold; phi_lo -= 20 * fold
    out_k = {0: 1.0, 1: 0.8, 2: 0.55}[pair] * (1 - 0.65 * fold)
    back = {0: -0.34, 1: -0.5, 2: 0.18}[pair]
    lmax = {0: 0.95, 1: 0.8, 2: 0.5}[pair] * scale
    bone_pts = [root]
    def dir_phi(phi, row=0):
        ph = math.radians(phi)
        d = np.array([side * math.cos(ph) * out_k, back * max(0.25, math.cos(ph)) - 0.03 * row, math.sin(ph)])
        return _norm(d)
    # leading-edge bone: root -> bend -> tip
    b1 = root + dir_phi(phi_hi - 6) * lmax * 0.5; b2 = b1 + dir_phi(phi_hi - 40) * lmax * 0.55
    mb_tube = M.tube
    mb_tube(mb, mat_b, root, b1, 0.030 * scale, 0.024 * scale, 4, cap0=False, cap1=False)
    mb_tube(mb, mat_b, b1, b2, 0.024 * scale, 0.016 * scale, 4, cap0=False, cap1=True)
    if skeletal:                                                                              # finger bones instead of full rows
        for k, phi in enumerate((phi_hi - 18, phi_hi - 52, phi_hi - 86)):
            a = b1 + (b2 - b1) * (0.2 + 0.35 * k)
            tip = a + dir_phi(phi) * lmax * (0.55 - 0.08 * k)
            mb_tube(mb, mat_b, a, tip, 0.014 * scale, 0.008 * scale, 4, cap0=False, cap1=True)
            for q in range(3):
                if rng.rand() < 0.6: continue
                aa = a + (tip - a) * (0.35 + 0.2 * q)
                feather(M, mb, mat_f, aa, dir_phi(phi - 10 + q * 6), lmax * 0.35, 0.05 * scale, up, 0.0)
        return
    for r in range(rows):
        L = lmax * (1.0 - 0.24 * r)
        for k in range(per_row):
            t = k / max(1, per_row - 1)
            if rng.rand() < torn * (0.45 + 0.1 * r): continue                                  # missing feather
            phi = phi_hi + (phi_lo - phi_hi) * t + (rng.rand() - 0.5) * 4
            lf = L * (0.7 + 0.3 * math.sin(math.pi * (0.15 + 0.85 * t))) * (1 - torn * rng.rand() * 0.6)
            base = root + (b1 - root) * (1 - t) * 0.9 + np.array([0, -0.012 * r, -0.004 * r])
            dphi = math.radians(abs(phi_hi - phi_lo) / max(1, per_row - 1))
            width = max(0.05, lf * 0.62 * dphi * 1.05) * (1.0 - 0.1 * t)
            feather(M, mb, mat_f, base, dir_phi(phi, r), lf, width, up, curl=0.02 * (1 - t))

def halo(M, mb, v, c, r, thick=0.018, seg=20, arc=360.0, start=0.0, tilt=(0, 0)):
    mat = "%s_glow" % v; c = np.array(c, float)
    n = max(3, int(seg * arc / 360.0))
    def P(a):
        x, y = r * math.cos(a), r * math.sin(a)
        z = x * math.sin(math.radians(tilt[0])) + y * math.sin(math.radians(tilt[1]))
        return c + np.array([x, y, z])
    for i in range(n):
        a0 = math.radians(start + arc * i / n); a1 = math.radians(start + arc * (i + 1) / n)
        M.tube(mb, mat, P(a0), P(a1), thick, thick, 4, cap0=False, cap1=False)

def robe(M, mb, v, jag=0.0, hem=0.40, rng=None, sleeves=True):
    mat = "%s_cloth" % v
    M.frustum_ring(mb, mat, (0, 0), 0.0, 1.02, hem, 0.19, 14, jit=jag, rng=rng, bottom_cap=False, vrep=1.0)
    # tabard panels front / back so the hem reads as layered
    for sgn in (1, -1):
        yy = sgn * 0.19
        a = np.array([-0.11, yy, 1.02]); b = np.array([0.11, yy, 1.02]); c = np.array([0.15, sgn * (hem * 0.86), 0.03]); d = np.array([-0.15, sgn * (hem * 0.86), 0.03])
        if sgn > 0: tri2(M, mb, mat, a, b, c, (0.3, 1), (0.7, 1), (0.8, 0)); tri2(M, mb, mat, a, c, d, (0.3, 1), (0.8, 0), (0.2, 0))
        else: tri2(M, mb, mat, b, a, d, (0.7, 1), (0.3, 1), (0.2, 0)); tri2(M, mb, mat, b, d, c, (0.7, 1), (0.2, 0), (0.8, 0))
    # waist sash
    M.frustum_ring(mb, "%s_trim" % v, (0, 0), 0.99, 1.07, 0.205, 0.205, 12)

def body(M, mb, v, rng, variant_opts):
    o = variant_opts
    cloth = "%s_cloth" % v; skin = "%s_skin" % v; trim = "%s_trim" % v; hair = "%s_hair" % v; glow = "%s_glow" % v
    # torso + shoulders
    M.frustum_ring(mb, cloth, (0, 0), 1.0, 1.44, 0.20, 0.215, 10, vrep=0.4)
    M.box(mb, cloth, (0, 0, 1.40), (0.54, 0.26, 0.10), uvs=(1, 0.3))
    # neck + head
    M.tube(mb, skin, (0, 0, 1.44), (0, 0, 1.53), 0.045, 0.040, 6, cap0=False, cap1=False)
    sphere(M, mb, skin, (0, 0.0, 1.64), 0.112, seg=9, rings=6, sc=(0.92, 1.0, 1.08))
    # eyes: two small glowing slits on the front (quads CCW seen from +y, where +x is screen-left)
    for sx in (-1, 1):
        x0, x1 = sorted((sx * 0.030, sx * 0.062)); z0, z1 = 1.655, 1.672
        mb.quad(glow, np.array([x1, 0.104, z0]), np.array([x0, 0.104, z0]), np.array([x0, 0.104, z1]), np.array([x1, 0.104, z1]))
    # hair / hood
    if o.get("hood"):
        M.frustum_ring(mb, cloth, (0, -0.02), 1.50, 1.80, 0.20, 0.05, 9, vrep=0.7)
        sphere(M, mb, cloth, (0, -0.03, 1.66), 0.145, seg=9, rings=6, sc=(1.0, 1.05, 1.15))
    elif o.get("helm"):
        sphere(M, mb, trim, (0, 0.0, 1.68), 0.128, seg=9, rings=6, sc=(1.0, 1.04, 1.05))
        M.box(mb, trim, (0, 0.11, 1.66), (0.10, 0.025, 0.035), uvs=(1, 1))                  # visor slit plate
        for sx in (-1, 1): feather(M, mb, "%s_feather" % v, (sx * 0.12, 0.0, 1.74), (sx * 0.6, -0.5, 0.7), 0.26, 0.035, (0, 0, 1))
    else:
        sphere(M, mb, hair, (0, -0.025, 1.69), 0.118, seg=9, rings=5, sc=(1.0, 1.02, 0.95))
        for sx in (-1, 1): M.tube(mb, hair, (sx * 0.10, -0.04, 1.66), (sx * 0.13, -0.07, 1.36), 0.04, 0.028, 5, cap0=False, cap1=True)
        M.tube(mb, hair, (0, -0.10, 1.70), (0, -0.14, 1.28), 0.07, 0.04, 6, cap0=False, cap1=True)
    # arms in a shallow A-pose, open sleeves
    for sx in (-1, 1):
        sh = np.array([sx * 0.26, 0.0, 1.40]); el = np.array([sx * 0.37, 0.01, 1.13]); wr = np.array([sx * 0.45, 0.07, 0.88])
        M.tube(mb, cloth, sh, el, 0.060, 0.052, 6, cap0=False, cap1=False)
        M.tube(mb, cloth, el, wr, 0.052, 0.115 if o.get("flare", True) else 0.05, 7, cap0=False, cap1=False)
        sphere(M, mb, skin, wr + np.array([sx * 0.01, 0.02, -0.07]), 0.048, seg=6, rings=4, sc=(0.9, 1.1, 1.2))
        if o.get("pauldron"):
            sphere(M, mb, trim, sh + np.array([sx * 0.03, 0, 0.03]), 0.105, seg=8, rings=5, sc=(1.1, 1.0, 0.7))
            M.tube(mb, trim, el + np.array([0, 0, 0.02]), wr + np.array([0, 0, 0.12]), 0.062, 0.058, 6, cap0=False, cap1=False)    # vambrace
    if o.get("armor"):
        M.box(mb, trim, (0, 0.03, 1.27), (0.40, 0.25, 0.30), uvs=(1, 1))                      # breastplate
        M.box(mb, trim, (0, 0.0, 1.02), (0.36, 0.24, 0.10), uvs=(1, 0.4))                     # belt plate
        for sx in (-1, 1):
            M.tube(mb, trim, (sx * 0.10, 0.02, 0.52), (sx * 0.11, 0.03, 0.10), 0.075, 0.07, 6, cap0=False, cap1=False)    # greaves (visible under a short robe)
        M.box(mb, trim, (0, 0.0, 0.86), (0.32, 0.30, 0.22), uvs=(1, 0.6))                     # tassets
    # sigil on the chest (glow)
    if o.get("sigil", True):
        c = np.array([0, 0.222 if not o.get("armor") else 0.2, 1.24])
        a = c + np.array([0, 0, 0.07]); b = c + np.array([0.045, 0, 0]); d = c + np.array([0, 0, -0.07]); e = c + np.array([-0.045, 0, 0])
        mb.tri(glow, b, d, e); mb.tri(glow, b, e, a)

VARIANTS = {
    "seraph":      dict(pairs=(0, 1, 2), rows=3, per_row=10, torn=0.0, skeletal=(), halo="double", jag=0.0, hem=0.42, opts=dict(flare=True)),
    "dissociate":  dict(pairs=(0,), rows=3, per_row=9, torn=0.45, skeletal=(), halo="broken", jag=0.35, hem=0.40, opts=dict(flare=True)),
    "reincarnate": dict(pairs=(0,), rows=3, per_row=9, torn=0.0, skeletal=(1,), halo="ember", jag=0.12, hem=0.40, opts=dict(hood=True, flare=True)),
    "sentinel":    dict(pairs=(0,), rows=3, per_row=8, torn=0.0, skeletal=(), halo="thin", jag=0.0, hem=0.30, opts=dict(helm=True, armor=True, pauldron=True, flare=False), scale=0.8),
}

def build_angel(M, name, variant, seed=5, statue=False, tex_variant=None, wing_fold=0.0):
    """Returns an MB for one angel.  `tex_variant` overrides the material palette (statues use 'marble')."""
    v = tex_variant or variant; cfg = VARIANTS[variant]
    rng = np.random.RandomState(seed)
    mb = M.MB(name)
    robe(M, mb, v, jag=cfg["jag"], hem=cfg["hem"], rng=rng)
    body(M, mb, v, rng, cfg["opts"])
    # wings: the arrays (side, root) per wing
    for pair in cfg["pairs"]:
        for side in (-1, 1):
            sk = (pair in cfg["skeletal"]) and side == 1
            if variant == "reincarnate" and pair == 0 and side == 1: sk = True               # one whole wing, one skeletal
            root = (side * 0.10, -0.13, 1.36 if pair != 1 else 1.22)
            wing(M, mb, v, side, root, rng, pair=pair, scale=cfg.get("scale", 1.0), rows=cfg["rows"], per_row=cfg["per_row"],
                 torn=cfg["torn"] * (1.0 if side == 1 else 0.6), skeletal=sk, fold=wing_fold)
    # halo (floating)
    if cfg["halo"] == "double":
        halo(M, mb, v, (0, -0.03, 2.0), 0.27, 0.032); halo(M, mb, v, (0, -0.03, 2.0), 0.19, 0.018)
        halo(M, mb, v, (0, -0.03, 2.0), 0.36, 0.016, seg=24, tilt=(12, 4))
    elif cfg["halo"] == "broken":
        halo(M, mb, v, (0, -0.03, 1.98), 0.26, 0.030, arc=235, start=40); halo(M, mb, v, (0.06, -0.03, 1.93), 0.26, 0.020, arc=70, start=290, tilt=(10, 0))
    elif cfg["halo"] == "ember":
        halo(M, mb, v, (0, -0.16, 1.80), 0.30, 0.034, seg=16, tilt=(0, 70))                   # ring behind the head, like a dead sun
    else:
        halo(M, mb, v, (0, -0.03, 1.98), 0.20, 0.024)
    return mb

def feet_to_zero(mb):
    z = min(float(np.min([p[2] for P, _, _ in mb.sub.values() for p in P])), 0.0)
    return z
