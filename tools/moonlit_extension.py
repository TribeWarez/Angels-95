#!/usr/bin/env python3
"""Moonlit_Hill extension: five new areas, the paths that connect them, and the ethereal temples.

Loaded by tools/gen_moonlit_hill.py (never run on its own).  Every hook receives `G`, the generator's globals, so this
file shares its GLB writer, materials, terrain sampler and world buffers.

Areas (all inside the +-88 play area, each flattened into the terrain and cleared of forest):
  pool      Moon Pool Shrine      - a long reflecting pool crossed by a marble causeway to a seraph shrine   (NW)
  dawn      Temple of Dawn        - the big roofless temple: three tiers, two colonnades, angel statues, an altar
                                    under a light beam, a standing halo and an armillary                     (SW ridge)
  obs       Celestial Observatory - a colonnaded dais with a floating armillary and four rune obelisks       (S)
  cloister  Weeping Cloister      - a ruined cloister with a glowing fountain and a rose-window ring         (SE)
  wings     Sanctum of Wings      - a statue plaza round a wing sculpture and four halo gates                (E)

Collision rules honoured here (the engine's brush collision is AABB-only and a jump rises 2.25):
  * every colliding brush is axis-aligned (rotated brushes get a bigger conservative AABB);
  * steps rise <= 0.6, and nothing standable has less than 5.05 of clear space above it (beams sit >= 5.6 up);
  * statues / halos / crystals / ruins are Mesh.Static (no collision) standing on collision pedestals.
"""
import math
import numpy as np

# Each site is an oriented rectangle: local x in [-hx, hx], local y in [ylo, yhi]; k quarter-turns put the local -y (entrance) side on
# world south(0) / east(1) / north(2) / west(3).  The terrain is levelled inside the rectangle and blends back over `blend` units.
# name: (cx, cy, k, hx, ylo, yhi, blend)
SITES = {"pool": (-128.0, 100.0, 0, 19.0, -21.0, 33.0, 8.0), "dawn": (-130.0, -120.0, 2, 20.0, -28.0, 26.0, 12.0),
         "obs": (10.0, -140.0, 2, 16.0, -16.0, 16.0, 8.0), "cloister": (122.0, -118.0, 3, 15.0, -15.0, 15.0, 8.0),
         "wings": (150.0, 30.0, 2, 14.0, -15.0, 15.0, 6.0)}
TEMPLES = tuple(SITES)   # the five temples; tools/gen_moonlit_sanctuary.py adds hub districts to SITES that get no ruins

# Natural relief added to the terrain (x, y, height, radius): mesas under the temples, a basin round the pool, and outer hills.
RELIEF = [(-128, 100, -1.2, 40), (-130, -120, 1.0, 44), (10, -140, 3.0, 36), (122, -118, 4.0, 36), (150, 30, 4.0, 38),
          (-160, 30, 6.0, 24), (100, 140, 8.0, 25), (-50, 150, 6.0, 22), (175, -80, 7.0, 22), (-30, -150, 5.0, 25), (60, 120, 5.0, 20), (-95, -30, 4.0, 18)]
def relief(x, y):
    x = np.asarray(x, float); y = np.asarray(y, float); r = 0.0
    for (cx, cy, h, rad) in RELIEF: r = r + h * np.exp(-(np.hypot(x - cx, y - cy) / rad) ** 2)
    return r

def to_local(name, x, y):
    cx, cy, k = SITES[name][:3]
    return [(x - cx, y - cy), (y - cy, cx - x), (cx - x, cy - y), (cy - y, x - cx)][k]

def to_world(name, lx, ly):
    cx, cy, k = SITES[name][:3]
    dx, dy = [(lx, ly), (-ly, lx), (-lx, -ly), (ly, -lx)][k]
    return cx + dx, cy + dy

def entry(name, extra=0.0):
    return to_world(name, 0.0, SITES[name][4] - extra)

PATHS = [
    ("path_pool",  [(-44, -2), (-55, 16), (-72, 36), (-92, 54), (-112, 68), (-124, 76), entry("pool")]),
    ("path_north", [to_world("pool", 19.0, 0.0), (-86, 94), (-64, 82), (-46, 70)]),
    ("path_dawn",  [(-30, -32), (-52, -44), (-76, -60), (-98, -78), (-118, -88), (-128, -91), entry("dawn")]),
    ("path_obs",   [(8, -30), (14, -58), (5, -84), (12, -106), (11, -118), entry("obs")]),
    ("path_cloister", [to_world("obs", -16.0, 0.0), (50, -142), (76, -134), (96, -124), entry("cloister")]),
    ("path_wings", [(60, 52), (70, 38), (92, 32), (115, 36), (133, 42), (143, 45), entry("wings")]),
    ("path_circuit", [to_world("wings", 0.0, 15.0), (156, -10), (160, -40), (150, -70), (134, -90), (124, -100), to_world("cloister", -15.0, 0.0)]),
]
CLEAR = []
for _n, (_cx, _cy, _k, _hx, _lo, _hi, _bl) in SITES.items():
    _m = max(1, int((_hi - _lo) / 14))
    for _i in range(_m + 1):
        _x, _y = to_world(_n, 0.0, _lo + (_hi - _lo) * _i / _m); CLEAR.append((_x, _y, _hx + 4.0))

def in_site(x, y, extra=0.0):
    for n, (cx, cy, k, hx, lo, hi, bl) in SITES.items():
        lx, ly = to_local(n, x, y)
        if abs(lx) < hx + extra and lo - extra < ly < hi + extra: return True
    return False

ENT = []     # playerstart / pickup lines; the generator appends them AFTER its own so pad #1 stays the single-player start
_LEVEL = {}
def flatten(h, x, y, raw, smoothstep):
    """h: terrain height array (already built); level each site: pull h towards the site's mean natural height inside the rectangle."""
    x = np.asarray(x, float); y = np.asarray(y, float); out = np.asarray(h, float)
    for n, (cx, cy, k, hx, lo, hi, bl) in SITES.items():
        if n not in _LEVEL:
            pts = [to_world(n, a * hx * 0.6, lo + (hi - lo) * b) for a in (-1, 0, 1) for b in (0.1, 0.5, 0.9)]
            _LEVEL[n] = round(float(np.mean([raw(px, py) for px, py in pts])) / 0.094) * 0.094
        lx, ly = [(x - cx, y - cy), (y - cy, cx - x), (cx - x, cy - y), (cy - y, x - cx)][k]
        d = np.hypot(np.maximum(np.abs(lx) - hx, 0.0), np.maximum(np.maximum(lo - ly, ly - hi), 0.0))
        w = 1.0 - smoothstep(0.0, bl, d)
        out = out * (1 - w) + _LEVEL[n] * w
    return out

# ------------------------------------------------------------------------------------------------ textures
def _vn(n, g, seed):
    r = np.random.RandomState(seed); lat = r.rand(g + 1, g + 1); lat[g, :] = lat[0, :]; lat[:, g] = lat[:, 0]
    xs = np.linspace(0, g, n, endpoint=False); xi = xs.astype(int); f = xs - xi; f = f * f * (3 - 2 * f)
    a = lat[np.ix_(xi, xi)]; b = lat[np.ix_(xi, xi + 1)]; c = lat[np.ix_(xi + 1, xi)]; d = lat[np.ix_(xi + 1, xi + 1)]
    fx = f[:, None]; fy = f[None, :]
    return (a * (1 - fx) + c * fx) * (1 - fy) + (b * (1 - fx) + d * fx) * fy

def _fbm(n, g, o, seed):
    out = np.zeros((n, n)); amp = 1.0; tot = 0.0
    for i in range(o): out += amp * _vn(n, g * 2 ** i, seed + 13 * i); tot += amp; amp *= 0.5
    return out / tot

_BAY = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]) / 16.0 - 0.5

def _fin(rgb, a=None, bits=5):
    n = rgb.shape[0]; lv = (1 << bits) - 1; m = rgb.shape[1]
    d = np.tile(_BAY, (n // 4 + 1, m // 4 + 1))[:n, :m, None] / lv
    out = (np.clip(np.round(np.clip(rgb + d * 0.8, 0, 1) * lv) / lv, 0, 1) * 255).astype(np.uint8)
    if a is None: return out
    return np.dstack([out, (np.clip(a, 0, 1) * 255).astype(np.uint8)])

def tex_marble(n=128, seed=61, dark=False):
    f = _fbm(n, 4, 5, seed); g = _fbm(n, 3, 3, seed + 5)
    vein = np.abs(np.sin((np.add.outer(np.arange(n), np.arange(n)) / n * 6.0 + g * 5.0) * math.pi))
    base = np.array([218, 222, 236]) / 255.0 if not dark else np.array([84, 82, 112]) / 255.0
    rgb = base[None, None, :] * (0.80 + 0.30 * f[..., None])
    v = (vein < 0.08)[..., None]; rgb = np.where(v, rgb * (0.72 if not dark else 1.5), rgb)
    for k in (0, n // 2):                                                      # slab joints
        rgb[k:k + 1, :] *= 0.62; rgb[:, k:k + 1] *= 0.62
    if dark:                                                                   # glowing lilac inlay lines
        line = ((np.abs(np.arange(n) - n // 4) < 1)[:, None] | (np.abs(np.arange(n) - 3 * n // 4) < 1)[None, :]) * 1.0
        rgb = rgb * (1 - line[..., None] * 0.9) + line[..., None] * np.array([150, 130, 255]) / 255.0 * 0.9
    return _fin(rgb)

def tex_gold(n=32, seed=62):
    f = _fbm(n, 4, 3, seed); base = np.array([226, 188, 96]) / 255.0
    rgb = base[None, None, :] * (0.62 + 0.55 * f[..., None])
    rgb[np.abs(np.arange(n) - n // 2) < 2, :] *= 0.7
    return _fin(rgb)

def tex_water(n=128, seed=63):
    f = _fbm(n, 5, 4, seed); X, Y = np.meshgrid(np.arange(n), np.arange(n), indexing="ij")
    rip = 0.5 + 0.5 * np.sin((X * 0.8 + f * 40) * 2 * math.pi / n * 3) * np.sin((Y + f * 30) * 2 * math.pi / n * 5)
    base = np.array([14, 30, 78]) / 255.0; hi = np.array([120, 170, 255]) / 255.0
    rgb = base[None, None, :] * (1 - rip[..., None] * 0.5) + hi[None, None, :] * (rip[..., None] ** 4) * 0.6
    return _fin(rgb, 0.80 + 0.15 * rip)

def tex_beam(w=32, h=128):
    u = np.abs(np.linspace(-1, 1, w))[None, :] * np.ones((h, 1)); v = np.linspace(0, 1, h)[:, None] * np.ones((1, w))
    a = np.clip(1.0 - u, 0, 1) ** 1.6 * np.clip(np.minimum(v, 1.0 - v) / 0.2, 0, 1) * 0.55
    rgb = np.dstack([np.full((h, w), 0.78), np.full((h, w), 0.72), np.full((h, w), 1.0)])
    return _fin(rgb, a)

def tex_crystal(n=32):
    f = _fbm(n, 3, 3, 64); X, Y = np.meshgrid(np.arange(n), np.arange(n), indexing="ij")
    base = np.array([170, 150, 255]) / 255.0; core = np.array([240, 235, 255]) / 255.0
    t = np.clip(1.0 - np.hypot(X - n / 2, Y - n / 2) / (n * 0.75), 0, 1)
    return _fin(base[None, None, :] * (1 - t[..., None]) + core[None, None, :] * t[..., None] * (0.8 + 0.2 * f[..., None]))

def make_textures(M):
    G = vars(M); T = G["TEXDIR"]; save = G["save_png"]
    save(T + "/temple_marble_128.png", tex_marble()); save(T + "/temple_floor_128.png", tex_marble(seed=71, dark=True))
    save(T + "/temple_gold_32.png", tex_gold()); save(T + "/water_moon_128.png", tex_water())
    save(T + "/beam_soft_32.png", tex_beam()); save(T + "/crystal_glow_32.png", tex_crystal())
    G["MATS"].update({"tmarble": ("temple_marble_128.png", (1, 1, 1, 1), "OPAQUE", False), "tgold": ("temple_gold_32.png", (1, 1, 1, 1), "OPAQUE", False),
                      "tcrystal": ("crystal_glow_32.png", (1, 1, 1, 1), "OPAQUE", False)})

# ------------------------------------------------------------------------------------------------ meshes
def _ring(G, mb, mat, c, axis, r, thick, seg=20, sides=4):
    c = np.array(c, float); ax = np.array(axis, float); ax /= np.linalg.norm(ax)
    u, w = G["frame"](ax)
    P = [c + (u * math.cos(2 * math.pi * i / seg) + w * math.sin(2 * math.pi * i / seg)) * r for i in range(seg + 1)]
    for i in range(seg): G["tube"](mb, mat, P[i], P[i + 1], thick, thick, sides, cap0=False, cap1=False)

def _octa(G, mb, mat, c, r, h):
    c = np.array(c, float); V = G["V"]
    top = c + V(0, 0, h / 2); bot = c - V(0, 0, h / 2)
    eq = [c + V(r * math.cos(a), r * math.sin(a), 0) for a in (0, math.pi / 2, math.pi, 3 * math.pi / 2)]
    for i in range(4):
        a, b = eq[i], eq[(i + 1) % 4]
        mb.tri(mat, a, b, top, (0, 0), (1, 0), (0.5, 1)); mb.tri(mat, b, a, bot, (0, 0), (1, 0), (0.5, 1))

def register_meshes(M):
    import importlib.util, os
    G = vars(M); MB, V, reg = G["MB"], G["V"], G["reg"]; st = {}
    sp = importlib.util.spec_from_file_location("angel_models", os.path.join(os.path.dirname(os.path.abspath(__file__)), "angel_models.py"))
    A = importlib.util.module_from_spec(sp); sp.loader.exec_module(A); A.register_materials(M, "marble", G["TEXDIR"], seed=77)
    sp2 = importlib.util.spec_from_file_location("angel_player_detail", os.path.join(os.path.dirname(os.path.abspath(__file__)), "angel_player_detail.py"))
    D = importlib.util.module_from_spec(sp2); sp2.loader.exec_module(D)
    m = MB("halo_ring_h"); _ring(G, m, "tgold", (0, 0, 0), (0, 0, 1), 2.4, 0.11, 28); _ring(G, m, "tgold", (0, 0, 0), (0, 0, 1), 1.9, 0.05, 24); st["halo_ring_h"] = reg("halo_ring_h", m)
    m = MB("halo_ring_v"); _ring(G, m, "tgold", (0, 0, 0), (0, 1, 0), 3.4, 0.14, 32); _ring(G, m, "tgold", (0, 0, 0), (0, 1, 0), 2.7, 0.06, 28)
    for a in range(0, 360, 45):                                                                      # radial spokes: a rose window
        c, s = math.cos(math.radians(a)), math.sin(math.radians(a)); G["tube"](m, "tgold", V(0.6 * c, 0, 0.6 * s), V(2.7 * c, 0, 2.7 * s), 0.04, 0.04, 4, cap0=False, cap1=False)
    st["halo_ring_v"] = reg("halo_ring_v", m)
    m = MB("armillary")
    for (ax, r, t) in (((0, 0, 1), 2.6, 0.07), ((1, 0, 0), 2.3, 0.06), ((0, 1, 0.45), 2.0, 0.06), ((1, 0.6, 0), 1.7, 0.05)): _ring(G, m, "tgold", (0, 0, 0), ax, r, t, 28)
    _octa(G, m, "tcrystal", (0, 0, 0), 0.5, 1.3); st["armillary"] = reg("armillary", m)
    m = MB("crystal_float"); _octa(G, m, "tcrystal", (0, 0, 0), 0.28, 1.5); st["crystal_float"] = reg("crystal_float", m)
    m = MB("crystal_cluster"); rg = np.random.RandomState(7)
    for i in range(6):
        a = rg.uniform(0, 6.28); d = rg.uniform(0.0, 0.5); h = rg.uniform(0.8, 2.0); _octa(G, m, "tcrystal", (math.cos(a) * d, math.sin(a) * d, h / 2 - 0.1), rg.uniform(0.14, 0.26), h)
    st["crystal_cluster"] = reg("crystal_cluster", m)
    m = MB("brazier_ethereal"); G["frustum_ring"](m, "tmarble", (0, 0), 0.0, 0.9, 0.35, 0.28, 8); G["frustum_ring"](m, "tmarble", (0, 0), 0.9, 1.15, 0.28, 0.6, 8)
    for i in range(3): _octa(G, m, "tcrystal", (math.cos(i * 2.09) * 0.18, math.sin(i * 2.09) * 0.18, 1.5 + 0.2 * i), 0.14, 0.7 + 0.2 * i)
    st["brazier_ethereal"] = reg("brazier_ethereal", m)
    rg = np.random.RandomState(3)
    m = MB("avenue_pillar"); G["frustum_ring"](m, "tmarble", (0, 0), 0.0, 0.5, 0.62, 0.5, 8); G["frustum_ring"](m, "tmarble", (0, 0), 0.5, 3.6, 0.42, 0.34, 8)
    G["frustum_ring"](m, "tgold", (0, 0), 3.6, 3.85, 0.5, 0.5, 8); _octa(G, m, "lamp", (0, 0, 4.35), 0.22, 0.9); st["avenue_pillar"] = reg("avenue_pillar", m)
    m = MB("column_broken"); G["frustum_ring"](m, "tmarble", (0, 0), 0.0, 3.2, 0.62, 0.55, 10, jit=0.0)
    for i in range(10):                                                                         # jagged break
        a0 = 2 * math.pi * i / 10; a1 = 2 * math.pi * (i + 1) / 10; h = 3.2 + rg.uniform(0.1, 0.9)
        m.tri("tmarble", V(0.55 * math.cos(a0), 0.55 * math.sin(a0), 3.2), V(0.55 * math.cos(a1), 0.55 * math.sin(a1), 3.2), V(0.4 * math.cos((a0 + a1) / 2), 0.4 * math.sin((a0 + a1) / 2), h), (0, 0), (1, 0), (0.5, 1))
    st["column_broken"] = reg("column_broken", m)
    m = MB("column_fallen")
    for i in range(4): G["tube"](m, "tmarble", V(i * 1.15 + rg.uniform(-0.03, 0.03), 0, 0.55), V((i + 1) * 1.15 - 0.08, rg.uniform(-0.05, 0.05), 0.55), 0.55, 0.55, 8, cap0=True, cap1=True)
    st["column_fallen"] = reg("column_fallen", m)
    m = MB("arch_ruin")                                                                         # two piers and a broken pointed arch
    for sx in (-1, 1): G["box"](m, "tmarble", (sx * 2.0, 0, 2.4), (0.9, 0.9, 4.8), uvs=(1, 3))
    pts = []
    for i in range(0, 8):
        a = math.pi * i / 10
        pts.append((-2.0 + 4.0 * (1 - math.cos(a)) / 2 * 1.0, 4.8 + 2.2 * math.sin(a)))
    for (px, pz) in pts[:7]: G["box"](m, "tmarble", (px, 0, pz + 0.2), (0.7, 0.8, 0.7), yaw=0, uvs=(1, 1))
    st["arch_ruin"] = reg("arch_ruin", m)
    # marble angel statues (the player-model builder with the marble palette)
    for nm, var in (("angel_statue_seraph", "seraph"), ("angel_statue_dissociate", "dissociate"), ("angel_statue_sentinel", "sentinel")):
        mb = D.build_angel(M, nm, var, A.VARIANTS[var], seed=11 + len(nm), statue=True, tex="marble")
        st[nm] = reg(nm, mb)
    return st

# ------------------------------------------------------------------------------------------------ builder
FL_BEAM = 128 | 1024 | 2048 | (1 << 28)                    # TRANSLUCENT | TWO_SIDED | UNLIT | NO_BSP_CUTS
FL_WATER = 128 | 1024 | (1 << 18) | (1 << 28)              # + PAN_U: the surface drifts

class Site:
    def __init__(s, G, name):
        s.G = G; s.name = name; s.cx, s.cy, s.k = SITES[name][:3]
        s.g0 = float(G["ground"](s.cx, s.cy)); s.W = G["WORLD_LINES"]; s.WREL = G["WREL"]
        s.ang = math.degrees(0)
    def xy(s, lx, ly): return to_world(s.name, lx, ly)
    def sz(s, sx, sy): return (sy, sx) if s.k % 2 else (sx, sy)
    def tex(s, tex, sx, sy, sz, tile):
        if not tex: return ""
        su = max(sx, sy) / tile / 16.0; sv = (su if sz < 1.3 else sz / tile / 16.0)
        return " texPath=%s/oztex/%s texScaleU=%.4f texScaleV=%.4f" % (s.WREL, tex, su, sv)
    def box(s, lx, ly, z0, sx, sy, h, tex="temple_marble_128.png", tile=4.0, flags=0, glow=None, extra=""):
        x, y = s.xy(lx, ly); wx, wy = s.sz(sx, sy)
        line = "add box %.2f %.2f %.2f %.2f %.2f %.2f 0%s" % (x, y, s.g0 + z0 + h / 2, wx, h, wy, s.tex(tex, wx, wy, h, tile))
        if flags: line += " flags=%d" % flags
        if glow: line += " surfGlow=(%.2f,%.2f,%.2f)" % glow
        s.W["brush"].append(line + extra)
    def paved(s, lx, ly, sx, sy, h, tex="temple_floor_128.png", tile=6.0):
        """A floor slab that also reaches 0.4 below the site level, so quantised terrain never shows through."""
        s.box(lx, ly, -0.4, sx, sy, h + 0.4, tex=tex, tile=tile)
    def cyl(s, lx, ly, z0, r, h, tex="temple_marble_128.png", seg=14, tile=4.0, glow=None, flags=0, rt=None):
        x, y = s.xy(lx, ly); su = 2 * math.pi * r / tile / 16.0
        line = "add cyl %.2f %.2f %.2f %.2f %.2f %.2f %d 0" % (x, y, s.g0 + z0 + h, rt if rt is not None else r, r, h, seg)
        line += " texPath=%s/oztex/%s texScaleU=%.4f texScaleV=%.4f" % (s.WREL, tex, su, h / tile / 16.0)
        if flags: line += " flags=%d" % flags
        if glow: line += " surfGlow=(%.2f,%.2f,%.2f)" % glow
        s.W["brush"].append(line)
    def facing(s, lx, ly, tx, ty):
        x, y = s.xy(lx, ly); X, Y = s.xy(tx, ty); return math.degrees(math.atan2(Y - y, X - x))
    def mesh(s, name, lx, ly, z0, face=None, scale=1.0, wind=False):
        """face = world angle (deg CCW from +x) the model's front should point to; None = local +y (away from the entrance)."""
        x, y = s.xy(lx, ly)
        if face is None: face = s.facing(lx, ly, lx, ly + 1.0)
        s.G["place"](name, x, y, yaw=90.0 - face, scale=scale, z=s.g0 + z0, wind=wind)
    def statue(s, which, lx, ly, z0, scale=1.45, toward=(0.0, 0.0)):
        s.mesh(which, lx, ly, z0, face=s.facing(lx, ly, toward[0], toward[1]), scale=scale)
    def light(s, lx, ly, z, col, inten, rad, effect=4):
        x, y = s.xy(lx, ly); s.W["env"].append("light point %.1f %.1f %.2f %d %d %d %.2f %d effect=%d" % (x, y, s.g0 + z, col[0], col[1], col[2], inten, rad, effect))
    def emit(s, kind, lx, ly, z, tail):
        x, y = s.xy(lx, ly); s.W["env"].append("ParticleEmitter %s %.1f %.1f %.2f %s" % (kind, x, y, s.g0 + z, tail))
    def start(s, lx, ly, face_local_deg, floor=0.0):
        x, y = s.xy(lx, ly); yaw = (face_local_deg + 90.0 * s.k) % 360
        ENT.append("playerstart %.1f %.1f %.2f %d" % (x, y, s.g0 + floor + 0.6, yaw))
    def pickup(s, kind, lx, ly, z=1.0):
        x, y = s.xy(lx, ly); ENT.append("pickup %s %.1f %.1f %.2f 30" % (kind, x, y, s.g0 + z))
    def beam(s, lx, ly, z0, h, w=3.4):
        x, y = s.xy(lx, ly)
        tx = "texPath=%s/oztex/beam_soft_32.png texScaleU=%.4f texScaleV=%.4f" % (s.WREL, w / 4 / 16.0, h / 16 / 16.0)
        for (sx, sy) in ((w, 0.02), (0.02, w)):
            s.W["brush"].append("add box %.2f %.2f %.2f %.2f %.2f %.2f 0 %s flags=%d surfAlpha=0.7" % (x, y, s.g0 + z0 + h / 2, sx, h, sy, tx, FL_BEAM))

def build(M, rng, paths):
    G = vars(M)
    ang = {"seraph": "angel_statue_seraph", "dissociate": "angel_statue_dissociate", "sentinel": "angel_statue_sentinel"}
    GOLD = "temple_gold_32.png"; FLOOR = "temple_floor_128.png"; MAR = "temple_marble_128.png"
    GL_L = (0.70, 0.62, 1.0); GL_C = (0.45, 0.90, 1.0); GL_G = (1.0, 0.86, 0.45)
    WATER = "water_moon_128.png"

    # ===================================================================== 1. MOON POOL SHRINE (entrance south, shrine north)
    s = Site(G, "pool")
    s.paved(0, 6, 34, 52, 0.35)
    s.box(0, 4, 0.35, 12.0, 28.0, 0.55, tile=3.0)                                               # pool block (0.9 high)
    for sx in (-1, 1): s.box(sx * 5.4, 4, 0.9, 1.2, 28.0, 0.4, tile=2.0)                        # kerb lips
    for sy in (-1, 1): s.box(0, 4 + sy * 13.4, 0.9, 12.0, 1.2, 0.4, tile=2.0)
    s.box(0, 4, 0.9, 9.6, 26.0, 0.04, tex=WATER, tile=6.0, flags=FL_WATER, extra=" surfAlpha=0.85 panU=0.01")   # water film
    s.box(0, 6, 0.9, 3.6, 32.0, 0.12, tex=MAR, tile=2.5)                                        # causeway (tops at 1.02)
    for i in range(6):
        ly = -6.5 + i * 4.8
        for sx in (-1, 1):
            s.cyl(sx * 2.3, ly, 1.02, 0.22, 2.0, tile=2.0); s.cyl(sx * 2.3, ly, 3.02, 0.28, 0.3, tex=GOLD, tile=1.0)
    s.box(0, -11.5, 0.35, 4.4, 2.4, 0.30, tile=2.5)                                               # step up to the causeway (0.65, then 1.02)
    # shrine platform
    s.box(0, 26.5, 0.35, 15.0, 10.0, 0.55, tile=4.0); s.box(0, 27.0, 0.9, 11.0, 7.0, 0.5, tile=3.0)
    for (cx_, cy_) in ((-5.5, 24.0), (5.5, 24.0), (-5.5, 30.0), (5.5, 30.0)):
        s.cyl(cx_, cy_, 1.4, 0.5, 6.0, tile=3.0); s.cyl(cx_, cy_, 7.4, 0.65, 0.35, tex=GOLD, tile=1.0)
    for sy in (24.0, 30.0): s.box(0, sy, 7.75, 12.6, 1.0, 0.7, tile=3.0)
    for sx in (-5.5, 5.5): s.box(sx, 27.0, 7.75, 1.0, 7.0, 0.7, tile=3.0)
    s.box(0, 28.0, 1.4, 2.4, 2.4, 1.3, tile=2.0)
    s.statue(ang["seraph"], 0, 28.0, 2.7, scale=1.5, toward=(0, 0))
    s.mesh("halo_ring_v", 0, 29.5, 5.6, scale=0.8)
    for (lx, ly, hz) in ((-4.0, 21.0, 3.6), (4.0, 21.0, 4.1), (0.0, 22.0, 6.4)): s.mesh("crystal_float", lx, ly, hz)
    s.beam(0, 28.0, 9.2, 40.0, 3.0)
    for sx in (-1, 1): s.mesh("crystal_cluster", sx * 9.5, -4.0, 0.0, scale=1.2); s.mesh("brazier_ethereal", sx * 10.0, 17.0, 0.0)
    for (lx, ly, t) in ((-8, 0.0, "fern"), (8, 3.0, "fern"), (-11, 12, "mushrooms"), (11, 10, "mushrooms"), (-10, 24, "bush"), (10, 25, "bush")):
        s.mesh(t, lx, ly, 0.0, wind=(t == "fern"))
    s.light(0, 28.0, 5.0, (150, 200, 255), 0.65, 22); s.light(0, 4.0, 3.5, (120, 150, 255), 0.5, 22)
    s.emit("fly", 0, 8.0, 1.8, "10 6 0.35 60 0.14 0.05 150 230 255 90 140 255 0.0 12 0 0 1 0")
    s.emit("mist", 0, 4.0, 1.0, "6 7 0.35 90 1.6 5.0 130 150 220 60 80 150 -0.02 10 0 0 1 0")
    s.start(0, -17.0, 90, 0.35); s.pickup("ManaVial", -4.0, 26.0, 2.3); s.pickup("ManaVial", 4.0, 26.0, 2.3); s.pickup("Medkit", 0.0, 21.0, 1.9)

    # ===================================================================== 2. TEMPLE OF DAWN (entrance south of local frame, altar north)
    s = Site(G, "dawn")
    s.paved(0, 0, 38, 50, 0.7, tile=8.0)                                                          # tier 1 (to 0.7): local y -25..25
    s.box(0, 0.5, 0.7, 20, 40, 0.6, tile=4.0)                                                     # nave walkway to 1.3
    s.box(0, 0.5, 1.3, 0.8, 38, 0.03, tex=GOLD, tile=2.0, glow=GL_L)                              # glowing inlay
    s.box(0, -26.4, -0.4, 13.0, 2.0, 0.95, tile=3.0)                                              # approach step 0.55
    for i, (w, d) in enumerate(((12.0, 9.0), (9.5, 7.0), (7.0, 5.0))): s.box(0, 20.5 - 0 + 0, 1.3 + i * 0.6, w, d, 0.6, tile=3.0) if False else None
    s.box(0, 20.0, 1.3, 12, 9, 0.6, tile=3.0); s.box(0, 20.5, 1.9, 9.5, 7, 0.6, tile=3.0); s.box(0, 21.0, 2.5, 7, 5, 0.6, tile=3.0)
    s.cyl(0, 21.0, 3.1, 1.1, 1.0, tex=GOLD, tile=1.5, glow=GL_G)
    ys = [-15.0 + i * 5.0 for i in range(7)]
    for sx in (-1, 1):
        for ly in ys:
            s.box(sx * 11.0, ly, 0.7, 1.7, 1.7, 0.35, tile=2.0); s.cyl(sx * 11.0, ly, 1.05, 0.62, 6.0, tile=3.0); s.cyl(sx * 11.0, ly, 7.05, 0.78, 0.35, tex=GOLD, tile=1.0)
        s.box(sx * 11.0, 0.0, 7.4, 1.2, 36.0, 0.8, tile=4.0)
    for ly in (-15.0, 15.0): s.box(0, ly, 7.4, 22.0, 1.2, 0.8, tile=4.0)
    for sx in (-1, 1):
        for i, ly in enumerate((-12.0, -4.0, 4.0, 12.0)):
            s.box(sx * 15.5, ly, 0.7, 1.8, 1.8, 1.3, tile=2.0)
            s.statue(ang["seraph" if (i + (sx > 0)) % 2 == 0 else "dissociate"], sx * 15.5, ly, 2.0, scale=1.45, toward=(0, ly))
    for (lx, ly) in ((-16.0, -21.0), (16.0, -21.0), (-16.0, 21.0), (16.0, 21.0)):
        s.cyl(lx, ly, 0.7, 0.4, 3.2, tile=2.0); s.cyl(lx, ly, 3.9, 0.5, 0.4, tex=GOLD, tile=1.0)
    s.mesh("halo_ring_v", 0, 23.5, 7.4, scale=1.5)
    s.mesh("armillary", 0, 21.0, 9.4, scale=1.3)
    for (lx, ly, hz) in ((-5, 13, 5.0), (5, 13, 6.0), (-7, 3, 6.5), (7, 3, 5.6), (0, 8, 8.6)): s.mesh("crystal_float", lx, ly, hz, scale=1.3)
    s.beam(0, 21.0, 9.0, 60.0, 4.5)
    for sx in (-1, 1): s.mesh("crystal_cluster", sx * 17.0, -19.0, 0.7, scale=1.5); s.mesh("brazier_ethereal", sx * 6.0, -19.5, 0.7)
    s.light(0, 21.0, 6.0, (170, 190, 255), 0.9, 30); s.light(0, 0.0, 5.0, (190, 160, 255), 0.55, 26)
    s.emit("fly", 0, 2.0, 2.0, "16 7 0.4 70 0.16 0.05 190 210 255 120 150 255 0.0 18 0 0 1 0")
    s.emit("mist", 0, 0.0, 1.0, "7 8 0.4 90 2.0 6.0 150 160 235 70 80 150 -0.02 22 0 0 1 0")
    s.emit("smoke", 0, 21.0, 3.4, "5 6 1.4 10 0.4 1.6 190 200 255 110 120 190 -0.4 1.0 0 0 1 0")
    s.start(0, -22.0, 90, 0.7); s.pickup("Powerup", 0.0, 21.0, 4.6); s.pickup("Medkit", -13.0, 0.0, 1.7); s.pickup("ManaVial", 13.0, 0.0, 1.7); s.pickup("Ammo", 0.0, -12.0, 2.3)

    # ===================================================================== 3. CELESTIAL OBSERVATORY
    s = Site(G, "obs")
    s.paved(0, 0, 32, 32, 0.4, tile=8.0)
    s.box(0, 0, 0.4, 20, 20, 0.5, tile=4.0); s.box(0, 0, 0.9, 13, 13, 0.5, tile=3.0)
    half = 8.5; pos = []
    for i in range(5):
        t = -half + i * 4.25
        for (x, y) in ((t, -half), (t, half), (-half, t), (half, t)):
            if (x, y) not in pos: pos.append((x, y))
    for (x, y) in pos: s.cyl(x, y, 0.9, 0.55, 6.5, tile=3.0); s.cyl(x, y, 7.4, 0.72, 0.3, tex=GOLD, tile=1.0)
    for sy in (-half, half): s.box(0, sy, 7.7, 2 * half + 1.4, 1.1, 0.7, tile=4.0)
    for sx in (-half, half): s.box(sx, 0, 7.7, 1.1, 2 * half + 1.4, 0.7, tile=4.0)
    s.cyl(0, 0, 1.4, 1.6, 1.2, tile=2.0); s.cyl(0, 0, 2.6, 1.3, 0.12, tex=GOLD, tile=1.0, glow=GL_C)
    s.mesh("armillary", 0, 0, 5.6, scale=1.1)
    for (lx, ly) in ((-13.0, -13.0), (13.0, -13.0), (-13.0, 13.0), (13.0, 13.0)):
        s.box(lx, ly, 0.4, 2.2, 2.2, 0.9, tile=2.0); s.box(lx, ly, 1.3, 1.3, 1.3, 7.0, tile=2.5); s.box(lx, ly, 8.3, 1.3, 1.3, 0.3, tex=GOLD, tile=1.0)
        s.box(lx, ly, 2.5, 1.36, 0.5, 4.4, tex=GOLD, tile=2.0, glow=GL_C) if False else None
    s.statue(ang["sentinel"], -11.0, 0.0, 0.4, scale=1.5, toward=(0, 0)); s.statue(ang["sentinel"], 11.0, 0.0, 0.4, scale=1.5, toward=(0, 0))
    s.light(0, 0, 5.5, (150, 220, 255), 0.7, 26); s.light(-13.0, 13.0, 9.6, (110, 220, 255), 0.4, 15); s.light(13.0, -13.0, 9.6, (110, 220, 255), 0.4, 15)
    s.emit("fly", 0, 0, 1.5, "12 6 0.35 80 0.14 0.05 150 230 255 90 160 255 0.0 14 0 0 1 0")
    s.pickup("ManaVial", -5.0, 5.0, 2.4); s.pickup("HealthVial", 5.0, 5.0, 2.4); s.pickup("Ammo", 0.0, -6.0, 1.9)

    # ===================================================================== 4. WEEPING CLOISTER
    s = Site(G, "cloister")
    s.paved(0, 0, 30, 30, 0.3, tile=6.0)
    WS = "house_stone_128.png"
    def wall(lx, ly, sx, sy, h=4.2): s.box(lx, ly, 0.3, sx, sy, h, tex=WS, tile=4.0)
    wall(-8.5, -13, 9.0, 1.0); wall(8.5, -13, 9.0, 1.0)                                       # south arcade: gap x -4..4 (the entrance)
    wall(-9, 13, 8.0, 1.0); wall(5.5, 13, 15.0, 1.0, 2.6)                                     # north: gap x -5..-2.. then a low broken run
    wall(13, -8.5, 1.0, 8.0); wall(13, 7.5, 1.0, 10.0, 3.0)
    wall(-13, -9.5, 1.0, 6.0); wall(-13, 9.0, 1.0, 8.0)                                       # west: gap y -6.5..5 (back door to the circuit path)
    for (lx, ly) in ((-13, -13), (13, -13), (-13, 13), (13, 13)): s.box(lx, ly, 0.3, 1.8, 1.8, 5.0, tex=WS, tile=3.0)
    s.cyl(0, 0, 0.3, 3.6, 0.7, tile=3.0); s.cyl(0, 0, 1.0, 2.6, 0.5, tile=2.0); s.cyl(0, 0, 1.5, 0.45, 2.0, tile=2.0)
    s.box(0, 0, 1.5, 4.6, 4.6, 0.05, tex=WATER, tile=4.0, flags=FL_WATER, extra=" surfAlpha=0.8 panU=0.02") if False else None
    s.cyl(0, 0, 1.5, 2.5, 0.05, tex=WATER, tile=4.0, flags=FL_WATER)
    s.cyl(0, 0, 3.5, 0.9, 0.2, tex=GOLD, tile=1.0, glow=GL_C)
    for (lx, ly) in ((-7, -7), (7, -7), (-7, 7), (7, 7)):
        s.mesh("fern", lx, ly, 0.3, wind=True); s.mesh("grass_clump", lx + 1.0, ly + 0.6, 0.3, wind=True); s.mesh("flowers", lx - 1.2, ly - 0.8, 0.3)
    s.mesh("column_broken", -9.5, 8.0, 0.3); s.mesh("column_fallen", 5.0, -8.8, 0.3); s.mesh("column_fallen", -3.0, 9.0, 0.3)
    s.mesh("arch_ruin", 0, 11.0, 0.3, scale=1.0)
    s.statue(ang["dissociate"], 8.5, 0.0, 0.3, scale=1.4, toward=(0, 0)); s.statue(ang["dissociate"], -8.5, 6.0, 0.3, scale=1.3, toward=(0, 0))
    s.mesh("halo_ring_v", 0, 14.0, 6.4, scale=0.9)
    s.light(0, 0, 4.5, (120, 200, 255), 0.7, 20); s.light(0, 12.0, 6.0, (200, 160, 255), 0.4, 16)
    s.emit("mist", 0, 0, 1.0, "5 6 0.3 90 1.4 4.5 140 170 230 70 90 150 -0.02 12 0 0 1 0"); s.emit("fly", 0, 0, 2.0, "8 6 0.3 60 0.12 0.05 160 230 255 90 140 255 0.0 12 0 0 1 0")
    s.start(0, -10.0, 90, 0.3); s.pickup("HealthVial", 3.0, -9.0, 1.2); s.pickup("Medkit", -9.0, 9.0, 1.2); s.pickup("Ammo", 9.0, 9.0, 1.2)

    # ===================================================================== 5. SANCTUM OF WINGS
    s = Site(G, "wings")
    s.paved(0, 0, 28, 28, 0.4, tile=8.0)
    s.box(0, 0, 0.4, 18, 18, 0.5, tile=4.0)
    s.cyl(0, 0, 0.9, 3.0, 0.8, tile=3.0); s.cyl(0, 0, 1.7, 2.4, 0.06, tex=WATER, tile=4.0, flags=FL_WATER)
    for sgn in (-1, 1):
        for i in range(5):
            h = 5.0 + 1.6 * i; bx = sgn * (4.2 + i * 1.5); by = 7.0 + i * 0.5
            s.box(bx, by, 0.9, 1.1, 1.8, h, tile=3.0); s.box(bx, by, 0.9 + h, 1.1, 1.8, 0.3, tex=GOLD, tile=1.0)
    s.cyl(0, 7.0, 0.9, 1.0, 9.0, tile=3.0); s.cyl(0, 7.0, 9.9, 1.25, 0.35, tex=GOLD, tile=1.0, glow=GL_G)
    s.mesh("halo_ring_h", 0, 7.0, 11.4, scale=1.1)
    s.beam(0, 7.0, 10.6, 50.0, 3.2)
    for i in range(6):
        a = math.radians(i * 60 + 20); lx, ly = 10.0 * math.cos(a), 10.0 * math.sin(a)
        if ly > 3.5: continue                                                                    # the wing blades own the north side
        s.box(lx, ly, 0.9, 1.9, 1.9, 1.2, tile=2.0)
        s.statue(ang[("seraph", "dissociate", "sentinel")[i % 3]], lx, ly, 2.1, scale=1.4, toward=(0, 0))
    for (lx, ly, ax) in ((0, -12.5, 0), (-12.0, 2.0, 1), (12.0, 2.0, 1)):
        if ax == 0: s.cyl(lx - 2.6, ly, 0.4, 0.5, 6.5, tile=3.0); s.cyl(lx + 2.6, ly, 0.4, 0.5, 6.5, tile=3.0); s.box(lx, ly, 6.9, 6.4, 1.0, 0.7, tile=3.0)
        else: s.cyl(lx, ly - 2.6, 0.4, 0.5, 6.4, tile=3.0); s.cyl(lx, ly + 2.6, 0.4, 0.5, 6.4, tile=3.0); s.box(lx, ly, 6.8, 1.0, 6.4, 0.7, tile=3.0)
        s.mesh("halo_ring_h", lx, ly, 9.4, scale=0.7)
    s.light(0, 0, 4.5, (150, 220, 255), 0.7, 26); s.light(0, 7.0, 10.5, (255, 220, 150), 0.5, 22)
    s.emit("fly", 0, 2.0, 2.5, "14 7 0.4 80 0.15 0.05 200 220 255 120 150 255 0.0 16 0 0 1 0")
    s.emit("mist", 0, 0, 1.0, "5 7 0.3 90 1.6 5.0 140 170 235 70 90 150 -0.02 14 0 0 1 0")
    s.pickup("HealthVial", -8.0, -3.0, 1.9); s.pickup("ManaVial", 8.0, -3.0, 1.9); s.pickup("Medkit", 0.0, -9.0, 1.9)

    kinds = ["Ammo", "HealthVial", "ManaVial", "Medkit"]
    for i_, (nm_, _pts) in enumerate(PATHS):
        sp = paths[nm_]
        for fr in (0.33, 0.66):
            p = sp[int(len(sp) * fr)]
            ENT.append("pickup %s %.1f %.1f %.2f 30" % (kinds[(i_ + int(fr * 3)) % 4], p[0], p[1], G["ground"](p[0], p[1]) + 1.0))
    dress(M, rng, paths)

    # --- Deathmatch weapon pickups -------------------------------------------------------------
    # Appended AFTER every original pickup so the 43 pre-existing pickup network IDs do not
    # shift. 1-2 per temple (pool/dawn/obs/cloister/wings) + one in each central contested
    # space (hill plateau, maze gate, graveyard, manor interior). The starting pistol is
    # always carried, so no pistol pickup is wasted here.
    for (site_nm, kind, lx, ly, z) in (
        ("pool", "smg_01", -9.0, 1.0, 1.20),
        ("dawn", "rifle_01", -5.0, 8.0, 2.30),
        ("dawn", "shotgun_01", 5.0, 8.0, 2.30),
        ("obs", "flux_carbine", -8.0, 8.0, 1.90),
        ("cloister", "etheral_waver", -9.0, -9.0, 1.30),
        ("wings", "selenite_blade", 7.0, -7.0, 1.90),
    ):
        Site(G, site_nm).pickup(kind, lx, ly, z)
    hx, hy = G["HC"]
    ghx, ghy = G["HOUSE"]
    ma, my = G["MAZE"]
    for (kind, wx, wy, wz) in (
        ("rifle_01", hx - 3.0, hy - 7.0, None),                       # hill plateau
        ("smg_01", ma + 25.0, my + 4.0, None),                        # maze east gate / garden approach
        ("shotgun_01", 40.0, 94.5, None),                             # graveyard centre aisle
        ("automag", ghx - 3.5, ghy + 1.0, G["ground"](ghx, ghy) + 1.7),  # manor interior (floor top + 1.0)
    ):
        z = (G["ground"](wx, wy) + 1.0) if wz is None else wz
        ENT.append("pickup %s %.1f %.1f %.2f 30" % (kind, wx, wy, z))


# ------------------------------------------------------------------------------------------------ processional avenues and outliers
def dress(M, rng, paths):
    """Mesh-only decoration (no collision): marble pillars lining every approach, statues and crystal posts on the long walks,
    and a ring of ruins round each temple, so the walk between areas is part of the place."""
    G = vars(M); place = G["place"]; ground = G["ground"]; near_path = G["near_path"]
    ang = ["angel_statue_seraph", "angel_statue_dissociate", "angel_statue_sentinel"]
    for nm, sp in paths.items():
        if nm not in dict(PATHS): continue
        sp = np.asarray(sp, float); seg = np.hypot(*np.diff(sp, axis=0).T); cum = np.concatenate([[0.0], np.cumsum(seg)]); total = cum[-1]
        def at(d):
            i = int(np.clip(np.searchsorted(cum, d) - 1, 0, len(sp) - 2)); t = (d - cum[i]) / max(seg[i], 1e-6)
            p = sp[i] * (1 - t) + sp[i + 1] * t; a = sp[i + 1] - sp[i]; a = a / np.linalg.norm(a); return p, a
        ends = [nm != "path_north" and True, nm in ("path_circuit", "path_north")]       # (end of the path is a temple, start is a temple too)
        for end_near, rng_d in ((True, np.arange(total - 6.0, max(total - 62.0, 0), -8.0)), (ends[1], np.arange(6.0, min(62.0, total), 8.0))):
            if not end_near: continue
            for k, d in enumerate(rng_d):
                p, a = at(d)
                for sg in (-1, 1):
                    x, y = p[0] - a[1] * 3.0 * sg, p[1] + a[0] * 3.0 * sg
                    place("avenue_pillar", x, y, yaw=rng.uniform(0, 360), dz=-0.05)
                if k % 3 == 2:
                    sg = 1 if (k // 3) % 2 == 0 else -1; x, y = p[0] - a[1] * 6.0 * sg, p[1] + a[0] * 6.0 * sg
                    face = math.degrees(math.atan2(p[1] - y, p[0] - x)); place(ang[(k // 3) % 3], x, y, yaw=90.0 - face, scale=1.25, dz=-0.1)
        d = 70.0                                                                          # crystal posts and small ruins on the long middle
        while d < total - 70.0:
            p, a = at(d); sg = 1 if rng.rand() < 0.5 else -1; off = rng.uniform(3.5, 6.0)
            x, y = p[0] - a[1] * off * sg, p[1] + a[0] * off * sg
            place(["crystal_cluster", "column_broken", "crystal_cluster", "column_fallen"][int(rng.randint(4))], x, y, yaw=rng.uniform(0, 360), scale=rng.uniform(0.9, 1.3), dz=-0.1)
            d += rng.uniform(16.0, 26.0)
    for n, (cx, cy, k, hx, lo, hi, bl) in [(t, SITES[t]) for t in TEMPLES]:               # ruins round each temple
        rad = max(hx, hi, -lo) + 10.0; placed = 0; tries = 0
        while placed < 16 and tries < 400:
            tries += 1; a = rng.uniform(0, 2 * math.pi); r = rng.uniform(rad, rad + 28.0)
            x, y = cx + r * math.cos(a), cy + r * math.sin(a)
            if abs(x) > 168 or abs(y) > 168 or in_site(x, y, 6.0) or near_path(x, y, 4.0): continue
            if any(in_site(x, y, 6.0) for _ in [0]) : continue
            kind = ["column_broken", "column_fallen", "crystal_cluster", "arch_ruin", ang[int(rng.randint(3))], "terrain_rock_outcrop_b"][int(rng.randint(6))]
            face = math.degrees(math.atan2(cy - y, cx - x))
            place(kind, x, y, yaw=(90.0 - face) if kind.startswith("angel") else rng.uniform(0, 360), scale=1.2 if kind.startswith("angel") else rng.uniform(0.8, 1.2), dz=-0.15)
            placed += 1
