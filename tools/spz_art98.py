#!/usr/bin/env python3
"""Silent Pines '98 art kit: painted 256 px textures, smooth-shaded models and alpha-card foliage.

The look this aims for is a 1998 PC shooter (Unreal / Half-Life era), not voxel and not modern flat low-poly:
  * big painted textures with the lighting baked in (chiselled rock plates lit from above, dark crevices, moss),
    sampled smoothly (the GLBs opt in with `"oz_filter":"trilinear"`, see Mesh.cpp ReadGltfFlags),
  * Gouraud (smooth) normals on trunks, rocks and cliffs instead of one flat colour per face,
  * foliage made of crossed alpha-cut cards round an opaque core, vines and roots as hanging alpha strips.

Imported by gen_silentpines_zone.py: call init(M, SP) after spz_models.init, then make_textures() before any build.
"""
import math, os
import numpy as np
from PIL import Image, ImageDraw

M = SP = None
V = lambda x, y, z: np.array([x, y, z], dtype=float)

def init(m, sp):
    global M, SP
    M, SP = m, sp
    M.MATS.update({
        # name: (texture, colour, alphaMode, doubleSided)
        "r98rock": ("spz98_rock_256.png", (1, 1, 1, 1), "OPAQUE", False),
        "r98moss": ("spz98_rockmoss_256.png", (1, 1, 1, 1), "OPAQUE", False),
        "r98isle": ("spz98_islerock_256.png", (1, 1, 1, 1), "OPAQUE", False),
        "r98snow": ("spz98_snow_256.png", (1, 1, 1, 1), "OPAQUE", False),
        "b98bark": ("spz98_bark_256.png", (1, 1, 1, 1), "OPAQUE", False),
        "b98gbark": ("spz98_gbark_256.png", (1, 1, 1, 1), "OPAQUE", False),
        "l98oak": ("spz98_leaf_oak_256.png", (1, 1, 1, 1), "MASK", True),
        "l98grove": ("spz98_leaf_grove_256.png", (1, 1, 1, 1), "MASK", True),
        "l98core": ("spz98_leafcore_256.png", (1, 1, 1, 1), "OPAQUE", False),
        "l98gcore": ("spz98_gleafcore_256.png", (1, 1, 1, 1), "OPAQUE", False),
        "p98need": ("spz98_needles_256.png", (1, 1, 1, 1), "MASK", True),
        "v98vine": ("spz98_vine_256.png", (1, 1, 1, 1), "MASK", True),
        "v98root": ("spz98_roots_256.png", (1, 1, 1, 1), "MASK", True),
        "g98grass": ("spz98_grass_256.png", (1, 1, 1, 1), "OPAQUE", False),
        "w98fall": ("spz98_waterfall_256.png", (1, 1, 1, 1), "MASK", True),
        "c98fern": ("spz98_gfern_128.png", (1, 1, 1, 1), "MASK", True),
        "c98tuft": ("spz98_gtuft_128.png", (1, 1, 1, 1), "MASK", True),
        "c98curl": ("spz98_gcurl_128.png", (1, 1, 1, 1), "MASK", True),
        "c98bloom": ("spz98_gbloom_128.png", (1, 1, 1, 1), "MASK", True),
        "c98grass": ("spz98_mgrass_128.png", (1, 1, 1, 1), "MASK", True),
        "s98shade": ("spz98_shade_256.png", (1, 1, 1, 1), "MASK", False),
        "m98cap": ("spz98_mushcap_128.png", (1, 1, 1, 1), "OPAQUE", False),
        "i98pine": ("spz98_pineimp_256.png", (1, 1, 1, 1), "MASK", True),
        "b98gbarkglow": ("spz98_gbarkglow_256.png", (1, 1, 1, 1), "OPAQUE", False),
        "f98moss": ("spz98_mossfloor_256.png", (1, 1, 1, 1), "MASK", False),
        "i98oak": ("spz98_oakimp_256.png", (1, 1, 1, 1), "MASK", True),
        "i98gtree": ("spz98_gtreeimp_256.png", (1, 1, 1, 1), "MASK", True),
        "m98stem": ("spz98_mushstem_64.png", (1, 1, 1, 1), "OPAQUE", False),
    })
    if hasattr(M, "SMOOTH_PREFIX"):
        M.SMOOTH_PREFIX = tuple(set(M.SMOOTH_PREFIX) | {"spz_"})
    if hasattr(M, "SHARED_TEX_PREFIX"):
        M.SHARED_TEX_PREFIX = tuple(set(M.SHARED_TEX_PREFIX) | {"spz_"})
    if hasattr(M, "GLOW"):                       # bioluminescent undergrowth, vines, bark veins and tech runes (oz_glow)
        M.GLOW.update({"c98fern": 0.35, "c98curl": 0.45, "c98bloom": 0.55, "m98cap": 0.6, "v98vine": 0.16,
                       "b98gbarkglow": 0.35})

# =================================================================================================================
# TEXTURES
# =================================================================================================================
def _u8(rgb):
    return (np.clip(rgb, 0, 1) * 255 + 0.5).astype(np.uint8)

def _voronoi(n, cells, seed, aniso=1.0):
    """Tileable cellular noise: F1, F2 (in texture units), cell index, and the vector to the nearest feature point."""
    rng = np.random.RandomState(seed)
    pts = rng.rand(cells, 2)
    off = np.array([(dx, dy) for dx in (-1, 0, 1) for dy in (-1, 0, 1)], float)
    P = (pts[None, :, :] + off[:, None, :]).reshape(-1, 2).astype(np.float32)
    ids = np.tile(np.arange(cells), 9)
    X, Y = M.grid(n, n)
    q = np.stack([X.ravel(), Y.ravel()], 1).astype(np.float32)
    f1 = np.full(len(q), 9.0, np.float32); f2 = np.full(len(q), 9.0, np.float32)
    idx = np.zeros(len(q), int); vec = np.zeros((len(q), 2), np.float32)
    for s in range(0, len(q), 8192):
        d = q[s:s + 8192, None, :] - P[None, :, :]
        d[..., 1] *= aniso                                  # >1: plates stretched sideways (bedded rock)
        dd = np.sqrt((d ** 2).sum(-1))
        o = np.argsort(dd, 1)[:, :2]
        r = np.arange(len(o))
        f1[s:s + 8192] = dd[r, o[:, 0]]; f2[s:s + 8192] = dd[r, o[:, 1]]
        idx[s:s + 8192] = ids[o[:, 0]]; vec[s:s + 8192] = d[r, o[:, 0]]
    return (f1.reshape(n, n), f2.reshape(n, n), idx.reshape(n, n), vec.reshape(n, n, 2))

def tex_rock98(n=256, seed=901, pal=((58, 56, 54), (98, 94, 86), (140, 134, 120), (184, 178, 160)),
               moss=0.55, moss_col=(70, 104, 46), cells=26, strata=0.35, aniso=2.2):
    """Unreal-style rock: angular plates with a baked top-left light, dark cracks, grit and moss on the ledges."""
    X, Y = M.grid(n, n)
    f1, f2, cid, vec = _voronoi(n, cells, seed, aniso)
    rng = np.random.RandomState(seed + 5)
    tone = rng.uniform(-0.12, 0.12, cells)[cid]
    # Each plate is a shallow pyramid: light falls on the face turned up-left (image up = up on the wall).
    L = np.array([-0.45, -0.89])
    vn = vec / (np.linalg.norm(vec, axis=-1, keepdims=True) + 1e-6)
    bevel = -(vn[..., 0] * L[0] + vn[..., 1] * L[1]) * np.clip(f1 * cells ** 0.5 * 1.2, 0, 1)
    mott = M.fbm_at(X, Y, 3, 3, 3, seed + 6) - 0.5                      # large light/dark weathering
    band = 0.5 + 0.5 * np.sin(Y * 2 * math.pi * 9 + 2.0 * M.fbm_at(X, Y, 3, 3, 2, seed + 1))
    grit = M.fbm_at(X, Y, 32, 32, 3, seed + 2)
    t = 0.48 + tone + 0.16 * bevel + 0.35 * mott + strata * 0.18 * (band - 0.5) + 0.28 * (grit - 0.5)
    rgb = M.colorize(t, [(0, pal[0]), (0.38, pal[1]), (0.66, pal[2]), (1, pal[3])])
    edge = f2 - f1
    crack = 1 - M.smoothstep(0.003, 0.016, edge)
    rgb = rgb * (1 - 0.6 * crack[..., None])
    # light lip just below a crack (the plate edge catching the light)
    lip = (M.smoothstep(0.022, 0.03, edge) * (1 - M.smoothstep(0.03, 0.045, edge)) * (vn[..., 1] > 0.3))
    rgb = rgb + 0.08 * lip[..., None]
    if moss > 0:
        ledge = M.smoothstep(0.1, 0.7, -vn[..., 1]) * M.smoothstep(0.45, 0.75, M.fbm_at(X, Y, 6, 6, 3, seed + 3) + 0.25 * moss)
        mc = np.array(moss_col) / 255.0 * (0.75 + 0.5 * M.fbm_at(X, Y, 40, 40, 2, seed + 4))[..., None]
        rgb = rgb * (1 - ledge[..., None]) + mc * ledge[..., None]
    return _u8(rgb)

def tex_snow98(n=256, seed=907):
    X, Y = M.grid(n, n)
    f1, f2, cid, vec = _voronoi(n, 14, seed)
    vn = vec / (np.linalg.norm(vec, axis=-1, keepdims=True) + 1e-6)
    t = 0.62 + 0.18 * (-vn[..., 1]) * np.clip(f1 * 6, 0, 1) + 0.2 * (M.fbm_at(X, Y, 16, 16, 3, seed + 1) - 0.5)
    rgb = M.colorize(t, [(0, (150, 164, 192)), (0.5, (208, 218, 236)), (1, (250, 252, 255))])
    rock = M.smoothstep(0.72, 0.8, M.fbm_at(X, Y, 5, 5, 3, seed + 2))[..., None]
    return _u8(rgb * (1 - rock) + np.array([88, 86, 84]) / 255.0 * rock)

def tex_bark98(w=128, h=256, seed=911, pal=((34, 24, 18), (70, 50, 34), (112, 84, 58), (150, 122, 92)), moss=0.25):
    """Deep vertical furrows with lit ridges; the texture wraps round a trunk (u) and runs up it (v)."""
    X, Y = np.meshgrid(np.arange(w) / w, np.arange(h) / h)
    ridge = M.fbm_at(X, Y, 14, 3, 3, seed)
    fur = np.abs(np.sin((X + 0.08 * M.fbm_at(X, Y, 3, 2, 2, seed + 1)) * 2 * math.pi * 7))
    t = 0.55 * fur + 0.45 * ridge
    t = t + 0.15 * (M.fbm_at(X, Y, 24, 48, 2, seed + 2) - 0.5)
    rgb = M.colorize(t, [(0, pal[0]), (0.35, pal[1]), (0.7, pal[2]), (1, pal[3])])
    deep = (1 - M.smoothstep(0.08, 0.3, fur))[..., None]
    rgb = rgb * (1 - 0.6 * deep)
    if moss:
        m = M.smoothstep(0.6, 0.66, M.fbm_at(X, Y, 6, 10, 4, seed + 3) + 0.2 * moss)[..., None]
        m = m * (0.6 + 0.4 * M.fbm_at(X, Y, 40, 60, 2, seed + 4)[..., None])
        rgb = rgb * (1 - 0.7 * m) + np.array([64, 96, 42]) / 255.0 * 0.7 * m
    return _u8(rgb)

def _leaf_poly(cx, cy, L, W, a):
    ca, sa = math.cos(a), math.sin(a)
    pts = [(0, -L * 0.5), (W * 0.5, -L * 0.1), (W * 0.32, L * 0.3), (0, L * 0.5), (-W * 0.32, L * 0.3), (-W * 0.5, -L * 0.1)]
    return [(cx + x * ca - y * sa, cy + x * sa + y * ca) for x, y in pts]

def tex_leaves98(n=256, seed=921, pal=((22, 46, 22), (52, 96, 36), (104, 150, 58), (176, 210, 104)),
                 clumps=7, leaves=1500, core=False, tint=None):
    """Clusters of painted leaves, darker inside and underneath, lit from above.  RGBA with a cut-out edge, unless
    core=True: then the card is filled edge to edge (the opaque inner blob of a canopy)."""
    S = n * 2
    rng = np.random.RandomState(seed)
    img = Image.new("RGBA", (S, S), pal[0] + (0 if not core else 255,))
    d = ImageDraw.Draw(img)
    cs = [(rng.uniform(0.28, 0.72) * S, rng.uniform(0.25, 0.75) * S, rng.uniform(0.16, 0.26) * S) for _ in range(clumps)]
    if core:
        cs = [(rng.uniform(0, 1) * S, rng.uniform(0, 1) * S, rng.uniform(0.18, 0.3) * S) for _ in range(clumps * 3)]
    items = []
    for _ in range(leaves):
        cx, cy, r = cs[rng.randint(len(cs))]
        a = rng.uniform(0, 2 * math.pi); rr = r * math.sqrt(rng.uniform(0, 1))
        x, y = cx + math.cos(a) * rr, cy + math.sin(a) * rr
        if core:
            x %= S; y %= S
        depth = rr / r                                   # 0 = clump centre (behind), 1 = rim (in front, lit)
        lit = 1 - y / S                                  # higher in the card = more light
        items.append((depth, x, y, lit))
    items.sort()
    pals = [np.array(c, float) for c in pal]
    for depth, x, y, lit in items:
        k = np.clip(0.25 + 0.55 * depth + 0.35 * lit + rng.uniform(-0.18, 0.18), 0, 0.999) * (len(pals) - 1)
        i = int(k); f = k - i
        c = pals[i] * (1 - f) + pals[i + 1] * f
        if tint is not None and rng.rand() < 0.12: c = np.array(tint, float)
        L = rng.uniform(0.04, 0.065) * S
        poly = _leaf_poly(x, y, L, L * rng.uniform(0.45, 0.6), rng.uniform(0, 2 * math.pi))
        col = tuple(int(v) for v in c) + (255,)
        d.polygon(poly, fill=col)
        if core:
            for ox in (-S, 0, S):
                for oy in (-S, 0, S):
                    if ox or oy: d.polygon([(px + ox, py + oy) for px, py in poly], fill=col)
        # a lighter midrib stroke on the bigger, lit leaves
        if lit > 0.4 and depth > 0.5:
            d.line([poly[0], poly[3]], fill=tuple(int(min(255, v * 1.25)) for v in c) + (255,), width=1)
    img = img.resize((n, n), Image.LANCZOS)
    a = np.array(img)
    if not core:
        alpha = a[..., 3]
        a[..., :3] = np.where((alpha < 40)[..., None], np.array(pal[0], np.uint8), a[..., :3])   # no light fringe
        a[..., 3] = np.where(alpha > 110, 255, 0).astype(np.uint8)
    return a

def tex_needles98(n=256, seed=931, pal=((20, 44, 32), (40, 82, 50), (70, 120, 64), (124, 168, 92))):
    """Pine skirt: u wraps round the tier, v runs from the trunk (top, dark) to the ragged needle tips (bottom)."""
    S = n * 2
    rng = np.random.RandomState(seed)
    base = np.zeros((S, S, 3))
    X, Y = np.meshgrid(np.arange(S) / S, np.arange(S) / S)
    t = 0.25 + 0.55 * Y + 0.25 * (M.fbm_at(X, Y, 10, 6, 3, seed) - 0.5)
    base = M.colorize(t, [(0, pal[0]), (0.45, pal[1]), (0.8, pal[2]), (1, pal[3])])
    img = Image.fromarray(_u8(base)).convert("RGBA")
    d = ImageDraw.Draw(img)
    pals = [np.array(c, float) for c in pal]
    # alpha: solid down to a ragged hem of drooping needle clumps
    mask = Image.new("L", (S, S), 0); md = ImageDraw.Draw(mask)
    md.rectangle([0, 0, S, int(S * 0.62)], fill=255)
    for _ in range(220):
        x = rng.uniform(0, S); L = rng.uniform(0.18, 0.36) * S; w = rng.uniform(0.012, 0.03) * S
        y0 = S * 0.55; y1 = min(S - 2, y0 + L)
        for ox in (-S, 0, S):
            md.polygon([(x + ox - w, y0), (x + ox + w, y0), (x + ox + w * 0.25, y1), (x + ox - w * 0.25, y1)], fill=255)
    # needle strokes
    for _ in range(5200):
        x = rng.uniform(0, S); y = rng.uniform(0, S)
        L = rng.uniform(0.02, 0.05) * S; a = math.pi / 2 + rng.uniform(-0.5, 0.5)
        k = np.clip(0.2 + 0.75 * y / S + rng.uniform(-0.25, 0.25), 0, 0.999) * 3; i = int(k); f = k - i
        c = tuple(int(v) for v in pals[i] * (1 - f) + pals[i + 1] * f) + (255,)
        for ox in (-S, 0, S):
            d.line([(x + ox, y), (x + ox + math.cos(a) * L, y + math.sin(a) * L)], fill=c, width=2)
    img.putalpha(mask)
    img = img.resize((n, n), Image.LANCZOS)
    a = np.array(img)
    a[..., 3] = np.where(a[..., 3] > 110, 255, 0).astype(np.uint8)
    a[..., :3] = np.where((a[..., 3] == 0)[..., None], np.array(pal[0], np.uint8), a[..., :3])
    return a

def tex_strands98(w=128, h=256, seed=941, kind="vine"):
    """Hanging strands (u across, v down): glowing grove vines with small leaves and luminous beads, or brown roots."""
    S = 2
    rng = np.random.RandomState(seed)
    W, H = w * S, h * S
    bg = (16, 60, 58) if kind == "vine" else (50, 34, 22)
    img = Image.new("RGBA", (W, H), bg + (0,))
    d = ImageDraw.Draw(img)
    strands = 4 if kind == "vine" else 6
    for k in range(strands):
        x = (k + 0.5) / strands * W + rng.uniform(-6, 6) * S
        ph = rng.uniform(0, 6.28); amp = rng.uniform(2, 6) * S
        length = rng.uniform(0.8, 1.0) * H
        pts = [(x + amp * math.sin(ph + y / H * 9), y) for y in np.linspace(0, length, 40)]
        if kind == "vine":
            d.line(pts, fill=(30, 120, 110, 255), width=3 * S)
            d.line(pts, fill=(80, 210, 196, 255), width=1 * S)
            for j in range(10, 40, 3):
                px, py = pts[j]
                for sgn in (-1, 1):
                    poly = _leaf_poly(px + sgn * 5 * S, py, 9 * S, 5 * S, sgn * 1.0 + rng.uniform(-0.3, 0.3))
                    d.polygon(poly, fill=(40 + rng.randint(30), 150 + rng.randint(50), 130 + rng.randint(50), 255))
            for j in range(4, 40, 5):
                px, py = pts[j]; r = rng.uniform(1.5, 3.0) * S
                d.ellipse([px - r, py - r, px + r, py + r], fill=(190, 255, 246, 255))
            px, py = pts[-1]; r = 4 * S
            d.ellipse([px - r, py - r, px + r, py + r], fill=(220, 255, 250, 255))
        else:
            wid = rng.uniform(2, 4) * S
            for j in range(len(pts) - 1):
                f = 1 - j / len(pts)
                c = (70 + rng.randint(30), 48 + rng.randint(20), 30, 255)
                d.line([pts[j], pts[j + 1]], fill=c, width=max(1, int(wid * f + 1)))
            for _ in range(4):                                  # side rootlets
                j = rng.randint(5, 35); px, py = pts[j]; sgn = rng.choice([-1, 1])
                d.line([(px, py), (px + sgn * rng.uniform(6, 14) * S, py + rng.uniform(10, 30) * S)], fill=(84, 60, 38, 255), width=S)
    img = img.resize((w, h), Image.LANCZOS)
    a = np.array(img)
    alpha = a[..., 3]
    a[..., :3] = np.where((alpha < 40)[..., None], np.array(bg, np.uint8), a[..., :3])
    a[..., 3] = np.where(alpha > 100, 255, 0).astype(np.uint8)
    return a

def tex_grass98(n=256, seed=951):
    """Meadow matched to the mesh art: painted blade clumps in the pines' and oaks' greens (blue-green shadows,
    yellow-green tips), soft mottling that survives the 8-unit terrain repeat, sparse clover and dirt.  Tileable."""
    S = n * 2
    rng = np.random.RandomState(seed)
    X, Y = np.meshgrid(np.arange(S) / S, np.arange(S) / S)
    mott = M.fbm_at(X, Y, 3, 3, 3, seed) - 0.5
    t = 0.46 + 0.22 * mott + 0.16 * (M.fbm_at(X, Y, 12, 12, 2, seed + 1) - 0.5)
    rgb = M.colorize(t, [(0, (34, 64, 30)), (0.4, (56, 98, 40)), (0.7, (84, 130, 52)), (1, (120, 160, 72))])
    hue = (M.fbm_at(X, Y, 2, 2, 2, seed + 7) - 0.5)[..., None]               # a slow drift between blue- and yellow-green
    rgb = rgb + hue * np.array([0.10, 0.02, -0.08])
    img = Image.fromarray(_u8(rgb)); d = ImageDraw.Draw(img)
    def wrap(fn):
        for ox in (-S, 0, S):
            for oy in (-S, 0, S): fn(ox, oy)
    for _ in range(1400):                                                     # clumps: dark base, lit tips
        cx, cy = rng.uniform(0, S), rng.uniform(0, S)
        k = rng.randint(5, 11); lit = rng.uniform(0.3, 1.0)
        for j in range(k):
            x0 = cx + rng.uniform(-6, 6); L = rng.uniform(10, 22); a = -math.pi / 2 + rng.uniform(-0.7, 0.7)
            x1, y1 = x0 + math.cos(a) * L, cy + math.sin(a) * L
            base = (int(30 + 20 * lit), int(58 + 30 * lit), int(30 + 12 * lit))
            tip = (int(96 + 70 * lit), int(140 + 60 * lit), int(56 + 34 * lit))
            xm, ym = (x0 + x1) / 2, (cy + y1) / 2
            wrap(lambda ox, oy: (d.line([(x0 + ox, cy + oy), (xm + ox, ym + oy)], fill=base, width=3),
                                 d.line([(xm + ox, ym + oy), (x1 + ox, y1 + oy)], fill=tip, width=2)))
    for _ in range(40):                                                       # clover patches
        cx, cy = rng.uniform(0, S), rng.uniform(0, S)
        for j in range(rng.randint(4, 9)):
            x, y = cx + rng.uniform(-14, 14), cy + rng.uniform(-14, 14); r = rng.uniform(3, 5)
            c = (60 + rng.randint(30), 118 + rng.randint(30), 52)
            wrap(lambda ox, oy: d.ellipse([x + ox - r, y + oy - r, x + ox + r, y + oy + r], fill=c))
    for _ in range(70):                                                       # flowers and dirt specks
        x, y = rng.uniform(0, S), rng.uniform(0, S); kind = rng.rand(); r = rng.uniform(1.5, 3.5)
        c = (232, 236, 210) if kind < 0.25 else ((214, 196, 90) if kind < 0.35 else (92, 76, 54))
        wrap(lambda ox, oy: d.ellipse([x + ox - r, y + oy - r, x + ox + r, y + oy + r], fill=c))
    return np.array(img.resize((n, n), Image.LANCZOS))

def tex_water98(n=256, seed=991):
    """Crystal river surface (Unreal style): clear cyan with soft rolling ripples and bright crests.  Tileable."""
    X, Y = M.grid(n, n)
    f1, f2, cid, vec = _voronoi(n, 22, seed, 1.0)
    r = M.fbm_at(X, Y, 6, 6, 3, seed + 1)
    t = 0.5 + 0.35 * (r - 0.5) + 0.2 * np.clip(f1 * 5.0, 0, 1)
    rgb = M.colorize(t, [(0, (16, 120, 150)), (0.45, (40, 186, 206)), (0.8, (120, 232, 240)), (1, (210, 255, 255))])
    crest = 1 - M.smoothstep(0.0, 0.018, f2 - f1)
    rgb = rgb + crest[..., None] * np.array([0.16, 0.14, 0.1])
    return _u8(rgb)

def tex_caustic98(n=256, seed=992):
    """Bright caustic web on a transparent ground: the second, counter-scrolling water layer."""
    f1, f2, cid, vec = _voronoi(n, 30, seed, 1.0)
    e = 1 - M.smoothstep(0.002, 0.012, f2 - f1)
    rgb = np.dstack([0.75 + 0.25 * e, 0.95 + 0.05 * e, np.ones_like(e)])
    return np.dstack([_u8(rgb), (np.clip(e * 1.3, 0, 1) * 200).astype(np.uint8)])

def tex_pebbles98(n=256, seed=993):
    """River bed: rounded pebbles in cool greys and ochres, shaded from above, seen through the water."""
    X, Y = M.grid(n, n)
    f1, f2, cid, vec = _voronoi(n, 70, seed, 1.0)
    rng = np.random.RandomState(seed)
    pal = np.array([(120, 128, 126), (150, 146, 128), (96, 110, 116), (170, 160, 140), (110, 98, 84)]) / 255.0
    base = pal[rng.randint(0, len(pal), 70)][cid]
    vn = vec / (np.linalg.norm(vec, axis=-1, keepdims=True) + 1e-6)
    r = np.clip(f1 / (0.5 * (f1 + f2) + 1e-6), 0, 1)                         # 0 centre .. 1 rim of the pebble
    dome = np.sqrt(1 - r ** 2)
    shade = 0.55 + 0.35 * dome + 0.3 * (-vn[..., 1]) * r * dome
    gap = M.smoothstep(0.0, 0.012, f2 - f1)
    rgb = base * shade[..., None] * (0.35 + 0.65 * gap)[..., None]
    rgb = rgb * (0.9 + 0.2 * M.fbm_at(X, Y, 30, 30, 2, seed + 1))[..., None]
    return _u8(rgb)

def tex_waterfall98(w=128, h=256, seed=961):
    X, Y = np.meshgrid(np.arange(w) / w, np.arange(h) / h)
    s = M.fbm_at(X, Y, 18, 2, 3, seed)
    t = 0.35 + 0.65 * s
    rgb = M.colorize(t, [(0, (60, 150, 176)), (0.5, (120, 214, 230)), (0.85, (200, 246, 250)), (1, (250, 255, 255))])
    edge = np.minimum(X, 1 - X)
    alpha = ((edge + 0.06 * (s - 0.5)) > 0.06).astype(np.uint8) * 255
    return np.dstack([_u8(rgb), alpha])

def tex_plant98(kind, n=128, seed=971, pal=((10, 60, 60), (30, 150, 140), (110, 236, 220)), glow=(210, 255, 248)):
    """Ground-plant card, drawn from the bottom centre upwards: fern fronds, grass blades, fiddleheads or flower stalks."""
    S = n * 2; rng = np.random.RandomState(seed)
    img = Image.new("RGBA", (S, S), pal[0] + (0,)); d = ImageDraw.Draw(img)
    pals = [np.array(c, float) for c in pal]
    def col(t):
        k = np.clip(t, 0, 0.999) * (len(pals) - 1); i = int(k); f = k - i
        return tuple(int(v) for v in pals[i] * (1 - f) + pals[i + 1] * f) + (255,)
    bx, by = S / 2, S - 2
    if kind == "fern":
        for k in range(7):
            a = -math.pi / 2 + (k - 3) * 0.32 + rng.uniform(-0.1, 0.1); L = S * rng.uniform(0.75, 0.95)
            bend = 0.9 * (k - 3) / 3
            pts = []
            for t in np.linspace(0, 1, 24):
                aa = a + bend * t * t
                pts.append((bx + math.cos(aa) * L * t * 0.55 + (k - 3) * 2, by + math.sin(aa) * L * t))
            for j in range(2, 23):
                px, py = pts[j]; t = j / 23; ll = S * 0.11 * (1 - t) + 4
                for sgn in (-1, 1):
                    d.polygon(_leaf_poly(px + sgn * ll * 0.45, py - ll * 0.15, ll, ll * 0.42, sgn * 1.25), fill=col(0.3 + 0.6 * t))
            d.line(pts, fill=col(0.15), width=3)
    elif kind == "grass":
        for k in range(26):
            x0 = bx + rng.uniform(-S * 0.12, S * 0.12); L = S * rng.uniform(0.5, 0.95); a = -math.pi / 2 + rng.uniform(-0.55, 0.55)
            w = rng.uniform(4, 8); tip = (x0 + math.cos(a) * L, by + math.sin(a) * L)
            mid = (x0 + math.cos(a) * L * 0.5 + rng.uniform(-8, 8), by + math.sin(a) * L * 0.5)
            d.polygon([(x0 - w, by), (mid[0] - w * 0.6, mid[1]), tip, (mid[0] + w * 0.6, mid[1]), (x0 + w, by)], fill=col(rng.uniform(0.2, 0.9)))
            if glow is not None and rng.rand() < 0.5:
                d.ellipse([tip[0] - 4, tip[1] - 4, tip[0] + 4, tip[1] + 4], fill=glow + (255,))
    elif kind == "curl":
        for k in range(4):
            x0 = bx + (k - 1.5) * S * 0.18; h = S * rng.uniform(0.45, 0.75); w = rng.uniform(6, 9)
            d.line([(x0, by), (x0 + rng.uniform(-6, 6), by - h)], fill=col(0.35), width=int(w))
            cx, cy, R = x0 + S * 0.07, by - h, S * 0.07
            pts = [(cx - R * (1 - t * 0.85) * math.cos(t * 9), cy - R * (1 - t * 0.85) * math.sin(t * 9)) for t in np.linspace(0, 1, 30)]
            d.line(pts, fill=col(0.7), width=int(w))
            ex, ey = pts[-1]; d.ellipse([ex - 6, ey - 6, ex + 6, ey + 6], fill=glow + (255,))
    elif kind == "bloom":
        for k in range(7):
            x0 = bx + rng.uniform(-S * 0.2, S * 0.2); h = S * rng.uniform(0.4, 0.85); xt = x0 + rng.uniform(-S * 0.08, S * 0.08)
            d.line([(x0, by), (xt, by - h)], fill=(40, 90, 50, 255), width=4)
            for j in range(5):
                r = rng.uniform(7, 12); px, py = xt + rng.uniform(-10, 10), by - h + rng.uniform(-6, 22)
                d.ellipse([px - r, py - r, px + r, py + r], fill=col(rng.uniform(0.4, 1.0)))
    img = img.resize((n, n), Image.LANCZOS); a = np.array(img)
    alpha = a[..., 3]
    a[..., :3] = np.where((alpha < 40)[..., None], np.array(pal[0], np.uint8), a[..., :3])
    a[..., 3] = np.where(alpha > 100, 255, 0).astype(np.uint8)
    return a

def tex_mushcap98(n=128, seed=984):
    X, Y = M.grid(n, n); r = np.hypot(X - 0.5, Y - 0.5) * 2
    t = 0.55 + 0.35 * (1 - r) + 0.2 * (M.fbm_at(X, Y, 8, 8, 3, seed) - 0.5)
    rgb = M.colorize(t, [(0, (14, 70, 74)), (0.5, (40, 150, 150)), (0.85, (110, 226, 214)), (1, (190, 255, 246))])
    spots = M.smoothstep(0.7, 0.74, M.fbm_at(X, Y, 10, 10, 2, seed + 1))[..., None]
    return _u8(rgb * (1 - spots) + np.array([230, 255, 250]) / 255.0 * spots)

def tex_shade98(n=256, seed=981):
    """Shadow pool under a canopy: darker, bluish grass with dappled light spots and a ragged leafy rim."""
    g = tex_grass98(n, seed).astype(float) / 255.0
    X, Y = M.grid(n, n)
    r = np.hypot(X - 0.5, Y - 0.5) * 2
    rim = 0.86 + 0.12 * (M.fbm_at(X, Y, 10, 10, 3, seed + 1) - 0.5) * 2
    dap = M.smoothstep(0.7, 0.74, M.fbm_at(X, Y, 14, 14, 2, seed + 2))
    dark = g * np.array([0.5, 0.58, 0.66]) * (1 + 0.5 * dap)[..., None] * (0.8 + 0.3 * r)[..., None]
    alpha = ((r < rim) & ~((r > rim - 0.12) & (M.fbm_at(X, Y, 30, 30, 1, seed + 3) > 0.62))).astype(np.uint8) * 255
    return np.dstack([_u8(dark), alpha])

TEXTURES = {
    "spz98_gfern_128.png": lambda: tex_plant98("fern"),
    "spz98_gtuft_128.png": lambda: tex_plant98("grass", seed=972, pal=((14, 64, 60), (40, 170, 150), (140, 246, 226))),
    "spz98_gcurl_128.png": lambda: tex_plant98("curl", seed=973, pal=((16, 70, 60), (50, 170, 150), (140, 240, 220))),
    "spz98_gbloom_128.png": lambda: tex_plant98("bloom", seed=974, pal=((70, 30, 120), (150, 80, 220), (236, 190, 255))),
    "spz98_mgrass_128.png": lambda: tex_plant98("grass", seed=975, pal=((40, 80, 26), (90, 150, 50), (160, 206, 90)), glow=None),
    "spz98_shade_256.png": tex_shade98,
    "spz98_mushcap_128.png": lambda: tex_mushcap98(),
    "spz98_mushstem_64.png": lambda: _u8(M.colorize(M.fbm(64, 64, 2, 12, 3, 985), [(0, (150, 170, 160)), (1, (226, 236, 222))])),
    "spz98_rock_256.png": lambda: tex_rock98(moss=0.35),
    "spz98_rockmoss_256.png": lambda: tex_rock98(seed=902, moss=0.95, pal=((52, 54, 50), (88, 90, 80), (128, 128, 112), (168, 166, 146))),
    "spz98_islerock_256.png": lambda: tex_rock98(seed=903, moss=0.5, cells=18, strata=0.8,
                                                pal=((50, 40, 34), (92, 76, 60), (132, 114, 90), (172, 154, 124))),
    "spz98_snow_256.png": tex_snow98,
    "spz98_bark_256.png": lambda: tex_bark98(),
    "spz98_gbark_256.png": lambda: tex_bark98(seed=912, pal=((30, 26, 22), (64, 56, 46), (104, 94, 76), (146, 136, 112)), moss=0.6),
    "spz98_leaf_oak_256.png": lambda: tex_leaves98(pal=((16, 36, 16), (40, 80, 28), (78, 128, 42), (140, 186, 74))),
    "spz98_leaf_grove_256.png": lambda: tex_leaves98(seed=922, pal=((8, 32, 26), (22, 74, 50), (52, 130, 74), (112, 196, 120)),
                                                      tint=(90, 226, 210)),
    "spz98_leafcore_256.png": lambda: tex_leaves98(seed=923, core=True, leaves=1800,
                                                   pal=((10, 24, 10), (24, 52, 18), (46, 86, 30), (84, 124, 50))),
    "spz98_gleafcore_256.png": lambda: tex_leaves98(seed=924, core=True, leaves=1800,
                                                    pal=((6, 22, 18), (16, 52, 38), (34, 92, 58), (70, 140, 94))),
    "spz98_needles_256.png": tex_needles98,
    "spz98_vine_256.png": lambda: tex_strands98(kind="vine"),
    "spz98_roots_256.png": lambda: tex_strands98(seed=942, kind="root"),
    "spz98_grass_256.png": tex_grass98,
    "spz98_waterfall_256.png": tex_waterfall98,
    "spz98_water_256.png": tex_water98, "spz98_caustic_256.png": tex_caustic98, "spz98_pebbles_256.png": tex_pebbles98,
}

# The lit shader (LitFog.fs) applies pow(1/2.2) to the shaded colour although the textures are already sRGB, which
# lifts every dark value (0.2 -> 0.48) and flattens the image.  The '98 kit stores its colours pre-compensated, so
# crevices, shadow pools and canopy undersides stay dark; the meadow gets a gentler curve to keep the plain bright.
GAMMA = {"spz98_mushcap_128.png": 1.3, "spz98_grass_256.png": 1.6, "spz98_water_256.png": 1.7,
         "spz98_caustic_256.png": 1.2, "spz98_mgrass_128.png": 1.5, "spz98_snow_256.png": 1.4,
         "spz98_waterfall_256.png": 1.4, "spz98_gtuft_128.png": 1.5, "spz98_gcurl_128.png": 1.5,
         "spz98_gbloom_128.png": 1.6, "spz98_gfern_128.png": 1.6}
GAMMA_DEFAULT = 1.9

def bleed(a, passes=24):
    """Push the colours of opaque texels out into the transparent ones (alpha untouched).  Bilinear filtering and
    mipmaps blend neighbouring texels; with a dark colour stored under alpha 0, every leaf, needle and vine edge got
    a dark rim - the "cartoon outline" look.  Now the hidden texels carry the leaf's own colour."""
    if a.ndim != 3 or a.shape[2] != 4: return a
    rgb = a[..., :3].astype(np.float32); known = a[..., 3] > 0
    if known.all() or not known.any(): return a
    filled = known.copy()
    for _ in range(passes):
        if filled.all(): break
        acc = np.zeros_like(rgb); cnt = np.zeros(filled.shape, np.float32)
        for dy, dx in ((1, 0), (-1, 0), (0, 1), (0, -1), (1, 1), (1, -1), (-1, 1), (-1, -1)):
            m = np.roll(np.roll(filled, dy, 0), dx, 1)
            acc += np.roll(np.roll(rgb, dy, 0), dx, 1) * m[..., None]; cnt += m
        grow = (~filled) & (cnt > 0)
        rgb[grow] = acc[grow] / cnt[grow][:, None]
        filled |= grow
    if not filled.all():
        rgb[~filled] = rgb[filled].mean(0)
    out = a.copy(); out[..., :3] = np.clip(rgb, 0, 255).astype(np.uint8)
    return out

def _precomp(a, g):
    a = bleed(a)
    a = a.copy()
    rgb = a[..., :3].astype(float) / 255.0
    a[..., :3] = (np.power(rgb, g) * 255 + 0.5).astype(np.uint8)
    return a

def make_textures():
    for fn, f in TEXTURES.items():
        M.save_png(os.path.join(SP.TEXDIR, fn), _precomp(f(), GAMMA.get(fn, GAMMA_DEFAULT)))

# =================================================================================================================
# GEOMETRY HELPERS
# =================================================================================================================
def smooth_normals(mb, mats=None, crease=65.0):
    """Gouraud shading: average the normals of coincident vertices whose faces meet at less than `crease` degrees."""
    cc = math.cos(math.radians(crease))
    for mat, (P, N, U) in mb.sub.items():
        if mats is not None and mat not in mats or not P: continue
        Pa = np.array(P); Na = np.array(N)
        keys = np.round(Pa, 3)
        _, inv = np.unique(keys, axis=0, return_inverse=True)
        inv = inv.ravel()
        order = np.argsort(inv, kind="stable")
        out = Na.copy()
        bounds = np.flatnonzero(np.diff(inv[order])) + 1
        for grp in np.split(order, bounds):
            if len(grp) < 2: continue
            G = Na[grp]
            dots = G @ G.T
            acc = (dots > cc).astype(float) @ G
            out[grp] = acc / (np.linalg.norm(acc, axis=1, keepdims=True) + 1e-9)
        mb.sub[mat] = (P, [n for n in out], U)
    return mb

def project_uv(mb, mats, scale=0.125, origin=(0.0, 0.0, 0.0)):
    """Replace a material's UVs with a box projection (world units * scale), so one painted rock texture wraps a
    whole boulder or cliff at a constant density instead of being squeezed into every triangle."""
    o = np.array(origin, float)
    for mat in mats:
        if mat not in mb.sub: continue
        P, N, U = mb.sub[mat]
        U2 = []
        for k in range(0, len(P), 3):
            a, b, c = P[k] - o, P[k + 1] - o, P[k + 2] - o
            n = np.cross(b - a, c - a); ax = int(np.argmax(np.abs(n)))
            for p in (a, b, c):
                if ax == 2: U2.append((p[0] * scale, p[1] * scale))
                elif ax == 0: U2.append((p[1] * scale, -p[2] * scale))
                else: U2.append((p[0] * scale, -p[2] * scale))
        mb.sub[mat] = (P, N, U2)
    return mb

def flip_z(mb):
    """Mirror through z=0, keeping triangles facing outwards."""
    out = M.MB(mb.name); m = np.array([1.0, 1.0, -1.0])
    for mat, (P, N, U) in mb.sub.items():
        P2, N2, U2 = out._s(mat)
        for k in range(0, len(P), 3):
            for j in (0, 2, 1):
                P2.append(P[k + j] * m); N2.append(N[k + j] * m); U2.append(U[k + j])
    return out

def upgrade(mb, remap, uvs=0.08, crease=55.0):
    """Re-skin a kit model with the '98 materials: swap materials, smooth the shading, box-project the rock UVs."""
    out = M.MB(mb.name)
    for mat, (P, N, U) in mb.sub.items():
        P2, N2, U2 = out._s(remap.get(mat, mat)); P2 += P; N2 += N; U2 += U
    smooth_normals(out, [m for m in out.sub if m.startswith("r98")], crease)
    project_uv(out, [m for m in out.sub if m.startswith("r98")], uvs)
    return out

def _quad_n(mb, mat, a, b, c, d, n, u0=(0, 0), u1=(1, 1)):
    P, N, U = mb._s(mat)
    for p, uv in ((a, u0), (b, (u1[0], u0[1])), (c, u1), (a, u0), (c, u1), (d, (u0[0], u1[1]))):
        P.append(np.array(p, float)); N.append(np.array(n, float)); U.append(uv)

def card_clump(mb, mat, c, r, rng, centre=None, cards=3, flat=True):
    """Crossed alpha cards (the 1998 tree crown): `cards` vertical planes through c plus a tilted roof card.
    Normals point away from the tree centre and up, so the clump shades as one soft ball."""
    c = np.array(c, float)
    ctr = np.array(centre if centre is not None else c - V(0, 0, r), float)
    nrm = c - ctr; nrm[2] = abs(nrm[2]) + r * 0.6
    nrm = nrm / (np.linalg.norm(nrm) + 1e-9)
    a0 = rng.uniform(0, math.pi)
    hw, hh = r, r * 0.85
    for k in range(cards + (1 if flat else 0)):
        a = a0 + math.pi * k / (cards + (1 if flat else 0))
        dx = V(math.cos(a) * hw, math.sin(a) * hw, 0)
        # each card leans back by up to 35 deg: the crown reads as a ball of leaves, never as a flat plate
        tilt = rng.uniform(-0.6, 0.6)
        up = V(-math.sin(a) * math.sin(tilt) * hh, math.cos(a) * math.sin(tilt) * hh, math.cos(tilt) * hh)
        _quad_n(mb, mat, c - dx - up, c + dx - up, c + dx + up, c - dx + up, nrm, (0, 1), (1, 0))

def blob(mb, mat, c, r, squash, seed, uvs=0.25, sub=2):
    """Smooth, lumpy ellipsoid (canopy core, boulder)."""
    tmp = M.MB("tmp"); M.rock(tmp, mat, V(0, 0, 0), r, squash, seed, sub, False)
    smooth_normals(tmp, crease=90)
    project_uv(tmp, [mat], uvs)
    mb.merge(tmp, offset=tuple(c))

def trunk(mb, mat, pts, radii, sides=8, vrep=0.18, twist=0.0):
    """A bent trunk/branch through `pts`: a continuous tube (shared rings, so it shades round), bark UV wrapping
    twice round and running up at a constant density."""
    pts = [np.array(p, float) for p in pts]
    rings = []
    vacc = [0.0]
    for i in range(1, len(pts)): vacc.append(vacc[-1] + np.linalg.norm(pts[i] - pts[i - 1]))
    for i, p in enumerate(pts):
        ax = (pts[min(i + 1, len(pts) - 1)] - pts[max(i - 1, 0)])
        u, w = M.frame(ax)
        ring = []
        for k in range(sides + 1):
            a = 2 * math.pi * k / sides + twist * i
            d = u * math.cos(a) + w * math.sin(a)
            ring.append((p + d * radii[i], d))
        rings.append(ring)
    P, N, U = mb._s(mat)
    for i in range(len(pts) - 1):
        for k in range(sides):
            (a, na), (b, nb) = rings[i][k], rings[i][k + 1]
            (c, nc), (d, nd) = rings[i + 1][k + 1], rings[i + 1][k]
            ua, ub = 2.0 * k / sides, 2.0 * (k + 1) / sides
            va, vb = vacc[i] * vrep, vacc[i + 1] * vrep
            for p, n, uv in ((a, na, (ua, va)), (b, nb, (ub, va)), (c, nc, (ub, vb)),
                             (a, na, (ua, va)), (c, nc, (ub, vb)), (d, nd, (ua, vb))):
                P.append(p); N.append(n); U.append(uv)

def strands(mb, mat, top, length, w, rng, segs=3, sway=0.35):
    """Hanging alpha strip pair (vine or roots): two crossed ribbons, texture v running downwards."""
    top = np.array(top, float)
    pts = [top]
    for i in range(segs):
        pts.append(pts[-1] + V(rng.uniform(-sway, sway), rng.uniform(-sway, sway), -length / segs))
    a = rng.uniform(0, math.pi)
    for ax in (V(math.cos(a), math.sin(a), 0) * w, V(-math.sin(a), math.cos(a), 0) * w):
        nrm = np.cross(ax, V(0, 0, 1)); nrm /= np.linalg.norm(nrm) + 1e-9
        for i in range(segs):
            p0, p1 = pts[i], pts[i + 1]
            _quad_n(mb, mat, p1 - ax, p1 + ax, p0 + ax, p0 - ax, nrm, (0, (i + 1) / segs), (1, i / segs))

# =================================================================================================================
# MODELS
# =================================================================================================================
def build_pine98(name, h, rmax, tiers, seed):
    """Fir in the '98 style: a round bark trunk and stacked needle skirts with a ragged, drooping hem."""
    rng = np.random.RandomState(seed); mb = M.MB(name)
    trunk(mb, "b98bark", [V(0, 0, -0.4), V(0, 0, h * 0.5), V(0, 0, h * 0.92)],
          [rmax * 0.1, rmax * 0.065, rmax * 0.03], sides=6, vrep=0.25)
    sides = 9
    for i in range(tiers):
        f = i / max(1, tiers - 1)
        z0 = h * (0.14 + 0.66 * f); z1 = z0 + h * (0.36 - 0.12 * f)
        r0 = rmax * (1.0 - 0.78 * f) * rng.uniform(0.92, 1.06)
        rot = rng.uniform(0, 2 * math.pi)
        top = V(0, 0, z1); P, N, U = mb._s("p98need")
        ring = []
        for k in range(sides + 1):
            a = rot + 2 * math.pi * k / sides
            rr = r0 * (1 + 0.1 * math.sin(a * 3 + seed))
            ring.append(V(math.cos(a) * rr, math.sin(a) * rr, z0 - rng.uniform(0, 0.12) * h * 0.1))
        for k in range(sides):
            a, b = ring[k], ring[k + 1]
            for p, uv in ((top, (k / sides * 3, 0.0)), (a, (k / sides * 3, 1.0)), (b, ((k + 1) / sides * 3, 1.0))):
                n = p - V(0, 0, z0 - r0 * 0.6); n /= np.linalg.norm(n)
                P.append(np.array(p, float)); N.append(n); U.append(uv)
        # flip winding so the skirt faces outwards/up (the card is double-sided anyway)
        L = len(P)
        for j in range(L - sides * 3, L, 3):
            P[j + 1], P[j + 2] = P[j + 2], P[j + 1]; N[j + 1], N[j + 2] = N[j + 2], N[j + 1]; U[j + 1], U[j + 2] = U[j + 2], U[j + 1]
    return mb

def build_oak98(name, seed, s=1.0, leaf="l98oak", core="l98core", bark="b98bark"):
    """Broadleaf: a bent trunk forking into three limbs, each crowned by an opaque core and alpha leaf clumps."""
    mb = M.MB(name); rng = np.random.RandomState(seed)
    trunk(mb, bark, [V(0, 0, -0.4), V(0.15 * s, 0, 2.5 * s), V(-0.1 * s, 0.1 * s, 5.0 * s)],
          [0.7 * s, 0.5 * s, 0.42 * s], sides=8)
    crowns = []
    for k in range(3):
        a = 2 * math.pi * k / 3 + rng.uniform(-0.4, 0.4)
        end = V(math.cos(a) * 2.6 * s, math.sin(a) * 2.6 * s, rng.uniform(7.2, 8.2) * s)
        mid = V(math.cos(a) * 1.0 * s, math.sin(a) * 1.0 * s, 6.0 * s)
        trunk(mb, bark, [V(0, 0, 4.6 * s), mid, end], [0.36 * s, 0.26 * s, 0.14 * s], sides=6)
        crowns.append(end)
    crowns.append(V(0, 0, 9.4 * s))
    ctr = V(0, 0, 7.0 * s)
    for k, c in enumerate(crowns):
        r = rng.uniform(2.4, 3.0) * s
        blob(mb, core, c, r * 0.62, 0.75, seed * 10 + k, uvs=0.18 / s)
        card_clump(mb, leaf, c + V(0, 0, 0.3 * s), r * 1.15, rng, centre=ctr)
        for j in range(2):
            a = rng.uniform(0, 2 * math.pi)
            card_clump(mb, leaf, c + V(math.cos(a) * r * 0.7, math.sin(a) * r * 0.7, rng.uniform(-0.6, 0.6) * s),
                       r * 0.75, rng, centre=ctr, cards=2, flat=False)
    return mb

def build_ancient98(name, seed, s=1.0, vines=3, lean_to=None, bark="b98gbark", vine_len=(5, 13)):
    """Pandora Grove's great tree: flared, twisting trunk with deep bark, broad crowns of teal-green cards and
    long glowing vines.  lean_to=(dx, dy) leans the trunk that far over its height (gateway trees bow over a path)."""
    mb = M.MB(name); rng = np.random.RandomState(seed)
    lean = (V(lean_to[0], lean_to[1], 0) if lean_to is not None else V(rng.uniform(-0.6, 0.6), rng.uniform(-0.6, 0.6), 0)) * s
    # the lean grows with height (a bow, not a straight pole): upright foot, bending crown
    spine = [V(0, 0, -0.8), lean * 0.06 + V(0, 0, 5 * s), lean * 0.3 + V(0, 0, 11 * s), lean * 0.75 + V(0, 0, 17 * s),
             lean * 1.15 + V(0, 0, 21 * s)]
    trunk(mb, bark, spine, [2.9 * s, 2.2 * s, 1.9 * s, 1.6 * s, 1.1 * s], sides=12, vrep=0.12, twist=0.12)
    for k in range(7):                                                      # buttress roots
        a = 2 * math.pi * k / 7 + rng.uniform(-0.2, 0.2); d = V(math.cos(a), math.sin(a), 0)
        trunk(mb, bark, [d * 1.2 * s + V(0, 0, 4.0 * s), d * 3.4 * s + V(0, 0, 1.2 * s), d * 6.2 * s + V(0, 0, -0.6)],
              [1.2 * s, 0.75 * s, 0.3 * s], sides=7, vrep=0.15)
    crowns = []
    for k in range(6):
        a = 2 * math.pi * k / 6 + rng.uniform(-0.3, 0.3); h = rng.uniform(14, 19) * s; L = rng.uniform(7, 10) * s
        d = V(math.cos(a), math.sin(a), 0)
        base = lean * (h / (17 * s)) + V(0, 0, h)
        end = base + d * L + V(0, 0, rng.uniform(4, 7) * s)
        trunk(mb, bark, [base, base + d * L * 0.5 + V(0, 0, 1.2 * s), end], [1.0 * s, 0.7 * s, 0.35 * s], sides=7, vrep=0.15)
        crowns.append((end, rng.uniform(5.0, 6.5) * s))
    for k in range(3):
        crowns.append((lean * 1.3 + V(rng.uniform(-2.5, 2.5) * s, rng.uniform(-2.5, 2.5) * s, rng.uniform(24, 27) * s),
                       rng.uniform(6.0, 7.0) * s))
    ctr = lean + V(0, 0, 18 * s)
    for k, (c, r) in enumerate(crowns):
        blob(mb, "l98gcore", c, r * 0.6, 0.55, seed * 10 + k, uvs=0.12 / s)
        card_clump(mb, "l98grove", c + V(0, 0, 0.6 * s), r * 1.2, rng, centre=ctr)
        for j in range(3):
            a = rng.uniform(0, 2 * math.pi)
            card_clump(mb, "l98grove", c + V(math.cos(a) * r * 0.75, math.sin(a) * r * 0.75, rng.uniform(-1, 1) * s),
                       r * 0.7, rng, centre=ctr, cards=2, flat=False)
        for j in range(vines):
            a = rng.uniform(0, 2 * math.pi); rr = rng.uniform(0.3, 0.9) * r
            strands(mb, "v98vine", c + V(math.cos(a) * rr, math.sin(a) * rr, -r * 0.25), rng.uniform(*vine_len) * s, 0.9 * s, rng)
    return mb

def build_island98(name, seed, r):
    """Floating rock: painted earth-and-stone body, grass top, a small tree and hanging roots/vines."""
    rng = np.random.RandomState(seed)
    body = M.MB("tmp"); M.rock(body, "r98isle", V(0, 0, 0), r, 1.3, seed, 2, True)
    body = flip_z(body)
    smooth_normals(body, crease=80); project_uv(body, ["r98isle"], 0.09)
    mb = M.MB(name); mb.merge(body, offset=(0, 0, -0.455 * r))
    n = 12
    for k in range(n):                                                          # grass cap
        a0, a1 = 2 * math.pi * k / n, 2 * math.pi * (k + 1) / n
        p0, p1 = V(math.cos(a0) * r * 0.9, math.sin(a0) * r * 0.9, 0.1), V(math.cos(a1) * r * 0.9, math.sin(a1) * r * 0.9, 0.1)
        P, N, U = mb._s("g98grass")
        for p in (V(0, 0, 0.1), p0, p1):
            P.append(p); N.append(V(0, 0, 1)); U.append((p[0] / 8.0, p[1] / 8.0))
    mb.merge(build_oak98("tmp", seed + 7, s=min(0.55, r / 7.0), leaf="l98grove", core="l98gcore"),
             offset=(rng.uniform(-0.3, 0.3) * r, rng.uniform(-0.3, 0.3) * r, 0.0))
    for k in range(8):                                                          # greenery spilling over the rim
        a = 2 * math.pi * k / 8 + rng.uniform(-0.2, 0.2)
        card_clump(mb, "l98grove", V(math.cos(a) * r * 0.85, math.sin(a) * r * 0.85, 0.2), r * 0.32, rng,
                   centre=V(0, 0, -r * 0.3), cards=2, flat=False)
    for k in range(9):
        a = rng.uniform(0, 2 * math.pi); rr = rng.uniform(0.15, 0.7) * r
        strands(mb, "v98root" if k % 3 else "v98vine", V(math.cos(a) * rr, math.sin(a) * rr, -0.55 * r * (1 - rr / r * 0.6)),
                rng.uniform(2.5, 7.0), 0.7, rng, segs=2)
    return mb

def build_boulder98(name, seed, r=2.6, mat="r98moss"):
    """Rock outcrop: three smooth, painted stones."""
    mb = M.MB(name); rng = np.random.RandomState(seed)
    for k, (dx, dy, dz, rr, sq) in enumerate(((0, 0, 0.5, 1.0, 0.75), (0.85, 0.3, 0.2, 0.6, 0.8), (-0.6, -0.5, 0.0, 0.5, 0.9))):
        tmp = M.MB("tmp"); M.rock(tmp, mat, V(dx * r, dy * r, dz * r * 0.4), rr * r, sq, seed + k, 1, True)
        mb.merge(tmp)
    smooth_normals(mb, crease=75); project_uv(mb, [mat], 0.16)
    return mb

def build_plant98(name, mat, w=1.6, h=1.5, cards=3, seed=1):
    """Ground plant: `cards` crossed vertical alpha cards standing on the ground, lit as if facing up."""
    mb = M.MB(name); rng = np.random.RandomState(seed); a0 = rng.uniform(0, math.pi)
    for k in range(cards):
        a = a0 + math.pi * k / cards
        dx = V(math.cos(a), math.sin(a), 0) * w / 2
        n = V(-math.sin(a) * 0.35, math.cos(a) * 0.35, 0.94)
        _quad_n(mb, mat, -dx + V(0, 0, -0.08), dx + V(0, 0, -0.08), dx + V(0, 0, h), -dx + V(0, 0, h), n, (0, 1), (1, 0))
    return mb

def build_mush98(name, seed=61, n=5):
    """Glowing toadstools: pale stems and domed, spotted teal caps (smooth shaded)."""
    mb = M.MB(name); rng = np.random.RandomState(seed)
    for k in range(n):
        a = rng.uniform(0, 2 * math.pi); d = rng.uniform(0, 0.55) if k else 0.0
        x, y = math.cos(a) * d, math.sin(a) * d; h = rng.uniform(0.35, 0.8) * (1.0 if k else 1.3); r = h * rng.uniform(0.55, 0.8)
        trunk(mb, "m98stem", [V(x, y, -0.05), V(x + rng.uniform(-0.05, 0.05), y, h)], [r * 0.28, r * 0.2], sides=7, vrep=1.0)
        P, N, U = mb._s("m98cap"); rings, sides = 4, 12
        def pt(i, j):
            t = i / rings; ang = 2 * math.pi * j / sides
            rr = r * math.sin(t * math.pi / 2 + 0.25) if i else 0.0
            return V(x + math.cos(ang) * rr, y + math.sin(ang) * rr, h + r * 0.55 * math.cos(t * math.pi / 2)), \
                   (0.5 + 0.5 * t * math.cos(ang), 0.5 + 0.5 * t * math.sin(ang))
        for i in range(rings):
            for j in range(sides):
                (a0, u0), (b0, ub), (c0, uc), (d0, ud) = pt(i, j), pt(i, j + 1), pt(i + 1, j + 1), pt(i + 1, j)
                for tri in (((a0, u0), (d0, ud), (c0, uc)), ((a0, u0), (c0, uc), (b0, ub))):
                    for p, uv in tri:
                        nn = p - V(x, y, h - r * 0.4); P.append(p); N.append(nn / np.linalg.norm(nn)); U.append(uv)
        for j in range(sides):                                             # gills underneath
            (b0, _), (c0, _) = pt(rings, j), pt(rings, j + 1)
            Pg, Ng, Ug = mb._s("m98stem")
            for p, uv in ((V(x, y, h + 0.02), (0.5, 0.5)), (c0, (1, 0)), (b0, (0, 0))):
                Pg.append(p); Ng.append(V(0, 0, -1)); Ug.append(uv)
    return mb

def build_shade_pools(name, pools, ground, origin, mat="s98shade", lift=0.07):
    """One mesh of terrain-following ground patches: pools = [(x, y, r)]; vertices sit `lift` above the ground."""
    mb = M.MB(name); ox, oy, oz = origin; P, N, U = mb._s(mat)
    rings, sides = 4, 14
    for x, y, r in pools:
        pts = [[(x, y)]] + [[(x + math.cos(2 * math.pi * k / sides) * r * (i / rings), y + math.sin(2 * math.pi * k / sides) * r * (i / rings))
                             for k in range(sides)] for i in range(1, rings + 1)]
        def vtx(p):
            return V(p[0] - ox, p[1] - oy, ground(p[0], p[1]) + lift - oz), (0.5 + (p[0] - x) / (2 * r), 0.5 + (p[1] - y) / (2 * r))
        for i in range(rings):
            for k in range(sides):
                k2 = (k + 1) % sides
                if i == 0:
                    tri = [pts[0][0], pts[1][k], pts[1][k2]]
                    quads = [tri]
                else:
                    a, b, c, d = pts[i][k], pts[i][k2], pts[i + 1][k2], pts[i + 1][k]
                    quads = [[a, d, c], [a, c, b]]
                for t in quads:
                    vs = [vtx(p) for p in t]
                    n = np.cross(vs[1][0] - vs[0][0], vs[2][0] - vs[0][0])
                    if n[2] < 0: vs = [vs[0], vs[2], vs[1]]
                    for p, uv in vs:
                        P.append(p); N.append(V(0, 0, 1)); U.append(uv)
    return mb

def build_waterfall98(name, h=30.0, w=6.0, seed=5):
    """Glowing cascade: three staggered alpha sheets with a little bow, plus a foam skirt at the foot."""
    mb = M.MB(name); rng = np.random.RandomState(seed)
    for k, (off, ww) in enumerate(((0.0, w), (0.5, w * 0.8), (-0.4, w * 0.6))):
        segs = 6
        for i in range(segs):
            z0, z1 = h * (1 - i / segs), h * (1 - (i + 1) / segs)
            x0, x1 = off + 0.06 * h * (i / segs) ** 2, off + 0.06 * h * ((i + 1) / segs) ** 2
            _quad_n(mb, "w98fall", V(x1, -ww / 2, z1), V(x1, ww / 2, z1), V(x0, ww / 2, z0), V(x0, -ww / 2, z0), V(1, 0, 0),
                    (0, (i + 1) / segs * 3 + k * 0.3), (1, i / segs * 3 + k * 0.3))
    for k in range(5):
        a = rng.uniform(0, 2 * math.pi)
        card_clump(mb, "w98fall", V(1.5 + math.cos(a), math.sin(a) * w * 0.4, 0.8), 1.6, rng, cards=2, flat=False)
    return mb

# =================================================================================================================
# LOD STAND-INS (drawn by the engine beyond `loddist=`; see gen_moonlit_hill.LOD_MESHES)
# =================================================================================================================
def tex_pine_impostor98(w=128, h=256, seed=1201):
    """A whole fir painted on one card: trunk, five ragged tiers, lit from the left."""
    S = 2; rng = np.random.RandomState(seed)
    img = Image.new("RGBA", (w * S, h * S), (30, 64, 42, 0)); d = ImageDraw.Draw(img)
    W, H = w * S, h * S; cx = W / 2
    d.rectangle([cx - 5 * S, H * 0.78, cx + 5 * S, H], fill=(70, 48, 32, 255))
    tiers = 6
    for k in range(tiers):
        f = k / (tiers - 1)
        y0 = H * (0.86 - 0.78 * f) ; y1 = y0 - H * (0.30 - 0.1 * f)
        r = W * 0.49 * (1 - 0.78 * f)
        for j in range(60):                                          # needle clumps make the hem ragged
            t = j / 59.0; x = cx - r + 2 * r * t
            yb = y0 + rng.uniform(-4, 10) * S
            lit = 1.0 - t * 0.55
            c = (int(28 + 50 * lit), int(60 + 70 * lit), int(36 + 34 * lit), 255)
            d.polygon([(x - 6 * S, yb), (x + 6 * S, yb), (cx + (x - cx) * 0.12, y1)], fill=c)
    a = np.array(img.resize((w, h), Image.LANCZOS)); a[..., 3] = np.where(a[..., 3] > 110, 255, 0).astype(np.uint8)
    a[..., :3] = (a[..., :3] * 0.633).astype(np.uint8)                   # as dark as the near firs (card normals point up)
    return a

def tex_crown_impostor98(n=256, seed=1202, pal=((16, 36, 16), (40, 80, 28), (78, 128, 42), (140, 186, 74))):
    """A broadleaf tree on one card: trunk and a domed crown of painted leaves."""
    crown = tex_leaves98(n, seed, pal, clumps=9, leaves=2600)
    img = Image.fromarray(crown); base = Image.new("RGBA", (n, n), pal[0] + (0,)); d = ImageDraw.Draw(base)
    d.polygon([(n * 0.46, n), (n * 0.54, n), (n * 0.52, n * 0.55), (n * 0.48, n * 0.55)], fill=(74, 56, 40, 255))
    base.alpha_composite(img.resize((n, int(n * 0.8))), (0, 0))
    return np.array(base)

def build_impostor98(name, mat, w, h, cards=2, z0=-0.2):
    """Crossed vertical cards (4 triangles each pair): the classic distant-tree stand-in."""
    mb = M.MB(name)
    for k in range(cards):
        a = math.pi * k / cards
        dx = V(math.cos(a), math.sin(a), 0) * w / 2
        _quad_n(mb, mat, -dx + V(0, 0, z0), dx + V(0, 0, z0), dx + V(0, 0, z0 + h), -dx + V(0, 0, z0 + h), V(0, 0, 1), (0, 1), (1, 0))
    return mb

def build_rock_formation98(name, seed, length=18.0, height=6.0, mat="r98moss", sub=1, pieces=7):
    """A connected outcrop: overlapping, half-buried boulders along a ridge line (long axis = local x), so the
    rocks read as one formation growing out of the ground rather than lumps sitting on it.  A skirt below z=0
    keeps it grounded on slopes.  Returns (mesh, [(x, y, r, h)] collision discs in local space)."""
    rng = np.random.RandomState(seed); mb = M.MB(name); discs = []
    for k in range(pieces):
        t = (k / max(1, pieces - 1)) - 0.5
        bulge = math.cos(t * math.pi)                                # tallest in the middle
        r = (0.32 + 0.22 * bulge) * height * rng.uniform(0.85, 1.15)
        x = t * length + rng.uniform(-1.0, 1.0); y = rng.uniform(-0.18, 0.18) * length * 0.35
        zc = r * 0.15 - 0.6
        tmp = M.MB("tmp"); M.rock(tmp, mat, V(x, y, zc), r, rng.uniform(0.7, 0.95), seed * 10 + k, sub, False)
        mb.merge(tmp)
        if sub >= 1: discs.append((x, y, r * 0.8, zc + r * 0.85))
    for k in range(pieces // 2):                                     # rubble at the foot
        x = rng.uniform(-0.55, 0.55) * length; y = rng.choice([-1, 1]) * rng.uniform(0.25, 0.45) * height
        tmp = M.MB("tmp"); M.rock(tmp, mat, V(x, y, -0.3), rng.uniform(0.5, 1.1), 0.7, seed * 20 + k, max(0, sub - 1), True)
        mb.merge(tmp)
    smooth_normals(mb, crease=75); project_uv(mb, [mat], 0.11)
    return mb, discs

def build_formation_lod98(name, seed, length=18.0, height=6.0, mat="r98moss", pieces=7):
    mb, _ = build_rock_formation98(name, seed, length, height, mat, sub=0, pieces=max(3, pieces // 2))
    return mb

TEXTURES.update({
    "spz98_pineimp_256.png": tex_pine_impostor98,
    # spz98_oakimp_256 / spz98_gtreeimp_256 are baked from the real tree meshes: tools/bake_tree_impostors.ps1
})

def tex_bark_veins98(seed=1301):
    """Grove bark with cyan-emerald bioluminescent veins running in the furrows.  The bark is pre-compensated here
    and the veins painted on top at full brightness (GAMMA 1.0 for this file), so they read as glowing."""
    base = tex_bark98(seed=912, pal=((30, 26, 22), (64, 56, 46), (104, 94, 76), (146, 136, 112)), moss=0.6)
    base = (np.power(base.astype(float) / 255.0, GAMMA_DEFAULT) * 255).astype(np.uint8)
    h, w = base.shape[:2]; S = 2; rng = np.random.RandomState(seed)
    img = Image.fromarray(base).resize((w * S, h * S), Image.BILINEAR); d = ImageDraw.Draw(img)
    for k in range(4):
        x = rng.uniform(0, w * S); pts = []
        y0 = rng.uniform(0, h * S * 0.5); y1 = y0 + rng.uniform(0.35, 0.7) * h * S      # veins come and go
        for yy in np.linspace(y0, y1, 22):
            x += rng.uniform(-4, 4); pts.append((x % (w * S), yy))
        for width, col in ((5, (24, 96, 88)), (3, (60, 200, 176)), (1, (170, 250, 230))):
            seg = [pts[0]]
            for p_ in pts[1:]:
                if abs(p_[0] - seg[-1][0]) > w * S / 2: d.line(seg, fill=col, width=width); seg = []
                seg.append(p_)
            if len(seg) > 1: d.line(seg, fill=col, width=width)
    return np.array(img.resize((w, h), Image.LANCZOS))

def tex_mossfloor98(n=256, seed=1302):
    """Forest floor under the gateway canopy: deep moss, leaf litter, root threads; ragged cut-out rim."""
    X, Y = M.grid(n, n); rng = np.random.RandomState(seed)
    t = 0.45 + 0.3 * (M.fbm_at(X, Y, 8, 8, 3, seed) - 0.5) + 0.2 * (M.fbm_at(X, Y, 30, 30, 2, seed + 1) - 0.5)
    rgb = M.colorize(t, [(0, (20, 40, 22)), (0.45, (40, 76, 34)), (0.8, (70, 112, 48)), (1, (110, 140, 70))])
    img = Image.fromarray(_u8(rgb)); d = ImageDraw.Draw(img)
    for _ in range(140):                                             # leaf litter
        x, y = rng.uniform(0, n), rng.uniform(0, n); L_ = rng.uniform(3, 6)
        d.polygon(_leaf_poly(x, y, L_, L_ * 0.5, rng.uniform(0, 6.28)), fill=(int(90 + rng.randint(50)), int(70 + rng.randint(30)), 40))
    for _ in range(10):                                              # root threads
        x, y = rng.uniform(0, n), rng.uniform(0, n); pts = [(x, y)]
        for _k in range(8): x += rng.uniform(-14, 14); y += rng.uniform(-14, 14); pts.append((x, y))
        d.line(pts, fill=(62, 46, 32), width=2)
    r = np.hypot(X - 0.5, Y - 0.5) * 2
    rim = 0.86 + 0.12 * (M.fbm_at(X, Y, 10, 10, 3, seed + 2) - 0.5) * 2
    alpha = (r < rim).astype(np.uint8) * 255
    return np.dstack([np.array(img), alpha])

def tex_godray98(w=64, h=256, seed=1303):
    """Soft light shaft for the translucent, unlit, non-solid god-ray sheets: streaky, brightest at the top,
    fading out at the sides and the bottom (alpha carries the falloff)."""
    X, Y = np.meshgrid(np.arange(w) / w, np.arange(h) / h)
    streak = 0.55 + 0.45 * M.fbm_at(X, Y, 10, 1, 3, seed)
    side = np.clip(1 - np.abs(X - 0.5) * 2, 0, 1) ** 1.5
    fall = np.clip(1 - Y, 0, 1) ** 0.8 * M.smoothstep(0.0, 0.08, Y)
    a = np.clip(streak * side * fall * 2.2, 0, 1)
    rgb = np.dstack([np.full_like(X, 0.95), np.full_like(X, 1.0), np.full_like(X, 0.86)])
    return np.dstack([_u8(rgb), (a * 255).astype(np.uint8)])

def tex_portal98(n=256, seed=1304):
    """Portal surface: flowing cyan-emerald light veins with soft motes (scrolled by the brush's pan flags).
    Built from whole periods only, so it tiles: the old swirl showed a seam as it scrolled, and its motes were
    thresholded noise that read as torn scraps of paper."""
    v, u = np.mgrid[0:n, 0:n]; u = (u + 0.5) / n; v = (v + 0.5) / n; T = 2 * math.pi
    wu = u + 0.09 * np.sin(T * (v + 0.15)) + 0.04 * np.sin(T * (2 * v - u))
    wv = v + 0.09 * np.sin(T * (u + 0.4)) + 0.04 * np.sin(T * (2 * u + v))
    a = 1 - np.abs(np.sin(T * (wu + wv))); c = 1 - np.abs(np.sin(T * (2 * wu - wv)))
    t = np.clip(0.16 + 0.34 * (0.5 + 0.5 * np.sin(T * (wu - wv))) + 0.30 * a ** 3 + 0.24 * c ** 4, 0, 1)
    rgb = M.colorize(t, [(0, (4, 34, 48)), (0.45, (16, 128, 128)), (0.8, (84, 232, 204)), (1, (214, 255, 240))])
    mote = np.zeros((n, n))
    for k in range(34):
        fx, fy, r = (k * 0.61803399 + 0.13) % 1, (k * 0.75487767 + 0.37) % 1, 0.006 + 0.009 * ((k * 0.5698403) % 1)
        dx, dy = np.abs(u - fx), np.abs(v - fy)
        mote += np.exp(-(np.minimum(dx, 1 - dx) ** 2 + np.minimum(dy, 1 - dy) ** 2) / (r * r))
    m = np.clip(mote, 0, 1)[..., None]
    rgb = rgb * (1 - m) + np.array([235, 255, 246]) / 255.0 * m
    return np.dstack([_u8(rgb), np.full((n, n), 235, np.uint8)])

TEXTURES.update({
    "spz98_gbarkglow_256.png": tex_bark_veins98,
    "spz98_mossfloor_256.png": tex_mossfloor98,
    "spz98_godray_256.png": tex_godray98,
    "spz98_portal_256.png": tex_portal98,
})
GAMMA.update({"spz98_gbarkglow_256.png": 1.0, "spz98_godray_256.png": 1.0, "spz98_portal_256.png": 1.0,
              "spz98_mossfloor_256.png": 1.8})
