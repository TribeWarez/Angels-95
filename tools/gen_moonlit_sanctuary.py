"""Moonlit_Hill -> MOONLIT SANCTUARY: the hub world painted on the continent map (floating island, crystal shrine,
ring of monoliths, waterfalls off the edges, ley lines).

    python3 tools/gen_moonlit_sanctuary.py [repo_root]

This drives tools/gen_moonlit_hill.py (the base world: terrain, manor, labyrinth, graveyard, the five temples) and adds
the hub on top, so run THIS script instead of the base one; the base script alone gives back the plain showcase map.
It registers the hub districts as levelled sites with the base generator's own site/keep-out/path machinery
(moonlit_extension.SITES / CLEAR / PATHS), so the forest, grass and dressing keep clear of them automatically.

What the hub adds (OZONE x, y; z-up):
  * CRYSTAL SPIRE on the hill plateau (46, -16): tiered dais, 17 u glowing crystal, satellite shards, halo rings,
    the Herald's lectern (quest NPC spot).  Scarecrow / dead tree removed; the centre pickup moves off the dais.
  * LEY LINES: glowing ribbons draped over the terrain from the hill to every district and temple.
  * VALENDOR MARKET (-14, 25): paved plaza, six awning stalls round a crystal fountain (merchants).
  * FORGE (-45, 30): open timber smithy, hearth with live coals, chimney smoke, anvil, quench trough, racks.
  * JOB BOARD (6, 40): roofed notice boards + contract desk (jobs, content TBD).
  * HALL OF DISCIPLINES (-128, 26): sand training ground, sparring ring, dummies, archery butts, five skill steles.
  * ARTISANS' ROW (-66, -96): long workshop shed with alchemy, tailoring, carpentry, tannery and cooking stations.
  * PORTAL RINGS: the Lone Ring (single player, -24, -98) and the Bound Ring (co-op, 36, -98), one arch per campaign
    world, coloured by Sefirah.  `portal ... requires=<world> mode=sp|coop spawn=start`: an arch only opens once the
    world has been reached in the campaign (GameManager reached set, Campaign.sav `reached=`).
  * MOONREST INN terrace in front of the manor, a storyteller's fire in the grove, signposts, banners, lanterns.
  * FLOATING ISLETS round the island with waterfalls pouring off them (the '98 kit's island / waterfall builders).
  * Every GLB of the world references shared texture files (oztex/) instead of embedding them.
  * NPC anchor spots for every district are listed in the README and as `# npc-anchor` comments in World.ozone;
    the RPG hub / character / route defs placed in this world are moved onto them.

The `lightmap` line survives a re-run (it is kept if oztex/lightmap.png exists); re-bake after geometry changes:
    Angels95 --world Moonlit_Hill --bake-lightmap 1.0 --shot-res 640x360
"""
import os, sys, math, re, glob, importlib.util
import numpy as np
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
ARGS = [a for a in sys.argv[1:] if not a.startswith("--")]
ROOT = os.path.abspath(ARGS[0]) if ARGS else os.path.abspath(os.path.join(HERE, ".."))
_argv = sys.argv[:]
sys.argv = [sys.argv[0], ROOT]
_spec = importlib.util.spec_from_file_location("gen_moonlit_hill_lib", os.path.join(HERE, "gen_moonlit_hill.py"))
M = importlib.util.module_from_spec(_spec); sys.modules[_spec.name] = M; _spec.loader.exec_module(M)
sys.argv = _argv
EXT = M.EXT
V, MB, smoothstep = M.V, M.MB, M.smoothstep

class _SP:                          # the '98 kit writes its textures through SP.TEXDIR: point it at this world
    TEXDIR = M.TEXDIR
sys.path.insert(0, HERE)
import spz_art98 as A98
A98.init(M, _SP)
import spz_sites98 as S98
S98.init(M, _SP, A98)
cube = S98.cube

M.SHARED_TEX_PREFIX = ("",)                                  # every GLB of the world: shared texture files
M.SMOOTH_PREFIX = tuple(set(M.SMOOTH_PREFIX) | {"mhs_"})     # hub models are painted for smooth sampling
WREL = M.WREL
GAMES = os.path.join(ROOT, "GameData", "Game", "Angels95")

EMIT = {'fly': '10 6 0.35 60 0.14 0.05 150 230 255 90 140 255 0.0 12 0 0 1 0', 'mist': '6 8 0.35 45 1.6 5.0 150 190 230 70 100 160 -0.02 6 0 0 1 0', 'smoke': '9 4 0.9 14 0.25 1.4 150 150 175 90 90 120 -0.3 0.4 0 0 1 0'}

# ================================================================================================ flags
F_PROXY = 16
F_TRANS, F_TWO, F_UNLIT, F_NOCUT, F_PANU, F_PANV = 128, 1024, 2048, 1 << 28, 1 << 18, 1 << 19
F_VEIL = F_TRANS | F_TWO | F_UNLIT | F_NOCUT | F_PANV
F_WATER = EXT.FL_WATER

# ================================================================================================ sites
#  name: (cx, cy, k, hx, ylo, yhi, blend)  - k quarter-turns put the local -y (entrance) side S/E/N/W (0/1/2/3)
HUB_SITES = {
    "market":    (-14.0, 25.0, 0, 17.0, -12.0, 11.0, 8.0),
    "forge":     (-45.0, 30.0, 1, 9.0, -9.0, 9.0, 7.0),
    "jobs":      (6.0, 40.0, 0, 6.0, -5.0, 5.0, 5.0),
    "skills":    (-128.0, 26.0, 1, 18.0, -20.0, 20.0, 10.0),
    "craft":     (-66.0, -96.0, 2, 18.0, -13.0, 13.0, 9.0),
    "ring_sp":   (-24.0, -98.0, 1, 20.0, -20.0, 20.0, 9.0),
    "ring_coop": (36.0, -98.0, 3, 20.0, -20.0, 20.0, 9.0),
}
SPIRE = M.HC                                                  # hill plateau centre
HUB_PATHS = [
    ("path_hub_forge",  [(-31.0, 30.0), (-35.5, 30.0)]),
    ("path_hub_skills", [(-72.0, 36.0), (-88.0, 31.0), (-108.5, 26.0)]),
    ("path_hub_craft",  [(-76.0, -60.0), (-70.0, -72.0), (-66.0, -82.5)]),
    ("path_hub_sp",     [(5.0, -86.0), (1.0, -94.0), (-3.5, -98.0)]),
    ("path_hub_coop",   [(5.0, -86.0), (10.0, -94.0), (15.5, -98.0)]),
    ("path_hub_jobs",   [(20.0, 28.0), (8.0, 34.5)]),
]

def register_sites():
    EXT.SITES.update(HUB_SITES)
    for n, (cx, cy, k, hx, lo, hi, bl) in HUB_SITES.items():
        m = max(1, int((hi - lo) / 14))
        for i in range(m + 1):
            x, y = EXT.to_world(n, 0.0, lo + (hi - lo) * i / m); EXT.CLEAR.append((x, y, hx + 4.0))
    EXT.PATHS.extend(HUB_PATHS)

# ================================================================================================ textures
def _u8(a): return (np.clip(a, 0, 1) * 255 + 0.5).astype(np.uint8)
def _n(n, g, o, seed):
    X, Y = M.grid(n, n); return M.fbm_at(X, Y, g, g, o, seed)

def tex_flag(n=256, seed=2101):
    """Moonlit flagstones: irregular blue-grey slabs, dark joints, moss in the cracks."""
    f1, f2, cid, vec = A98._voronoi(n, 26, seed, 1.0)
    rng = np.random.RandomState(seed)
    tone = rng.uniform(0.82, 1.08, 26)[cid]
    base = np.array([0.50, 0.53, 0.58]) * tone[..., None]
    base = base * (0.85 + 0.3 * _n(n, 18, 3, seed + 1))[..., None]
    joint = M.smoothstep(0.0, 0.02, f2 - f1)
    moss = (1 - M.smoothstep(0.0, 0.035, f2 - f1)) * (_n(n, 6, 2, seed + 2) > 0.5)
    rgb = base * (0.3 + 0.7 * joint)[..., None]
    rgb = rgb * (1 - moss[..., None] * 0.6) + moss[..., None] * np.array([0.16, 0.30, 0.14])
    return _u8(rgb)

def tex_plank(n=256, seed=2102):
    X, Y = M.grid(n, n); rows = 8
    row = np.floor(Y * rows); rng = np.random.RandomState(seed)
    tone = rng.uniform(0.8, 1.15, rows)[row.astype(int)]
    grain = 0.5 + 0.5 * np.sin((X * 40 + 3 * _n(n, 4, 3, seed)) * 6.283 * 1.5)
    rgb = M.colorize(0.35 + 0.35 * grain * 0.6 + 0.2 * _n(n, 24, 2, seed + 1), [(0, (60, 40, 26)), (0.5, (112, 80, 50)), (1, (160, 122, 80))])
    rgb = rgb * tone[..., None]
    gap = M.smoothstep(0.0, 0.08, np.abs((Y * rows) % 1 - 0.0)) * M.smoothstep(0.0, 0.08, 1 - (Y * rows) % 1)
    rgb = rgb * (0.35 + 0.65 * gap)[..., None]
    for x0 in (0.18, 0.61):                                               # nail heads
        for r_ in range(rows):
            cy = (r_ + 0.5) / rows; m = np.hypot((X - x0) * n, (Y - cy) * n) < 2.2
            rgb[m] = (0.2, 0.2, 0.22)
    return _u8(rgb)

def tex_timber(n=128, seed=2103):
    X, Y = M.grid(n, n)
    g = 0.5 + 0.5 * np.sin((X * 7 + 2.5 * _n(n, 3, 3, seed)) * 6.283)
    rgb = M.colorize(0.3 + 0.4 * g + 0.2 * _n(n, 20, 2, seed + 1), [(0, (34, 24, 18)), (0.5, (70, 50, 34)), (1, (110, 82, 56))])
    return _u8(rgb)

def tex_awning(c0, c1, n=128, seed=2104):
    X, Y = M.grid(n, n)
    band = (np.floor(X * 6) % 2)[..., None]
    rgb = np.array(c0) / 255.0 * (1 - band) + np.array(c1) / 255.0 * band
    rgb = rgb * (0.8 + 0.3 * _n(n, 16, 3, seed))[..., None]
    hem = (Y > 0.9)[..., None]                                            # scalloped hem shade
    return _u8(np.where(hem, rgb * 0.7, rgb))

def tex_banners(n=256, seed=2105):
    """Four banner cloths side by side (u 0-.25 market gold/red, .25-.5 forge ember, .5-.75 skills blue, .75-1 craft green)."""
    X, Y = M.grid(n, n)
    cols = [((150, 30, 34), (230, 180, 70)), ((40, 34, 32), (240, 120, 40)), ((30, 60, 140), (200, 220, 255)), ((40, 100, 50), (230, 210, 140))]
    rgb = np.zeros((n, n, 3))
    for i, (bg, fg) in enumerate(cols):
        m = (X >= i / 4) & (X < (i + 1) / 4); lx = (X - i / 4) * 4
        emb = (np.abs(lx - 0.5) < 0.18) & (np.abs(Y - 0.42) < 0.18)          # device: a lozenge
        emb = emb & (np.abs(lx - 0.5) / 0.18 + np.abs(Y - 0.42) / 0.18 < 1.0)
        trim = (np.abs(lx - 0.5) > 0.42) | (Y < 0.04)
        c = np.where(emb[..., None] | trim[..., None], np.array(fg) / 255.0, np.array(bg) / 255.0)
        rgb = np.where(m[..., None], c, rgb)
    rgb = rgb * (0.82 + 0.28 * _n(n, 20, 3, seed))[..., None]
    a = np.full((n, n), 255, np.uint8)
    lx = (X * 4) % 1; tail = Y > 0.82 + 0.18 * np.abs(lx - 0.5) * 2         # swallow-tail cut
    a[(Y > 0.82) & ~tail] = 255; a[tail & (np.abs(lx - 0.5) < 0.5 - (1 - Y) * 2.6)] = 0
    return np.dstack([_u8(rgb), a])

def tex_crystal(n=128, seed=2106):
    X, Y = M.grid(n, n)
    t = 0.55 + 0.25 * np.sin(Y * 18 + 4 * _n(n, 3, 2, seed)) * 0.5 + 0.3 * (_n(n, 10, 3, seed + 1) - 0.5)
    t = t + 0.25 * (1 - np.abs(X - 0.5) * 2) ** 3
    rgb = M.colorize(t, [(0, (40, 30, 120)), (0.4, (70, 120, 230)), (0.7, (110, 220, 250)), (1, (235, 255, 255))])
    return _u8(rgb)

def tex_ley(n=64):
    X, Y = M.grid(n, n)
    c = np.exp(-((X - 0.5) / 0.16) ** 2)
    rgb = np.array([0.10, 0.40, 0.80]) * (0.3 + 0.7 * c)[..., None] + np.array([0.25, 0.40, 0.15]) * (c ** 6)[..., None]
    rgb = rgb * (0.85 + 0.15 * np.sin(Y * 6.283 * 4))[..., None]
    return _u8(rgb)

SEF = {1: (110, 235, 120), 2: (80, 190, 255), 3: (255, 190, 80), 4: (230, 95, 255), 5: (230, 230, 255)}
SEF_NAME = {1: "Terran Prime", 2: "Hydrosis Prime", 3: "Oasis 333", 4: "Cybrosis Subnet", 5: "Shattered Realm"}

def tex_rune(col, n=64, seed=2107):
    X, Y = M.grid(n, n); rng = np.random.RandomState(seed)
    img = Image.new("L", (n, n), 0); d = ImageDraw.Draw(img)
    for k in range(4):                                                    # four glyphs stacked
        y0 = k * n / 4 + 3; x0 = n * 0.25
        for _ in range(3):
            pts = [(x0 + rng.uniform(0, n * 0.5), y0 + rng.uniform(0, n / 4 - 6)) for _ in range(2)]
            d.line(pts, fill=255, width=3)
    g = np.array(img).astype(float) / 255.0
    rgb = np.array(col) / 255.0 * (0.25 + 0.75 * g)[..., None] + 0.35 * (g ** 2)[..., None]
    base = np.array([0.10, 0.10, 0.14]) * (1 - g)[..., None]
    return _u8(rgb * g[..., None] + base + 0.06)

def tex_veil(col, n=128, seed=2108):
    X, Y = M.grid(n, n)
    ang = np.arctan2(Y - 0.5, X - 0.5); r = np.hypot(X - 0.5, Y - 0.5)
    sw = 0.5 + 0.5 * np.sin(ang * 3 + r * 20 + 3 * M.fbm_at(X, Y, 4, 4, 2, seed))
    t = 0.2 + 0.6 * sw + 0.2 * (_n(n, 14, 2, seed + 1) - 0.5)
    c = np.array(col) / 255.0
    rgb = c[None, None, :] * (0.35 + 0.65 * t)[..., None] + (t ** 4)[..., None] * 0.6
    # Alpha follows the swirl: bright bands stay nearly solid, the troughs between them let the world
    # behind show through. A flat 225 made the veil read as a solid cloudy board, not an energy field.
    a = np.clip(40.0 + 215.0 * np.clip((t - 0.15) / 0.75, 0.0, 1.0) ** 1.4, 0, 255).astype(np.uint8)
    return np.dstack([_u8(rgb), a])

def tex_ember(n=64, seed=2109):
    f1, f2, cid, vec = A98._voronoi(n, 18, seed, 1.0)
    hot = 1 - M.smoothstep(0.0, 0.05, f2 - f1)
    t = 0.3 + 0.7 * hot * (0.6 + 0.4 * _n(n, 8, 2, seed))
    return _u8(M.colorize(t, [(0, (30, 12, 8)), (0.4, (140, 30, 10)), (0.75, (255, 120, 30)), (1, (255, 230, 140))]))

def tex_straw(n=128, seed=2110):
    X, Y = M.grid(n, n)
    s = 0.5 + 0.5 * np.sin((Y * 60 + 6 * _n(n, 6, 3, seed)) * 3.0)
    return _u8(M.colorize(0.3 + 0.5 * s + 0.2 * _n(n, 30, 2, seed + 1), [(0, (110, 84, 40)), (0.6, (190, 160, 90)), (1, (235, 215, 150))]))

def tex_target(n=128):
    X, Y = M.grid(n, n); r = np.hypot(X - 0.5, Y - 0.5) * 2
    ring = np.floor(r * 5).astype(int)
    pal = np.array([(230, 200, 60), (200, 40, 40), (40, 80, 170), (20, 20, 24), (235, 230, 215), (180, 150, 90)]) / 255.0
    rgb = pal[np.clip(ring, 0, 5)]
    return _u8(rgb * (0.85 + 0.2 * _n(n, 20, 2, 2111))[..., None])

def tex_notes(n=128, seed=2112):
    rng = np.random.RandomState(seed)
    img = Image.new("RGB", (n, n), (70, 50, 34)); d = ImageDraw.Draw(img)
    for _ in range(11):
        x, y = rng.uniform(2, n - 34), rng.uniform(2, n - 40); w, h = rng.uniform(22, 34), rng.uniform(26, 38)
        c = tuple(int(v) for v in rng.uniform([205, 190, 150], [240, 228, 190]))
        d.rectangle([x, y, x + w, y + h], fill=c, outline=(120, 100, 70))
        for k in range(int(h // 6)):
            d.line([x + 3, y + 5 + k * 5, x + w - rng.uniform(3, 10), y + 5 + k * 5], fill=(90, 70, 60), width=1)
        d.ellipse([x + w / 2 - 2, y + 1, x + w / 2 + 2, y + 5], fill=(170, 40, 30))
    a = np.array(img).astype(float) / 255.0
    return _u8(a * (0.85 + 0.25 * _n(n, 12, 2, seed + 1))[..., None])

def tex_sand(n=256, seed=2113):
    t = 0.5 + 0.35 * (_n(n, 10, 4, seed) - 0.5) + 0.25 * (_n(n, 60, 1, seed + 1) - 0.5)
    return _u8(M.colorize(t, [(0, (92, 82, 66)), (0.5, (140, 126, 100)), (1, (188, 172, 140))]))

def tex_goods(n=128, seed=2114):
    """Market goods seen from the counter: jars, fruit, cloth bolts, sacks."""
    rng = np.random.RandomState(seed)
    img = Image.new("RGB", (n, n), (90, 64, 40)); d = ImageDraw.Draw(img)
    pal = [(180, 50, 40), (220, 160, 50), (90, 140, 60), (60, 90, 170), (150, 90, 160), (210, 200, 170), (120, 80, 50)]
    for _ in range(46):
        x, y, r = rng.uniform(0, n), rng.uniform(0, n), rng.uniform(5, 12)
        c = pal[rng.randint(len(pal))]
        if rng.rand() < 0.6: d.ellipse([x - r, y - r, x + r, y + r], fill=c, outline=tuple(int(v * 0.6) for v in c))
        else: d.rectangle([x - r, y - r * 0.6, x + r, y + r * 0.6], fill=c, outline=tuple(int(v * 0.6) for v in c))
        d.ellipse([x - r * 0.4, y - r * 0.6, x - r * 0.1, y - r * 0.3], fill=tuple(min(255, int(v * 1.4)) for v in c))
    a = np.array(img).astype(float) / 255.0
    return _u8(a)

def tex_cloth(n=128, seed=2115):
    X, Y = M.grid(n, n)
    weave = 0.5 + 0.25 * np.sin(X * n * 1.6) * np.sin(Y * n * 1.6)
    rgb = M.colorize(0.4 + 0.3 * weave + 0.3 * (_n(n, 8, 3, seed) - 0.5), [(0, (60, 40, 90)), (0.5, (110, 70, 150)), (1, (180, 140, 210))])
    return _u8(rgb)

def tex_hide(n=128, seed=2116):
    X, Y = M.grid(n, n); r = np.hypot((X - 0.5) * 1.2, Y - 0.5) * 2
    edge = 0.9 + 0.12 * (_n(n, 8, 3, seed) - 0.5) * 2
    rgb = M.colorize(0.4 + 0.4 * _n(n, 6, 4, seed + 1), [(0, (90, 60, 36)), (1, (170, 130, 86))])
    a = (r < edge).astype(np.uint8) * 255
    return np.dstack([_u8(rgb), a])

HUB_TEX = {
    "mhs98_flag_256.png": tex_flag, "mhs98_plank_256.png": tex_plank, "mhs98_timber_128.png": tex_timber,
    "mhs98_awning_a_128.png": lambda: tex_awning((150, 36, 40), (225, 205, 160)),
    "mhs98_awning_b_128.png": lambda: tex_awning((40, 70, 140), (220, 190, 90), seed=2117),
    "mhs98_awning_c_128.png": lambda: tex_awning((50, 110, 60), (230, 220, 190), seed=2118),
    "mhs98_banner_256.png": tex_banners, "mhs98_crystal_128.png": tex_crystal, "mhs98_ley_64.png": tex_ley,
    "mhs98_ember_64.png": tex_ember, "mhs98_straw_128.png": tex_straw, "mhs98_target_128.png": tex_target,
    "mhs98_notes_128.png": tex_notes, "mhs98_sand_256.png": tex_sand, "mhs98_goods_128.png": tex_goods,
    "mhs98_cloth_128.png": tex_cloth, "mhs98_hide_128.png": tex_hide,
}
for _s, _c in SEF.items():
    HUB_TEX["mhs98_rune_s%d_64.png" % _s] = (lambda c: (lambda: tex_rune(c)))(_c)
    HUB_TEX["mhs98_veil_s%d_128.png" % _s] = (lambda c, s: (lambda: tex_veil(c, seed=2108 + s)))(_c, _s)
HUB_GAMMA = {"mhs98_crystal_128.png": 1.0, "mhs98_ley_64.png": 1.0, "mhs98_ember_64.png": 1.0}
for _s in SEF:
    HUB_GAMMA["mhs98_rune_s%d_64.png" % _s] = 1.0; HUB_GAMMA["mhs98_veil_s%d_128.png" % _s] = 1.0

M.MATS.update({
    "h_flag": ("mhs98_flag_256.png", (1, 1, 1, 1), "OPAQUE", False),
    "h_plank": ("mhs98_plank_256.png", (1, 1, 1, 1), "OPAQUE", False),
    "h_timber": ("mhs98_timber_128.png", (1, 1, 1, 1), "OPAQUE", False),
    "h_awnA": ("mhs98_awning_a_128.png", (1, 1, 1, 1), "OPAQUE", True),
    "h_awnB": ("mhs98_awning_b_128.png", (1, 1, 1, 1), "OPAQUE", True),
    "h_awnC": ("mhs98_awning_c_128.png", (1, 1, 1, 1), "OPAQUE", True),
    "h_banner": ("mhs98_banner_256.png", (1, 1, 1, 1), "MASK", True),
    "h_crystal": ("mhs98_crystal_128.png", (1, 1, 1, 1), "OPAQUE", False),
    "h_ley": ("mhs98_ley_64.png", (1, 1, 1, 1), "OPAQUE", False),
    "h_ember": ("mhs98_ember_64.png", (1, 1, 1, 1), "OPAQUE", False),
    "h_straw": ("mhs98_straw_128.png", (1, 1, 1, 1), "OPAQUE", False),
    "h_target": ("mhs98_target_128.png", (1, 1, 1, 1), "OPAQUE", False),
    "h_notes": ("mhs98_notes_128.png", (1, 1, 1, 1), "OPAQUE", False),
    "h_goods": ("mhs98_goods_128.png", (1, 1, 1, 1), "OPAQUE", False),
    "h_cloth": ("mhs98_cloth_128.png", (1, 1, 1, 1), "OPAQUE", True),
    "h_hide": ("mhs98_hide_128.png", (1, 1, 1, 1), "MASK", True),
})
for _s in SEF: M.MATS["h_rune%d" % _s] = ("mhs98_rune_s%d_64.png" % _s, (1, 1, 1, 1), "OPAQUE", False)
M.GLOW.update({"h_crystal": 0.9, "h_ley": 0.5, "h_ember": 0.8, "t98glow": 0.6})
for _s in SEF: M.GLOW["h_rune%d" % _s] = 0.4

_made = set()
def ensure_tex(fn):
    """Write a texture into this world's oztex/ once (hub, '98 kit or sites kit); base-world textures already exist."""
    if fn in _made: return
    _made.add(fn)
    p = os.path.join(M.TEXDIR, fn)
    if fn in HUB_TEX: M.save_png(p, A98._precomp(HUB_TEX[fn](), HUB_GAMMA.get(fn, A98.GAMMA_DEFAULT)))
    elif fn in A98.TEXTURES: M.save_png(p, A98._precomp(A98.TEXTURES[fn](), A98.GAMMA.get(fn, A98.GAMMA_DEFAULT)))
    elif fn in S98.TEXTURES: M.save_png(p, A98._precomp(S98.TEXTURES[fn](), S98.GAMMA.get(fn, A98.GAMMA_DEFAULT)))

def regh(name, mb):
    for mat in mb.sub: ensure_tex(M.MATS[mat][0])
    return M.reg(name, mb)

def tex_rel(fn):
    ensure_tex(fn); return "%s/oztex/%s" % (WREL, fn)

# ================================================================================================ geometry helpers
def post(mb, mat, x, y, z0, z1, r=0.14):
    cube(mb, mat, x - r, y - r, z0, x + r, y + r, z1)

def beam(mb, mat, a, b, r=0.12):
    """Square timber between two points (any direction)."""
    M.tube(mb, mat, a, b, r * 1.41, r * 1.41, sides=4, cap0=True, cap1=True, vrep=0.5, rot=45.0)

def slab_quad(mb, mat, a, b, c, d, uvs=0.25, both=True):
    """Planar quad with projected UVs; `both` adds the back face (roofs and awnings seen from below)."""
    pts = [np.array(p, float) for p in (a, b, c, d)]
    e1 = pts[1] - pts[0]; e2 = pts[3] - pts[0]
    L1, L2 = np.linalg.norm(e1), np.linalg.norm(e2)
    mb.quad(mat, pts[0], pts[1], pts[2], pts[3], (0, 0), (L1 * uvs, L2 * uvs))
    if both: mb.quad(mat, pts[0], pts[3], pts[2], pts[1], (0, 0), (L2 * uvs, L1 * uvs))

def bipyramid(mb, mat, c, r, h0, h1, sides=6, rot=0.0, lean=(0.0, 0.0)):
    """Crystal: a ring of `sides` points at height h0 (radius r) between a bottom tip at c and a top tip at h1."""
    c = np.array(c, float); top = c + V(lean[0], lean[1], h1); bot = c + V(0, 0, 0)
    ring = [c + V(math.cos(rot + 2 * math.pi * i / sides) * r + lean[0] * h0 / h1, math.sin(rot + 2 * math.pi * i / sides) * r + lean[1] * h0 / h1, h0)
            for i in range(sides)]
    for i in range(sides):
        a, b = ring[i], ring[(i + 1) % sides]
        mb.tri(mat, a, b, top, (i / sides, 0.6), ((i + 1) / sides, 0.6), ((i + 0.5) / sides, 0.0))
        mb.tri(mat, b, a, bot, ((i + 1) / sides, 0.6), (i / sides, 0.6), ((i + 0.5) / sides, 1.0))

def disc(mb, mat, c, r0, r1, z, seg=32, uvs=0.25):
    """Flat annulus (r0=0: disc) facing up, planar UVs."""
    c = V(c[0], c[1], 0.0)
    for i in range(seg):
        a0, a1 = 2 * math.pi * i / seg, 2 * math.pi * (i + 1) / seg
        p = [c + V(math.cos(a) * r, math.sin(a) * r, z) for r, a in ((r0, a0), (r1, a0), (r1, a1), (r0, a1))]
        uv = [(q[0] * uvs, q[1] * uvs) for q in p]
        P, N, U = mb._s(mat)
        for (q, u) in ((p[0], uv[0]), (p[1], uv[1]), (p[2], uv[2]), (p[0], uv[0]), (p[2], uv[2]), (p[3], uv[3])):
            P.append(q); N.append(V(0, 0, 1)); U.append(u)

def octa_tier(mb, mat, c, r, z0, z1, sides=8, uvs=0.25):
    M.frustum_ring(mb, mat, (c[0], c[1]), z0, z1, r, r, sides, rot=math.pi / sides)
    disc(mb, mat, c, 0, r, z1, sides, uvs)

def barrel(mb, x, y, z0=0.0, h=1.1, r=0.42):
    M.frustum_ring(mb, "h_plank", (x, y), z0, z0 + h / 2, r * 0.86, r, 10)
    M.frustum_ring(mb, "h_plank", (x, y), z0 + h / 2, z0 + h, r, r * 0.86, 10)
    disc(mb, "h_plank", (x, y), 0, r * 0.86, z0 + h, 10)
    for zz in (z0 + 0.15, z0 + h - 0.15):
        M.frustum_ring(mb, "k98iron", (x, y), zz - 0.04, zz + 0.04, r * 0.92 + 0.02, r * 0.92 + 0.02, 10)

def crate(mb, x, y, z0=0.0, s=0.9, yaw=0.0):
    cube(mb, "h_plank", x - s / 2, y - s / 2, z0, x + s / 2, y + s / 2, z0 + s, yaw=yaw, pivot=(x, y))

def lantern(mb, x, y, z):
    cube(mb, "k98iron", x - 0.18, y - 0.18, z - 0.25, x + 0.18, y + 0.18, z - 0.2)
    bipyramid(mb, "h_ember", (x, y, z - 0.22), 0.14, 0.18, 0.4, sides=4)
    cube(mb, "k98iron", x - 0.2, y - 0.2, z + 0.18, x + 0.2, y + 0.2, z + 0.24)

# ================================================================================================ the spire
def build_spire():
    mb = MB("mhs_spire"); rng = np.random.RandomState(5)
    for r, z0, z1 in ((7.0, -1.2, 0.45), (5.4, 0.45, 0.9), (3.9, 0.9, 1.35)):
        octa_tier(mb, "k98stone", (0, 0), r, z0, z1)
    for i in range(8):                                                     # rune inlays round the top tier
        a = 2 * math.pi * (i + 0.5) / 8
        x, y = math.cos(a) * 3.0, math.sin(a) * 3.0
        cube(mb, "h_rune2", x - 0.35, y - 0.35, 1.35, x + 0.35, y + 0.35, 1.38, yaw=math.degrees(a), pivot=(x, y))
    bipyramid(mb, "h_crystal", (0, 0, 0.3), 1.9, 5.0, 17.5, sides=6, rot=0.3)
    for i in range(7):                                                     # satellite shards
        a = 2 * math.pi * i / 7 + rng.uniform(-0.2, 0.2); d = rng.uniform(2.2, 3.4)
        h = rng.uniform(2.2, 5.5); lean = (math.cos(a) * h * 0.35, math.sin(a) * h * 0.35)
        bipyramid(mb, "h_crystal", (math.cos(a) * d, math.sin(a) * d, 1.0), h * 0.16, h * 0.3, h, sides=5, rot=a, lean=lean)
    for i in range(4):                                                     # four hanging braziers on the outer tier
        a = 2 * math.pi * (i + 0.125) / 4; x, y = math.cos(a) * 6.1, math.sin(a) * 6.1
        post(mb, "k98iron", x, y, 0.45, 2.6, 0.08)
        M.frustum_ring(mb, "k98iron", (x, y), 2.4, 2.8, 0.25, 0.45, 8)
        disc(mb, "h_ember", (x, y), 0, 0.4, 2.7, 8)
    A98.project_uv(mb, ["k98stone"], 0.22)
    return mb

def build_lectern():
    """The Herald's lectern: a stone pulpit with an open book and a crystal lamp (quest NPC spot)."""
    mb = MB("mhs_lectern")
    octa_tier(mb, "k98stone", (0, 0), 1.6, 0, 0.3)
    M.frustum_ring(mb, "k98stone", (0, 0), 0.3, 1.15, 0.35, 0.28, 6)
    cube(mb, "k98stone", -0.6, -0.45, 1.15, 0.6, 0.45, 1.3, yaw=0)
    slab_quad(mb, "h_notes", V(-0.55, -0.35, 1.33), V(0.55, -0.35, 1.33), V(0.55, 0.3, 1.45), V(-0.55, 0.3, 1.45), 0.9, both=False)
    post(mb, "k98iron", 0.9, 0.5, 0.3, 2.3, 0.05)
    bipyramid(mb, "h_crystal", (0.9, 0.5, 2.25), 0.16, 0.25, 0.7, sides=5)
    A98.project_uv(mb, ["k98stone"], 0.3)
    return mb

# ================================================================================================ market
def build_stall(name, awn, seed):
    """Market stall 4 x 2.6: counter, back shelf, four posts, sloping striped awning, goods. Front faces local -y."""
    mb = MB(name); rng = np.random.RandomState(seed)
    W, D = 4.0, 2.6
    for x in (-W / 2, W / 2):
        post(mb, "h_timber", x, -D / 2, 0, 2.7); post(mb, "h_timber", x, D / 2, 0, 3.2)
    cube(mb, "h_plank", -W / 2 + 0.1, -D / 2 + 0.05, 0, W / 2 - 0.1, -D / 2 + 0.6, 1.0)            # counter
    cube(mb, "h_timber", -W / 2, -D / 2 - 0.05, 1.0, W / 2, -D / 2 + 0.7, 1.08)
    slab_quad(mb, "h_goods", V(-W / 2 + 0.2, -D / 2 + 0.05, 1.09), V(W / 2 - 0.2, -D / 2 + 0.05, 1.09),
              V(W / 2 - 0.2, -D / 2 + 0.65, 1.09), V(-W / 2 + 0.2, -D / 2 + 0.65, 1.09), 0.3, both=False)
    for k in range(3):                                                    # back shelves with goods
        z = 0.5 + k * 0.7
        cube(mb, "h_plank", -W / 2 + 0.1, D / 2 - 0.5, z, W / 2 - 0.1, D / 2 - 0.1, z + 0.06)
        slab_quad(mb, "h_goods", V(-W / 2 + 0.15, D / 2 - 0.45, z + 0.07), V(W / 2 - 0.15, D / 2 - 0.45, z + 0.07),
                  V(W / 2 - 0.15, D / 2 - 0.45, z + 0.5), V(-W / 2 + 0.15, D / 2 - 0.45, z + 0.5), 0.3, both=False)
    slab_quad(mb, awn, V(-W / 2 - 0.3, -D / 2 - 0.9, 2.5), V(W / 2 + 0.3, -D / 2 - 0.9, 2.5),
              V(W / 2 + 0.3, D / 2 + 0.1, 3.35), V(-W / 2 - 0.3, D / 2 + 0.1, 3.35), 0.25)
    slab_quad(mb, awn, V(-W / 2 - 0.3, -D / 2 - 0.9, 2.15), V(W / 2 + 0.3, -D / 2 - 0.9, 2.15),
              V(W / 2 + 0.3, -D / 2 - 0.9, 2.5), V(-W / 2 - 0.3, -D / 2 - 0.9, 2.5), 0.25)              # valance
    for x in (-W / 2 + 0.4, W / 2 - 0.4):                                 # crates and a barrel beside it
        if rng.rand() < 0.6: crate(mb, x + rng.choice([-1, 1]) * 0.5 + (W / 2 + 0.2) * np.sign(x), rng.uniform(-0.6, 0.6), 0, 0.7, rng.uniform(0, 40))
    barrel(mb, W / 2 + 0.6, D / 2 - 0.3)
    lantern(mb, -W / 2, -D / 2 - 0.2, 2.45)
    A98.project_uv(mb, ["h_timber", "h_plank"], 0.35)
    return mb

def build_fountain():
    """Octagonal basin with a crystal on a pedestal instead of a jet; the water film is a brush."""
    mb = MB("mhs_fountain")
    M.frustum_ring(mb, "k98stone", (0, 0), -0.4, 0.75, 3.4, 3.4, 8, rot=math.pi / 8)
    M.frustum_ring(mb, "k98stone", (0, 0), 0.75, 0.9, 3.6, 3.6, 8, rot=math.pi / 8)
    disc(mb, "k98stone", (0, 0), 2.9, 3.6, 0.9, 8)
    M.frustum_ring(mb, "k98stone", (0, 0), 0.0, 0.6, 2.9, 2.9, 8, rot=math.pi / 8)               # inner wall (seen from the water)
    M.frustum_ring(mb, "k98stone", (0, 0), 0.0, 2.2, 0.55, 0.45, 8)
    octa_tier(mb, "k98stone", (0, 0), 0.8, 2.2, 2.45)
    bipyramid(mb, "h_crystal", (0, 0, 2.4), 0.55, 1.2, 3.6, sides=6)
    A98.project_uv(mb, ["k98stone"], 0.3)
    return mb

def build_banner(name, band):
    """Pole with crossbar and a swallow-tailed cloth; band 0..3 selects the cloth on the banner sheet."""
    mb = MB(name)
    M.tube(mb, "h_timber", V(0, 0, 0), V(0, 0, 5.0), 0.09, 0.07, sides=6, vrep=0.5)
    beam(mb, "h_timber", V(-0.75, 0, 4.6), V(0.75, 0, 4.6), 0.05)
    bipyramid(mb, "k98iron", (0, 0, 4.95), 0.08, 0.1, 0.4, sides=4)
    u0, u1 = band / 4.0 + 0.005, (band + 1) / 4.0 - 0.005
    P, N, U = mb._s("h_banner")
    a, b, c, d = V(-0.7, 0.02, 4.55), V(0.7, 0.02, 4.55), V(0.7, 0.0, 1.9), V(-0.7, 0.0, 1.9)
    for p, uv in ((a, (u0, 0)), (b, (u1, 0)), (c, (u1, 1)), (a, (u0, 0)), (c, (u1, 1)), (d, (u0, 1))):
        P.append(p); N.append(V(0, -1, 0)); U.append(uv)
    return mb

# ================================================================================================ forge
def build_forge():
    """Open smithy 11 x 8 (local x across, entrance local -y): back + side half-walls, timber frame, slate roof,
    hearth with coals and a tall chimney, anvil, quench trough, grindstone, weapon rack, coal heap."""
    mb = MB("mhs_forge"); rng = np.random.RandomState(9)
    W, D = 11.0, 8.0; x0, x1, y0, y1 = -W / 2, W / 2, -D / 2, D / 2
    cube(mb, "k98stone", x0, y1 - 0.6, 0, x1, y1, 2.2)                                    # back wall
    for sx in (x0, x1 - 0.6):
        cube(mb, "k98stone", sx, y0 + 2.0, 0, sx + 0.6, y1, 1.2)                         # side half-walls
    for x in (x0 + 0.3, 0, x1 - 0.3):
        for y in (y0 + 0.3, y1 - 0.3):
            post(mb, "h_timber", x, y, 0, 3.8 if y < 0 else 4.4, 0.2)
    for y in (y0 + 0.3, y1 - 0.3):
        beam(mb, "h_timber", V(x0, y, 3.8 if y < 0 else 4.4), V(x1, y, 3.8 if y < 0 else 4.4), 0.17)
    for x in (x0 + 0.3, 0, x1 - 0.3):
        beam(mb, "h_timber", V(x, y0 + 0.3, 3.8), V(x, y1 - 0.3, 4.4), 0.15)
    # single-pitch slate roof (low at the front) with overhang
    slab_quad(mb, "k98slate", V(x0 - 0.6, y0 - 0.9, 3.75), V(x1 + 0.6, y0 - 0.9, 3.75), V(x1 + 0.6, y1 + 0.5, 4.75), V(x0 - 0.6, y1 + 0.5, 4.75), 0.3)
    # hearth against the back wall, left of centre, and its chimney through the roof
    hx = -2.6
    cube(mb, "k98stone", hx - 1.6, y1 - 2.6, 0, hx + 1.6, y1 - 0.6, 1.0)
    cube(mb, "k98moss", hx - 1.7, y1 - 2.7, 1.0, hx + 1.7, y1 - 0.5, 1.12)
    disc(mb, "h_ember", (hx, y1 - 1.6), 0, 0.95, 1.13, 10)
    cube(mb, "k98stone", hx - 1.3, y1 - 1.2, 1.12, hx + 1.3, y1 - 0.6, 2.6)
    M.frustum_ring(mb, "k98stone", (hx, y1 - 1.3), 2.6, 3.6, 1.2, 0.8, 4, rot=math.pi / 4)
    cube(mb, "k98stone", hx - 0.6, y1 - 1.9, 3.6, hx + 0.6, y1 - 0.7, 7.4)
    cube(mb, "k98moss", hx - 0.7, y1 - 2.0, 7.4, hx + 0.7, y1 - 0.6, 7.6)
    # bellows (leather wedge) beside the hearth
    slab_quad(mb, "h_hide", V(hx + 1.8, y1 - 2.0, 0.6), V(hx + 2.9, y1 - 2.0, 0.6), V(hx + 2.9, y1 - 1.0, 0.95), V(hx + 1.8, y1 - 1.0, 0.95), 0.6)
    # anvil on a stump
    M.frustum_ring(mb, "h_timber", (0.6, -0.6), 0, 0.7, 0.45, 0.4, 8); disc(mb, "h_timber", (0.6, -0.6), 0, 0.4, 0.7, 8)
    cube(mb, "k98iron", 0.3, -0.8, 0.7, 0.9, -0.4, 0.85); cube(mb, "k98iron", 0.1, -0.85, 0.85, 1.3, -0.35, 1.05)
    bipyramid(mb, "k98iron", (1.3, -0.6, 0.85), 0.18, 0.1, 0.2, sides=4)
    # quench trough (water is a brush)
    cube(mb, "h_plank", 2.2, -2.2, 0, 4.2, -1.3, 0.75)
    # grindstone
    M.tube(mb, "k98stone", V(3.6, 1.6, 0.9), V(3.9, 1.6, 0.9), 0.6, 0.6, sides=12, cap0=True, cap1=True)
    for x in (3.4, 4.1): post(mb, "h_timber", x, 1.6, 0, 0.95, 0.07)
    # weapon rack on the right half-wall
    for k in range(5):
        x = 1.0 + k * 0.6
        beam(mb, "k98iron", V(x, y1 - 0.75, 0.2), V(x + 0.1, y1 - 0.85, 2.0), 0.035)
        bipyramid(mb, "k98iron", (x + 0.1, y1 - 0.85, 2.0), 0.08, 0.05, 0.3, sides=4)
    beam(mb, "h_timber", V(0.7, y1 - 0.8, 1.5), V(4.0, y1 - 0.8, 1.5), 0.05)
    # coal heap, barrels, crates
    A98.blob(mb, "h_ember", V(-5.0, y1 - 1.0, 0.0), 0.9, 0.45, 7, uvs=0.5, sub=1) if hasattr(A98, "blob") else None
    barrel(mb, -4.8, y0 + 1.0); barrel(mb, -4.0, y0 + 0.8); crate(mb, 4.6, y0 + 1.0, 0, 0.8, 20)
    lantern(mb, 0, y0 + 0.3, 3.5)
    A98.project_uv(mb, ["k98stone", "k98moss", "h_timber", "h_plank"], 0.28)
    return mb

# ================================================================================================ jobs
def build_jobboard():
    mb = MB("mhs_jobboard")
    for x in (-3.0, 3.0):
        for y in (-1.6, 1.6): post(mb, "h_timber", x, y, 0, 3.3, 0.15)
    slab_quad(mb, "k98slate", V(-3.6, -2.4, 3.2), V(3.6, -2.4, 3.2), V(3.6, 0, 4.2), V(-3.6, 0, 4.2), 0.3)
    slab_quad(mb, "k98slate", V(-3.6, 0, 4.2), V(3.6, 0, 4.2), V(3.6, 2.4, 3.2), V(-3.6, 2.4, 3.2), 0.3)
    for sx in (-1, 1):                                                    # two boards back to back on the ridge line
        cx = sx * 1.4
        post(mb, "h_timber", cx - 1.1, 0, 0, 2.6, 0.08); post(mb, "h_timber", cx + 1.1, 0, 0, 2.6, 0.08)
        cube(mb, "h_plank", cx - 1.15, -0.06, 0.9, cx + 1.15, 0.06, 2.4)
        slab_quad(mb, "h_notes", V(cx - 1.05, -0.07, 0.95), V(cx + 1.05, -0.07, 0.95), V(cx + 1.05, -0.07, 2.35), V(cx - 1.05, -0.07, 2.35), 0.7, both=False)
        slab_quad(mb, "h_notes", V(cx + 1.05, 0.07, 0.95), V(cx - 1.05, 0.07, 0.95), V(cx - 1.05, 0.07, 2.35), V(cx + 1.05, 0.07, 2.35), 0.7, both=False)
    cube(mb, "h_plank", -1.4, -4.2, 0.85, 1.4, -3.4, 0.95)                # contract desk in front
    for x in (-1.25, 1.25):
        for y in (-4.05, -3.55): post(mb, "h_timber", x, y, 0, 0.85, 0.05)
    slab_quad(mb, "h_notes", V(-0.5, -4.0, 0.96), V(0.4, -4.0, 0.96), V(0.4, -3.6, 0.96), V(-0.5, -3.6, 0.96), 1.5, both=False)
    crate(mb, 2.2, -3.6, 0, 0.7, 10); crate(mb, 2.3, -3.5, 0.7, 0.55, 35)
    lantern(mb, 0, -1.6, 3.1)
    A98.project_uv(mb, ["h_timber", "h_plank"], 0.35)
    return mb

# ================================================================================================ skills
def build_dummy(mb, x, y, yaw):
    post(mb, "h_timber", x, y, 0, 2.1, 0.08)
    beam(mb, "h_timber", V(x + math.cos(math.radians(yaw)) * -0.7, y + math.sin(math.radians(yaw)) * -0.7, 1.55),
         V(x + math.cos(math.radians(yaw)) * 0.7, y + math.sin(math.radians(yaw)) * 0.7, 1.55), 0.05)
    M.frustum_ring(mb, "h_straw", (x, y), 0.8, 1.7, 0.32, 0.36, 8)
    disc(mb, "h_straw", (x, y), 0, 0.36, 1.7, 8)
    A98.blob(mb, "h_straw", V(x, y, 1.95), 0.24, 1.0, 11, uvs=0.6, sub=1)

def build_target(mb, x, y, yaw):
    a = math.radians(yaw); f = V(-math.sin(a), math.cos(a), 0); r = V(math.cos(a), math.sin(a), 0)
    for s in (-1, 1): beam(mb, "h_timber", V(x, y, 0) + r * s * 0.6 + f * 0.25, V(x, y, 1.9) + r * s * 0.35 - f * 0.1, 0.05)
    beam(mb, "h_timber", V(x, y, 0) - f * 0.8, V(x, y, 1.7) - f * 0.05, 0.05)
    c = V(x, y, 1.25) - f * 0.0
    M.tube(mb, "h_straw", c - f * 0.12, c + f * 0.12, 0.75, 0.75, sides=14, cap0=False, cap1=False)
    P, N, U = mb._s("h_target")                                            # painted face toward -f
    seg = 14; ctr = c - f * 0.13
    for i in range(seg):
        a0, a1 = 2 * math.pi * i / seg, 2 * math.pi * (i + 1) / seg
        p0 = ctr + (r * math.cos(a0) + V(0, 0, math.sin(a0))) * 0.75; p1 = ctr + (r * math.cos(a1) + V(0, 0, math.sin(a1))) * 0.75
        for q, uv in ((ctr, (0.5, 0.5)), (p1, (0.5 + 0.5 * math.cos(a1), 0.5 - 0.5 * math.sin(a1))), (p0, (0.5 + 0.5 * math.cos(a0), 0.5 - 0.5 * math.sin(a0)))):
            P.append(q); N.append(-f); U.append(uv)

def build_skills():
    """Hall of Disciplines (local frame, entrance -y, 36 x 40): sparring ring, dummies, archery butts, racks,
    a stone dais with five skill steles (one per discipline colour)."""
    mb = MB("mhs_skills"); rng = np.random.RandomState(21)
    # sparring ring: low stone kerb, posts and rope beams
    rc = (0.0, -4.0); R = 6.5
    M.frustum_ring(mb, "k98stone", (rc[0], rc[1]), -0.2, 0.35, R + 0.4, R + 0.4, 24)
    M.frustum_ring(mb, "k98stone", (rc[0], rc[1]), -0.2, 0.35, R, R, 24)
    disc(mb, "k98stone", rc, R, R + 0.4, 0.35, 24)
    for i in range(12):
        a = 2 * math.pi * i / 12; x, y = rc[0] + math.cos(a) * (R + 0.2), rc[1] + math.sin(a) * (R + 0.2)
        if abs(math.degrees(a) - 270) < 20: continue                     # opening toward the entrance
        post(mb, "h_timber", x, y, 0.3, 1.6, 0.1)
        a2 = 2 * math.pi * (i + 1) / 12
        if abs(math.degrees(a2) % 360 - 270) < 20: continue
        x2, y2 = rc[0] + math.cos(a2) * (R + 0.2), rc[1] + math.sin(a2) * (R + 0.2)
        beam(mb, "h_straw", V(x, y, 1.35), V(x2, y2, 1.35), 0.04)
    for i in range(5):                                                    # dummy line on the west side
        build_dummy(mb, -13.0, -14.0 + i * 4.2, 0)
    for i in range(4):                                                    # archery butts on the east side, facing west
        build_target(mb, 14.5, -12.0 + i * 5.0, 90)
    for i in range(3):                                                    # shooting marks
        cube(mb, "h_timber", 4.5, -11.0 + i * 6.0, 0, 5.0, -9.5 + i * 6.0, 0.12)
    for k in range(2):                                                    # weapon racks
        y = 4.0 + k * 5.0
        beam(mb, "h_timber", V(-15.5, y - 1.2, 1.2), V(-15.5, y + 1.2, 1.2), 0.06)
        for j in range(6):
            yy = y - 1.0 + j * 0.4
            beam(mb, "h_timber" if j % 2 else "k98iron", V(-15.3, yy, 0.0), V(-15.7, yy, 2.1), 0.035)
    # skill dais at the back (local +y): 3 steps, five steles in an arc
    cube(mb, "k98stone", -9.0, 10.0, -0.4, 9.0, 18.0, 0.4); cube(mb, "k98stone", -7.5, 11.5, 0.4, 7.5, 18.0, 0.8)
    cube(mb, "k98moss", -9.05, 9.95, 0.38, 9.05, 10.4, 0.42)
    for i, s in enumerate((1, 2, 3, 4, 5)):
        a = math.radians(150 - i * 30); x, y = math.cos(a) * 6.0, 13.0 + math.sin(a) * 3.0
        cube(mb, "k98stone", x - 0.6, y - 0.35, 0.8, x + 0.6, y + 0.35, 4.3, yaw=math.degrees(a) - 90, pivot=(x, y))
        cube(mb, "h_rune%d" % s, x - 0.32, y - 0.38, 1.3, x + 0.32, y - 0.34, 3.9, yaw=math.degrees(a) - 90, pivot=(x, y))
        bipyramid(mb, "h_crystal", (x, y, 4.3), 0.3, 0.4, 1.1, sides=4)
    A98.project_uv(mb, ["k98stone", "k98moss", "h_timber"], 0.3)
    return mb

# ================================================================================================ artisans
def build_craft():
    """Artisans' Row (local frame, entrance -y, 36 x 26): one long lean-to shed along the back with five open bays -
    alchemy, tailoring, carpentry, tannery, cooking - each with its own bench and tools."""
    mb = MB("mhs_craft"); rng = np.random.RandomState(33)
    L, y0, y1 = 32.0, 4.0, 10.0
    cube(mb, "k98stone", -L / 2, y1 - 0.5, 0, L / 2, y1, 2.0)                             # back wall
    for i in range(6):
        x = -L / 2 + i * L / 5
        post(mb, "h_timber", x, y0, 0, 3.6, 0.18); post(mb, "h_timber", x, y1 - 0.25, 2.0, 4.6, 0.18)
        beam(mb, "h_timber", V(x, y0, 3.6), V(x, y1 - 0.25, 4.6), 0.14)
        if 0 < i < 5: cube(mb, "h_plank", x - 0.06, y0 + 1.5, 0, x + 0.06, y1 - 0.5, 1.9)  # bay partitions
    beam(mb, "h_timber", V(-L / 2, y0, 3.6), V(L / 2, y0, 3.6), 0.16)
    slab_quad(mb, "k98slate", V(-L / 2 - 0.6, y0 - 1.2, 3.4), V(L / 2 + 0.6, y0 - 1.2, 3.4), V(L / 2 + 0.6, y1 + 0.4, 4.8), V(-L / 2 - 0.6, y1 + 0.4, 4.8), 0.3)
    bay = lambda i: -L / 2 + (i + 0.5) * L / 5
    # 1 alchemy: bench with glowing flasks, cauldron over embers, herb drying line
    bx = bay(0)
    cube(mb, "h_plank", bx - 2.2, y1 - 1.6, 0.85, bx + 2.2, y1 - 0.6, 0.95)
    for x in (bx - 2.0, bx + 2.0): post(mb, "h_timber", x, y1 - 1.1, 0, 0.85, 0.06)
    for k in range(6):
        bipyramid(mb, "h_crystal", (bx - 1.6 + k * 0.6, y1 - 1.1, 0.95), 0.12, 0.12, 0.45, sides=5)
    M.frustum_ring(mb, "k98iron", (bx, y0 + 1.0), 0.35, 1.0, 0.55, 0.7, 12); disc(mb, "A_green" if False else "h_crystal", (bx, y0 + 1.0), 0, 0.62, 0.92, 12)
    for a in (0, 120, 240):
        r_ = math.radians(a); beam(mb, "k98iron", V(bx + math.cos(r_) * 0.9, y0 + 1.0 + math.sin(r_) * 0.9, 0), V(bx, y0 + 1.0, 1.7), 0.03)
    disc(mb, "h_ember", (bx, y0 + 1.0), 0, 0.45, 0.06, 8)
    beam(mb, "h_timber", V(bx - 2.2, y0 + 0.2, 2.8), V(bx + 2.2, y0 + 0.2, 2.8), 0.03)
    for k in range(7): A98.card_clump(mb, "c98fern", V(bx - 1.9 + k * 0.62, y0 + 0.2, 2.45), 0.3, rng, cards=2)
    # 2 tailoring: loom frame with cloth, bolts of cloth
    bx = bay(1)
    for x in (bx - 1.4, bx + 1.4):
        post(mb, "h_timber", x, y1 - 2.2, 0, 2.2, 0.08); post(mb, "h_timber", x, y1 - 1.0, 0, 2.2, 0.08)
    for z in (0.7, 2.1): beam(mb, "h_timber", V(bx - 1.5, y1 - 1.6, z), V(bx + 1.5, y1 - 1.6, z), 0.06)
    slab_quad(mb, "h_cloth", V(bx - 1.3, y1 - 1.6, 0.75), V(bx + 1.3, y1 - 1.6, 0.75), V(bx + 1.3, y1 - 1.6, 2.05), V(bx - 1.3, y1 - 1.6, 2.05), 0.6)
    for k in range(4):
        M.tube(mb, "h_cloth", V(bx - 1.6 + k * 0.5, y0 + 0.8, 0.22), V(bx - 1.6 + k * 0.5, y0 + 2.0, 0.22), 0.22, 0.22, sides=8, cap0=True, cap1=True)
    # 3 carpentry: workbench, sawhorse with a log, plank stack
    bx = bay(2)
    cube(mb, "h_plank", bx - 1.8, y1 - 1.7, 0.85, bx + 1.8, y1 - 0.8, 1.0)
    for x in (bx - 1.6, bx + 1.6): post(mb, "h_timber", x, y1 - 1.25, 0, 0.85, 0.08)
    for s in (-1, 1):
        beam(mb, "h_timber", V(bx - 0.9 + s * 0.3, y0 + 1.5, 0), V(bx - 0.9, y0 + 1.5, 0.9), 0.05)
        beam(mb, "h_timber", V(bx + 0.9 + s * 0.3, y0 + 1.5, 0), V(bx + 0.9, y0 + 1.5, 0.9), 0.05)
    M.tube(mb, "b98bark", V(bx - 1.5, y0 + 1.5, 1.1), V(bx + 1.5, y0 + 1.5, 1.1), 0.3, 0.28, sides=8, cap0=True, cap1=True)
    for k in range(5): cube(mb, "h_plank", bx + 0.5, y1 - 3.4 + k * 0.0, k * 0.12, bx + 2.3, y1 - 2.6, k * 0.12 + 0.1, yaw=k * 3, pivot=(bx + 1.4, y1 - 3.0))
    # 4 tannery: two drying frames with hides, a soaking tub
    bx = bay(3)
    for fx in (bx - 1.0, bx + 1.0):
        for x in (fx - 0.8, fx + 0.8): post(mb, "h_timber", x, y1 - 1.5, 0, 2.2, 0.06)
        beam(mb, "h_timber", V(fx - 0.9, y1 - 1.5, 2.1), V(fx + 0.9, y1 - 1.5, 2.1), 0.05)
        slab_quad(mb, "h_hide", V(fx - 0.7, y1 - 1.5, 0.6), V(fx + 0.7, y1 - 1.5, 0.6), V(fx + 0.7, y1 - 1.5, 2.0), V(fx - 0.7, y1 - 1.5, 2.0), 0.7)
    barrel(mb, bx, y0 + 1.2, 0, 0.8, 0.7)
    # 5 cooking: hearth with a spit, table, pots
    bx = bay(4)
    octa_tier(mb, "k98stone", (bx, y0 + 1.4), 0.9, 0, 0.35)
    disc(mb, "h_ember", (bx, y0 + 1.4), 0, 0.6, 0.36, 8)
    for s in (-1, 1): beam(mb, "k98iron", V(bx + s * 0.9, y0 + 1.4, 0.35), V(bx + s * 0.9, y0 + 1.4, 1.2), 0.03)
    beam(mb, "k98iron", V(bx - 1.0, y0 + 1.4, 1.15), V(bx + 1.0, y0 + 1.4, 1.15), 0.025)
    cube(mb, "h_plank", bx - 1.5, y1 - 1.6, 0.8, bx + 1.5, y1 - 0.8, 0.9)
    for x in (bx - 1.3, bx + 1.3): post(mb, "h_timber", x, y1 - 1.2, 0, 0.8, 0.06)
    for k in range(3): M.frustum_ring(mb, "k98iron", (bx - 0.9 + k * 0.9, y1 - 1.2), 0.9, 1.25, 0.25, 0.3, 8)
    for x in (-L / 2 + 0.4, L / 2 - 0.4): lantern(mb, x, y0 - 0.2, 3.1)
    barrel(mb, -L / 2 - 1.0, y0 + 1.0); crate(mb, L / 2 + 1.0, y0 + 1.0, 0, 0.9, 15); crate(mb, L / 2 + 1.2, y0 + 2.2, 0, 0.7, 40)
    A98.project_uv(mb, ["k98stone", "h_timber", "h_plank"], 0.3)
    return mb

# ================================================================================================ portal rings
def build_arch(mb, ang, R, sef, seed):
    """One portal arch on a ring at angle `ang` (radians, local frame), opening facing the ring centre:
    two rune pillars, a pointed stone head, a stepped plinth."""
    rng = np.random.RandomState(seed)
    c = V(math.cos(ang) * R, math.sin(ang) * R, 0); t = V(-math.sin(ang), math.cos(ang), 0); n = V(math.cos(ang), math.sin(ang), 0)
    yaw = math.degrees(ang) + 90.0
    def lc(u, v): return (c + t * u + n * v)
    for u in (-2.0, 2.0):
        p = lc(u, 0)
        cube(mb, "k98stone", p[0] - 0.45, p[1] - 0.45, 0.3, p[0] + 0.45, p[1] + 0.45, 5.2, yaw=yaw, pivot=(p[0], p[1]))
        q = lc(u, -0.47)
        cube(mb, "h_rune%d" % sef, q[0] - 0.22, q[1] - 0.03, 0.9, q[0] + 0.22, q[1] + 0.03, 4.6, yaw=yaw, pivot=(q[0], q[1]))
        cube(mb, "k98moss", p[0] - 0.55, p[1] - 0.55, 5.2, p[0] + 0.55, p[1] + 0.55, 5.45, yaw=yaw, pivot=(p[0], p[1]))
    # pointed head: two leaning stones meeting above the opening + keystone crystal
    for s in (-1, 1):
        a_ = lc(s * 2.0, 0); b_ = lc(0, 0)
        beam(mb, "k98stone", V(a_[0], a_[1], 5.3), V(b_[0], b_[1], 7.1), 0.34)
    k = lc(0, 0); bipyramid(mb, "h_crystal", (k[0], k[1], 6.6), 0.3, 0.5, 1.6, sides=4)
    p = lc(0, 0.2)
    cube(mb, "k98stone", p[0] - 2.8, p[1] - 0.9, -0.4, p[0] + 2.8, p[1] + 0.9, 0.3, yaw=yaw, pivot=(p[0], p[1]))

def build_ring(name, worlds, coop):
    """Portal ring (local frame, entrance -y): paved disc r 17, inner rune circle, an arch per world at R 17.5
    spanning 300 degrees (the gap faces the entrance), a centre plinth - the Lone Ring has one obelisk crowned by a
    crystal, the Bound Ring two twinned obelisks."""
    mb = MB(name)
    R = 17.5; n = len(worlds)
    for i, (w, sef) in enumerate(worlds):
        a = math.radians(-90 + 30 + i * 300.0 / max(1, n - 1))
        build_arch(mb, a, R, sef, 40 + i)
    disc(mb, "h_flag", (0, 0), 0, 16.2, 0.06, 40, 0.18)
    for s in SEF:                                                          # rune circle: one arc per Sefirah
        P, N, U = mb._s("h_rune%d" % s)
        for j in range(6):
            a0 = math.radians((s - 1) * 72 + j * 12); a1 = math.radians((s - 1) * 72 + (j + 1) * 12)
            pts = [V(math.cos(a) * r, math.sin(a) * r, 0.08) for r, a in ((8.6, a0), (9.2, a0), (9.2, a1), (8.6, a1))]
            for q, uv in ((pts[0], (0, 0)), (pts[1], (1, 0)), (pts[2], (1, 1)), (pts[0], (0, 0)), (pts[2], (1, 1)), (pts[3], (0, 1))):
                P.append(q); N.append(V(0, 0, 1)); U.append(uv)
    octa_tier(mb, "k98stone", (0, 0), 3.2, -0.3, 0.45); octa_tier(mb, "k98stone", (0, 0), 2.3, 0.45, 0.9)
    tops = [(0.0, 0.0)] if not coop else [(-0.9, 0.0), (0.9, 0.0)]
    for (x, y) in tops:
        M.frustum_ring(mb, "k98stone", (x, y), 0.9, 6.5 if not coop else 5.5, 0.6, 0.35, 4, rot=math.pi / 4)
        bipyramid(mb, "h_crystal", (x, y, 6.4 if not coop else 5.4), 0.45, 0.8, 2.6, sides=6)
    if coop: beam(mb, "k98iron", V(-0.9, 0, 4.6), V(0.9, 0, 4.6), 0.06)
    A98.project_uv(mb, ["k98stone", "k98moss"], 0.25)
    return mb

def ring_portals(site, worlds, mode, R=17.5):
    """Trigger boxes behind each veil + the veil brushes (translucent, unlit, panning)."""
    cx, cy, k = HUB_SITES[site][:3]
    g0 = M.ground(cx, cy)
    n = len(worlds); lines = []; brushes = []
    for i, (w, sef) in enumerate(worlds):
        a = math.radians(-90 + 30 + i * 300.0 / max(1, n - 1))
        lx, ly = math.cos(a) * R, math.sin(a) * R
        tx, ty = math.cos(a) * (R + 0.9), math.sin(a) * (R + 0.9)          # trigger just behind the veil
        X, Y = EXT.to_world(site, lx, ly); TX, TY = EXT.to_world(site, tx, ty)
        wang = math.degrees(math.atan2(Y - cy, X - cx))
        rot = -(wang + 90.0)                                                # brush rot is clockwise
        brushes.append("add box %.2f %.2f %.2f 3.6 4.6 0.12 %.1f texPath=%s texScaleU=0.0625 texScaleV=0.0625 flags=%d surfAlpha=0.78 panV=0.12"
                       % (X, Y, g0 + 0.3 + 2.4, rot, tex_rel("mhs98_veil_s%d_128.png" % sef), F_VEIL))
        label = world_label(w)
        lines.append("portal %s %.2f %.2f %.2f %.2f %.2f %.2f bidir requires=%s mode=%s label=%s spawn=start"
                     % (w, TX - 1.1, TY - 1.1, g0 + 0.3, TX + 1.1, TY + 1.1, g0 + 4.6, w, mode, label.replace(" ", "_")))
        # collision for the two pillars
        for u in (-2.0, 2.0):
            px, py = EXT.to_world(site, lx - math.sin(a) * u, ly + math.cos(a) * u)
            brushes.append("add box %.2f %.2f %.2f 1.0 5.4 1.0 0 flags=16" % (px, py, g0 + 2.7))
    return lines, brushes

# ================================================================================================ inn, story circle
def build_terrace():
    """Moonrest Inn terrace: four tables with benches/stools and lantern posts either side of the manor path."""
    mb = MB("mhs_terrace"); rng = np.random.RandomState(51)
    for (x, y) in ((-7.5, -1.5), (-7.0, 3.0), (7.0, -1.5), (7.5, 3.0)):
        cube(mb, "h_plank", x - 1.0, y - 0.6, 0.78, x + 1.0, y + 0.6, 0.86)
        for sx in (-0.85, 0.85):
            for sy in (-0.45, 0.45): post(mb, "h_timber", x + sx, y + sy, 0, 0.78, 0.05)
        for sy in (-1.05, 1.05):
            cube(mb, "h_plank", x - 1.0, y + sy - 0.18, 0.42, x + 1.0, y + sy + 0.18, 0.48)
            for sx in (-0.85, 0.85): post(mb, "h_timber", x + sx, y + sy, 0, 0.42, 0.04)
        for k in range(rng.randint(1, 4)):                                # mugs / plates
            M.frustum_ring(mb, "h_plank", (x + rng.uniform(-0.7, 0.7), y + rng.uniform(-0.35, 0.35)), 0.86, 1.02, 0.07, 0.08, 6)
    for x in (-10.0, 10.0):
        post(mb, "h_timber", x, 0.8, 0, 3.0, 0.08); beam(mb, "h_timber", V(x, 0.8, 2.9), V(x - np.sign(x) * 0.7, 0.8, 2.9), 0.04)
        lantern(mb, x - np.sign(x) * 0.7, 0.8, 2.75)
    barrel(mb, -10.5, 3.5); barrel(mb, -9.7, 4.2); barrel(mb, 10.4, 4.0)
    A98.project_uv(mb, ["h_timber", "h_plank"], 0.35)
    return mb

def build_circle():
    """Storyteller's fire: stone ring, embers, four log benches."""
    mb = MB("mhs_circle"); rng = np.random.RandomState(61)
    for i in range(9):
        a = 2 * math.pi * i / 9
        A98.blob(mb, "k98moss", V(math.cos(a) * 1.0, math.sin(a) * 1.0, 0.0), 0.28, 0.7, 70 + i, uvs=0.5, sub=1)
    disc(mb, "h_ember", (0, 0), 0, 0.8, 0.08, 10)
    for k in range(4):
        a = 2 * math.pi * k / 4 + 0.4; c = V(math.cos(a) * 3.6, math.sin(a) * 3.6, 0.32); t = V(-math.sin(a), math.cos(a), 0)
        M.tube(mb, "b98bark", c - t * 1.3, c + t * 1.3, 0.32, 0.3, sides=8, cap0=True, cap1=True)
    return mb

# ================================================================================================ ley lines
def build_leys(name, routes):
    """Glowing ribbons draped on the terrain (world space, place at 0 0 0); hidden where they pass under a plaza."""
    mb = MB(name)
    for pts in routes:
        sp = M.smooth_poly(pts, 1.2)
        prev = None
        for i in range(len(sp) - 1):
            a, b = sp[i], sp[i + 1]
            d = b - a; L = np.linalg.norm(d)
            if L < 1e-6: continue
            nrm = np.array([-d[1], d[0]]) / L * 0.28
            if any(EXT.in_site(q[0], q[1], -1.0) for q in (a, b)) and not near_spire(a): prev = None; continue
            za, zb = M.ground(a[0], a[1]) + 0.09, M.ground(b[0], b[1]) + 0.09
            pa0, pa1 = V(a[0] - nrm[0], a[1] - nrm[1], za), V(a[0] + nrm[0], a[1] + nrm[1], za)
            pb0, pb1 = V(b[0] - nrm[0], b[1] - nrm[1], zb), V(b[0] + nrm[0], b[1] + nrm[1], zb)
            mb.quad("h_ley", pa1, pa0, pb0, pb1, (0, i * 0.4), (1, (i + 1) * 0.4))
    return mb

def near_spire(p): return math.hypot(p[0] - SPIRE[0], p[1] - SPIRE[1]) < 30

# ================================================================================================ campaign worlds
def campaign_worlds():
    """(world, sefirah) in campaign order, read from GameData/Game/Angels95/Missions/<Sefirah_N_*>/*.ozls."""
    out = []
    for d in sorted(glob.glob(os.path.join(GAMES, "Missions", "Sefirah_*"))):
        sef = int(re.match(r"Sefirah_(\d)", os.path.basename(d)).group(1))
        ms = {}
        for f in glob.glob(os.path.join(d, "*.ozls")):
            t = open(f, encoding="utf-8", errors="ignore").read()
            for m in re.finditer(r'entity\s+"([^"]+)"\s*:\s*mission\s*\{(.*?)\n\}', t, re.S):
                body = m.group(2)
                w = re.search(r"\bworld\s*=\s*(\S+)", body); nx = re.search(r"\bnext\s*=\s*(\S+)", body)
                ms[m.group(1)] = (w.group(1) if w else m.group(1), nx.group(1) if nx else "")
        nexts = {v[1] for v in ms.values()}
        heads = [k for k in ms if k not in nexts] or sorted(ms)
        seen = set(); order = []
        for h in sorted(heads):
            k = h
            while k in ms and k not in seen: seen.add(k); order.append(k); k = ms[k][1]
        order += [k for k in sorted(ms) if k not in seen]
        out += [(ms[k][0], sef) for k in order]
    return out

def world_label(w):
    w = re.sub(r"^Sektor_\d+_", "", w)
    w = re.sub(r"(?<=[a-z])(?=[A-Z])", " ", w.replace("_", " "))
    return re.sub(r"\s+", " ", w).strip()

# ================================================================================================ main assembly
NPC_ANCHORS = []      # (id, x, y, z, yaw, what)
def anchor(site, aid, lx, ly, face_local, what):
    cx, cy, k = HUB_SITES[site][:3] if site in HUB_SITES else (0, 0, 0)
    x, y = EXT.to_world(site, lx, ly) if site in HUB_SITES else (lx, ly)
    z = M.ground(x, y) + (0.12 if site in ("market", "forge", "jobs", "craft") else 0.06 if site.startswith("ring") else 0.0)
    NPC_ANCHORS.append((aid, x, y, z, (face_local + 90.0 * k) % 360, what))

def place_site_mesh(site, name, lx=0.0, ly=0.0, z0=0.0, scale=1.0):
    s = EXT.Site(vars(M), site); s.mesh(name, lx, ly, z0, scale=scale)

def site_box(site, lx, ly, z0, sx, sy, h, tex=None, flags=0, tile=4.0, extra=""):
    s = EXT.Site(vars(M), site)
    s.box(lx, ly, z0, sx, sy, h, tex=(ensure_tex(tex) or tex) if tex else None, tile=tile, flags=flags, extra=extra)

def hub_build():
    W = M.WORLD_LINES; G = vars(M); rng = np.random.RandomState(777)
    hx, hy = SPIRE; zp = M.ground(hx, hy)

    # -- clear the plateau for the spire: scarecrow, dead tree and its glow light; move the centre pickup off the dais
    drop = lambda ln: any(k in ln for k in ("/scarecrow.glb", "/dead_tree_big.glb")) and math.hypot(float(ln.split()[2]) - hx, float(ln.split()[3]) - hy) < 16
    W["mesh"][:] = [ln for ln in W["mesh"] if not drop(ln)]
    M.INST[:] = [i for i in M.INST if not (i[0] in ("scarecrow", "dead_tree_big") and math.hypot(i[1] - hx, i[2] - hy) < 16)]
    W["env"][:] = [ln for ln in W["env"] if not (ln.startswith("light point 49.5 -11.0") or ln.startswith("light point 46.0 -16.0"))]
    # the islets float outside the old +-210 sky zone: grow it (same rules, larger box)
    W["env"][:] = [re.sub(r"^zone sky -210 -210 -10 210 210 90 ", "zone sky -340 -340 -10 340 340 120 ", ln) for ln in W["env"]]
    for key in ("entity",):
        for i, ln in enumerate(W[key]):
            t = ln.split()
            if t and t[0] == "pickup" and math.hypot(float(t[2]) - hx, float(t[3]) - hy) < 7.5:
                a = math.atan2(float(t[3]) - hy, float(t[2]) - hx) if math.hypot(float(t[2]) - hx, float(t[3]) - hy) > 0.5 else math.radians(60)
                nx, ny = hx + math.cos(a) * 9.5, hy + math.sin(a) * 9.5
                t[2], t[3], t[4] = "%.1f" % nx, "%.1f" % ny, "%.2f" % (M.ground(nx, ny) + 1.0)
                W[key][i] = " ".join(t)

    # -- crystal spire
    regh("mhs_spire", build_spire()); M.place("mhs_spire", hx, hy, z=zp)
    W["brush"].append("add cyl %.2f %.2f %.2f 7.0 7.0 1.65 8 0 flags=16" % (hx, hy, zp + 0.45))
    W["brush"].append("add cyl %.2f %.2f %.2f 2.0 2.0 18.0 6 0 flags=16" % (hx, hy, zp + 18.0))
    for z, sc in ((9.0, 3.2), (13.5, 2.2)): M.place("halo_ring_h", hx, hy, scale=sc, z=zp + z)
    for i in range(4):
        a = 2 * math.pi * i / 4 + 0.6; M.place("crystal_float", hx + math.cos(a) * 4.6, hy + math.sin(a) * 4.6, yaw=i * 40, scale=1.3, z=zp + 6.5 + i * 1.3)
    W["env"].append("light point %.1f %.1f %.2f 130 200 255 1.25 42 effect=4" % (hx + 3.4, hy - 2.0, zp + 9.0))
    W["env"].append("light point %.1f %.1f %.2f 255 170 90 0.55 12 effect=2" % (hx + 4.3, hy + 4.3, zp + 3.0))
    W["env"].append(("ParticleEmitter fly %.1f %.1f %.2f " % (hx, hy, zp + 4.0)) + EMIT["fly"])
    regh("mhs_lectern", build_lectern())
    lx, ly = hx + 8.5, hy + 5.0
    M.place("mhs_lectern", lx, ly, yaw=-60.0, z=M.ground(lx, ly))
    W["brush"].append("add cyl %.2f %.2f %.2f 1.6 1.6 1.3 8 0 flags=16" % (lx, ly, M.ground(lx, ly) + 1.3))
    NPC_ANCHORS.append(("herald", lx - 1.6, ly - 0.8, M.ground(lx - 1.6, ly - 0.8), 150.0, "quest giver at the Herald's lectern (spire)"))
    NPC_ANCHORS.append(("spire_keeper", hx - 6.0, hy + 7.5, zp, 300.0, "dialogue NPC on the spire plateau"))

    # -- market
    s = "market"
    site_box(s, 0, -0.5, 0, 34.0, 23.0, 0.12, tex="mhs98_flag_256.png", tile=5.0)
    regh("mhs_fountain", build_fountain()); place_site_mesh(s, "mhs_fountain", 0, 0, 0.12)
    site_box(s, 0, 0, 0.12, 6.0, 6.0, 0.6, tex="spz98_water_256.png", tile=4.0, flags=F_WATER, extra=" surfAlpha=0.85 panU=0.02")
    W["brush"].append(""); W["brush"].pop()
    EXT.Site(G, s).cyl(0, 0, 0.12, 3.6, 0.8, tex="mhs98_flag_256.png", seg=8, flags=F_PROXY)
    for i, awn in enumerate(("h_awnA", "h_awnB", "h_awnC")): regh("mhs_stall_%d" % i, build_stall("mhs_stall_%d" % i, awn, 80 + i))
    stalls = [(-11.0, 6.5, 180), (-4.0, 8.0, 180), (4.0, 8.0, 180), (11.0, 6.5, 180), (-13.5, -4.0, 270), (13.5, -4.0, 90)]
    st = EXT.Site(G, s)
    for i, (x, y, face) in enumerate(stalls):
        face_w = st.facing(x, y, x + math.cos(math.radians(face + 90)), y + math.sin(math.radians(face + 90)))
        st.mesh("mhs_stall_%d" % (i % 3), x, y, 0.12, face=face_w + 180.0)
        st.box(x, y, 0.12, 4.4 if face in (0, 180) else 3.0, 3.0 if face in (0, 180) else 4.4, 1.1, tex=None, flags=F_PROXY)
        fx, fy = x + 2.0 * math.cos(math.radians(face - 90)) * (0 if face in (0, 180) else 1), y + (-2.0 if face == 180 else 0)
        if face == 270: fx, fy = x + 2.0, y
        if face == 90: fx, fy = x - 2.0, y
        anchor(s, "merchant_%d" % (i + 1), fx, fy, {180: 180, 270: 270, 90: 90}[face] - 180, "merchant at market stall %d" % (i + 1))
    for x in (-16.0, 16.0):
        for y in (-11.0, 9.5): st.mesh("lantern_post", x, y, 0.12)
    regh("mhs_banner_0", build_banner("mhs_banner_0", 0))
    for x in (-6.5, 6.5): st.mesh("mhs_banner_0", x, -11.5, 0.12)
    for x, y in ((-8.0, -4.5), (8.0, -4.5)): st.mesh("bench", x, y, 0.12, face=st.facing(x, y, 0, 0))
    st.light(0, 0, 4.5, (150, 210, 255), 0.7, 14); st.light(-9, 5, 3.4, (255, 190, 110), 0.65, 13, effect=2); st.light(9, 5, 3.4, (255, 190, 110), 0.65, 13, effect=2)
    anchor(s, "portal_master", 3.0, -4.0, 180, "Portal Master beside the fountain (route arrival is the south edge)")
    anchor(s, "town_crier", -2.0, -10.0, 0, "dialogue NPC at the market entrance")
    anchor(s, "route_arrival", 0.0, -11.0, 0, "fast-travel arrival point")

    # -- forge
    s = "forge"; st = EXT.Site(G, s)
    site_box(s, 0, 0, 0, 18.0, 18.0, 0.12, tex="mhs98_flag_256.png", tile=5.0)
    regh("mhs_forge", build_forge()); st.mesh("mhs_forge", 0, 2.0, 0.12)
    for (lx_, ly_, sx, sy, h) in ((0, 5.7, 11.0, 0.6, 2.2), (-5.2, 2.9, 0.6, 6.0, 1.2), (5.2, 2.9, 0.6, 6.0, 1.2), (-2.6, 4.4, 3.2, 2.0, 2.6), (3.2, 0.25, 2.0, 0.9, 0.75)):
        st.box(lx_, ly_, 0.12, sx, sy, h, tex=None, flags=F_PROXY)
    st.box(3.2, 0.25, 0.55, 1.8, 0.7, 0.3, tex="spz98_water_256.png", tile=2.0, flags=F_WATER, extra=" surfAlpha=0.85 panU=0.01")
    st.light(-2.6, 2.9, 1.9, (255, 130, 50), 0.95, 12, effect=2); st.light(0.5, -2.0, 3.4, (255, 190, 110), 0.5, 10, effect=2)
    st.emit("smoke", -2.6, 4.7, 8.0, EMIT["smoke"])
    regh("mhs_banner_1", build_banner("mhs_banner_1", 1)); st.mesh("mhs_banner_1", -5.0, -6.5, 0.12); st.mesh("mhs_banner_1", 5.0, -6.5, 0.12)
    anchor(s, "blacksmith", 1.0, -1.6, 180, "blacksmith at the anvil")
    anchor(s, "armorer", -4.0, -1.5, 150, "armorer by the hearth")

    # -- jobs
    s = "jobs"; st = EXT.Site(G, s)
    site_box(s, 0, 0, 0, 12.0, 10.0, 0.12, tex="mhs98_flag_256.png", tile=5.0)
    regh("mhs_jobboard", build_jobboard()); st.mesh("mhs_jobboard", 0, 0.8, 0.12)
    st.box(0, 0.8, 0.12, 5.2, 0.4, 2.5, tex=None, flags=F_PROXY); st.box(0, -2.9, 0.12, 2.8, 0.9, 0.95, tex=None, flags=F_PROXY)
    st.light(0, -0.8, 3.0, (255, 190, 110), 0.55, 10, effect=2)
    anchor(s, "job_clerk", 0.0, -2.0, 180, "job clerk behind the contract desk (jobs TBD)")

    # -- skills
    s = "skills"; st = EXT.Site(G, s)
    site_box(s, 0, 0, 0, 36.0, 40.0, 0.1, tex="mhs98_sand_256.png", tile=6.0)
    regh("mhs_skills", build_skills()); st.mesh("mhs_skills", 0, 0, 0.1)
    st.box(0, 14.0, 0.1, 18.0, 8.0, 0.8, tex=None, flags=F_PROXY)
    for i in range(5): st.box(-13.0, -14.0 + i * 4.2, 0.1, 0.8, 0.8, 2.0, tex=None, flags=F_PROXY)
    for i in range(4): st.box(14.5, -12.0 + i * 5.0, 0.1, 1.2, 1.8, 2.0, tex=None, flags=F_PROXY)
    regh("mhs_banner_2", build_banner("mhs_banner_2", 2))
    for x in (-8.0, 8.0): st.mesh("mhs_banner_2", x, -19.0, 0.1)
    for x in (-17.0, 17.0):
        for y in (-18.0, 18.0): st.mesh("lantern_post", x, y, 0.1)
    st.light(0, 13.0, 5.0, (170, 190, 255), 0.75, 18); st.light(0, -4.0, 4.0, (255, 190, 110), 0.5, 14, effect=2)
    anchor(s, "weapon_trainer", 0.0, -11.5, 0, "weapon trainer at the sparring ring gate")
    anchor(s, "archery_trainer", 7.0, -5.0, 90, "archery trainer on the shooting line")
    anchor(s, "skill_master", 0.0, 12.0, 180, "skill master on the dais (five discipline steles)")
    anchor(s, "sparring_partner", -2.0, -4.0, 90, "sparring partner inside the ring")

    # -- artisans
    s = "craft"; st = EXT.Site(G, s)
    site_box(s, 0, 2.0, 0, 36.0, 22.0, 0.12, tex="mhs98_flag_256.png", tile=5.0)
    regh("mhs_craft", build_craft()); st.mesh("mhs_craft", 0, 0, 0.12)
    st.box(0, 9.75, 0.12, 32.0, 0.5, 2.0, tex=None, flags=F_PROXY)
    regh("mhs_banner_3", build_banner("mhs_banner_3", 3))
    for x in (-10.0, 10.0): st.mesh("mhs_banner_3", x, -9.5, 0.12)
    for i, (what, bx) in enumerate((("alchemist", -12.8), ("tailor", -6.4), ("carpenter", 0.0), ("tanner", 6.4), ("cook", 12.8))):
        anchor(s, what, bx, 6.0 if i != 4 else 7.5, 180, "%s at the %s bay" % (what, ("alchemy", "tailoring", "carpentry", "tannery", "cooking")[i]))
    st.light(-12.8, 5.4, 1.4, (120, 255, 160), 0.5, 9); st.light(12.8, 5.4, 1.2, (255, 130, 50), 0.6, 9, effect=2)
    st.light(0, 2.0, 3.2, (255, 190, 110), 0.55, 15, effect=2)
    st.emit("smoke", 12.8, 5.4, 1.0, EMIT["smoke"])

    # -- portal rings
    worlds = campaign_worlds()
    regh("mhs_ring_sp", build_ring("mhs_ring_sp", worlds, False)); place_site_mesh("ring_sp", "mhs_ring_sp")
    regh("mhs_ring_coop", build_ring("mhs_ring_coop", worlds, True)); place_site_mesh("ring_coop", "mhs_ring_coop")
    portals = []
    for site, mode in (("ring_sp", "sp"), ("ring_coop", "coop")):
        st = EXT.Site(G, site)
        pl, br = ring_portals(site, worlds, mode); portals += pl; W["brush"].extend(br)
        st.cyl(0, 0, -0.3, 3.2, 1.2, tex="mhs98_flag_256.png", seg=8, flags=F_PROXY)
        st.light(0, 0, 7.5, (170, 150, 255) if mode == "sp" else (255, 210, 140), 1.0, 26)
        st.emit("fly", 0, 0, 3.0, EMIT["fly"])
        anchor(site, "ring_warden_%s" % mode, 0.0, -14.0, 0, "%s ring warden at the ring entrance" % ("Lone (single player)" if mode == "sp" else "Bound (co-op)"))
    W["entity"].extend(portals)

    # -- Moonrest Inn terrace (manor), storyteller's fire (grove)
    regh("mhs_terrace", build_terrace())
    tx, ty = M.HOUSE[0], M.HOUSE[1] - 13.5
    M.place("mhs_terrace", tx, ty, z=M.ground(tx, ty))
    for (dx, dy) in ((-7.5, -1.5), (-7.0, 3.0), (7.0, -1.5), (7.5, 3.0)):
        W["brush"].append("add box %.2f %.2f %.2f 2.0 0.9 1.2 0 flags=16" % (tx + dx, ty + dy, M.ground(tx + dx, ty + dy) + 0.45))
    NPC_ANCHORS.append(("innkeeper", tx, ty + 6.0, M.ground(tx, ty + 6.0), 180.0, "innkeeper at the manor door (Moonrest Inn)"))
    NPC_ANCHORS.append(("inn_patron", tx - 7.5, ty - 0.4, M.ground(tx - 7.5, ty - 0.4), 270.0, "patron seated at the terrace (dialogue)"))
    NPC_ANCHORS.append(("bard", tx + 9.0, ty + 1.5, M.ground(tx + 9.0, ty + 1.5), 200.0, "bard by the terrace lantern"))
    regh("mhs_circle", build_circle())
    gx, gy = M.GROVE
    M.place("mhs_circle", gx, gy, z=M.ground(gx, gy))
    W["env"].append("light point %.1f %.1f %.2f 255 150 70 0.7 10 effect=2" % (gx, gy, M.ground(gx, gy) + 0.8))
    W["env"].append(("ParticleEmitter smoke %.1f %.1f %.2f " % (gx, gy, M.ground(gx, gy) + 0.6)) + EMIT["smoke"])
    NPC_ANCHORS.append(("storyteller", gx + 2.4, gy + 2.4, M.ground(gx + 2.4, gy + 2.4), 225.0, "storyteller at the grove fire"))

    # -- signposts, lanterns along the hub paths, crystal clusters on the ley lines
    for (x, y) in ((-28.0, 8.0), (8.0, -30.0), (-44.0, -2.0), (5.0, -84.0), (20.0, 28.0), (-72.0, 36.0), (-76.0, -60.0)):
        M.place("signpost", x + 1.8, y + 1.2, yaw=rng.uniform(0, 360))
    for nm, pts in HUB_PATHS:
        sp = M.smooth_poly(pts, 6.0)
        for i, p in enumerate(sp[1:-1]):
            if i % 2: continue
            M.place("lantern_post", p[0] + 2.2, p[1] + 1.0, yaw=rng.uniform(0, 360))

    # -- ley lines: from the hill skirt to every district and temple
    targets = [(-2.0, 24.0), (6.0, 34.5), (-108.0, 26.0), (-66.0, -82.5), (-4.0, -98.0), (16.0, -98.0), (22.0, 49.0),
               (-30.0, -48.0), EXT.entry("pool"), EXT.entry("dawn"), EXT.entry("obs"), EXT.entry("cloister"), EXT.entry("wings")]
    routes = []
    for (tx_, ty_) in targets:
        a = math.atan2(ty_ - hy, tx_ - hx); start = (hx + math.cos(a) * 5.5, hy + math.sin(a) * 5.5)
        d = math.hypot(tx_ - hx, ty_ - hy); mid = (hx + (tx_ - hx) * 0.5 - math.sin(a) * d * 0.08, hy + (ty_ - hy) * 0.5 + math.cos(a) * d * 0.08)
        routes.append([start, (hx + math.cos(a) * 12, hy + math.sin(a) * 12), mid, (tx_, ty_)])
        for t in (0.35, 0.62, 0.85):                                        # crystal clusters along the line
            p = (hx + (tx_ - hx) * t - math.sin(a) * d * 0.08 * math.sin(t * math.pi) + math.cos(a) * 1.6,
                 hy + (ty_ - hy) * t + math.cos(a) * d * 0.08 * math.sin(t * math.pi) + math.sin(a) * 1.6)
            if not EXT.in_site(p[0], p[1], 1.0) and math.hypot(p[0] - hx, p[1] - hy) > 22: M.place("crystal_cluster", p[0], p[1], yaw=rng.uniform(0, 360), scale=rng.uniform(0.6, 1.0))
    for i, r in enumerate(routes):          # one mesh per route: tight bounds, so frustum and light culling work
        nm = "mhs_ley_%02d" % i
        regh(nm, build_leys(nm, [r]))
        W["mesh"].append("Mesh.Static %s 0 0 0 0 scale=1 maxdist=260" % M.mpath(nm)); M.INST.append((nm, 0, 0, 0, 0, 1.0))

    # -- floating islets with waterfalls: the island outside the island
    sizes = {"mhs_islet_a": 6.0, "mhs_islet_b": 9.0, "mhs_islet_c": 13.0}
    for i, (nm, r) in enumerate(sizes.items()): regh(nm, A98.build_island98(nm, 300 + i, r))
    regh("mhs_fall", A98.build_waterfall98("mhs_fall", h=34.0, w=4.5, seed=17))
    isl = [("mhs_islet_c", 235, 40, 46), ("mhs_islet_b", 215, 100, 62), ("mhs_islet_a", 192, 150, 38), ("mhs_islet_c", 245, 205, 58),
           ("mhs_islet_b", 225, 262, 44), ("mhs_islet_c", 250, 330, 50), ("mhs_islet_a", 196, 290, 70)]
    for k, (nm, rad, ang, z) in enumerate(isl):
        a = math.radians(ang); x, y = math.cos(a) * rad, math.sin(a) * rad
        M.place(nm, x, y, yaw=rng.uniform(0, 360), z=z, scale=1.6)
        if k in (0, 3):
            r = sizes[nm] * 1.6; fx, fy = x - math.cos(a) * r * 0.75, y - math.sin(a) * r * 0.75
            M.place("mhs_fall", fx, fy, yaw=90.0 - math.degrees(a) + 180.0, z=z - 1.0)
            W["mesh"][-1] += " maxdist=420"
            W["env"].append(("ParticleEmitter mist %.1f %.1f %.2f " % (fx, fy, z - 30.0)) + EMIT["mist"])

    # -- extra dressing round the districts: flowers, bushes, crates (base-world props: batched by the base rules)
    for site in ("market", "forge", "jobs", "craft"):
        cx, cy, k, hxs, lo, hi, bl = HUB_SITES[site]
        for j in range(10):
            side = rng.randint(4); u = rng.uniform(-1, 1)
            lx_, ly_ = [(u * hxs, lo - 1.5), (u * hxs, hi + 1.5), (-hxs - 1.5, lo + (u + 1) / 2 * (hi - lo)), (hxs + 1.5, lo + (u + 1) / 2 * (hi - lo))][side]
            x, y = EXT.to_world(site, lx_, ly_)
            if M.near_path(x, y, 2.0): continue
            M.place(rng.choice(["flowers", "bush", "fern"]), x, y, yaw=rng.uniform(0, 360), scale=rng.uniform(0.8, 1.2), wind=True)
    return worlds

# ================================================================================================ RPG defs
DEF_DIR = os.path.join(ROOT, "GameData", "Global", "Npc")
def a_of(aid): return next(a for a in NPC_ANCHORS if a[0] == aid)

def move_def(path, x, y, z, yaw=None, radius=None):
    """Rewrite only the pos / yaw / radius lines of an existing def (positions are this generator's anchors)."""
    if not os.path.exists(path): return False
    t = open(path, encoding="utf-8").read(); o = t
    t = re.sub(r"(\bpos\s*=\s*)\([^)]*\)", r"\g<1>(%.1f, %.1f, %.2f)" % (x, y, z), t, count=1)
    if yaw is not None: t = re.sub(r"(\byaw\s*=\s*)[-\d.]+", r"\g<1>%d" % int(round(yaw)), t, count=1)
    if radius is not None: t = re.sub(r"(\bradius\s*=\s*)[-\d.]+", r"\g<1>%d" % int(radius), t, count=1)
    if t != o:
        with open(path, "w", encoding="utf-8", newline="\n") as f: f.write(t)
    return True

def write_hub_def(name, title, x, y, z, radius):
    p = os.path.join(DEF_DIR, "Hubs", name + ".ozls")
    body = ('entity "%s" : hub {\n    // Moonlit Sanctuary district (tools/gen_moonlit_sanctuary.py). Monsters do not attack or enter here.\n'
            '    title = "%s"\n    stats {\n        world = Moonlit_Hill\n        pos = (%.1f, %.1f, %.2f)\n        radius = %d\n    }\n}\n') % (name, title, x, y, z, radius)
    if not os.path.exists(os.path.dirname(p)): return
    old = open(p, encoding="utf-8").read() if os.path.exists(p) else None
    if old != body:
        with open(p, "w", encoding="utf-8", newline="\n") as f: f.write(body)

def update_rpg_defs():
    if not os.path.isdir(DEF_DIR): return []
    moved = []
    mx, my = HUB_SITES["market"][:2]
    if move_def(os.path.join(DEF_DIR, "Hubs", "hub_valendor.ozls"), mx - 10.0, my + 1.0, M.ground(mx, my) + 0.12, radius=36): moved.append("hub_valendor")
    a = a_of("route_arrival")
    if move_def(os.path.join(DEF_DIR, "Routes", "route_valendor.ozls"), a[1], a[2], a[3]): moved.append("route_valendor")
    a = a_of("portal_master")
    if move_def(os.path.join(DEF_DIR, "Characters", "npc_citadel_portal.ozls"), a[1], a[2], a[3], a[4]): moved.append("npc_citadel_portal")
    a = a_of("armorer")
    if move_def(os.path.join(DEF_DIR, "Characters", "npc_citadel_armorer.ozls"), a[1], a[2], a[3], a[4]): moved.append("npc_citadel_armorer")
    hx, hy = SPIRE
    for name, title, (x, y), r in (("hub_sanctuary_spire", "Crystal Spire", SPIRE, 30),
                                   ("hub_sanctuary_rings", "Portal Rings", (6.0, -98.0), 46),
                                   ("hub_sanctuary_disciplines", "Hall of Disciplines", HUB_SITES["skills"][:2], 30),
                                   ("hub_sanctuary_artisans", "Artisans' Row", HUB_SITES["craft"][:2], 28),
                                   ("hub_sanctuary_inn", "Moonrest Inn", (M.HOUSE[0], M.HOUSE[1] - 6.0), 22)):
        write_hub_def(name, title, x, y, M.ground(x, y), r)
    return moved

# ================================================================================================ run
def main():
    lm_line = None
    wf = os.path.join(M.WDIR, "World.ozone")
    if os.path.exists(wf) and os.path.exists(os.path.join(M.TEXDIR, "lightmap.png")):
        for ln in open(wf):
            if ln.startswith("lightmap "): lm_line = ln.rstrip("\n")
    old_models = set(glob.glob(os.path.join(M.MODELDIR, "*.glb")))
    register_sites()
    M.make_textures()
    M.make_heightmap()
    st = M.build_all_meshes()
    M.assemble_world()
    worlds = hub_build()
    M.add_prop_colliders()
    M.batch_plants()
    M.write_world()
    with open(wf, encoding="utf-8") as f: txt = f.read()
    extra = ["", "# --- Moonlit Sanctuary hub (tools/gen_moonlit_sanctuary.py) -------------------------------"]
    extra += ["# npc-anchor %-20s %8.1f %8.1f %6.2f yaw %5.0f  %s" % a for a in NPC_ANCHORS]
    if lm_line: extra += ["", "# baked lightmap (keep after re-runs; re-bake after geometry changes)", lm_line]
    txt = txt.replace("levelinfo", "levelinfo", 1)
    with open(wf, "w", encoding="utf-8", newline="\n") as f: f.write(txt.rstrip("\n") + "\n" + "\n".join(extra) + "\n")
    moved = update_rpg_defs()
    new_models = set(glob.glob(os.path.join(M.MODELDIR, "*.glb")))
    print("hub: %d campaign worlds x 2 rings, %d npc anchors, defs moved: %s" % (len(worlds), len(NPC_ANCHORS), ", ".join(moved) or "-"))
    stale = sorted(os.path.basename(p) for p in old_models - new_models)
    if stale: print("stale models (no longer written): %s" % " ".join(stale))
    print("models: %d, %.1f MB" % (len(new_models), sum(os.path.getsize(p) for p in new_models) / 2 ** 20))

if __name__ == "__main__":
    main()
