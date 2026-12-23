#!/usr/bin/env python3
"""Sektor_01_SilentPines - detail, exploration and safe-area pass (Episode 1 / Sefirah 1, mission 1).

The hand-authored layout (gorge floor, plateau, stairs, bridge, shrine, pool, waterfall, scar) is kept as it is.
This script appends everything it makes between `# >>> GENERATED detail pass` / `# <<< GENERATED detail pass`
markers in World.ozone and rewrites that block on every run, so re-run it instead of editing the block:

    python3 tools/gen_silentpines.py [repo_root]

It loads tools/gen_moonlit_hill.py as a LIBRARY (that file's __main__ is guarded) for the GLB writer, the mesh
builders and the per-cell prop batching, and swaps in a daytime palette.  Output:
    GameData/Worlds/Sektor_01_SilentPines/oztex/*.png         day textures (PS1 style, 5-bit dither like Moonlit)
    GameData/Worlds/Sektor_01_SilentPines/Models/sp_*.glb     prop meshes + merged per-cell batches

What the pass adds (see the world README for coordinates):
  * Gorge walls: rock faces in front of the masonry side walls, a cliff band behind them with pines on top, a rim
    round the plateau so nobody walks off its north/south/west edge into the void.
  * Pine forest bands on both sides of the gorge, river-bank reeds and ferns, undergrowth, rocks, logs, stumps.
  * Dirt trails linking every area.
  * Exploration: Fallen Watchtower (NW ridge, climbable ledge), Hollow Log grove (SW), Woodcutters' Clearing (SE),
    River Dock + stepping-stone crossing (N), Pilgrim's Cairn (E, beside the falls).  Each has its own reward.
  * Ranger Outpost on the plateau: a MOB-FREE hub (cabin, campfire, quartermaster tent, notice board, lookout)
    with marked spots for the quest NPCs of the planned MMO-style quest system.  The River Dock is a second,
    smaller mob-free rest spot.  The two monsters that stood on the plateau are moved down into the gorge and the
    plateau patrol nodes are removed.
  * Per-area ambience (`zone sound`, Music_Atmo_1-3.wav), daylight particles and four lights (budget 24).
"""
import os, sys, math, re, importlib.util
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else os.path.abspath(os.path.join(HERE, ".."))

# ---- the Moonlit generator as a library --------------------------------------------------------------------------
_argv = sys.argv[:]
sys.argv = [sys.argv[0], ROOT]
_sp = importlib.util.spec_from_file_location("gen_moonlit_lib", os.path.join(HERE, "gen_moonlit_hill.py"))
M = importlib.util.module_from_spec(_sp); sys.modules["gen_moonlit_lib"] = M; _sp.loader.exec_module(M)
sys.argv = _argv
V, MB, box, tube, rock, pyramid, frustum_ring, rotz = M.V, M.MB, M.box, M.tube, M.rock, M.pyramid, M.frustum_ring, M.rotz
fbm, fbm_at, grid, colorize, ps1, smoothstep = M.fbm, M.fbm_at, M.grid, M.colorize, M.ps1, M.smoothstep

WORLD = "Sektor_01_SilentPines"
WDIR = os.path.join(ROOT, "GameData", "Worlds", WORLD)
TEXDIR = os.path.join(WDIR, "oztex")
MODELDIR = os.path.join(WDIR, "Models")
WREL = "GameData/Worlds/" + WORLD
for d in (TEXDIR, MODELDIR):
    os.makedirs(d, exist_ok=True)
M.WORLD_NAME, M.WDIR, M.TEXDIR, M.TILEDIR, M.MODELDIR, M.WREL = WORLD, WDIR, TEXDIR, TEXDIR, MODELDIR, WREL
M.TEXSRC = {}
M.TEX_BYTES.clear(); M.MESHES.clear(); M.INST.clear()
for k in M.WORLD_LINES: M.WORLD_LINES[k].clear()

PLATEAU_Z = 18.0
# Openings the regional zone (tools/gen_silentpines_zone.py) walks through.  Nothing generated here may close them.
GATE_Y = (-9.0, 9.0)       # west gate behind the Ranger Outpost: plateau rim, west cliffs and palisade stay open
MOUTH_X = (0.0, 34.0)      # river mouths: the cliff band (and props on the wall) stay open; masonry gap is x 4..30
def _in(v, r, pad=0.0): return r[0] - pad < v < r[1] + pad
def ground(x, y):
    """Walkable floor height of the hand-authored layout (Z-up): plateau west of x=-70, gorge floor elsewhere."""
    return PLATEAU_Z if x < -70.0 else 0.0
M.ground = ground

RNG = np.random.RandomState(1995)

# ================================================================================================================
# TEXTURES (day palette)
# ================================================================================================================
def _flecks(rgb, n, count, mul, seed):
    rng = np.random.RandomState(seed)
    ys = rng.randint(0, n, count); xs = rng.randint(0, n, count)
    rgb[ys, xs] = np.minimum(1, rgb[ys, xs] * mul)
    return rgb

def tex_needles(n=64, seed=6):
    t = 0.5 * fbm(n, n, 6, 6, 3, seed) + 0.5 * fbm(n, n, 18, 10, 2, seed + 4)
    rgb = colorize(t, [(0, (22, 48, 26)), (0.5, (44, 84, 40)), (0.85, (70, 116, 54)), (1, (102, 142, 70))])
    return ps1(_flecks(rgb, n, 180, 1.45, seed))

def tex_bark(w=32, h=64, seed=7):
    X, Y = grid(w, h)
    t = 0.7 * fbm_at(X, Y, 6, 2, 3, seed) + 0.3 * fbm_at(X, Y, 12, 4, 2, seed + 3)
    return ps1(colorize(t, [(0, (40, 26, 18)), (0.5, (78, 54, 36)), (0.85, (110, 80, 56)), (1, (136, 104, 76))]))

def tex_stone(n=128, seed=2):
    t = 0.6 * fbm(n, n, 4, 4, 4, seed) + 0.4 * fbm(n, n, 12, 12, 2, seed + 3)
    rgb = colorize(t, [(0, (46, 48, 46)), (0.5, (88, 90, 84)), (0.8, (118, 118, 108)), (1, (148, 146, 132))])
    moss = smoothstep(0.55, 0.85, fbm(n, n, 3, 3, 3, seed + 9))[..., None]
    rgb = rgb * (1 - 0.5 * moss) + np.array([64, 104, 46]) / 255.0 * 0.5 * moss
    return ps1(rgb)

def tex_cap(n=64, seed=4):
    t = fbm(n, n, 6, 6, 3, seed)
    rgb = colorize(t, [(0, (46, 82, 36)), (0.6, (74, 116, 50)), (1, (112, 148, 70))])
    return ps1(_flecks(rgb, n, 90, 1.3, seed))

def tex_grass(n=64, seed=1):
    t = 0.55 * fbm(n, n, 4, 4, 3, seed) + 0.45 * fbm(n, n, 16, 16, 2, seed + 5)
    rgb = colorize(t, [(0, (40, 72, 30)), (0.45, (62, 104, 42)), (0.75, (86, 132, 52)), (1, (118, 160, 70))])
    return ps1(_flecks(rgb, n, 140, 1.35, seed))

def tex_path(n=64, seed=5):
    t = 0.6 * fbm(n, n, 5, 5, 3, seed) + 0.4 * fbm(n, n, 14, 14, 2, seed + 1)
    rgb = colorize(t, [(0, (78, 60, 42)), (0.5, (112, 88, 62)), (0.85, (140, 116, 84)), (1, (164, 140, 104))])
    return ps1(_flecks(rgb, n, 80, 1.3, seed))

def tex_wood(n=64, seed=9):
    X, Y = grid(n, n)
    t = 0.7 * fbm_at(X, Y, 2, 12, 3, seed) + 0.3 * fbm_at(X, Y, 4, 24, 2, seed + 1)
    return ps1(colorize(t, [(0, (62, 40, 24)), (0.5, (104, 72, 44)), (0.85, (140, 102, 66)), (1, (168, 130, 88))]))

def tex_planks(n=128, seed=19):
    X, Y = grid(n, n)
    t = 0.7 * fbm_at(X, Y, 2, 16, 3, seed) + 0.3 * fbm_at(X, Y, 3, 32, 2, seed + 1)
    rgb = colorize(t, [(0, (70, 46, 28)), (0.5, (112, 78, 48)), (0.85, (146, 108, 70)), (1, (172, 136, 92))])
    seam = (np.arange(n) % (n // 8) == 0)
    rgb[:, seam] *= 0.45
    return ps1(rgb)

def tex_logwall(n=128, seed=21):
    """Horizontal round logs with dark chinking."""
    X, Y = grid(n, n)
    t = 0.6 * fbm_at(X, Y, 16, 2, 3, seed) + 0.4 * fbm_at(X, Y, 32, 4, 2, seed + 2)
    rgb = colorize(t, [(0, (72, 48, 30)), (0.5, (116, 82, 52)), (1, (162, 124, 84))])
    rows = 8; v = (Y * rows) % 1.0
    shade = (0.55 + 0.45 * np.sin(v * math.pi))[..., None]
    rgb = rgb * shade
    rgb[(v < 0.06) | (v > 0.94)] = np.array([30, 24, 20]) / 255.0
    return ps1(rgb)

def tex_shingle(n=64, seed=23):
    X, Y = grid(n, n)
    rows = 8; v = (Y * rows) % 1.0; col = np.floor(X * 8 + (np.floor(Y * rows) % 2) * 0.5) % 8
    t = 0.6 * fbm_at(X, Y, 8, 8, 2, seed) + 0.25 * (col / 8.0)
    rgb = colorize(t, [(0, (54, 40, 32)), (0.6, (88, 64, 46)), (1, (122, 92, 64))])
    rgb *= (0.6 + 0.4 * v)[..., None]
    return ps1(rgb)

def tex_canvas(n=32, seed=10):
    X, Y = grid(n, n)
    weave = (np.sin(X * 2 * math.pi * 8) * np.sin(Y * 2 * math.pi * 8)) * 0.5 + 0.5
    t = 0.65 * fbm_at(X, Y, 4, 4, 2, seed) + 0.35 * weave
    return ps1(colorize(t, [(0, (120, 104, 76)), (0.5, (170, 152, 112)), (1, (210, 196, 150))]))

def tex_iron(n=16, seed=8):
    t = fbm(n, n, 2, 2, 2, seed)
    return ps1(colorize(t, [(0, (34, 32, 32)), (0.6, (60, 56, 54)), (1, (96, 90, 84))]))

def tex_blade(n=16):
    t = np.linspace(1, 0, n)[:, None] * np.ones((1, n))
    return ps1(colorize(t, [(0, (36, 62, 26)), (0.5, (74, 118, 44)), (1, (150, 186, 90))]), dither=False)

def tex_leafy(n=64, seed=33, cols=((34, 70, 28), (62, 108, 40), (96, 146, 58))):
    t = 0.5 * fbm(n, n, 8, 8, 3, seed) + 0.5 * fbm(n, n, 24, 24, 2, seed + 1)
    rgb = colorize(t, [(0, cols[0]), (0.55, cols[1]), (1, cols[2])])
    return ps1(_flecks(rgb, n, 200, 1.4, seed))

def tex_bloom(n=16, seed=53):
    t = fbm(n, n, 3, 3, 2, seed)
    return ps1(colorize(t, [(0, (230, 196, 60)), (0.5, (250, 226, 120)), (1, (255, 250, 220))]))

def tex_mush(n=16, seed=54):
    X, Y = grid(n, n)
    dots = (fbm_at(X, Y, 6, 6, 1, seed) > 0.68)[..., None]
    rgb = np.where(dots, np.array([240, 234, 220]) / 255.0, np.array([178, 44, 34]) / 255.0)
    return ps1(rgb)

def tex_glowcap(n=16, seed=55):
    t = fbm(n, n, 3, 3, 2, seed)
    return ps1(colorize(t, [(0, (60, 200, 150)), (1, (190, 255, 220))]), dither=False)

def tex_litter(n=16, seed=52):
    t = fbm(n, n, 4, 4, 2, seed)
    return ps1(colorize(t, [(0, (92, 56, 26)), (0.6, (138, 90, 40)), (1, (176, 128, 64))]))

def tex_lamp(n=8):
    rgb = np.zeros((n, n, 3)); rgb[...] = np.array([255, 222, 150]) / 255.0
    rgb[0::2] *= 0.9
    return ps1(rgb, dither=False)

def tex_paper(n=32, seed=61):
    t = fbm(n, n, 4, 4, 2, seed)
    rgb = colorize(t, [(0, (196, 182, 146)), (1, (236, 226, 196))])
    for r in range(4, n - 4, 4):
        rgb[r, 4:n - 4] *= 0.55          # ink lines
    return ps1(rgb, dither=False)

def tex_ash(n=16, seed=62):
    t = fbm(n, n, 4, 4, 2, seed)
    return ps1(colorize(t, [(0, (30, 26, 24)), (0.7, (70, 62, 56)), (1, (140, 72, 40))]))

def tex_cliff(n=128, seed=71):
    """Brush texture for the cliff band behind the side walls: fractured rock, faint strata, cracks, moss."""
    X, Y = grid(n, n)
    strata = (np.sin(Y * 2 * math.pi * 5 + fbm_at(X, Y, 4, 2, 3, seed) * 5.0) * 0.5 + 0.5)
    t = 0.25 * strata + 0.75 * fbm_at(X, Y, 6, 6, 4, seed + 1)
    t = np.clip((t - 0.5) * 1.8 + 0.5, 0, 1)
    rgb = colorize(t, [(0, (48, 44, 40)), (0.35, (88, 80, 70)), (0.7, (126, 116, 98)), (1, (166, 154, 128))])
    cracks = np.abs(fbm_at(X, Y, 10, 3, 2, seed + 7) - 0.5) < 0.025
    rgb[cracks] *= 0.35
    moss = smoothstep(0.6, 0.85, fbm_at(X, Y, 3, 3, 3, seed + 5))[..., None]
    rgb = rgb * (1 - 0.5 * moss) + np.array([60, 98, 44]) / 255.0 * 0.5 * moss
    return ps1(rgb)

def tex_bed(n=32, seed=63):
    X, Y = grid(n, n)
    check = ((np.floor(X * 4) + np.floor(Y * 4)) % 2)[..., None]
    base = colorize(fbm_at(X, Y, 4, 4, 2, seed), [(0, (120, 40, 34)), (1, (170, 70, 52))])
    return ps1(base * (0.8 + 0.2 * check))

TEXTURES = {
    "sp_needles.png": tex_needles, "sp_bark.png": tex_bark, "sp_stone_128.png": tex_stone, "sp_moss.png": tex_cap,
    "sp_grass.png": tex_grass, "sp_path.png": tex_path, "sp_wood.png": tex_wood, "sp_planks_128.png": tex_planks,
    "sp_logwall_128.png": tex_logwall, "sp_shingle.png": tex_shingle, "sp_canvas.png": tex_canvas, "sp_iron.png": tex_iron,
    "sp_blade.png": tex_blade, "sp_fern.png": lambda: tex_leafy(32, 36), "sp_hedge.png": lambda: tex_leafy(64, 33),
    "sp_bloom.png": tex_bloom, "sp_mush.png": tex_mush, "sp_glowcap.png": tex_glowcap, "sp_litter.png": tex_litter,
    "sp_lamp.png": tex_lamp, "sp_paper.png": tex_paper, "sp_ash.png": tex_ash, "sp_cliff_128.png": tex_cliff,
    "sp_bed.png": tex_bed,
}

def make_textures():
    for fn, f in TEXTURES.items():
        M.save_png(os.path.join(TEXDIR, fn), f())

M.MATS = {   # name -> (texture, base colour, alphaMode, doubleSided); names match the Moonlit builders
    "needles": ("sp_needles.png", (1, 1, 1, 1), "OPAQUE", False),
    "bark": ("sp_bark.png", (1, 1, 1, 1), "OPAQUE", False),
    "stone": ("sp_stone_128.png", (1, 1, 1, 1), "OPAQUE", False),
    "wallstone": ("sp_stone_128.png", (1, 1, 1, 1), "OPAQUE", False),
    "cap": ("sp_moss.png", (1, 1, 1, 1), "OPAQUE", False),
    "grass": ("sp_grass.png", (1, 1, 1, 1), "OPAQUE", False),
    "path": ("sp_path.png", (1, 1, 1, 1), "OPAQUE", False),
    "wood": ("sp_wood.png", (1, 1, 1, 1), "OPAQUE", False),
    "planks": ("sp_planks_128.png", (1, 1, 1, 1), "OPAQUE", False),
    "shingle": ("sp_shingle.png", (1, 1, 1, 1), "OPAQUE", True),
    "windroof": ("sp_shingle.png", (1, 1, 1, 1), "OPAQUE", True),
    "cloth": ("sp_canvas.png", (1, 1, 1, 1), "OPAQUE", True),
    "iron": ("sp_iron.png", (1, 1, 1, 1), "OPAQUE", False),
    "blade": ("sp_blade.png", (1, 1, 1, 1), "OPAQUE", True),
    "fern": ("sp_fern.png", (1, 1, 1, 1), "OPAQUE", True),
    "hedge": ("sp_hedge.png", (1, 1, 1, 1), "OPAQUE", False),
    "bloom": ("sp_bloom.png", (1, 1, 1, 1), "OPAQUE", True),
    "mush": ("sp_mush.png", (1, 1, 1, 1), "OPAQUE", True),
    "glowcap": ("sp_glowcap.png", (1, 1, 1, 1), "OPAQUE", True),
    "litter": ("sp_litter.png", (1, 1, 1, 1), "OPAQUE", True),
    "lamp": ("sp_lamp.png", (1, 1, 1, 1), "OPAQUE", False),
    "paper": ("sp_paper.png", (1, 1, 1, 1), "OPAQUE", True),
    "ash": ("sp_ash.png", (1, 1, 1, 1), "OPAQUE", False),
    "bed": ("sp_bed.png", (1, 1, 1, 1), "OPAQUE", False),
}

# ================================================================================================================
# NEW PROP BUILDERS  (OZONE Z-up, origin on the ground)
# ================================================================================================================
def quad2(mb, mat, a, b, c, d, u0=(0, 0), u1=(1, 1)):
    """Both windings: the renderer back-face culls GLB props whatever `doubleSided` says (thin cloth vanished)."""
    mb.quad(mat, a, b, c, d, u0, u1); mb.quad(mat, d, c, b, a, (u0[0], u1[1]), (u1[0], u0[1]))

def build_gable_roof(name, L, W, H, over=0.6):
    """Shingle gable roof, ridge along x.  Origin = wall-top centre; L x W is the wall footprint."""
    mb = MB(name); hl = L / 2 + over; hw = W / 2 + over; T = 0.25
    for s in (-1, 1):
        e0, e1 = V(-hl, s * hw, -0.25), V(hl, s * hw, -0.25); r0, r1 = V(-hl, 0, H), V(hl, 0, H)
        quad2(mb, "shingle", e0, e1, r1, r0, (0, 0), (L / 2, 2))                       # seen from inside the cabin too
    for sx in (-1, 1):                                     # gable infill (log wall look)
        x = sx * L / 2
        a, b, c = V(x, -W / 2, 0), V(x, W / 2, 0), V(x, 0, H - 0.3)
        if sx > 0: mb.tri("wood", a, b, c, (0, 0), (2, 0), (1, 1))
        else:      mb.tri("wood", b, a, c, (0, 0), (2, 0), (1, 1))
    box(mb, "wood", V(0, 0, H + 0.05), (L + 2 * over, 0.3, 0.3))
    return mb

def build_tent(name):
    """Open-fronted A-frame canvas tent, 4 x 3.4, ridge 3.1; front (open) faces -y."""
    mb = MB(name); L, hw, H = 4.0, 1.9, 3.1
    for s in (-1, 1):
        e0, e1, r0, r1 = V(s * hw, -L / 2, 0), V(s * hw, L / 2, 0), V(0, -L / 2, H), V(0, L / 2, H)
        quad2(mb, "cloth", e0, e1, r1, r0, (0, 0), (2, 1))
    mb.tri("cloth", V(-hw, L / 2, 0), V(hw, L / 2, 0), V(0, L / 2, H)); mb.tri("cloth", V(hw, L / 2, 0), V(-hw, L / 2, 0), V(0, L / 2, H))   # closed back
    for y in (-L / 2 - 0.1, L / 2 + 0.1):
        tube(mb, "wood", V(0, y, 0), V(0, y, H + 0.25), 0.07, 0.06, 5)
    tube(mb, "wood", V(0, -L / 2 - 0.1, H), V(0, L / 2 + 0.1, H), 0.05, 0.05, 4)
    for sx in (-1, 1):                                                       # guy ropes + pegs
        tube(mb, "iron", V(sx * (hw + 0.9), -L / 2 - 0.9, 0), V(0, -L / 2 - 0.1, H), 0.015, 0.015, 3)
    box(mb, "bed", V(0.5, 0.6, 0.12), (1.0, 2.0, 0.24))                       # bedroll
    return mb

def build_campfire(name):
    mb = MB(name); rng = np.random.RandomState(4)
    for k in range(9):
        a = k * 2 * math.pi / 9
        rock(mb, "stone", V(math.cos(a) * 1.05, math.sin(a) * 1.05, 0.12), 0.32 + rng.uniform(0, 0.08), 0.7, 40 + k, 0)
    frustum_ring(mb, "ash", (0, 0), 0.0, 0.06, 0.95, 0.85, 9, bottom_cap=False)
    for k in range(5):
        a = k * 2 * math.pi / 5 + 0.3
        tube(mb, "bark", V(math.cos(a) * 0.8, math.sin(a) * 0.8, 0.05), V(math.cos(a) * 0.08, math.sin(a) * 0.08, 0.7), 0.11, 0.06, 5)
    return mb

def build_log_bench(name):
    mb = MB(name)
    tube(mb, "bark", V(-1.3, 0, 0.32), V(1.3, 0, 0.32), 0.3, 0.3, 7, cap0=True, cap1=True)
    for x in (-0.9, 0.9):
        box(mb, "wood", V(x, 0, 0.08), (0.3, 0.7, 0.16))
    return mb

def build_log_pile(name):
    mb = MB(name); rng = np.random.RandomState(8)
    rows = [(0.26, 5), (0.72, 4), (1.18, 3)]
    for z, n in rows:
        for i in range(n):
            y = (i - (n - 1) / 2) * 0.5
            tube(mb, "bark", V(-1.5, y, z), V(1.5 + rng.uniform(-0.15, 0.15), y, z), 0.24, 0.24, 6, cap0=True, cap1=True)
    for x in (-1.2, 1.2):
        for s in (-1, 1):
            tube(mb, "wood", V(x, s * 1.4, 0), V(x, s * 1.4, 1.5), 0.07, 0.07, 4)
    return mb

def build_stump(name, seed=3):
    mb = MB(name); rng = np.random.RandomState(seed)
    frustum_ring(mb, "bark", (0, 0), -0.1, 0.65, 0.75, 0.55, 8, jit=0.05, rng=rng, bottom_cap=False)
    frustum_ring(mb, "wood", (0, 0), 0.65, 0.66, 0.55, 0.0, 8)
    for k in range(4):
        a = k * math.pi / 2 + 0.4
        tube(mb, "bark", V(0, 0, 0.3), V(math.cos(a) * 1.1, math.sin(a) * 1.1, -0.1), 0.22, 0.08, 5)
    return mb

def build_chopping_block(name):
    mb = build_stump(name, 11)
    tube(mb, "wood", V(0.1, 0.0, 0.66), V(0.55, 0.35, 1.25), 0.04, 0.035, 4)          # axe handle
    box(mb, "iron", V(0.12, 0.02, 0.72), (0.34, 0.06, 0.2), yaw=38)                    # axe head buried in the block
    return mb

def build_sawhorse(name):
    mb = MB(name)
    for x in (-0.9, 0.9):
        for s in (-1, 1):
            tube(mb, "wood", V(x, s * 0.45, 0), V(x, 0, 1.0), 0.06, 0.05, 4)
    tube(mb, "wood", V(-1.1, 0, 1.0), V(1.1, 0, 1.0), 0.08, 0.08, 4)
    tube(mb, "bark", V(-1.8, 0, 1.25), V(1.8, 0.2, 1.25), 0.22, 0.22, 6, cap0=True, cap1=True)   # log being sawn
    return mb

def build_notice_board(name):
    mb = MB(name)
    for x in (-1.1, 1.1):
        box(mb, "wood", V(x, 0, 1.4), (0.18, 0.18, 2.8))
    box(mb, "planks", V(0, 0, 1.75), (2.2, 0.1, 1.4))
    for i, (x, z, w, h) in enumerate(((-0.6, 2.0, 0.6, 0.7), (0.15, 1.85, 0.55, 0.8), (0.75, 2.05, 0.45, 0.5), (-0.3, 1.35, 0.7, 0.45), (0.6, 1.4, 0.4, 0.5))):
        mb.quad("paper", V(x - w / 2, -0.06, z - h / 2), V(x + w / 2, -0.06, z - h / 2), V(x + w / 2, -0.06, z + h / 2), V(x - w / 2, -0.06, z + h / 2))
    for s in (-1, 1):                                                                   # little roof
        e0, e1, r = V(-1.4, s * 0.55, 2.55), V(1.4, s * 0.55, 2.55), 3.0
        if s > 0: mb.quad("shingle", e0, e1, V(1.4, 0, r), V(-1.4, 0, r))
        else:     mb.quad("shingle", e1, e0, V(-1.4, 0, r), V(1.4, 0, r))
    return mb

def build_table(name):
    mb = MB(name)
    box(mb, "planks", V(0, 0, 1.0), (2.2, 1.1, 0.12))
    for sx in (-0.95, 0.95):
        for sy in (-0.45, 0.45):
            box(mb, "wood", V(sx, sy, 0.47), (0.1, 0.1, 0.94))
    box(mb, "paper", V(-0.4, 0.1, 1.07), (0.6, 0.45, 0.02), yaw=12)                    # map
    tube(mb, "iron", V(0.6, -0.2, 1.06), V(0.6, -0.2, 1.3), 0.08, 0.07, 6)             # mug
    return mb

def build_stool(name):
    mb = MB(name)
    frustum_ring(mb, "wood", (0, 0), 0.62, 0.7, 0.32, 0.32, 8)
    for k in range(3):
        a = k * 2 * math.pi / 3
        tube(mb, "wood", V(math.cos(a) * 0.28, math.sin(a) * 0.28, 0), V(math.cos(a) * 0.18, math.sin(a) * 0.18, 0.64), 0.04, 0.04, 4)
    return mb

def build_bed(name):
    mb = MB(name)
    box(mb, "wood", V(0, 0, 0.3), (2.2, 1.1, 0.4)); box(mb, "bed", V(0, 0, 0.58), (2.0, 1.0, 0.18))
    box(mb, "canvas" if False else "cloth", V(-0.75, 0, 0.72), (0.45, 0.8, 0.14))
    box(mb, "wood", V(-1.08, 0, 0.6), (0.08, 1.1, 1.0))
    return mb

def build_shelf(name):
    mb = MB(name); rng = np.random.RandomState(5)
    for z in (0.6, 1.3, 2.0):
        box(mb, "planks", V(0, 0, z), (2.0, 0.45, 0.06))
        for k in range(4):
            x = -0.7 + k * 0.45 + rng.uniform(-0.05, 0.05)
            tube(mb, "iron" if k % 2 else "wood", V(x, 0, z + 0.03), V(x, 0, z + 0.2 + rng.uniform(0, 0.15)), 0.08, 0.07, 6)
    for x in (-1.0, 1.0):
        box(mb, "wood", V(x, 0, 1.1), (0.06, 0.45, 2.2))
    return mb

def build_hollow_log(name):
    """Giant fallen hollow trunk, 11 long, 2.4 inner radius - walk through it (no collision)."""
    mb = MB(name); rng = np.random.RandomState(9); n = 12; L = 11.0; ro, ri = 2.9, 2.35
    jit = [1 + rng.uniform(-0.06, 0.06) for _ in range(n)]
    for i in range(n):
        a0, a1 = i * 2 * math.pi / n, (i + 1) * 2 * math.pi / n
        j0, j1 = jit[i], jit[(i + 1) % n]
        for (r, mat, out) in ((ro, "bark", True), (ri, "wood", False)):
            p = lambda a, jj, x: V(x, math.cos(a) * r * jj, math.sin(a) * r * jj + ro)
            q0, q1, q2, q3 = p(a0, j0, -L / 2), p(a1, j1, -L / 2), p(a1, j1, L / 2), p(a0, j0, L / 2)
            if out: mb.quad(mat, q0, q1, q2, q3, (0, 0), (4, 1))      # CCW seen from outside
            else:   mb.quad(mat, q0, q3, q2, q1, (0, 0), (4, 1))      # CCW seen from inside the trunk
        for x, s in ((-L / 2, -1), (L / 2, 1)):                                       # ring ends
            o0 = V(x, math.cos(a0) * ro * j0, math.sin(a0) * ro * j0 + ro); o1 = V(x, math.cos(a1) * ro * j1, math.sin(a1) * ro * j1 + ro)
            i0 = V(x, math.cos(a0) * ri * j0, math.sin(a0) * ri * j0 + ro); i1 = V(x, math.cos(a1) * ri * j1, math.sin(a1) * ri * j1 + ro)
            if s > 0: mb.quad("wood", o0, o1, i1, i0)
            else:     mb.quad("wood", o1, o0, i0, i1)
    # sink it: a flat floor of moss inside
    mb.quad("cap", V(-L / 2, -1.8, 0.5), V(L / 2, -1.8, 0.5), V(L / 2, 1.8, 0.5), V(-L / 2, 1.8, 0.5), (0, 0), (5, 2))
    for k in range(6):                                                                 # glow caps inside
        x = rng.uniform(-L / 2 + 1, L / 2 - 1); y = rng.choice([-1.6, 1.6])
        frustum_ring(mb, "glowcap", (x, y), 0.6, 0.75, 0.18, 0.0, 6, bottom_cap=True)
    return mb

def build_reeds(name, seed=14):
    mb = MB(name); rng = np.random.RandomState(seed)
    for k in range(16):
        a = rng.uniform(0, 6.283); r = 0.7 * math.sqrt(rng.rand()); x, y = math.cos(a) * r, math.sin(a) * r; h = rng.uniform(1.1, 2.0)
        tube(mb, "blade", V(x, y, -0.2), V(x + rng.uniform(-0.15, 0.15), y + rng.uniform(-0.15, 0.15), h), 0.025, 0.012, 3)
        if k % 3 == 0:
            tube(mb, "bark", V(x, y, h - 0.35), V(x, y, h - 0.05), 0.045, 0.045, 5)   # cattail head
    return mb

def build_cairn(name):
    mb = MB(name); rng = np.random.RandomState(12)
    z = 0.0
    for k, r in enumerate((0.9, 0.75, 0.62, 0.5, 0.4, 0.3)):
        rock(mb, "stone", V(rng.uniform(-0.08, 0.08), rng.uniform(-0.08, 0.08), z + r * 0.55), r, 0.6, 60 + k, 0)
        z += r * 0.75
    tube(mb, "wood", V(0.9, 0.3, 0), V(0.9, 0.3, 2.6), 0.05, 0.04, 4)                 # prayer pole + cloth strips
    for k in range(3):
        quad2(mb, "cloth", V(0.9, 0.3, 2.4 - k * 0.3), V(0.9, 0.3 + 0.7, 2.3 - k * 0.3), V(0.9, 0.3 + 0.7, 2.15 - k * 0.3), V(0.9, 0.3, 2.25 - k * 0.3))
    return mb

def build_lookout_rail(name, L=5.0):
    mb = MB(name)
    for x in np.linspace(-L / 2, L / 2, 5):
        box(mb, "wood", V(x, 0, 0.6), (0.14, 0.14, 1.2))
    box(mb, "wood", V(0, 0, 1.15), (L, 0.12, 0.1)); box(mb, "wood", V(0, 0, 0.65), (L, 0.08, 0.08))
    return mb

def build_tower_rubble(name, seed=31):
    mb = MB(name); rng = np.random.RandomState(seed)
    for k in range(14):
        c = V(rng.uniform(-3, 3), rng.uniform(-3, 3), 0.25)
        box(mb, "stone", c, (rng.uniform(0.6, 1.3), rng.uniform(0.5, 0.9), rng.uniform(0.4, 0.7)), yaw=rng.uniform(0, 90), jit=0.08, rng=rng)
    return mb

def build_banner_pole(name):
    mb = MB(name)
    tube(mb, "wood", V(0, 0, 0), V(0, 0, 5.2), 0.08, 0.06, 5)
    quad2(mb, "cloth", V(0.05, 0, 4.9), V(1.6, 0, 4.7), V(1.6, 0, 3.6), V(0.05, 0, 3.5), (0, 0), (1, 1))
    return mb

# ================================================================================================================
# PLACEMENT HELPERS
# ================================================================================================================
LINES = {"brush": [], "mesh": [], "entity": [], "env": [], "zone": []}
KEEP_OUT = []          # (x, y, r): nothing generated inside
PATHS = []             # sampled trail points
PLACED = []            # (x, y, r) of generated solid props

def tex(fn): return "%s/oztex/%s" % (WREL, fn)

def brush(cx, cy, cz0, sx, sy, sz, fn=None, tile=4.0, flags=0):
    """Axis-aligned box from z=cz0 up by sz.  OZONE brush order is x y zc w h(vertical) d."""
    line = "add box %.2f %.2f %.2f %.2f %.2f %.2f 0" % (cx, cy, cz0 + sz / 2, sx, sz, sy)
    if fn:
        su = max(sx, sy) / tile / 16.0; sv = sz / tile / 16.0
        line += " texPath=%s texScaleU=%.4f texScaleV=%.4f" % (tex(fn), max(su, 0.004), max(sv, 0.004))
    if flags: line += " flags=%d" % flags
    LINES["brush"].append(line)

def cyl(x, y, ztop, r, h, fn, sides=10, tile=2.0):
    LINES["brush"].append("add cyl %.2f %.2f %.2f %.2f %.2f %.2f %d 0 texPath=%s texScaleU=%.4f texScaleV=%.4f" %
                          (x, y, ztop, r, r, h, sides, tex(fn), 2 * math.pi * r / tile / 16.0, h / tile / 16.0))

def brush_x_gap(x0, x1, cy, cz0, sy, sz, gap, fn="sp_cliff_128.png", tile=3.5):
    """Cliff brush spanning x0..x1, cut where it crosses `gap` (x range)."""
    for a, b in ((x0, min(x1, gap[0])), (max(x0, gap[1]), x1)):
        if b - a > 1.0: brush((a + b) / 2, cy, cz0, b - a, sy, sz, fn, tile=tile)

def brush_y_gap(cx, y0, y1, cz0, sx, sz, gap, fn="sp_cliff_128.png", tile=3.5):
    """Cliff brush spanning y0..y1, cut where it crosses `gap` (y range)."""
    for a, b in ((y0, min(y1, gap[0])), (max(y0, gap[1]), y1)):
        if b - a > 1.0: brush(cx, (a + b) / 2, cz0, sx, b - a, sz, fn, tile=tile)

def place(mesh, x, y, yaw=0.0, scale=1.0, z=None, dz=0.0, solid=0.0):
    zz = (ground(x, y) if z is None else z) + dz
    M.INST.append((mesh, x, y, zz, yaw, scale))
    M.WORLD_LINES["mesh"].append("Mesh.Static %s %.2f %.2f %.2f %.1f scale=%.2f" % (M.mpath(mesh), x, y, zz, yaw, scale))
    if solid: PLACED.append((x, y, solid * scale))

def free(x, y, r, paths=2.4, props=True):
    for kx, ky, kr in KEEP_OUT:
        if math.hypot(x - kx, y - ky) < kr + r: return False
    if props:
        for px, py, pr in PLACED:
            if math.hypot(x - px, y - py) < pr + r: return False
    if PATHS and paths > 0:
        a = np.array(PATHS)
        if float(np.min(np.hypot(a[:, 0] - x, a[:, 1] - y))) < paths + r: return False
    return True

def keep_box(x0, y0, x1, y1, pad=0.0):
    """Approximate a rectangle with keep-out circles (cheap and good enough at 3 u spacing)."""
    for x in np.arange(x0, x1 + 0.01, 3.0):
        for y in np.arange(y0, y1 + 0.01, 3.0):
            KEEP_OUT.append((float(x), float(y), 2.2 + pad))

def in_river(x, y, pad=0.0): return 8.0 - pad < x < 26.0 + pad
def in_play(x, y): return -110.0 < x < 84.0 and -67.0 < y < 67.0

# ================================================================================================================
# WORLD READ / KEEP-OUTS FROM THE HAND-AUTHORED LAYOUT
# ================================================================================================================
WORLD_FILE = os.path.join(WDIR, "World.ozone")
BEGIN = "# >>> GENERATED detail pass (tools/gen_silentpines.py) - do not edit by hand; re-run the generator ---"
END = "# <<< GENERATED detail pass ---"

# Monsters that stood on the plateau (now the mob-free Ranger Outpost) -> new posts in the gorge.
NPC_MOVES = {"npc Walker -88 -8 18": "npc Walker -36 -30 0", "npc Skaarj -96 10 18": "npc Skaarj -44 30 0"}
# Plateau patrol nodes: nothing patrols the outpost any more (stair_top..valley chain is kept).
DROP_LINES = {"PathNode ledge_a -96 0 18.5 radius=4 next=ledge_b", "PathNode ledge_b -80 0 18.5 radius=4 next=stair_top"}

EOL = "\n"
def read_base():
    global EOL
    with open(WORLD_FILE, encoding="utf-8", newline="") as f:
        text = f.read()
    if "\r\n" in text: EOL = "\r\n"                       # AngelEd writes CRLF on Windows: keep the file's own endings
    text = text.replace("\r\n", "\n")
    if BEGIN in text:
        a = text.index(BEGIN); b = text.index(END, a) + len(END)
        text = text[:a].rstrip("\n") + "\n" + text[b:].lstrip("\n")
    out, seen_mesh = [], set()
    for ln in text.split("\n"):
        s = ln.strip()
        if s in NPC_MOVES: ln = NPC_MOVES[s]
        if s in DROP_LINES: continue
        if s.startswith("zone sky -112 -80 -12 160 80 52 1 name=silentpines_sky"):
            ln = ln.replace("zone sky -112 -80 -12 160 80 52", "zone sky -122 -82 -12 160 82 52")   # covers the new west / side cliffs
        if s.startswith("Mesh.Static"):                     # the AngelEd export wrote 10 pines twice (drawn twice)
            if s in seen_mesh: continue
            seen_mesh.add(s)
        out.append(ln)
    return "\n".join(out).rstrip("\n") + "\n"

def collect_keepouts(base):
    for ln in base.split("\n"):
        t = ln.split()
        if not t: continue
        try:
            if t[0] == "npc": KEEP_OUT.append((float(t[2]), float(t[3]), 2.5))
            elif t[0] == "pickup": KEEP_OUT.append((float(t[2]), float(t[3]), 2.0))
            elif t[0] == "playerstart": KEEP_OUT.append((float(t[1]), float(t[2]), 4.0))
            elif t[0] == "Mesh.Static": PLACED.append((float(t[2]), float(t[3]), 2.2))
            elif t[0] == "light" and t[1] == "point": KEEP_OUT.append((float(t[2]), float(t[3]), 1.0))
        except (ValueError, IndexError):
            pass
    keep_box(-70, -5, -12, 5)            # stairs
    keep_box(-112, GATE_Y[0] - 1, -102, GATE_Y[1] + 1)   # west gate into the regional zone
    keep_box(0, -10, 34, 10)             # bridge + landings
    keep_box(57, 27, 79, 47, 1.0)        # shrine + exit portal
    keep_box(72, -14, 92, 14, 1.0)       # pool, falls, scar entrance
    keep_box(38, -50, 64, -22, 0.5)      # the two ruin enclosures
    keep_box(-74, -70, -68, 70)          # plateau edge rails / cliff
    keep_box(-5, -11, 1, 11)             # bridge trigger volume

# ================================================================================================================
# CONTENT
# ================================================================================================================
def _art98():
    """The Silent Pines '98 kit (tools/spz_art98.py), when present: the gorge's pines, rocks and cliff faces then
    match the zone around it (painted textures, smooth shading, needle skirts).  None = the original look."""
    try:
        import spz_art98 as A
    except ImportError:
        return None
    A.init(M, sys.modules[__name__])
    A.make_textures()
    # smooth (mipmapped) sampling only for the batches that hold '98 meshes; the other props keep their 64 px look
    M.SMOOTH_PREFIX = tuple(set(M.SMOOTH_PREFIX) | {"sp_b_tree", "sp_b_rock", "sp_pine", "sp_rock_", "sp_cliff"})
    M.SHARED_TEX_PREFIX = tuple(set(M.SHARED_TEX_PREFIX) | {"sp_"})       # every gorge GLB uses the shared files
    return A

def build_all_meshes():
    st = {}
    def reg(name, mb): st[name] = M.reg(name, mb)
    A98 = _art98()
    if A98:
        reg("sp_pine_small", A98.build_pine98("sp_pine_small", 6.0, 2.2, 4, 11))
        reg("sp_pine_mid", A98.build_pine98("sp_pine_mid", 10.0, 3.1, 5, 12))
        reg("sp_pine_tall", A98.build_pine98("sp_pine_tall", 15.0, 3.9, 6, 13))
        reg("sp_pine_giant", A98.build_pine98("sp_pine_giant", 20.0, 4.8, 7, 14))
    else:
        reg("sp_pine_small", M.build_fir("sp_pine_small", 6.0, 2.0, 4, 11))
        reg("sp_pine_mid", M.build_fir("sp_pine_mid", 10.0, 2.9, 5, 12))
        reg("sp_pine_tall", M.build_fir("sp_pine_tall", 15.0, 3.7, 6, 13))
        reg("sp_pine_giant", M.build_fir("sp_pine_giant", 20.0, 4.6, 7, 14))
    reg("sp_fern", M.build_fern("sp_fern", 41))
    reg("sp_grass", M.build_grass_tuft("sp_grass", 22, 77, 0.55))
    reg("sp_flowers", M.build_flowers("sp_flowers", 9))
    reg("sp_mushrooms", M.build_mushrooms("sp_mushrooms", 7))
    reg("sp_litter", M.build_leaf_litter("sp_litter", 12))
    reg("sp_bush", M.build_bush("sp_bush", 5))
    reg("sp_reeds", build_reeds("sp_reeds"))
    if A98:
        reg("sp_rock_a", A98.build_boulder98("sp_rock_a", 21, 2.4))
        reg("sp_rock_b", A98.build_boulder98("sp_rock_b", 37, 2.0, "r98rock"))
        for nm, sd in (("sp_cliff", 9), ("sp_cliff_b", 23)):     # same footprint as the old face, '98 rock
            mb = M.build_cliff_face(nm, 8.0, 6.0, sd)
            reg(nm, A98.upgrade(mb, {k: "r98rock" for k in mb.sub}, uvs=0.12))
    else:
        reg("sp_rock_a", M.build_rock_outcrop("sp_rock_a", 21))
        reg("sp_rock_b", M.build_rock_outcrop("sp_rock_b", 37))
        reg("sp_cliff", M.build_cliff_face("sp_cliff", 8.0, 6.0, 9))
        reg("sp_cliff_b", M.build_cliff_face("sp_cliff_b", 8.0, 6.0, 23))
    reg("sp_stone", M.build_standing_stone("sp_stone", 5))
    reg("sp_log", M.build_fallen_log("sp_log"))
    reg("sp_stump", build_stump("sp_stump"))
    reg("sp_logpile", build_log_pile("sp_logpile"))
    reg("sp_chopblock", build_chopping_block("sp_chopblock"))
    reg("sp_sawhorse", build_sawhorse("sp_sawhorse"))
    reg("sp_hollow", build_hollow_log("sp_hollow"))
    reg("sp_cairn", build_cairn("sp_cairn"))
    reg("sp_rubble", build_tower_rubble("sp_rubble"))
    reg("sp_fence", M.build_wood_fence("sp_fence"))
    reg("sp_lantern", M.build_lantern_post("sp_lantern"))
    reg("sp_signpost", M.build_signpost("sp_signpost"))
    reg("sp_barrel", M.build_barrel("sp_barrel"))
    reg("sp_crate", M.build_crate("sp_crate"))
    reg("sp_bench", build_log_bench("sp_bench"))
    reg("sp_tent", build_tent("sp_tent"))
    reg("sp_campfire", build_campfire("sp_campfire"))
    reg("sp_board", build_notice_board("sp_board"))
    reg("sp_table", build_table("sp_table"))
    reg("sp_stool", build_stool("sp_stool"))
    reg("sp_bed", build_bed("sp_bed"))
    reg("sp_shelf", build_shelf("sp_shelf"))
    reg("sp_roof", build_gable_roof("sp_roof", 12.0, 8.0, 3.4))
    reg("sp_rail", build_lookout_rail("sp_rail"))
    reg("sp_banner", build_banner_pole("sp_banner"))
    return st

TRAIL_MB = MB("sp_trails")
def trail(name, pts, width=1.3):
    """Every trail goes into ONE world-space mesh (one draw call for the whole network)."""
    mb, sp = M.build_path_strip(name, pts, width=width, seed=len(PATHS))
    TRAIL_MB.merge(mb)
    PATHS.extend([(float(p[0]), float(p[1])) for p in sp])

def trails_done():
    M.reg("sp_trails", TRAIL_MB)
    M.WORLD_LINES["mesh"].append("Mesh.Static %s 0 0 0 0.0 scale=1.00" % M.mpath("sp_trails"))

TRAILS = [
    # plateau / Ranger Outpost
    ("sp_trail_outpost", [(-74, 0), (-80, 1), (-86, 5), (-92, 12), (-98, 22), (-100, 31)]),
    ("sp_trail_tent", [(-86, 4), (-92, -6), (-97, -16), (-100, -21)]),
    ("sp_trail_lookout", [(-92, 13), (-86, 26), (-80, 38), (-77, 44)]),
    # gorge
    ("sp_trail_main", [(-13, 0), (-6, 0), (-1, 0)]),
    ("sp_trail_shrine", [(33, 0), (40, 2), (48, 8), (55, 18), (60, 26)]),
    ("sp_trail_pool", [(48, 6), (58, 3), (66, 1), (71, 0)]),
    ("sp_trail_north", [(40, 3), (37, 16), (34, 30), (31, 44), (29, 50)]),
    ("sp_trail_west", [(-13, 4), (-22, 14), (-32, 24), (-40, 38), (-42, 50)]),
    ("sp_trail_ford", [(7, 52), (0, 54), (-12, 56), (-26, 56), (-36, 56)]),
    ("sp_trail_sw", [(-13, -4), (-22, -16), (-34, -30), (-46, -44), (-54, -52)]),
    ("sp_trail_south", [(40, -2), (36, -14), (34, -26), (40, -42), (50, -54), (58, -58)]),
    ("sp_trail_cairn", [(64, -20), (70, -30), (76, -42), (79, -50)]),
]

def gorge_walls():
    """Rock faces in front of the 11-high masonry walls (y=+-72), a cliff band behind them, the plateau rim."""
    rng = np.random.RandomState(7)
    for side in (1, -1):
        x = -68.0
        while x < 84.0:
            if not (8.0 < x < 26.0):                       # river runs out under the wall: leave the mouth open
                nm = "sp_cliff" if rng.rand() < 0.5 else "sp_cliff_b"
                sc = rng.uniform(1.6, 2.0)
                if not _in(x, MOUTH_X, 4.0):               # same rng draws as before, so nothing else moves
                    place(nm, x, side * 70.4, yaw=0.0 if side > 0 else 180.0, scale=sc, z=-0.3)
            x += 8.0 * 1.6 * 0.9
        # cliff band behind the wall: 15-23 u above the wall top, broken into uneven segments, pines on top
        x = -118.0
        while x < 92.0:
            w = rng.uniform(26, 36); top = rng.uniform(26, 34)
            yc = side * rng.uniform(75.5, 77.5)
            brush_x_gap(x - 0.1, x + w + 0.1, yc, -1.0, 6.0, top + 1.0, MOUTH_X)
            if rng.rand() < 0.6:                                      # a lower shelf in front breaks the wall line
                sw = w * rng.uniform(0.4, 0.8)
                brush_x_gap(x + w * 0.5 - sw / 2, x + w * 0.5 + sw / 2, side * 73.6, -1.0, 1.6, rng.uniform(13.0, 18.0), MOUTH_X)
            tx = x + rng.uniform(1.5, 4.0)
            while tx < x + w - 1.5:
                args = (rng.choice(["sp_pine_tall", "sp_pine_giant", "sp_pine_mid"]), tx, yc + side * rng.uniform(-1.2, 1.5),
                        rng.uniform(0, 360), rng.uniform(0.9, 1.3))
                if not _in(tx, MOUTH_X, 1.0):
                    place(args[0], args[1], args[2], yaw=args[3], scale=args[4], z=top - 0.4)
                tx += rng.uniform(5.5, 9.0)
            x += w
    # boulders, shrubs and saplings along the top of the 11-high masonry walls soften the straight edge
    for side in (1, -1):
        x = -68.0 + rng.uniform(0, 4)
        while x < 84.0:
            k = rng.rand(); gap = _in(x, (3.0, 31.0))        # no wall top over the river mouth
            if k < 0.45:
                a = (rng.choice(["sp_rock_a", "sp_rock_b"]), rng.uniform(0, 360), rng.uniform(0.7, 1.2))
                if not gap: place(a[0], x, side * 72.4, yaw=a[1], scale=a[2], z=10.6)
            elif k < 0.75:
                a = (rng.uniform(0, 360), rng.uniform(1.0, 1.5))
                if not gap: place("sp_bush", x, side * 72.2, yaw=a[0], scale=a[1], z=10.8)
            else:
                a = (rng.uniform(0, 360), rng.uniform(0.8, 1.1))
                if not gap: place("sp_pine_small", x, side * 72.4, yaw=a[0], scale=a[1], z=10.8)
            x += rng.uniform(4.0, 8.0)
    # west end behind the plateau (was open void at x=-112)
    y = -79.0
    while y < 79.0:
        h = rng.uniform(32, 38)
        brush_y_gap(-115.5, y - 0.1, y + 20.1, -1.0, 5.0, h, GATE_Y)
        for ty in (y + 5.0, y + 15.0):
            if -70 < ty < 70:
                a = (rng.choice(["sp_pine_tall", "sp_pine_giant"]), -116.0 + rng.uniform(-0.8, 0.8), ty + rng.uniform(-2, 2),
                     rng.uniform(0, 360), rng.uniform(0.9, 1.25))
                if not _in(a[2], GATE_Y, 3.0):
                    place(a[0], a[1], a[2], yaw=a[3], scale=a[4], z=h - 1.4)
        y += 20.0
    # plateau rim: the plateau box ends at y=+-70 above the 11-high wall, so its edges dropped into the void
    for side in (1, -1):
        brush(-91.0, side * 71.6, PLATEAU_Z - 0.5, 42.4, 3.2, 6.5, "sp_cliff_128.png", tile=4.0)
    brush_y_gap(-112.6, -73.0, 73.0, PLATEAU_Z - 0.5, 1.4, 6.5, GATE_Y, tile=4.0)

def forest():
    rng = np.random.RandomState(11)
    n_tree = 0
    for _ in range(4000):
        x = rng.uniform(-66, 83); y = rng.uniform(-66, 66) * 1.0
        band = abs(y)
        # dense on the flanks, sparse glades in the middle
        p = smoothstep(26, 50, band) * 0.92 + 0.04
        if in_river(x, y, 3.0) or rng.rand() > p: continue
        kind = rng.choice(["sp_pine_small", "sp_pine_mid", "sp_pine_tall"], p=[0.3, 0.45, 0.25])
        r = {"sp_pine_small": 1.6, "sp_pine_mid": 2.4, "sp_pine_tall": 3.0}[kind]
        if not free(x, y, r): continue
        sc = rng.uniform(0.85, 1.3)
        place(kind, x, y, yaw=rng.uniform(0, 360), scale=sc, dz=-0.2, solid=r / sc)
        LINES["brush"].append("add cyl %.2f %.2f %.2f 0.45 0.45 4.00 6 0 flags=16" % (x, y, 4.0))   # trunk collision only
        n_tree += 1
        if n_tree >= 150: break
    # undergrowth (batched, draw distance capped)
    for _ in range(2300):
        x = rng.uniform(-68, 84); y = rng.uniform(-67, 67)
        if in_river(x, y, 0.3): continue
        k = rng.rand()
        if k < 0.42: nm, r = "sp_grass", 0.5
        elif k < 0.66: nm, r = "sp_fern", 0.7
        elif k < 0.78: nm, r = "sp_litter", 1.0
        elif k < 0.85: nm, r = "sp_flowers", 0.6
        elif k < 0.88: nm, r = "sp_bush", 1.0
        elif k < 0.90: nm, r = "sp_mushrooms", 0.5
        else: continue
        if abs(y) < 22 and rng.rand() < 0.55: continue        # keep the central glade readable
        if not free(x, y, r, paths=1.0, props=False): continue
        place(nm, x, y, yaw=rng.uniform(0, 360), scale=rng.uniform(0.8, 1.3))
    # river banks: reeds both sides
    for y in np.arange(-66, 67, 4.6):
        for bx in (8.4, 25.6):
            if abs(y) < 11 or abs(y - 52) < 2.5: continue
            xx = bx + rng.uniform(-0.4, 0.4); yy = float(y) + rng.uniform(-1, 1)
            if free(xx, yy, 0.6, paths=0.5, props=False):
                place("sp_reeds", xx, yy, yaw=rng.uniform(0, 360), scale=rng.uniform(0.8, 1.2))
    # rocks, logs, stumps
    for nm, cnt, r, collide in (("sp_rock_a", 14, 3.0, "rock"), ("sp_rock_b", 12, 3.0, "rock"), ("sp_log", 10, 2.6, "log"),
                                ("sp_stump", 16, 1.0, "stump"), ("sp_stone", 4, 1.0, "stone")):
        c = 0
        for _ in range(600):
            x = rng.uniform(-66, 82); y = rng.uniform(-66, 66)
            if in_river(x, y, 2.0) or not free(x, y, r): continue
            sc = rng.uniform(0.8, 1.25); yaw = rng.uniform(0, 360)
            place(nm, x, y, yaw=yaw, scale=sc, solid=r)
            if collide == "rock":
                LINES["brush"].append("add cyl %.2f %.2f %.2f %.2f %.2f %.2f 8 0 flags=16" % (x, y, 1.5 * sc, 1.8 * sc, 1.8 * sc, 1.5 * sc))
            elif collide == "log":
                a = math.radians(yaw); ex = 4.6 * sc * abs(math.cos(a)) + 1.0 * sc * abs(math.sin(a)); ey = 4.6 * sc * abs(math.sin(a)) + 1.0 * sc * abs(math.cos(a))
                LINES["brush"].append("add box %.2f %.2f %.2f %.2f %.2f %.2f 0 flags=16" % (x, y, 0.5 * sc, ex, 1.0 * sc, ey))
            elif collide == "stone":
                LINES["brush"].append("add cyl %.2f %.2f %.2f %.2f %.2f %.2f 8 0 flags=16" % (x, y, 4.3 * sc, 0.8 * sc, 0.8 * sc, 4.3 * sc))
            c += 1
            if c >= cnt: break

# ---- exploration points of interest ------------------------------------------------------------------------------
POI = {}

def poi_watchtower():
    """Fallen Watchtower, NW ridge: a ruined stone tower; inner stair blocks (0.6 rises) up to a 3.0 ledge."""
    cx, cy = -40.0, 58.0; POI["Fallen Watchtower"] = (cx, cy)
    s = "sp_stone_128.png"
    brush(cx, cy, 0.0, 9.0, 9.0, 0.6, s)                                   # plinth (one step)
    brush(cx, cy + 4.1, 0.6, 9.0, 0.9, 7.2, s)                             # north wall (full)
    brush(cx - 4.1, cy + 1.0, 0.6, 0.9, 7.0, 5.4, s)                       # west wall (broken)
    brush(cx + 4.1, cy + 2.0, 0.6, 0.9, 5.0, 3.6, s)                       # east wall (low stump)
    brush(cx - 3.0, cy - 4.1, 0.6, 3.0, 0.9, 2.2, s)                       # south wall fragments, gap in the middle
    brush(cx + 3.2, cy - 4.1, 0.6, 2.6, 0.9, 1.4, s)
    for i, z in enumerate((1.2, 1.8, 2.4, 3.0)):                           # stair along the west wall, rising north
        brush(cx - 2.8, cy - 2.0 + i * 1.2, 0.6, 1.7, 1.2, z - 0.6, s)
    brush(cx - 0.4, cy + 2.6, 0.6, 6.6, 2.2, 2.4, s)                       # the 3.0 ledge along the north wall
    place("sp_rubble", cx + 1.5, cy - 7.5, yaw=20); place("sp_rubble", cx + 7.0, cy - 2.0, yaw=75, scale=0.9)
    place("sp_log", cx + 7.5, cy + 3.5, yaw=80, scale=0.9)
    place("sp_banner", cx + 3.4, cy + 3.2, z=3.0)
    LINES["entity"] += ["pickup ManaVial %.1f %.1f 3.7 30" % (cx - 0.5, cy + 2.6), "pickup Coin %.1f %.1f 3.7 60" % (cx + 1.2, cy + 2.6),
                        "pickup Coin %.1f %.1f 3.7 60" % (cx + 2.2, cy + 2.6)]
    keep_box(cx - 8, cy - 8, cx + 8, cy + 6)

def poi_hollow():
    """Hollow Log grove, SW corner: a giant hollow trunk (walk through it) in a ring of standing stones."""
    cx, cy = -56.0, -56.0; POI["Hollow Log grove"] = (cx, cy)
    place("sp_hollow", cx, cy, yaw=30.0, z=-0.45)
    for k in range(7):
        a = k * 2 * math.pi / 7 + 0.2
        x, y = cx + math.cos(a) * 9.5, cy + math.sin(a) * 9.5
        if in_play(x, y):
            place("sp_stone", x, y, yaw=math.degrees(a), scale=0.8 + 0.1 * (k % 3))
            LINES["brush"].append("add cyl %.2f %.2f %.2f 0.7 0.7 3.6 8 0 flags=16" % (x, y, 3.6))
    for k in range(10):
        a = k * 0.63; r = 6.0 + (k % 3)
        place("sp_mushrooms", cx + math.cos(a) * r, cy + math.sin(a) * r, yaw=k * 40.0, scale=1.2)
    LINES["entity"] += ["pickup Powerup %.1f %.1f 1.0 90" % (cx, cy)]
    LINES["entity"] += ["light point %.1f %.1f 2.0 120 255 190 0.5 10 effect=4" % (cx, cy)]
    LINES["env"] += ["ParticleEmitter fly %.1f %.1f 1.5 3 5 0.3 30 0.24 0.12 170 255 200 90 220 160 0.02 7 0 0 1 0" % (cx, cy)]
    keep_box(cx - 11, cy - 11, cx + 11, cy + 11)

def poi_woodcutters():
    """Woodcutters' Clearing, SE: log piles, sawhorse, chopping block, a supply stash."""
    cx, cy = 58.0, -58.0; POI["Woodcutters' Clearing"] = (cx, cy)
    place("sp_logpile", cx + 4, cy - 4, yaw=10, solid=2.0); place("sp_logpile", cx - 5, cy - 5, yaw=-15, scale=0.9, solid=2.0)
    LINES["brush"].append("add box %.2f %.2f 0.80 3.6 1.60 3.0 0 flags=16" % (cx + 4, cy - 4))
    LINES["brush"].append("add box %.2f %.2f 0.75 3.4 1.50 2.8 0 flags=16" % (cx - 5, cy - 5))
    place("sp_sawhorse", cx + 1, cy + 3, yaw=60); place("sp_chopblock", cx - 3, cy + 2, yaw=0)
    for dx, dy in ((7, 2), (-8, 3), (2, 7), (-2, -9), (9, -8)):
        place("sp_stump", cx + dx, cy + dy, yaw=dx * 30.0, scale=1.1)
    place("sp_crate", cx + 6.5, cy + 5.5, yaw=15); place("sp_crate", cx + 7.4, cy + 4.6, yaw=40, scale=0.8); place("sp_barrel", cx + 5.6, cy + 6.4)
    LINES["brush"].append("add box %.2f %.2f 0.48 2.6 0.95 2.6 0 flags=16" % (cx + 6.9, cy + 5.1))
    place("sp_signpost", cx - 6, cy + 8, yaw=135)
    LINES["entity"] += ["pickup Ammo %.1f %.1f 0.7 30" % (cx + 6.0, cy + 3.6), "pickup HealthVial %.1f %.1f 0.7 30" % (cx - 3.0, cy + 3.5)]
    keep_box(cx - 10, cy - 10, cx + 10, cy + 9)

def poi_dock():
    """River Dock + stepping stones (N): a second crossing; small mob-free rest spot (fisherman NPC spot)."""
    y = 52.0; POI["River Dock"] = (28.0, y)
    brush(28.0, y, -0.15, 4.0, 4.0, 0.5, "sp_planks_128.png", tile=2.0)            # bank landing, top 0.35
    brush(24.0, y, -0.15, 4.0, 2.6, 0.5, "sp_planks_128.png", tile=2.0)            # pier over the water
    for px in (22.3, 25.7):
        for py in (y - 1.2, y + 1.2):
            cyl(px, py, 0.6, 0.16, 2.0, "sp_wood.png" if False else "sp_planks_128.png", sides=6)
    for i, x in enumerate(np.linspace(9.2, 20.6, 7)):                              # stepping stones, tops 0.3
        cyl(float(x), y + (0.6 if i % 2 else -0.6), 0.30, 0.95, 1.6, "sp_stone_128.png", sides=9)
    place("sp_barrel", 29.4, y + 1.4); place("sp_crate", 29.6, y - 1.3, yaw=20)
    place("sp_stool", 25.0, y + 0.6, z=0.35)
    place("sp_lantern", 30.2, y + 2.0, yaw=200, scale=0.8)
    LINES["entity"] += ["pickup Coin 29.0 %.1f 1.1 60" % (y - 0.2)]
    KEEP_OUT.append((26.0, y, 4.5)); KEEP_OUT.append((15.0, y, 2.0))

def poi_cairn():
    """Pilgrim's Cairn, E beside the falls: a prayer cairn with offerings."""
    cx, cy = 79.0, -54.0; POI["Pilgrim's Cairn"] = (cx, cy)
    place("sp_cairn", cx, cy, yaw=200, solid=1.5)
    LINES["brush"].append("add cyl %.2f %.2f 3.20 1.0 1.0 3.20 8 0 flags=16" % (cx, cy))
    for k in range(5):
        a = k * 1.25
        place("sp_flowers", cx + math.cos(a) * 2.5, cy + math.sin(a) * 2.5, yaw=k * 50.0, scale=0.8)
    place("sp_stone", cx - 3.5, cy + 3.0, yaw=40, scale=0.7)
    LINES["entity"] += ["pickup EnergyCrystal %.1f %.1f 1.0 60" % (cx - 1.8, cy + 1.6), "pickup HealthVial %.1f %.1f 0.7 30" % (cx - 0.6, cy + 2.8)]
    keep_box(cx - 5, cy - 5, cx + 5, cy + 5)

# ---- Ranger Outpost (mob-free hub on the plateau) ---------------------------------------------------------------
NPC_SPOTS = []    # (id, x, y, z, yaw, role)

def outpost():
    Z = PLATEAU_Z
    POI["Ranger Outpost"] = (-95.0, 10.0)
    # cabin: log walls 12 x 8, door gap in the south wall, interior headroom 5.6
    cx, cy = -100.0, 38.0; L, W, H, T = 12.0, 8.0, 5.6, 0.6
    lw = "sp_logwall_128.png"
    brush(cx, cy, Z, L, W, 0.2, "sp_planks_128.png", tile=3.0)                          # floor (0.2 rise)
    brush(cx, cy + W / 2 - T / 2, Z, L, T, H, lw, tile=5.6)                              # north
    brush(cx - L / 2 + T / 2, cy, Z, T, W, H, lw, tile=5.6)                              # west
    brush(cx + L / 2 - T / 2, cy, Z, T, W, H, lw, tile=5.6)                              # east
    dg = 2.4
    seg = (L - dg) / 2
    brush(cx - dg / 2 - seg / 2, cy - W / 2 + T / 2, Z, seg, T, H, lw, tile=5.6)         # south, either side of the door
    brush(cx + dg / 2 + seg / 2, cy - W / 2 + T / 2, Z, seg, T, H, lw, tile=5.6)
    brush(cx, cy - W / 2 - 0.9, Z, 3.4, 1.6, 0.3, "sp_planks_128.png", tile=2.0)        # porch step
    place("sp_roof", cx, cy, z=Z + H)
    place("sp_table", cx + 2.5, cy + 0.5, z=Z + 0.2, yaw=0); place("sp_stool", cx + 2.5, cy - 0.6, z=Z + 0.2); place("sp_stool", cx + 3.6, cy + 1.2, z=Z + 0.2)
    place("sp_bed", cx - 3.9, cy + 2.4, z=Z + 0.2, yaw=0); place("sp_shelf", cx - 1.0, cy + 3.4, z=Z + 0.2, yaw=0)
    place("sp_barrel", cx + 5.0, cy + 3.0, z=Z + 0.2)
    LINES["entity"] += ["light point %.1f %.1f %.1f 255 196 130 0.55 12 effect=2" % (cx, cy, Z + 4.2)]
    # campfire circle
    fx, fy = -92.0, 9.0
    place("sp_campfire", fx, fy, solid=1.6)
    LINES["brush"].append("add cyl %.2f %.2f %.2f 1.2 1.2 0.6 8 0 flags=16" % (fx, fy, Z + 0.6))
    for k, a in enumerate((20, 100, 190, 280)):
        r = math.radians(a)
        place("sp_bench", fx + math.cos(r) * 3.4, fy + math.sin(r) * 3.4, yaw=a + 90)
    LINES["entity"] += ["light point %.1f %.1f %.1f 255 150 60 0.75 14 effect=2" % (fx, fy, Z + 1.6)]
    LINES["env"] += ["ParticleEmitter fire %.1f %.1f %.1f 26 0.8 1.6 10 0.32 0.05 255 180 80 255 70 10 -1.5 0.7 0 0 1 0 glow=1" % (fx, fy, Z + 0.4),
                     "ParticleEmitter smoke %.1f %.1f %.1f 4 6 1.0 12 0.4 1.8 150 150 150 110 110 120 -0.3 0.6 0 0 1 0" % (fx, fy, Z + 1.6),
                     "ParticleEmitter sparks %.1f %.1f %.1f 5 1.4 1.4 40 0.1 0.04 255 220 140 255 120 40 0.2 0.6 0 0 1 0 glow=1" % (fx, fy, Z + 0.6)]
    # quartermaster tent + supplies
    tx, ty = -100.0, -24.0
    place("sp_tent", tx, ty, yaw=270.0)       # opening faces east (OZONE yaw turns the prop clockwise seen from above)
    LINES["brush"].append("add box %.2f %.2f %.2f 4.2 3.0 4.4 0 flags=16" % (tx - 0.6, ty, Z + 1.5))
    for dx, dy, nm in ((3.2, 3.0, "sp_crate"), (3.6, 4.0, "sp_crate"), (3.0, -3.2, "sp_barrel"), (3.9, -3.0, "sp_barrel"), (-2.8, 3.8, "sp_logpile")):
        place(nm, tx + dx, ty + dy, yaw=dx * 20.0, solid=1.0)
    LINES["brush"].append("add box %.2f %.2f %.2f 2.2 0.95 2.4 0 flags=16" % (tx + 3.4, ty + 3.5, Z + 0.48))
    place("sp_lantern", tx + 4.6, ty - 1.2, yaw=270)
    LINES["entity"] += ["light point %.1f %.1f %.1f 255 206 140 0.45 10 effect=2" % (tx + 4.6, ty - 1.2, Z + 3.6)]
    LINES["entity"] += ["pickup HealthVial %.1f %.1f %.1f 30" % (tx + 2.0, ty + 1.0, Z + 0.7), "pickup ManaVial %.1f %.1f %.1f 30" % (tx + 2.0, ty - 1.0, Z + 0.7),
                        "pickup Ammo %.1f %.1f %.1f 30" % (tx + 2.6, ty, Z + 0.7)]
    # notice board (quest board) by the spawn, lookout deck at the NE rim, palisade, banners
    place("sp_board", -85.0, 12.0, yaw=337.0, solid=1.4)     # faces the spawn
    LINES["brush"].append("add box -85.00 12.00 %.2f 2.4 2.8 0.5 0 flags=16" % (Z + 1.4))
    brush(-76.5, 44.0, Z, 5.0, 5.0, 0.5, "sp_planks_128.png", tile=2.0)             # lookout deck, top +0.5
    place("sp_rail", -76.5, 46.6, z=Z + 0.5); place("sp_rail", -74.1, 44.0, yaw=90, z=Z + 0.5)
    place("sp_banner", -78.8, 46.2, z=Z + 0.5); place("sp_banner", -83.0, -3.0); place("sp_banner", -83.0, 3.0)
    for x in np.arange(-108.0, -73.0, 4.0):                                          # palisade along the rims
        for side in (1, -1):
            place("sp_fence", float(x) + 2.0, side * 69.0, yaw=0.0)
    for y in np.arange(-66.0, 66.0, 4.0):
        if not _in(float(y) + 2.0, GATE_Y, 2.0):                                    # west gate stays open
            place("sp_fence", -110.5, float(y) + 2.0, yaw=90.0)
    for x, y in ((-82.0, -6.0), (-82.0, 6.0), (-95.0, 30.0)):
        place("sp_lantern", x, y, yaw=90.0)
    place("sp_signpost", -76.0, 4.0, yaw=270.0)
    # outpost dressing: trees round the edge, grass
    rng = np.random.RandomState(31)
    for _ in range(260):
        x = rng.uniform(-110, -72); y = rng.uniform(-67, 67)
        if -104 < x < -80 and -30 < y < 50 and rng.rand() < 0.85: continue           # keep the camp open
        if rng.rand() < 0.12 and free(x, y, 2.6):
            place(rng.choice(["sp_pine_mid", "sp_pine_tall"]), x, y, yaw=rng.uniform(0, 360), scale=rng.uniform(0.9, 1.2), dz=-0.2, solid=2.4)
            LINES["brush"].append("add cyl %.2f %.2f %.2f 0.45 0.45 4.00 6 0 flags=16" % (x, y, Z + 4.0))
        elif free(x, y, 0.5, paths=1.0, props=False):
            place(rng.choice(["sp_grass", "sp_fern", "sp_flowers"]), x, y, yaw=rng.uniform(0, 360), scale=rng.uniform(0.8, 1.2))
    # Quest NPC spots (no NPC yet: the talk/quest runtime does not exist).  Each has a seat or post to stand at.
    NPC_SPOTS.extend([
        ("ranger_captain", -86.5, 10.5, Z, 200.0, "quest giver at the notice board - first contact after the spawn"),
        ("quartermaster", -96.8, -24.0, Z, 90.0, "vendor / supply quests, in front of the tent"),
        ("herbalist", -100.0, 32.6, Z, 180.0, "on the cabin porch - gathering quests (flowers, mushrooms in the gorge)"),
        ("scout", -76.5, 44.0, Z + 0.5, 90.0, "on the lookout deck - points out the watchtower and the cairn"),
        ("storyteller", -92.0, 12.4, Z, 180.0, "at the campfire - lore, the shrine and the scar"),
        ("fisherman", 25.0, 52.6, 0.35, 270.0, "River Dock (mob-free rest spot in the gorge)"),
    ])

def atmosphere():
    rng = np.random.RandomState(5)
    for k in range(4):                                                                # pollen / dust in the sun
        x = rng.uniform(-60, 75); y = rng.uniform(-50, 50)
        LINES["env"].append("ParticleEmitter fly %.1f %.1f 2.5 3 7 0.25 40 0.2 0.1 255 246 200 255 230 150 -0.01 9 0 0 1 0" % (x, y))
    for y in (-40.0, 30.0):                                                           # river mist
        LINES["env"].append("ParticleEmitter mist 17.0 %.1f -0.2 6 4.0 0.6 30 0.6 2.2 230 238 240 205 215 225 -0.05 6 0 0 1 0" % y)
    for x, y in ((-95.0, 0.0),):                                                       # outpost pollen
        LINES["env"].append("ParticleEmitter fly %.1f %.1f %.1f 2 7 0.25 40 0.2 0.1 255 246 200 255 230 150 -0.01 9 0 0 1 0" % (x, y, PLATEAU_Z + 2.0))

AMB = "GameData/Audio/Ambience/Music_Atmo_%d.wav"
def ambience():
    def z(name, x0, y0, z0, x1, y1, z1, n, vol):
        LINES["zone"].append("zone sound %.1f %.1f %.1f %.1f %.1f %.1f 1 name=%s ambience=%s volume=%.2f" % (x0, y0, z0, x1, y1, z1, name, AMB % n, vol))
    z("sp_amb_gorge", -122, -82, -12, 160, 82, 52, 1, 1.6)
    z("sp_amb_outpost", -112, -70, 14, -70, 70, 40, 2, 1.3)
    z("sp_amb_cabin", -106, 34, 17, -94, 42, 24, 3, 1.0)
    z("sp_amb_hollow", -67, -67, -2, -45, -45, 12, 2, 1.6)
    z("sp_amb_dock", 20, 46, -2, 34, 58, 8, 2, 1.2)
    z("sp_amb_shrine", 56, 26, -2, 80, 48, 12, 3, 1.5)
    z("sp_amb_scar", 92, -50, -8, 182, 48, 40, 3, 1.8)

# ================================================================================================================
def write_world(base):
    M.batch_plants()
    out = [BEGIN,
           "# Detail / exploration / safe-area pass. Areas: " + ", ".join("%s (%.0f, %.0f)" % (k, v[0], v[1]) for k, v in POI.items()) + ".",
           "# QUEST NPC SPOTS (for the planned MMO-style quest system; no NPC is placed yet - the runtime has no talkable NPC):"]
    for nid, x, y, z, yaw, role in NPC_SPOTS:
        out.append("#   %-15s %7.1f %6.1f %5.1f yaw %5.1f  %s" % (nid, x, y, z, yaw, role))
    out.append("# Mob-free: the plateau (Ranger Outpost) and the River Dock. Keep `npc` lines out of x<-70 and the dock.")
    out += LINES["brush"] + M.WORLD_LINES["mesh"] + LINES["entity"] + LINES["env"] + LINES["zone"] + [END]
    text = base.rstrip("\n") + "\n\n" + "\n".join(out) + "\n"
    with open(WORLD_FILE, "w", encoding="utf-8", newline="") as f:
        f.write(text.replace("\n", EOL))
    return len(out)

# Batch rules: (prefix, meshes, cell size, max draw distance; 0 = unlimited)
M.BATCH = (
    ("sp_b_plant", ("sp_grass", "sp_fern", "sp_flowers", "sp_mushrooms", "sp_litter", "sp_reeds", "sp_bush"), 64.0, 75.0),
    ("sp_b_tree", ("sp_pine_small", "sp_pine_mid", "sp_pine_tall", "sp_pine_giant"), 96.0, 0.0),
    ("sp_b_rock", ("sp_rock_a", "sp_rock_b", "sp_cliff", "sp_cliff_b", "sp_stone", "sp_log", "sp_stump", "sp_rubble", "sp_cairn"), 96.0, 0.0),
    ("sp_b_camp", ("sp_fence", "sp_lantern", "sp_signpost", "sp_barrel", "sp_crate", "sp_bench", "sp_tent", "sp_campfire", "sp_board",
                   "sp_table", "sp_stool", "sp_bed", "sp_shelf", "sp_roof", "sp_rail", "sp_banner", "sp_logpile", "sp_chopblock",
                   "sp_sawhorse"), 96.0, 0.0),
)

if __name__ == "__main__":
    import glob
    for old in glob.glob(os.path.join(MODELDIR, "sp_*.glb")):      # stale batches from an earlier layout
        try: os.remove(old)
        except OSError: pass                                         # read-only/no-delete mounts: files are overwritten
    base = read_base()
    collect_keepouts(base)
    make_textures()
    st = build_all_meshes()
    for name, pts in TRAILS: trail(name, pts)
    trails_done()
    gorge_walls(); outpost()
    poi_watchtower(); poi_hollow(); poi_woodcutters(); poi_dock(); poi_cairn()
    forest(); atmosphere(); ambience()
    n = write_world(base)
    print("SilentPines: %d generated lines, %d mesh instances, %d brushes, %d meshes" % (n, len(M.INST), len(LINES["brush"]), len(st)))
    for k, v in sorted(st.items()): print("  %-16s %6d tris" % (k, v))
