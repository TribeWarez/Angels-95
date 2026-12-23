#!/usr/bin/env python3
"""Northwind_Refinery '98 pass - the Silent Pines treatment for the deathmatch refinery (deterministic, idempotent).

    python3 tools/gen_northwind_refinery.py [repo_root]           # 1. brush detail pass (cover, snow caps, lamps, pickups)
    python3 tools/gen_northwind98.py [repo_root]                  # 2. this pass - run it again after every step 1
    python3 tools/gen_northwind98.py [repo_root] --remove         # undo step 2 (back to the brush look)
    Angels95 --world Northwind_Refinery --bake-lightmap 0.5       # 3. re-bake the ground lightmap after geometry changes

The LAYOUT IS UNCHANGED.  Every drawn brush (hand-authored and step 1's) keeps its exact numbers as a collision-only
proxy (`flags=16`), and the look comes from textured models built on top of the same boxes and cylinders:

  * Painted 256 px '98 textures (oztex/nw98_*.png, shared by every model, gamma pre-compensated like Silent Pines):
    corrugated cladding with a concrete plinth on the yard walls, riveted panels in the corridors, grating catwalks,
    diamond-plate stairs, white tanks with weld seams, brick furnace house and stack, crates, containers, oil drums,
    jersey barriers, insulated pipes, hazard paint, yellow rails, ice, slush trails.
  * Shape-aware conversion: thin long boxes become round pipes with flanges, generated drum stacks become ribbed drums,
    barriers get the jersey profile, snow caps and drifts get soft tops, rails become posts + tubes, tanks get weld rings,
    ladders and roof rails, glow brushes become self-lit (`oz_glow`) lenses, strips and bulbs.
  * Detail nobody collides with: icicles under every outdoor roof edge, conduit runs on the yard walls, floodlight
    heads on the lamp poles, glowing yard signs over the doors (N TANK FARM / S FURNACE / W LOADING / E PROCESS) and a
    NORTHWIND title board, drifts along the wall bases, slush trails on the walking lines, manhole covers.
  * Everything is merged into 9 cell batches (80 u cells, the hall is one cell) - ~1700 estimated brush draw calls
    become well under the 500 budget.  The floors stay brushes so the baked ground lightmap still finds the ground.
  * Lights to 23 of 24 (step 1 drops its hall, furnace-yard and beacon lights; the tree light goes, its bulbs glow), moonlight lower and a little
    stronger so the lightmap's moon shadows read, time limit switched on (deathmatch: 30 frags / 15 minutes).

Hand-line edits are reversible: a converted line is kept as `#nw98p <original>` (proxy follows) or `#nw98d <original>`
(dropped: bulbs, decals and glow plates that only ever were decoration), a swapped line as `#nw98r <original>`.
Needs numpy + Pillow.  Loads tools/gen_moonlit_hill.py as a library (GLB writer, mesh builder) and the Silent Pines
'98 helpers (tools/spz_art98.py, tools/spz_sites98.py).
"""
import os, sys, math, re, json, struct, importlib.util, glob
import numpy as np
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
_args = [a for a in sys.argv[1:] if not a.startswith("--")]
ROOT = os.path.abspath(_args[0]) if _args else os.path.abspath(os.path.join(HERE, ".."))
REMOVE = "--remove" in sys.argv

_argv = sys.argv[:]
sys.argv = [sys.argv[0], ROOT]
_sp = importlib.util.spec_from_file_location("gen_moonlit_lib", os.path.join(HERE, "gen_moonlit_hill.py"))
M = importlib.util.module_from_spec(_sp); sys.modules["gen_moonlit_lib"] = M; _sp.loader.exec_module(M)
sys.argv = _argv
if HERE not in sys.path: sys.path.insert(0, HERE)
import spz_art98 as A
import spz_sites98 as S

WORLD = "Northwind_Refinery"
WDIR = os.path.join(ROOT, "GameData", "Worlds", WORLD)
TEXDIR = os.path.join(WDIR, "oztex")
TILEDIR = os.path.join(TEXDIR, "tileset")
MODELDIR = os.path.join(WDIR, "Models")
WREL = "GameData/Worlds/" + WORLD
WORLD_FILE = os.path.join(WDIR, "World.ozone")
SP = sys.modules[__name__]
A.init(M, SP); S.init(M, SP, A)
M.WORLD_NAME, M.WDIR, M.TEXDIR, M.TILEDIR, M.MODELDIR, M.WREL = WORLD, WDIR, TEXDIR, TILEDIR, MODELDIR, WREL
M.TEXSRC = {}
M.TEX_BYTES.clear(); M.MESHES.clear(); M.INST.clear()
M.SMOOTH_PREFIX = ("nw_",)              # painted for mipmapped trilinear sampling
M.SHARED_TEX_PREFIX = ("nw_",)          # every batch references the shared oztex/nw98_*.png files
V = M.V
G, F, C, SS = M.grid, M.fbm_at, M.colorize, M.smoothstep
_u8 = lambda rgb: (np.clip(rgb, 0, 1) * 255 + 0.5).astype(np.uint8)
TAU = 2 * math.pi

BEGIN = "# >>> GENERATED 98 pass (tools/gen_northwind98.py) - do not edit by hand; re-run the generator ---"
END = "# <<< GENERATED 98 pass ---"
LIGHTS_MARK = "# ============================================================================\n# Lights\n"

# =================================================================================================================
# TEXTURES (256 px painted, stored gamma pre-compensated: LitFog linearises sRGB, which washes plain textures out)
# =================================================================================================================
def T_snow(n=256, seed=2001):
    X, Y = G(n, n)
    drift = F(X, Y, 3, 3, 4, seed)
    rip = 0.5 + 0.5 * np.sin((X * 0.8 + Y * 0.35) * TAU * 7 + drift * 8)
    t = 0.56 + 0.22 * (drift - 0.5) + 0.10 * (rip - 0.5) + 0.14 * (F(X, Y, 24, 24, 3, seed + 1) - 0.5)
    rgb = C(t, [(0, (132, 148, 178)), (0.45, (196, 208, 228)), (1, (246, 250, 255))])
    grit = SS(0.74, 0.84, F(X, Y, 10, 10, 3, seed + 2))[..., None]          # trodden grey patches
    rgb = rgb * (1 - 0.35 * grit) + np.array([118, 122, 132]) / 255.0 * 0.35 * grit
    r = np.random.RandomState(seed); sp = r.rand(n, n) > 0.996
    rgb[sp] = 1.0
    return _u8(rgb)

def T_clad(n=256, seed=2002):
    """Corrugated wall cladding: 16 ribs per tile, blue-grey paint, rust running down from the top and the sheet seam,
    a grime band at the foot.  Image top = top of a 10-high wall (box projection maps v to -z)."""
    X, Y = G(n, n)
    rib = 0.5 + 0.5 * np.cos(X * TAU * 16)
    t = 0.5 + 0.24 * (F(X, Y, 4, 4, 3, seed) - 0.5) + 0.08 * (F(X, Y, 48, 6, 2, seed + 1) - 0.5)
    rgb = C(t, [(0, (52, 64, 78)), (0.5, (84, 98, 112)), (1, (122, 134, 146))])
    rgb = rgb * (0.74 + 0.36 * rib)[..., None]
    streak = SS(0.55, 0.82, F(X, Y, 56, 3, 2, seed + 2)) * (np.clip(1.0 - Y * 1.6, 0, 1) ** 1.5 + 0.7 * SS(0.47, 0.5, Y) * (1 - SS(0.5, 0.75, Y)))
    rust = np.array([112, 60, 34]) / 255.0
    rgb = rgb * (1 - 0.6 * streak[..., None]) + rust * 0.6 * streak[..., None]
    seam = np.abs(Y - 0.5) < 0.006
    rgb[seam] *= 0.45
    riv = (np.abs(Y - 0.515) < 0.008) & (rib > 0.9)
    rgb[riv] = rgb[riv] * 0.6 + 0.25
    grime = SS(0.78, 1.0, Y)[..., None] * (0.7 + 0.3 * F(X, Y, 20, 4, 2, seed + 3)[..., None])
    rgb = rgb * (1 - 0.55 * grime) + np.array([46, 40, 36]) / 255.0 * 0.4 * grime
    return _u8(rgb)

def T_panel(n=256, seed=2003):
    """Riveted steel plates (corridors, process blocks): 2x2 plates per tile, chipped grey-green paint."""
    X, Y = G(n, n)
    t = 0.5 + 0.2 * (F(X, Y, 6, 6, 3, seed) - 0.5) + 0.1 * (F(X, Y, 40, 40, 2, seed + 1) - 0.5)
    rgb = C(t, [(0, (48, 58, 56)), (0.5, (78, 90, 86)), (1, (114, 124, 118))])
    px, py = (X * 2) % 1.0, (Y * 2) % 1.0
    edge = np.minimum(np.minimum(px, 1 - px), np.minimum(py, 1 - py))
    rgb = rgb * (1 + 0.18 * SS(0.03, 0.0, edge) * (py < 0.5))[..., None]       # lit upper lip
    rgb[edge < 0.008] *= 0.35
    rv = ((np.minimum(px, 1 - px) < 0.035) | (np.minimum(py, 1 - py) < 0.035)) & \
         ((np.abs(((X * 16) % 1.0) - 0.5) < 0.12) & (np.abs(((Y * 16) % 1.0) - 0.5) < 0.12))
    rgb[rv] = rgb[rv] * 0.5 + 0.28
    chip = SS(0.70, 0.76, F(X, Y, 18, 18, 3, seed + 2))[..., None]
    rgb = rgb * (1 - chip) + np.array([96, 58, 36]) / 255.0 * chip
    rgb = rgb * (1 - 0.3 * SS(0.85, 1.0, Y))[..., None]
    return _u8(rgb)

def T_grate(n=256, seed=2004):
    X, Y = G(n, n)
    rgb = np.zeros((n, n, 3)) + np.array([16, 18, 22]) / 255.0
    tone = (0.75 + 0.5 * F(X, Y, 8, 8, 3, seed))[..., None]
    bar = np.array([104, 108, 112]) / 255.0 * tone
    vx = ((X * 16) % 1.0) < 0.22
    hy = ((Y * 32) % 1.0) < 0.28
    rgb = np.where((vx | hy)[..., None], bar, rgb)
    frame = ((X * 2) % 1.0 < 0.03) | ((Y * 2) % 1.0 < 0.03)
    rgb = np.where(frame[..., None], np.array([132, 132, 128]) / 255.0 * tone, rgb)
    rust = SS(0.66, 0.78, F(X, Y, 12, 12, 3, seed + 1))[..., None] * (vx | hy | frame)[..., None]
    rgb = rgb * (1 - 0.6 * rust) + np.array([110, 62, 34]) / 255.0 * 0.6 * rust
    snow = SS(0.72, 0.8, F(X, Y, 9, 9, 3, seed + 2))[..., None] * (vx | hy)[..., None]
    rgb = rgb * (1 - snow) + np.array([214, 222, 236]) / 255.0 * snow
    return _u8(rgb)

def T_tread(n=256, seed=2005):
    X, Y = G(n, n)
    t = 0.5 + 0.2 * (F(X, Y, 5, 5, 3, seed) - 0.5)
    rgb = C(t, [(0, (62, 64, 66)), (0.5, (96, 98, 100)), (1, (140, 142, 144))])
    cx = (X * 16) % 1.0; cy = (Y * 16) % 1.0
    k = ((np.floor(X * 16) + np.floor(Y * 16)) % 2).astype(bool)
    dx, dy = cx - 0.5, cy - 0.5
    u = np.where(k, dx + dy, dx - dy); v = np.where(k, dx - dy, dx + dy)
    lozenge = (np.abs(u) < 0.32) & (np.abs(v) < 0.08)
    lit = lozenge & (v < 0)
    rgb[lozenge] *= 1.25; rgb[lit] = np.clip(rgb[lit] * 1.15, 0, 1)
    sh = (np.abs(u) < 0.34) & (v > 0.08) & (v < 0.12)
    rgb[sh] *= 0.6
    rust = SS(0.68, 0.78, F(X, Y, 10, 10, 3, seed + 1))[..., None]
    rgb = rgb * (1 - 0.5 * rust) + np.array([108, 64, 38]) / 255.0 * 0.5 * rust
    return _u8(rgb)

def T_pipe(n=256, seed=2006):
    """Insulated pipe cladding: rows run ALONG the pipe (v), aluminium bands with lapped seams."""
    X, Y = G(n, n)
    t = 0.55 + 0.16 * (F(X, Y, 4, 16, 3, seed) - 0.5) + 0.06 * (F(X, Y, 64, 64, 1, seed + 1) - 0.5)
    rgb = C(t, [(0, (98, 104, 110)), (0.5, (146, 152, 156)), (1, (190, 194, 196))])
    by = (Y * 4) % 1.0
    rgb = rgb * (0.86 + 0.2 * by)[..., None]                    # each band overlaps the next: bright lip, dark under
    rgb[by < 0.025] *= 0.45
    rgb[(by > 0.025) & (by < 0.05)] *= 1.15
    strap = np.abs(by - 0.5) < 0.02
    rgb[strap] = rgb[strap] * 0.7 + 0.12
    dent = SS(0.74, 0.8, F(X, Y, 14, 14, 3, seed + 2))[..., None]
    rgb = rgb * (1 - 0.25 * dent)
    return _u8(rgb)

def T_tank(n=256, seed=2007):
    """White-painted tank shell: plate rows, staggered vertical welds, rust runs from the seams, a dark band at the foot."""
    X, Y = G(n, n)
    t = 0.55 + 0.18 * (F(X, Y, 4, 4, 3, seed) - 0.5) + 0.06 * (F(X, Y, 48, 48, 2, seed + 1) - 0.5)
    rgb = C(t, [(0, (150, 152, 148)), (0.5, (192, 192, 184)), (1, (224, 222, 212))])
    row = np.floor(Y * 4); ry = (Y * 4) % 1.0
    vx = ((X * 2 + row * 0.5) % 1.0)
    weld = (ry < 0.02) | (np.minimum(vx, 1 - vx) < 0.008)
    rgb[weld] = rgb[weld] * 0.62
    bead = ((ry > 0.02) & (ry < 0.035))
    rgb[bead] = rgb[bead] * 1.05
    run = SS(0.6, 0.82, F(X, Y, 64, 3, 2, seed + 2)) * SS(0.0, 0.3, ry) * (1 - SS(0.3, 0.9, ry))
    rgb = rgb * (1 - 0.55 * run[..., None]) + np.array([120, 66, 36]) / 255.0 * 0.55 * run[..., None]
    rgb = rgb * (1 - 0.3 * SS(0.9, 1.0, Y))[..., None]
    return _u8(rgb)

def T_brick(n=256, seed=2008):
    X, Y = G(n, n)
    rows = 16; row = np.floor(Y * rows); ry = (Y * rows) % 1.0
    bx = (X * 8 + 0.5 * (row % 2)); col = np.floor(bx); rx = bx % 1.0
    rng = np.random.RandomState(seed); tone = rng.uniform(-0.12, 0.12, (rows + 1, 10))
    tb = tone[row.astype(int) % rows, col.astype(int) % 9]
    t = 0.5 + tb + 0.18 * (F(X, Y, 32, 32, 2, seed + 1) - 0.5)
    rgb = C(t, [(0, (62, 28, 22)), (0.5, (104, 48, 34)), (1, (146, 78, 56))])
    mortar = (ry < 0.1) | (rx < 0.05)
    rgb = np.where(mortar[..., None], np.array([58, 54, 50]) / 255.0 * (0.8 + 0.4 * F(X, Y, 20, 20, 2, seed + 2))[..., None], rgb)
    soot = SS(0.55, 0.85, F(X, Y, 4, 2, 3, seed + 3))[..., None]           # tileable soot (no gradient: no seam per tile)
    rgb = rgb * (1 - 0.45 * soot)
    return _u8(rgb)

def T_ceil(n=256, seed=2009):
    a = S.tex_concrete98(n, seed).astype(float) / 255.0
    return _u8(a * np.array([0.78, 0.80, 0.84]))

def T_conc(n=256, seed=2010):
    return S.tex_concrete98(n, seed)

def T_crate(n=256, seed=2011):
    """Wooden crate face (each face gets the whole image): frame, planks, diagonal brace, stencil."""
    X, Y = G(n, n)
    grain = F(X, Y, 3, 28, 3, seed)
    t = 0.5 + 0.3 * (grain - 0.5) + 0.12 * (F(X, Y, 40, 40, 2, seed + 1) - 0.5)
    rgb = C(t, [(0, (70, 48, 28)), (0.5, (120, 88, 54)), (1, (168, 132, 86))])
    plank = (Y * 5) % 1.0
    rgb[plank < 0.04] *= 0.4
    img = Image.fromarray(_u8(rgb)); d = ImageDraw.Draw(img)
    fr = (92, 64, 38)
    for k in range(4):
        d.rectangle([k, k, n - 1 - k, n - 1 - k], outline=(54, 36, 20))
    d.rectangle([0, 0, n, 22], fill=fr); d.rectangle([0, n - 23, n, n], fill=fr)
    d.rectangle([0, 0, 22, n], fill=fr); d.rectangle([n - 23, 0, n, n], fill=fr)
    d.polygon([(22, n - 40), (40, n - 22), (n - 22, 40), (n - 40, 22)], fill=(104, 74, 44))
    for (x, y) in ((11, 11), (n - 12, 11), (11, n - 12), (n - 12, n - 12)):
        d.ellipse([x - 3, y - 3, x + 3, y + 3], fill=(40, 38, 36))
    # No stencil text: the crate faces' UV orientation differs per face, so lettering read backwards on some of them.
    a = np.array(img).astype(float) / 255.0
    wear = SS(0.7, 0.8, F(X, Y, 8, 8, 3, seed + 2))[..., None]
    return _u8(a * (1 - 0.25 * wear))

def T_cont(n=256, seed=2012):
    X, Y = G(n, n)
    rib = 0.5 + 0.5 * np.sign(np.sin(X * TAU * 12)) * np.abs(np.sin(X * TAU * 12)) ** 0.5
    t = 0.5 + 0.22 * (F(X, Y, 4, 4, 3, seed) - 0.5)
    rgb = C(t, [(0, (92, 32, 26)), (0.5, (138, 54, 40)), (1, (172, 84, 62))])
    rgb = rgb * (0.78 + 0.3 * rib)[..., None]
    rail = (Y < 0.05) | (Y > 0.95)
    rgb[rail] = rgb[rail] * 0.6
    rust = SS(0.6, 0.8, F(X, Y, 40, 4, 2, seed + 1))[..., None] * (0.4 + 0.6 * (1 - Y))[..., None]
    rgb = rgb * (1 - 0.5 * rust) + np.array([74, 40, 24]) / 255.0 * 0.5 * rust
    return _u8(rgb)

def T_drum(n=256, seed=2013):
    """Oil drum wrap: u around, v down the drum (image top = lid); two rolling hoops and a hazard label."""
    X, Y = G(n, n)
    t = 0.5 + 0.2 * (F(X, Y, 6, 3, 3, seed) - 0.5)
    rgb = C(t, [(0, (26, 52, 92)), (0.5, (42, 78, 128)), (1, (70, 108, 160))])
    for h in (0.33, 0.66):
        b = np.abs(Y - h) < 0.025
        rgb[b] = rgb[b] * 1.35
        rgb[np.abs(Y - h - 0.03) < 0.01] *= 0.55
    rgb[(Y < 0.05) | (Y > 0.95)] *= 0.6
    img = Image.fromarray(_u8(rgb)); d = ImageDraw.Draw(img)
    d.rectangle([96, 104, 160, 150], fill=(214, 206, 180))
    d.polygon([(128, 108), (152, 127), (128, 146), (104, 127)], fill=(226, 130, 30))
    a = np.array(img).astype(float) / 255.0
    dent = SS(0.66, 0.78, F(X, Y, 10, 10, 3, seed + 1))[..., None]
    a = a * (1 - dent * 0.55) + np.array([100, 60, 36]) / 255.0 * dent * 0.55
    return _u8(a)

def T_mach(n=256, seed=2014):
    X, Y = G(n, n)
    t = 0.5 + 0.2 * (F(X, Y, 5, 5, 3, seed) - 0.5) + 0.08 * (F(X, Y, 48, 48, 2, seed + 1) - 0.5)
    rgb = C(t, [(0, (40, 70, 64)), (0.5, (62, 100, 90)), (1, (98, 136, 122))])
    px, py = (X * 2) % 1.0, (Y * 2) % 1.0
    rgb[(np.minimum(px, 1 - px) < 0.01) | (np.minimum(py, 1 - py) < 0.01)] *= 0.4
    bolt = (np.hypot((px - 0.06) * 30, (py - 0.06) * 30) < 0.6) | (np.hypot((px - 0.94) * 30, (py - 0.06) * 30) < 0.6) | \
           (np.hypot((px - 0.06) * 30, (py - 0.94) * 30) < 0.6) | (np.hypot((px - 0.94) * 30, (py - 0.94) * 30) < 0.6)
    rgb[bolt] = np.array([150, 150, 140]) / 255.0
    chip = SS(0.68, 0.74, F(X, Y, 20, 20, 3, seed + 2))[..., None]
    rgb = rgb * (1 - chip) + np.array([120, 116, 108]) / 255.0 * chip
    oil = SS(0.6, 0.9, F(X, Y, 6, 2, 3, seed + 3))[..., None] * SS(0.6, 1.0, Y)[..., None]
    return _u8(rgb * (1 - 0.45 * oil))

def T_hazard(n=256, seed=2015):
    X, Y = G(n, n)
    band = (np.floor((X + Y) * 8) % 2).astype(float)
    rgb = band[..., None] * np.array([224, 172, 30]) / 255.0 + (1 - band[..., None]) * np.array([30, 28, 26]) / 255.0
    rgb = rgb * (0.7 + 0.45 * F(X, Y, 8, 8, 3, seed))[..., None]
    wear = SS(0.6, 0.75, F(X, Y, 6, 6, 3, seed + 1))[..., None]
    return _u8(rgb * (1 - wear) + np.array([104, 100, 96]) / 255.0 * wear)

def T_rail(n=128, seed=2016):
    X, Y = G(n, n)
    t = 0.5 + 0.25 * (F(X, Y, 6, 6, 3, seed) - 0.5)
    rgb = C(t, [(0, (150, 112, 24)), (0.5, (204, 160, 40)), (1, (236, 196, 72))])
    chip = SS(0.7, 0.76, F(X, Y, 16, 16, 3, seed + 1))[..., None]
    return _u8(rgb * (1 - chip) + np.array([54, 50, 46]) / 255.0 * chip)

def T_ice(n=128, seed=2017):
    X, Y = G(n, n)
    t = 0.5 + 0.35 * (F(X, Y, 16, 2, 3, seed) - 0.5)
    return _u8(C(t, [(0, (150, 190, 220)), (0.5, (196, 228, 246)), (1, (240, 252, 255))]))

def T_steel(n=128, seed=2018):
    return S.tex_metal98(n, seed)

def T_slush(n=256, seed=2019):
    """Slush trail (RGBA cut-out): grey-brown trodden snow with ragged edges along u (the trail runs along v)."""
    X, Y = G(n, n)
    t = 0.5 + 0.3 * (F(X, Y, 6, 12, 3, seed) - 0.5)
    rgb = C(t, [(0, (128, 136, 154)), (0.5, (164, 172, 190)), (1, (198, 206, 222))])
    tracks = (np.abs(X - 0.32) < 0.05) | (np.abs(X - 0.68) < 0.05)
    rgb[tracks] *= 0.86
    edge = np.abs(X - 0.5) * 2 + 0.35 * (F(X, Y, 4, 16, 3, seed + 1) - 0.5)
    alpha = (edge < 0.82).astype(np.uint8) * 255
    out = np.dstack([_u8(rgb), alpha])
    return out

# glow atlas: one flat colour per 32 px cell (constant UV at the cell centre), filled in build order
GLOW_CELLS = []           # list of rgb tuples
def glow_cell(col):
    col = tuple(round(min(1.0, max(0.0, c)) * 20) / 20.0 for c in col)
    best = None
    for i, c in enumerate(GLOW_CELLS):
        if max(abs(a - b) for a, b in zip(c, col)) < 0.06: best = i; break
    if best is None:
        if len(GLOW_CELLS) < 16: GLOW_CELLS.append(col); best = len(GLOW_CELLS) - 1
        else: best = min(range(16), key=lambda i: sum((a - b) ** 2 for a, b in zip(GLOW_CELLS[i], col)))
    return ((best % 4) + 0.5) / 4.0, ((best // 4) + 0.5) / 4.0

def T_glow():
    img = np.zeros((128, 128, 3), np.uint8)
    for i, c in enumerate(GLOW_CELLS):
        x, y = (i % 4) * 32, (i // 4) * 32
        img[y:y + 32, x:x + 32] = (np.array(c) * 255).astype(np.uint8)
    return img

SIGNS = [   # row -> (letter, text, colour); rows 0-3 yard boards, 4-5 the title board (two rows tall), 6 danger, 7 exit
    ("N", "TANK FARM", (0.30, 0.80, 1.00)), ("S", "FURNACE", (1.00, 0.50, 0.15)),
    ("W", "LOADING", (0.40, 1.00, 0.55)), ("E", "PROCESS", (1.00, 0.35, 0.65)),
]
def T_sign(n=256):
    img = Image.new("RGB", (n, 512), (18, 20, 24)); d = ImageDraw.Draw(img)
    def font(sz):
        try: return ImageFont.load_default(size=sz)
        except TypeError: return ImageFont.load_default()
    for r, (ch, txt, col) in enumerate(SIGNS):
        y0 = r * 64; c = tuple(int(v * 255) for v in col)
        d.rectangle([0, y0, n - 1, y0 + 63], fill=(20, 22, 26), outline=c, width=4)
        d.rectangle([4, y0 + 4, 64, y0 + 59], fill=c)
        d.text((16, y0 + 6), ch, fill=(16, 16, 18), font=font(50))
        d.text((78, y0 + 16), txt, fill=(236, 238, 240), font=font(28))
    y0 = 256                                                         # NORTHWIND title, 128 tall
    d.rectangle([0, y0, n - 1, y0 + 127], fill=(26, 18, 12), outline=(255, 190, 110), width=5)
    d.text((16, y0 + 16), "NORTHWIND", fill=(255, 214, 150), font=font(38))
    d.text((40, y0 + 72), "REFINERY  95", fill=(255, 160, 80), font=font(28))
    y0 = 384                                                         # danger board
    d.rectangle([0, y0, n - 1, y0 + 63], fill=(214, 168, 28), outline=(20, 20, 20), width=5)
    d.text((22, y0 + 14), "DANGER  HOT METAL", fill=(20, 20, 20), font=font(24))
    y0 = 448                                                         # exit
    d.rectangle([0, y0, n - 1, y0 + 63], fill=(16, 90, 40), outline=(200, 255, 210), width=4)
    d.text((70, y0 + 12), "EXIT >", fill=(230, 255, 236), font=font(34))
    return np.array(img)

TEX = {   # file -> (painter, gamma)
    "nw98_snow_256.png": (T_snow, 1.45), "nw98_clad_256.png": (T_clad, 1.7), "nw98_panel_256.png": (T_panel, 1.7),
    "nw98_grate_256.png": (T_grate, 1.6), "nw98_tread_256.png": (T_tread, 1.7), "nw98_pipe_256.png": (T_pipe, 1.7),
    "nw98_tank_256.png": (T_tank, 1.6), "nw98_brick_256.png": (T_brick, 1.7), "nw98_ceil_256.png": (T_ceil, 1.7),
    "nw98_conc_256.png": (T_conc, 1.7), "nw98_crate_256.png": (T_crate, 1.7), "nw98_cont_256.png": (T_cont, 1.7),
    "nw98_drum_256.png": (T_drum, 1.7), "nw98_mach_256.png": (T_mach, 1.7), "nw98_hazard_256.png": (T_hazard, 1.6),
    "nw98_rail_128.png": (T_rail, 1.6), "nw98_ice_128.png": (T_ice, 1.4), "nw98_steel_128.png": (T_steel, 1.7),
    "nw98_slush_256.png": (T_slush, 1.45), "nw98_sign_256.png": (T_sign, 1.0),
}
MATS = {"snow": "nw98_snow_256.png", "clad": "nw98_clad_256.png", "panel": "nw98_panel_256.png", "grate": "nw98_grate_256.png",
        "tread": "nw98_tread_256.png", "pipe": "nw98_pipe_256.png", "tank": "nw98_tank_256.png", "brick": "nw98_brick_256.png",
        "ceil": "nw98_ceil_256.png", "conc": "nw98_conc_256.png", "crate": "nw98_crate_256.png", "cont": "nw98_cont_256.png",
        "drum": "nw98_drum_256.png", "mach": "nw98_mach_256.png", "hazard": "nw98_hazard_256.png", "rail": "nw98_rail_128.png",
        "ice": "nw98_ice_128.png", "steel": "nw98_steel_128.png", "slush": "nw98_slush_256.png", "sign": "nw98_sign_256.png",
        "glow": "nw98_glow_128.png"}
GLOW = {"nw_glow": 1.0, "nw_sign": 0.8}                 # material -> oz_glow scale (self-lit)
PROJ = {"snow": 0.12, "clad": 0.1, "panel": 0.16, "grate": 0.25, "tread": 0.3, "brick": 0.18, "ceil": 0.1, "conc": 0.125,
        "cont": 0.18, "mach": 0.2, "hazard": 0.33, "rail": 0.5, "steel": 0.25}   # box-projected materials: tiles per unit

def register_mats():
    for k, fn in MATS.items():
        mode = "MASK" if k == "slush" else "OPAQUE"
        M.MATS["nw_" + k] = (fn, (1, 1, 1, 1), mode, False)

def make_textures():
    os.makedirs(TEXDIR, exist_ok=True)
    for fn, (f, g) in TEX.items():
        a = f()
        M.save_png(os.path.join(TEXDIR, fn), a if g == 1.0 else A._precomp(a, g))
    # the floors stay brushes (the lightmap bake needs drawn ground): their tileset slots get the same painted look
    os.makedirs(TILEDIR, exist_ok=True)
    for fn, f, g in (("01_floor_snow.png", lambda: T_snow(256, 2101), 1.45), ("08_floor_snow_b.png", lambda: T_snow(256, 2108), 1.45),
                     ("03_floor_concrete.png", lambda: T_conc(256, 2103), 1.7), ("04_wall_vent.png", lambda: T_grate(256, 2104), 1.6)):
        Image.fromarray(A._precomp(f(), g)).save(os.path.join(TILEDIR, fn))

def make_glow_texture():
    M.save_png(os.path.join(TEXDIR, MATS["glow"]), T_glow())

# =================================================================================================================
# MESH HELPERS (authoring space: OZONE Z-up, CCW outward)
# =================================================================================================================
def tri_n(mb, mat, ps, ns, uvs):
    P, N, U = mb._s(mat)
    for p, n, u in zip(ps, ns, uvs):
        P.append(np.asarray(p, float)); N.append(np.asarray(n, float)); U.append(tuple(u))

def hexa(mb, c, mats, uv=None):
    """8 corners (x0y0z0 x1y0z0 x1y1z0 x0y1z0, then the top four); mats: {'top','bottom','side'} -> material or None."""
    c = [np.asarray(p, float) for p in c]
    for key, f in (("bottom", (0, 3, 2, 1)), ("top", (4, 5, 6, 7)), ("side", (0, 1, 5, 4)), ("side", (1, 2, 6, 5)),
                   ("side", (2, 3, 7, 6)), ("side", (3, 0, 4, 7))):
        m = mats.get(key)
        if m: mb.quad(m, c[f[0]], c[f[1]], c[f[2]], c[f[3]], (0, 0), (1, 1) if uv is None else uv)

def corners(cx, cy, z0, z1, w, d, yaw=0.0, inset=0.0, inset_x=None, inset_y=None):
    hw, hd = w / 2.0, d / 2.0
    ix = inset if inset_x is None else inset_x; iy = inset if inset_y is None else inset_y
    pts = []
    for (z, sx, sy) in ((z0, hw, hd), (z1, max(0.02, hw - ix), max(0.02, hd - iy))):
        for (ux, uy) in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
            x, y = ux * sx, uy * sy
            if yaw:
                a = math.radians(yaw); x, y = x * math.cos(a) - y * math.sin(a), x * math.sin(a) + y * math.cos(a)
            pts.append((cx + x, cy + y, z))
    return pts

def cylinder(mb, mat, cx, cy, z0, z1, rb, rt, seg=16, top=True, bottom=False, us=0.1, vs=0.1, vtile=None, cap_mat=None):
    """Smooth-shaded vertical frustum; u = arc length * us, v = -z * vs (or 0..vtile over the height)."""
    h = max(1e-6, z1 - z0); slope = (rb - rt) / h
    circ = TAU * max(rb, rt)
    for i in range(seg):
        a0, a1 = TAU * i / seg, TAU * (i + 1) / seg
        n0 = np.array([math.cos(a0), math.sin(a0), slope]); n0 /= np.linalg.norm(n0)
        n1 = np.array([math.cos(a1), math.sin(a1), slope]); n1 /= np.linalg.norm(n1)
        p0b = (cx + rb * math.cos(a0), cy + rb * math.sin(a0), z0); p1b = (cx + rb * math.cos(a1), cy + rb * math.sin(a1), z0)
        p1t = (cx + rt * math.cos(a1), cy + rt * math.sin(a1), z1); p0t = (cx + rt * math.cos(a0), cy + rt * math.sin(a0), z1)
        u0, u1 = circ * i / seg * us, circ * (i + 1) / seg * us
        if vtile is None: vb, vt = -z0 * vs, -z1 * vs
        else: vb, vt = vtile, 0.0
        tri_n(mb, mat, (p0b, p1b, p1t), (n0, n1, n1), ((u0, vb), (u1, vb), (u1, vt)))
        tri_n(mb, mat, (p0b, p1t, p0t), (n0, n1, n0), ((u0, vb), (u1, vt), (u0, vt)))
        cm = cap_mat or mat
        if top and rt > 0.01:
            tri_n(mb, cm, ((cx, cy, z1), p0t, p1t), [(0, 0, 1)] * 3,
                  ((cx * us, cy * us), (p0t[0] * us, p0t[1] * us), (p1t[0] * us, p1t[1] * us)))
        if bottom and rb > 0.01:
            tri_n(mb, cm, ((cx, cy, z0), p1b, p0b), [(0, 0, -1)] * 3,
                  ((cx * us, cy * us), (p1b[0] * us, p1b[1] * us), (p0b[0] * us, p0b[1] * us)))

def tube_axis(mb, mat, p0, p1, r, seg=10, vs=0.25, caps=True):
    """Smooth round tube between two points; u around (0..1), v along (world units * vs)."""
    p0 = np.asarray(p0, float); p1 = np.asarray(p1, float); ax = p1 - p0; L = np.linalg.norm(ax)
    if L < 1e-6: return
    u, w = M.frame(ax)
    for i in range(seg):
        a0, a1 = TAU * i / seg, TAU * (i + 1) / seg
        d0 = u * math.cos(a0) + w * math.sin(a0); d1 = u * math.cos(a1) + w * math.sin(a1)
        q0, q1, q2, q3 = p0 + d0 * r, p0 + d1 * r, p1 + d1 * r, p1 + d0 * r
        uu0, uu1 = i / seg, (i + 1) / seg
        tri_n(mb, mat, (q0, q2, q1), (d0, d1, d1), ((uu0, 0), (uu1, L * vs), (uu1, 0)))
        tri_n(mb, mat, (q0, q3, q2), (d0, d0, d1), ((uu0, 0), (uu0, L * vs), (uu1, L * vs)))
        if caps:
            n = ax / L
            tri_n(mb, mat, (p1, q3, q2), [n] * 3, ((0.5, 0.5), (0.5 + 0.5 * math.cos(a0), 0.5), (0.5 + 0.5 * math.cos(a1), 0.5)))
            tri_n(mb, mat, (p0, q1, q0), [-n] * 3, ((0.5, 0.5), (0.5 + 0.5 * math.cos(a1), 0.5), (0.5 + 0.5 * math.cos(a0), 0.5)))

def octa(mb, mat, c, r, uv):
    c = np.asarray(c, float)
    pts = [c + V(r, 0, 0), c + V(0, r, 0), c + V(-r, 0, 0), c + V(0, -r, 0)]
    top, bot = c + V(0, 0, r), c - V(0, 0, r)
    for i in range(4):
        a, b = pts[i], pts[(i + 1) % 4]
        mb.tri(mat, a, b, top, uv, uv, uv); mb.tri(mat, b, a, bot, uv, uv, uv)

def glow_box(mb, cx, cy, cz, w, h, d, col):
    uv = glow_cell(col)
    hexa(mb, corners(cx, cy, cz - h / 2, cz + h / 2, w, d), {"top": "nw_glow", "bottom": "nw_glow", "side": "nw_glow"}, uv=None)
    P, N, U = mb.sub["nw_glow"]
    for k in range(len(U) - 36, len(U)): U[k] = uv

def project(mb, mats=None):
    for m, s in PROJ.items():
        key = "nw_" + m
        if key in mb.sub and (mats is None or m in mats):
            A.project_uv(mb, [key], s)
    return mb

# =================================================================================================================
# WORLD PARSING / EDITING
# =================================================================================================================
def restore(text):
    out, lines, i = [], text.split("\n"), 0
    while i < len(lines):
        ln = lines[i]
        if ln.startswith("#nw98p ") or ln.startswith("#nw98r "): out.append(ln[7:]); i += 2; continue
        if ln.startswith("#nw98d "): out.append(ln[7:]); i += 1; continue
        out.append(ln); i += 1
    text = "\n".join(out)
    if BEGIN in text:
        a = text.index(BEGIN); b = text.index(END, a) + len(END)
        text = text[:a] + text[b:].lstrip("\n")
    return text

class Prim:
    __slots__ = ("kind", "n", "kw", "line", "idx", "gen")
    def __init__(s, kind, n, kw, line, idx, gen): s.kind, s.n, s.kw, s.line, s.idx, s.gen = kind, n, kw, line, idx, gen

def parse(lines):
    prims, gen = [], False
    for i, ln in enumerate(lines):
        if ln.startswith("# >>> GENERATED geometry"): gen = True
        if ln.startswith("# <<< GENERATED geometry"): gen = False
        t = ln.split()
        if len(t) < 3 or t[0] != "add" or t[1] not in ("box", "cyl", "sph"): continue
        n, kw = [], {}
        for x in t[2:]:
            if "=" in x: k, v = x.split("=", 1); kw[k] = v
            else:
                try: n.append(float(x))
                except ValueError: pass
        prims.append(Prim(t[1], n, kw, ln, i, gen))
    return prims

def flags(p): return int(p.kw.get("flags", "0"))
def glow_col(p):
    m = re.match(r"\(([^)]*)\)", p.kw.get("surfGlow", ""))
    return tuple(float(v) for v in m.group(1).split(",")) if m else None

# =================================================================================================================
# CONVERSION
# =================================================================================================================
CELL = 80.0
def cell_of(x, y):
    return (max(-1, min(1, int(math.floor((x + 40.0) / CELL)))), max(-1, min(1, int(math.floor((y + 40.0) / CELL)))))

STRUCT, DETAIL = {}, {}           # cell -> MB (world coordinates)
def mb_for(x, y, detail=False):
    d = DETAIL if detail else STRUCT
    k = cell_of(x, y)
    if k not in d: d[k] = M.MB("cell")
    return d[k]

def put(x, y, part, detail=False):
    mb_for(x, y, detail).merge(part)

STATS = {"conv": 0, "drop": 0, "keep": 0}
DOORS = {   # yard-side and hall-side door plates of step 1 (centre x, y, z) -> sign row
    (0.0, 50.62, 9.45): 0, (0.0, 29.38, 11.4): 0, (0.0, -50.62, 9.45): 1, (0.0, -29.38, 11.4): 1,
    (-50.62, 0.0, 9.45): 2, (-29.38, 0.0, 11.4): 2, (50.62, 0.0, 9.45): 3, (29.38, 0.0, 11.4): 3}

def is_floor(p):
    if p.kind != "box" or len(p.n) < 6: return False
    cx, cy, cz, w, h, d = p.n[:6]
    return cz + h / 2 <= 0.05 and h <= 1.0 and w * d >= 60

def slot_of(p):
    if p.kind == "box": return int(p.n[7]) if len(p.n) > 7 else 0
    if p.kind == "cyl": return int(p.n[8]) if len(p.n) > 8 else 0
    return 0

def sign_board(mb, cx, cy, cz, w, h, nrm, row, rows=1):
    """Flat glowing board facing nrm (unit x/y vector), centred, w wide and h tall, 0.12 proud of the plane."""
    nx, ny = nrm; tx, ty = -ny, nx
    v0, v1 = row / 8.0, (row + rows) / 8.0
    base = np.array([cx + nx * 0.06, cy + ny * 0.06, cz])
    a = base + V(-tx * w / 2, -ty * w / 2, -h / 2); b = base + V(tx * w / 2, ty * w / 2, -h / 2)
    c = base + V(tx * w / 2, ty * w / 2, h / 2); d = base + V(-tx * w / 2, -ty * w / 2, h / 2)
    # u runs right-to-left in authoring space: write_glb's Y/Z swap mirrors the model, so this reads left-to-right in game
    tri_n(mb, "nw_sign", (a, b, c), [(nx, ny, 0)] * 3, ((1, v1), (0, v1), (0, v0)))
    tri_n(mb, "nw_sign", (a, c, d), [(nx, ny, 0)] * 3, ((1, v1), (0, v0), (1, v0)))
    back = M.MB("b")                                    # steel backing plate and two hangers
    hexa(back, corners(cx - nx * 0.02, cy - ny * 0.02, cz - h / 2 - 0.08, cz + h / 2 + 0.08,
                       abs(tx) * (w + 0.2) + abs(nx) * 0.1, abs(ty) * (w + 0.2) + abs(ny) * 0.1),
         {"top": "nw_steel", "bottom": "nw_steel", "side": "nw_steel"})
    mb.merge(project(back))

def conv_box(p, mb):
    cx, cy, cz, w, h, d = p.n[:6]
    yaw = -(p.n[6] if len(p.n) > 6 else 0.0)
    z0, z1 = cz - h / 2, cz + h / 2
    slot = slot_of(p); fl = flags(p)
    thin = min(w, d); long_ = max(w, d)
    part = M.MB("p"); detail = False
    full = lambda m: {"top": m, "bottom": m, "side": m}
    if fl & 16384:                                                   # glow brush
        col = glow_col(p) or (1, 0.8, 0.5)
        key = (round(cx, 2), round(cy, 2), round(cz, 2))
        if key in DOORS:
            row = DOORS[key]
            c = cy if abs(cy) > abs(cx) else cx
            sgn = (1 if c > 0 else -1) * (1 if abs(c) > 40 else -1)     # yard side faces the yard, hall side the hall
            nrm = (0, sgn) if abs(cy) > abs(cx) else (sgn, 0)
            sign_board(part, cx, cy, cz, 7.0, 1.1, nrm, row)
            return part, False, "drop"
        glow_box(part, cx, cy, cz, w, h, d, col)
        drop = (h <= 0.2 or thin <= 0.2)                             # plates and strips: decoration only
        return part, False, "drop" if drop else "proxy"
    if "texPath" in p.kw:                                            # hazard decal (floor stripe)
        hexa(part, corners(cx, cy, z0, z1, w, d, yaw), {"top": "nw_hazard"})
        return project(part), True, "drop"
    if slot in (1, 8):                                               # snow caps, berms, drifts: soft tops
        inset = min(0.35 * min(w, d), 0.45 * h + 0.08) if h > 0.5 else min(0.06, 0.2 * min(w, d))
        hexa(part, corners(cx, cy, z0, z1, w, d, yaw, inset), {"top": "nw_snow", "side": "nw_snow"})
        return project(part), False, "proxy"
    if slot == 3:
        if abs(h - 1.1) < 0.01 and abs(thin - 0.9) < 0.01:          # jersey barrier profile
            jersey(part, cx, cy, z0, z1, w, d)
            return project(part), False, "proxy"
        hexa(part, corners(cx, cy, z0, z1, w, d, yaw), full("nw_conc"))
        return project(part), False, "proxy"
    if slot == 2:
        if abs(w - 1.3) < 0.01 and abs(d - 1.3) < 0.01:               # step 1 pilasters
            hexa(part, corners(cx, cy, z0, z1, w, d, yaw), full("nw_conc"))
        elif abs(w - 1.7) < 0.01 and abs(d - 1.7) < 0.01 and h < 0.5:
            hexa(part, corners(cx, cy, z0, z1, w, d, yaw), full("nw_steel"))
        elif long_ <= 1.01 or z0 > 11.0:                               # columns, ribs, lamp heads, roof trusses
            hexa(part, corners(cx, cy, z0, z1, w, d, yaw), full("nw_steel"))
        elif abs(h - 1.0) < 0.01 and abs(thin - 1.2) < 0.01 and abs(long_ - 6.0) < 0.01:   # step 1 pipe bundle (its slot-4 lid is skipped)
            pipe_bundle(part, cx, cy, z0, w, d)
        elif thin <= 1.01:                                           # wall: plinth + cladding + coping
            zp = min(z1, z0 + 1.2) if z0 < 0.5 else z0
            if zp > z0: hexa(part, corners(cx, cy, z0, zp, w, d, yaw), {"bottom": "nw_conc", "side": "nw_conc"})
            hexa(part, corners(cx, cy, zp, z1, w, d, yaw), {"top": "nw_steel", "side": "nw_clad", "bottom": None if zp > z0 else "nw_clad"})
            if z1 > 10.5:                                            # hall walls: one cladding tile over the full 14 u
                project(part, set(PROJ) - {"clad"}); A.project_uv(part, ["nw_clad"], 1.0 / z1)
                return part, False, "proxy"
        else:                                                        # skyline blocks, big boxes
            hexa(part, corners(cx, cy, z0, z1, w, d, yaw), {"top": "nw_ceil", "bottom": "nw_clad", "side": "nw_clad"})
        return project(part), False, "proxy"
    if slot == 4 and abs(h - 0.3) < 0.01 and abs(thin - 1.2) < 0.01 and abs(long_ - 5.4) < 0.01 and z0 > 0.9:
        return part, False, "proxy"                                  # pipe bundle lid: drawn by the bundle
    if slot in (4, 5) and long_ >= 5 and thin <= 1.3 and h <= 1.3 and not (h <= 0.85 and thin <= 0.35):   # pipes
        r = min(thin, h) / 2.0
        if w >= d: p0, p1 = (cx - w / 2, cy, cz), (cx + w / 2, cy, cz)
        else: p0, p1 = (cx, cy - d / 2, cz), (cx, cy + d / 2, cz)
        pipe(part, p0, p1, r)
        return part, False, "proxy"
    if slot in (4, 5) and h > 4 and thin <= 1.3 and long_ <= 1.3:  # vertical pipe-ish posts (legs, masts)
        hexa(part, corners(cx, cy, z0, z1, w, d, yaw), full("nw_steel"))
        return project(part), False, "proxy"
    if slot == 4:
        if h <= 0.85 and thin <= 0.35:                               # railing: posts + tubes (collision stays the plate)
            railing(part, cx, cy, z0, z1, w, d)
            return part, False, "proxy"
        if h <= 0.85 and z0 <= 0.01:                                 # plinth on the floor
            hexa(part, corners(cx, cy, z0, z1, w, d, yaw), full("nw_conc"))
        elif h <= 0.85:                                              # catwalk deck / platform
            hexa(part, corners(cx, cy, z0, z1, w, d, yaw), {"top": "nw_grate", "bottom": "nw_grate", "side": "nw_steel"})
        elif abs(cx + 22) < 0.01 and abs(cy + 80) < 0.01:            # furnace house
            hexa(part, corners(cx, cy, z0, z1, w, d, yaw), {"top": "nw_ceil", "bottom": None, "side": "nw_brick"})
        elif abs(h - 2.4) < 0.01 and abs(long_ - 12) < 0.01:         # stacked container
            hexa(part, corners(cx, cy, z0, z1, w, d, yaw), {"top": "nw_cont", "bottom": "nw_cont", "side": "nw_cont"})
        else:
            hexa(part, corners(cx, cy, z0, z1, w, d, yaw), {"top": "nw_steel", "bottom": "nw_panel", "side": "nw_panel"})
        return project(part), False, "proxy"
    if slot == 5:
        if z0 <= 0.01 and thin <= 2.01 and h <= 7.01 and long_ <= 6.01:   # stair treads
            hexa(part, corners(cx, cy, z0, z1, w, d, yaw), {"top": "nw_tread", "bottom": "nw_steel", "side": "nw_steel"})
        else:
            hexa(part, corners(cx, cy, z0, z1, w, d, yaw), {"top": "nw_steel", "bottom": "nw_steel", "side": "nw_mach"})
        return project(part), False, "proxy"
    if slot == 6:
        if h >= 1.0: hexa(part, corners(cx, cy, z0, z1, w, d, yaw), full("nw_conc"))
        else:
            hexa(part, corners(cx, cy, z0, z1, w, d, yaw), {"top": "nw_ceil", "bottom": "nw_ceil", "side": "nw_steel"})
            if z0 > 5.5: ICICLE_EDGES.append((cx, cy, z0, w, d))
        return project(part), False, "proxy"
    if slot == 7:
        if long_ <= 3.2 and h <= 3.2:                                # crate
            hexa(part, corners(cx, cy, z0, z1, w, d, yaw), full("nw_crate"))
            return part, False, "proxy"
        if abs(h - 2.4) < 0.01 and abs(long_ - 12) < 0.01:
            hexa(part, corners(cx, cy, z0, z1, w, d, yaw), full("nw_cont"))
        elif long_ >= 15:                                            # conveyor
            hexa(part, corners(cx, cy, z0, z1, w, d, yaw), {"top": "nw_tread", "bottom": "nw_steel", "side": "nw_mach"})
        else:
            hexa(part, corners(cx, cy, z0, z1, w, d, yaw), {"top": "nw_steel", "bottom": "nw_steel", "side": "nw_mach"})
        return project(part), False, "proxy"
    hexa(part, corners(cx, cy, z0, z1, w, d, yaw), full("nw_panel"))
    return project(part), False, "proxy"

def conv_cyl(p, mb):
    cx, cy, zt, rt, rb, h = p.n[:6]
    seg = int(p.n[6]) if len(p.n) > 6 else 12
    z0 = zt - h; slot = slot_of(p); fl = flags(p)
    part = M.MB("c")
    r = max(rt, rb)
    if fl & 32: return None, False, "keep"
    if abs(cx) < 0.01 and abs(cy + 95) < 0.01 and slot != 5 and slot != 1:   # bands and the cap on the stack
        cylinder(part, {7: "nw_hazard", 3: "nw_conc"}.get(slot, "nw_steel"), cx, cy, z0, zt, rb, rt, 28, us=0.2, vs=0.3, bottom=True)
        return part, False, "proxy"
    if slot == 1:
        cylinder(part, "nw_snow", cx, cy, z0, zt, rb, max(0.05, rt - 0.12), 20, us=0.12, vs=0.12)
        return part, False, "proxy"
    if slot == 2 and abs(r - 0.5) < 0.01 and h <= 1.2:               # oil drum
        drum(part, cx, cy, z0, zt, 0.5)
        return part, False, "proxy"
    if slot == 2 and r <= 0.45:                                      # lamp pole
        cylinder(part, "nw_steel", cx, cy, z0, zt, rb, rt, 10, us=0.25, vs=0.25)
        return part, False, "proxy"
    if abs(cx) < 0.01 and abs(cy + 95) < 0.01 and slot == 5:         # the stack
        cylinder(part, "nw_brick", cx, cy, z0, zt, rb, rt, 28, us=0.18, vs=0.18)
        ladder(part, cx, cy, 0.4, zt - 0.6, max(rb, rt) + 0.2, math.radians(40), taper=(rb, rt, z0, zt))
        return part, False, "proxy"
    if slot == 2 and abs(cx - 30) < 0.01 and abs(cy + 110) < 0.01:   # cooling tower
        cylinder(part, "nw_conc", cx, cy, z0, zt, rb, rt, 32, us=0.08, vs=0.08)
        return part, False, "proxy"
    if slot == 2 and r >= 2.5:                                       # tank
        tank(part, cx, cy, z0, zt, r)
        return part, False, "proxy"
    if slot in (3, 7) and r >= 2.5:                                  # stack / tower bands
        cylinder(part, "nw_hazard" if slot == 7 else "nw_conc", cx, cy, z0, zt, rb, rt, 28, us=0.2, vs=0.3, bottom=True)
        return part, False, "proxy"
    if slot == 4 and r >= 2:                                         # distillation column: insulated
        cylinder(part, "nw_pipe", cx, cy, z0, zt, rb, rt, 24, us=0.08, vs=0.25)
        return part, False, "proxy"
    if slot == 5 and r <= 0.6:                                       # risers
        cylinder(part, "nw_pipe", cx, cy, z0, zt, rb, rt, 10, us=0.3, vs=0.25)
        return part, False, "proxy"
    if slot == 5 and r >= 2:                                         # boiler
        cylinder(part, "nw_mach", cx, cy, z0, zt, rb, rt, 24, us=0.15, vs=0.15, cap_mat="nw_steel")
        return part, False, "proxy"
    m = {5: "nw_mach", 4: "nw_steel", 3: "nw_conc", 6: "nw_ceil", 7: "nw_hazard"}.get(slot, "nw_steel")
    cylinder(part, m, cx, cy, z0, zt, rb, rt, max(12, seg), us=0.25, vs=0.25, cap_mat="nw_steel" if m == "nw_mach" else None)
    return part, False, "proxy"

def conv_sph(p, mb):
    cx, cy, cz, r = p.n[:4]
    col = glow_col(p)
    part = M.MB("s")
    if col is not None:
        octa(part, "nw_glow", (cx, cy, cz), r * 1.1, glow_cell(col))
        return part, False, "drop"
    octa(part, "nw_steel", (cx, cy, cz), r, (0.5, 0.5))
    return part, False, "proxy"

# ---- shape builders -------------------------------------------------------------------------------------------
def jersey(mb, cx, cy, z0, z1, w, d):
    along_x = w >= d; L = max(w, d); T = min(w, d); h = z1 - z0
    prof = [(-T / 2, 0), (T / 2, 0), (T / 2, 0.08 * h), (0.22 * T, 0.30 * h), (0.16 * T, h), (-0.16 * T, h), (-0.22 * T, 0.30 * h), (-T / 2, 0.08 * h)]
    def P(s, t, z):                                          # s along, t across
        return (cx + s, cy + t, z0 + z) if along_x else (cx + t, cy + s, z0 + z)
    n = len(prof); ctr0 = V(cx, cy, z0 + 0.4 * h)
    for i in range(n):
        (t0, h0), (t1, h1) = prof[i], prof[(i + 1) % n]
        a, b, c, d_ = V(*P(-L / 2, t0, h0)), V(*P(-L / 2, t1, h1)), V(*P(L / 2, t1, h1)), V(*P(L / 2, t0, h0))
        quad_out(mb, "nw_conc", a, b, c, d_, ctr0)
    for s in (-L / 2, L / 2):                                 # end caps (fan)
        ctr = V(*P(s, 0, 0.45 * h)); out = V(*P(s * 2, 0, 0.45 * h))
        for i in range(n):
            (t0, h0), (t1, h1) = prof[i], prof[(i + 1) % n]
            a, b = V(*P(s, t0, h0)), V(*P(s, t1, h1))
            if np.dot(np.cross(b - ctr, a - ctr), out - ctr) > 0: mb.tri("nw_conc", ctr, b, a)
            else: mb.tri("nw_conc", ctr, a, b)

def quad_out(mb, mat, a, b, c, d, centre):
    nrm = np.cross(b - a, c - a); mid = (a + b + c + d) / 4.0
    if np.dot(nrm, mid - centre) >= 0: mb.quad(mat, a, b, c, d)
    else: mb.quad(mat, a, d, c, b)

def pipe(mb, p0, p1, r, flanges=True):
    r = max(0.12, r * 0.92)
    tube_axis(mb, "nw_pipe", p0, p1, r, seg=10 if r < 0.45 else 14)
    if not flanges: return
    p0 = np.asarray(p0, float); p1 = np.asarray(p1, float); L = np.linalg.norm(p1 - p0); ax = (p1 - p0) / max(L, 1e-6)
    k = int(L // 5.0)
    for i in range(1, k + 1):
        c = p0 + ax * (i * L / (k + 1))
        tube_axis(mb, "nw_steel", c - ax * 0.07, c + ax * 0.07, r * 1.28, seg=10)

def pipe_bundle(mb, cx, cy, z0, w, d):
    along_x = w >= d; L = max(w, d)
    for (t, z, r) in ((-0.38, 0.36, 0.33), (0.0, 0.36, 0.33), (0.38, 0.36, 0.33), (-0.2, 0.95, 0.3), (0.2, 0.95, 0.3)):
        if along_x: pipe(mb, (cx - L / 2, cy + t, z0 + z), (cx + L / 2, cy + t, z0 + z), r / 0.92, flanges=False)
        else: pipe(mb, (cx + t, cy - L / 2, z0 + z), (cx + t, cy + L / 2, z0 + z), r / 0.92, flanges=False)
    for s in (-L / 2 + 0.6, L / 2 - 0.6):                     # sleepers
        if along_x: hexa(mb, corners(cx + s, cy, z0, z0 + 0.22, 0.4, 1.3), {"top": "nw_steel", "side": "nw_steel"})
        else: hexa(mb, corners(cx, cy + s, z0, z0 + 0.22, 1.3, 0.4), {"top": "nw_steel", "side": "nw_steel"})

def railing(mb, cx, cy, z0, z1, w, d):
    along_x = w >= d; L = max(w, d)
    def P(s, z): return (cx + s, cy, z) if along_x else (cx, cy + s, z)
    tube_axis(mb, "nw_rail", P(-L / 2, z1 - 0.06), P(L / 2, z1 - 0.06), 0.06, seg=6)
    tube_axis(mb, "nw_rail", P(-L / 2, (z0 + z1) / 2), P(L / 2, (z0 + z1) / 2), 0.04, seg=6)
    n = max(1, int(L / 1.6))
    for i in range(n + 1):
        s = -L / 2 + L * i / n
        tube_axis(mb, "nw_rail", P(s, z0), P(s, z1 - 0.06), 0.05, seg=6, caps=False)
    hexa(mb, corners(cx, cy, z0, z0 + 0.12, w if along_x else 0.06, 0.06 if along_x else d), {"top": "nw_rail", "side": "nw_rail"})

def drum(mb, cx, cy, z0, z1, r):
    cylinder(mb, "nw_drum", cx, cy, z0, z1, r, r, 14, us=1.0 / (TAU * r), vtile=1.0, cap_mat="nw_steel")
    for f in (0.33, 0.66):
        z = z0 + (z1 - z0) * f
        cylinder(mb, "nw_steel", cx, cy, z - 0.025, z + 0.025, r + 0.025, r + 0.025, 14, top=False)
    cylinder(mb, "nw_steel", cx, cy, z1 - 0.04, z1 + 0.03, r + 0.01, r + 0.01, 14, top=False)

def tank(mb, cx, cy, z0, z1, r):
    cylinder(mb, "nw_tank", cx, cy, z0, z1, r, r, 32, us=0.07, vs=0.07, cap_mat="nw_steel")
    z = z0 + 3.5
    while z < z1 - 1.0:
        cylinder(mb, "nw_steel", cx, cy, z - 0.08, z + 0.08, r + 0.06, r + 0.06, 32, top=False)
        z += 3.5
    cylinder(mb, "nw_steel", cx, cy, z0, z0 + 0.5, r + 0.08, r + 0.08, 32, top=False)
    a = math.atan2(-cy, -cx) + 0.5                                  # ladder on the side facing the middle of the plant
    ladder(mb, cx, cy, z0 + 0.3, z1 + 1.0, r + 0.35, a)
    zr = z1 + 0.3
    for k in range(12):                                             # roof handrail
        b = TAU * k / 12
        x, y = cx + (r - 0.3) * math.cos(b), cy + (r - 0.3) * math.sin(b)
        tube_axis(mb, "nw_rail", (x, y, zr), (x, y, zr + 1.0), 0.04, seg=5, caps=False)
    for k in range(24):
        b0, b1 = TAU * k / 24, TAU * (k + 1) / 24
        p0 = (cx + (r - 0.3) * math.cos(b0), cy + (r - 0.3) * math.sin(b0), zr + 1.0)
        p1 = (cx + (r - 0.3) * math.cos(b1), cy + (r - 0.3) * math.sin(b1), zr + 1.0)
        tube_axis(mb, "nw_rail", p0, p1, 0.05, seg=5, caps=False)

def ladder(mb, cx, cy, z0, z1, rr, a, taper=None):
    nx, ny = math.cos(a), math.sin(a); tx, ty = -ny, nx
    def R(z):
        if not taper: return rr
        rb, rt, zb, zt = taper
        return rr - max(rb, rt) + rb + (rt - rb) * (z - zb) / max(1e-6, zt - zb)
    for s in (-0.3, 0.3):
        p0 = (cx + nx * R(z0) + tx * s, cy + ny * R(z0) + ty * s, z0)
        p1 = (cx + nx * R(z1) + tx * s, cy + ny * R(z1) + ty * s, z1)
        tube_axis(mb, "nw_rail", p0, p1, 0.04, seg=5)
    z = z0 + 0.3
    while z < z1 - 0.1:
        rz = R(z)
        tube_axis(mb, "nw_steel", (cx + nx * rz - tx * 0.3, cy + ny * rz - ty * 0.3, z), (cx + nx * rz + tx * 0.3, cy + ny * rz + ty * 0.3, z), 0.025, seg=4, caps=False)
        z += 0.45

# =================================================================================================================
# DETAIL (cosmetic only: no collision, nothing below 5.05 over a walkable floor except flush floor decals and drifts)
# =================================================================================================================
ICICLE_EDGES = []
YARDS = {"N": (-44, 51, 44, 119), "S": (-44, -119, 44, -51), "W": (-119, -44, -51, 44), "E": (51, -44, 119, 44)}
LANES = [(-8, 49, 8, 64), (-8, -64, 8, -49), (-64, -8, -49, 8), (49, -8, 64, 8),
         (30, 92, 46, 108), (-46, -108, -30, -92), (-64, -28, -48, -12), (62, 33, 78, 46), (-78, -46, -62, -33)]

def in_lane(x, y, pad=0.0):
    return any(x0 - pad < x < x1 + pad and y0 - pad < y < y1 + pad for (x0, y0, x1, y1) in LANES)

def icicles(rng):
    n = 0
    for (cx, cy, zb, w, d) in ICICLE_EDGES:
        if abs(cx) < 31 and abs(cy) < 31 and w < 60: continue            # inside the hall
        edges = [((cx - w / 2, cy - d / 2), (cx + w / 2, cy - d / 2)), ((cx + w / 2, cy - d / 2), (cx + w / 2, cy + d / 2)),
                 ((cx + w / 2, cy + d / 2), (cx - w / 2, cy + d / 2)), ((cx - w / 2, cy + d / 2), (cx - w / 2, cy - d / 2))]
        for (a, b) in edges:
            L = math.hypot(b[0] - a[0], b[1] - a[1]); k = int(L / 0.75)
            for i in range(k):
                if rng.rand() < 0.35: continue
                t = (i + rng.rand()) / max(k, 1)
                x, y = a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t
                if abs(x) < 30.7 and abs(y) < 30.7: continue                # never indoors (hall and its door mouths)
                ln = rng.uniform(0.25, 1.4) * (1.3 if rng.rand() < 0.15 else 1.0)
                r = rng.uniform(0.06, 0.13)
                part = M.MB("i")
                M.frustum_ring(part, "nw_ice", (x, y), zb - ln, zb + 0.02, 0.0, r, 4, rot=rng.uniform(0, 1.5))
                # frustum_ring with r0=0 makes an inverted cone: flip so the tip points down
                mb_for(x, y, True).merge(part); n += 1
    return n

def conduits(lines_prims):
    """Two cable conduits on the yard face of every long yard wall, at 8.6 (well above anything reachable)."""
    n = 0
    for p in lines_prims:
        if p.kind != "box" or slot_of(p) != 2 or len(p.n) < 6: continue
        cx, cy, cz, w, h, d = p.n[:6]
        if abs(cz - 5) > 0.01 or abs(h - 10) > 0.01 or min(w, d) > 1.01 or max(w, d) < 10: continue
        if abs(cx) < 31 and abs(cy) < 31: continue
        # which side faces a yard?
        for k, (x0, y0, x1, y1) in YARDS.items():
            if w > d and x0 - 1 <= cx <= x1 + 1 and (abs(cy - (y0 - 1)) < 1.5 or abs(cy - (y1 + 1)) < 1.5):
                sgn = 1 if abs(cy - (y0 - 1)) < 1.5 else -1; yy = cy + sgn * 0.62
                part = M.MB("cd")
                tube_axis(part, "nw_steel", (cx - w / 2 + 0.3, yy, 8.6), (cx + w / 2 - 0.3, yy, 8.6), 0.13, seg=6)
                tube_axis(part, "nw_pipe", (cx - w / 2 + 0.3, yy + sgn * 0.05, 8.15), (cx + w / 2 - 0.3, yy + sgn * 0.05, 8.15), 0.09, seg=6)
                put(cx, cy, part, True); n += 1; break
            if d > w and y0 - 1 <= cy <= y1 + 1 and (abs(cx - (x0 - 1)) < 1.5 or abs(cx - (x1 + 1)) < 1.5):
                sgn = 1 if abs(cx - (x0 - 1)) < 1.5 else -1; xx = cx + sgn * 0.62
                part = M.MB("cd")
                tube_axis(part, "nw_steel", (xx, cy - d / 2 + 0.3, 8.6), (xx, cy + d / 2 - 0.3, 8.6), 0.13, seg=6)
                tube_axis(part, "nw_pipe", (xx + sgn * 0.05, cy - d / 2 + 0.3, 8.15), (xx + sgn * 0.05, cy + d / 2 - 0.3, 8.15), 0.09, seg=6)
                put(cx, cy, part, True); n += 1; break
    return n

def floodlights():
    for (lx, ly) in ((-40, 60), (40, 110), (-40, -110), (40, -60), (-110, 0), (110, 0), (-43, 108)):
        part = M.MB("f")
        a = math.atan2(-ly, -lx); nx, ny = math.cos(a), math.sin(a)
        z = 8.75 if (lx, ly) != (-43, 108) else 8.65
        hexa(part, corners(lx + nx * 0.25, ly + ny * 0.25, z, z + 0.55, 1.1, 1.1, math.degrees(a)), {"top": "nw_steel", "bottom": None, "side": "nw_steel"})
        uv = glow_cell((1.0, 0.85, 0.55))
        hexa(part, corners(lx + nx * 0.25, ly + ny * 0.25, z - 0.06, z, 0.95, 0.95, math.degrees(a)), {"bottom": "nw_glow", "side": "nw_glow"})
        P, N, U = part.sub["nw_glow"]
        for k in range(len(U)): U[k] = uv
        put(lx, ly, project(part))

def signs():
    part = M.MB("t")                                              # title board on the tank farm's back wall
    sign_board(part, 0, 119.42, 6.0, 12.0, 3.0, (0, -1), 4, rows=2)
    put(0, 110, part)
    part = M.MB("t")                                              # danger board on the furnace house court face
    sign_board(part, -22, -73.94, 7.0, 6.0, 1.5, (0, 1), 6)
    put(-22, -74, part)
    for (x, y, nrm) in ((-6.0, 37.0, (1, 0)), (6.0, -37.0, (-1, 0)), (-37.0, -6.0, (0, 1)), (37.0, 6.0, (0, -1))):
        part = M.MB("e")                                          # exit boards in the corridors, pointing at the yards
        sign_board(part, x + nrm[0] * 0.5, y + nrm[1] * 0.5, 6.4, 2.6, 0.65, nrm, 7)
        put(x, y, part)

def drifts(rng, starts, picks, solids):
    n = 0
    for k, (x0, y0, x1, y1) in YARDS.items():
        e = 0.45
        runs = [((x0, y0 - e), (x1, y0 - e), (0, 1)), ((x0, y1 + e), (x1, y1 + e), (0, -1)),
                ((x0 - e, y0), (x0 - e, y1), (1, 0)), ((x1 + e, y0), (x1 + e, y1), (-1, 0))]
        for (a, b, nrm) in runs:
            L = math.hypot(b[0] - a[0], b[1] - a[1]); s = rng.uniform(0, 6)
            while s < L - 3:
                ln = rng.uniform(4, 11); t0, t1 = s / L, min(1.0, (s + ln) / L); s += ln + rng.uniform(3, 9)
                pa = (a[0] + (b[0] - a[0]) * t0, a[1] + (b[1] - a[1]) * t0); pb = (a[0] + (b[0] - a[0]) * t1, a[1] + (b[1] - a[1]) * t1)
                mid = ((pa[0] + pb[0]) / 2, (pa[1] + pb[1]) / 2)
                if in_lane(mid[0], mid[1], 3.0) or in_lane(pa[0], pa[1], 2.0) or in_lane(pb[0], pb[1], 2.0): continue
                if any(math.hypot(mid[0] - sx, mid[1] - sy) < 4.0 for sx, sy in starts): continue
                if any(s[0] - 1.0 < q[0] < s[2] + 1.0 and s[1] - 1.0 < q[1] < s[3] + 1.0 for s in solids for q in (pa, pb, mid)): continue
                tmp = M.MB("dr")
                drift_strip(tmp, pa, pb, nrm, rng.uniform(1.2, 2.2), rng.uniform(0.22, 0.38), rng)
                mb_for(mid[0], mid[1], True).merge(tmp)
                n += 1
    return n

def drift_strip(mb, pa, pb, nrm, depth, hmax, rng, seg=8):
    """Snow banked against a wall: a ridge that falls from hmax at the wall to 0 at `depth`, tapering at both ends."""
    pa, pb = np.array(pa), np.array(pb); nv = np.array(nrm, float)
    prof = [(0.0, 1.0), (0.35, 0.85), (0.7, 0.45), (1.0, 0.0)]
    grid_ = []
    for i in range(seg + 1):
        t = i / seg; base = pa + (pb - pa) * t; taper = math.sin(math.pi * t) ** 0.6
        row = []
        for (f, hf) in prof:
            q = base + nv * depth * f * (0.7 + 0.3 * taper)
            row.append(V(q[0], q[1], 0.01 + hmax * hf * taper * (0.85 + 0.3 * rng.rand())))
        grid_.append(row)
    for i in range(seg):
        for j in range(len(prof) - 1):
            a, b, c, d = grid_[i][j], grid_[i + 1][j], grid_[i + 1][j + 1], grid_[i][j + 1]
            if np.cross(b - a, d - a)[2] >= 0: mb.quad("nw_snow", a, b, c, d)
            else: mb.quad("nw_snow", a, d, c, b)
    A.project_uv(mb, ["nw_snow"], PROJ["snow"])
    A.smooth_normals(mb, ["nw_snow"], 70.0)

SLUSH = [   # walking lines through the snow yards (door -> door / trench), drawn as cut-out decals
    [(0, 52), (0, 64), (14, 78), (28, 92), (44, 100)], [(0, 64), (-18, 80), (-30, 104)],
    [(0, -52), (0, -62), (-16, -74), (-32, -92), (-44, -100)], [(0, -62), (18, -86), (30, -100)],
    [(-52, 0), (-66, -4), (-80, -14), (-98, -14), (-108, -12)], [(-66, -4), (-70, -18), (-70, -33)], [(-52, -20), (-60, -20), (-66, -10)],
    [(52, 0), (64, 6), (76, 6), (86, 2), (100, -8)], [(64, 6), (70, 20), (70, 38), (70, 44)],
]
def slush():
    for pts in SLUSH:
        sp = M.smooth_poly([np.array(p, float) for p in pts], 1.2) if hasattr(M, "smooth_poly") else [np.array(p, float) for p in pts]
        sp = [np.array(p, float) for p in sp]
        part = M.MB("sl"); v = 0.0
        for i in range(len(sp) - 1):
            a, b = sp[i], sp[i + 1]; dv = b - a; L = np.linalg.norm(dv)
            if L < 1e-6: continue
            t = dv / L; nrm = np.array([-t[1], t[0]]) * 1.05
            q = [V(*(a - nrm), 0.018), V(*(a + nrm), 0.018), V(*(b + nrm), 0.018), V(*(b - nrm), 0.018)]
            tri_n(part, "nw_slush", (q[0], q[2], q[1]), [(0, 0, 1)] * 3, ((0, v), (1, v + L * 0.12), (1, v)))      # CCW from above
            tri_n(part, "nw_slush", (q[0], q[3], q[2]), [(0, 0, 1)] * 3, ((0, v), (0, v + L * 0.12), (1, v + L * 0.12)))
            v += L * 0.12
        m = sp[len(sp) // 2]
        put(m[0], m[1], part, True)

def manholes(rng, starts, picks, solids):
    for k, (x0, y0, x1, y1) in YARDS.items():
        c = 0; tries = 0
        while c < 3 and tries < 200:
            tries += 1
            x, y = rng.uniform(x0 + 6, x1 - 6), rng.uniform(y0 + 6, y1 - 6)
            if in_lane(x, y, 1.0) or any(math.hypot(x - sx, y - sy) < 3 for sx, sy in starts + picks): continue
            if any(s[0] - 1.2 < x < s[2] + 1.2 and s[1] - 1.2 < y < s[3] + 1.2 for s in solids): continue
            part = M.MB("mh")
            cylinder(part, "nw_steel", x, y, 0.0, 0.03, 0.75, 0.75, 14, us=0.6)
            cylinder(part, "nw_tread", x, y, 0.03, 0.045, 0.6, 0.6, 14, us=0.6, bottom=False)
            put(x, y, part, True); c += 1

# =================================================================================================================
# GLB OUTPUT
# =================================================================================================================
def patch_glow(path):
    with open(path, "rb") as f: data = f.read()
    jl = struct.unpack("<I", data[12:16])[0]
    js = json.loads(data[20:20 + jl].decode()); blob = data[20 + jl:]
    hit = False
    for m in js.get("materials", []):
        if m.get("name") in GLOW:
            m.setdefault("extras", {})["oz_glow"] = GLOW[m["name"]]; hit = True
    if not hit: return
    j = json.dumps(js, separators=(",", ":")).encode(); j += b" " * ((-len(j)) % 4)
    total = 12 + 8 + len(j) + len(blob)
    with open(path, "wb") as f:
        f.write(struct.pack("<III", 0x46546C67, 2, total) + struct.pack("<II", len(j), 0x4E4F534A) + j + blob)

def write_cells(cells, prefix, maxdist):
    lines = []; tris = 0
    for (i, j), mb in sorted(cells.items()):
        items = [p for P, _, _ in mb.sub.values() for p in P]
        if not items: continue
        pts = np.array(items)
        origin = np.array([float(pts[:, 0].mean()), float(pts[:, 1].mean()), 0.0])
        parts = []; cur = M.MB(""); verts = 0
        for mat, (P, N, U) in mb.sub.items():                      # split by material when a part grows past the 16-bit limit
            for k in range(0, len(P), 3):
                if verts >= 58000: parts.append(cur); cur = M.MB(""); verts = 0
                P2, N2, U2 = cur._s(mat)
                for q in range(3):
                    P2.append(P[k + q] - origin); N2.append(N[k + q]); U2.append(U[k + q])
                verts += 3
        parts.append(cur)
        for k, part in enumerate(parts):
            nm = "nw_%s_%d_%d_%d" % (prefix, i + 1, j + 1, k)
            tris += M.write_glb(nm, part, weld=True)
            patch_glow(os.path.join(MODELDIR, nm + ".glb"))
            lines.append("Mesh.Static %s %.2f %.2f %.2f 0.0 scale=1.00%s" % (M.mpath(nm), origin[0], origin[1], origin[2],
                                                                              " maxdist=%d" % maxdist if maxdist else ""))
    return lines, tris

# =================================================================================================================
# MAIN
# =================================================================================================================
HAND_SWAPS = [   # (exact original line, replacement) - moonlight lower/stronger for the baked moon shadows; DM time limit on
    ("light directional -60 40 70 130 150 200 0.20", "light directional -60 45 40 138 158 214 0.27"),
    ("levelinfo 7 12 3 0 15 30 0 GameData/Global/Sky/sky_grad_night.png GameData/Global/Sky/sky_grad_night.png gametype=deathmatch skycap=planar",
     "levelinfo 7 12 3 1 15 30 0 GameData/Global/Sky/sky_grad_night.png GameData/Global/Sky/sky_grad_night.png gametype=deathmatch skycap=planar"),
]

HAND_DROPS = [   # exact original lines taken out (kept as #nw98d): the tree light - its FBX bulbs glow on their own (light budget)
    "light point 3 15 5 255 220 160 0.6 12",
]

def main():
    with open(WORLD_FILE, encoding="utf-8") as f: raw = f.read()
    eol = "\r\n" if "\r\n" in raw else "\n"
    text = restore(raw.replace("\r\n", "\n"))
    if REMOVE:
        with open(WORLD_FILE, "w", encoding="utf-8", newline="") as f: f.write(text.replace("\n", eol))
        for g in glob.glob(os.path.join(MODELDIR, "nw_*.glb")):
            try: os.remove(g)
            except OSError: pass
        print("98 pass removed (models left on disk if the folder does not allow deleting)"); return
    os.makedirs(MODELDIR, exist_ok=True)
    for g in glob.glob(os.path.join(MODELDIR, "nw_*.glb")):
        try: os.remove(g)
        except OSError: pass
    register_mats(); make_textures()
    lines = text.split("\n")
    prims = parse(lines)
    starts = [(float(l.split()[1]), float(l.split()[2])) for l in lines if l.startswith("playerstart ")]
    picks = [(float(l.split()[2]), float(l.split()[3])) for l in lines if l.startswith("pickup ")]
    solids = []
    edits = {}                                                     # line index -> list of replacement lines
    for p in prims:
        fl = flags(p)
        if (fl & 16) or (fl & 32) or is_floor(p) or len(p.n) < 4:
            STATS["keep"] += 1; continue
        if p.kind == "box": part, detail, mode = conv_box(p, None)
        elif p.kind == "cyl": part, detail, mode = conv_cyl(p, None)
        else: part, detail, mode = conv_sph(p, None)
        if mode == "keep" or part is None: STATS["keep"] += 1; continue
        x, y = p.n[0], p.n[1]
        if part.sub: put(x, y, part, detail)
        if mode == "drop":
            edits[p.idx] = ["#nw98d " + p.line]; STATS["drop"] += 1
        else:
            proxy = " ".join(t for t in p.line.split() if not t.startswith(("flags=", "surfGlow=", "texPath=", "texScaleU=", "texScaleV="))) + " flags=16"
            edits[p.idx] = ["#nw98p " + p.line, proxy]; STATS["conv"] += 1
        wallish = p.kind == "box" and len(p.n) >= 6 and (min(p.n[3], p.n[5]) <= 1.01 and p.n[4] >= 6 or abs(p.n[3] - 1.3) < 0.01 and abs(p.n[5] - 1.3) < 0.01)
        if wallish: pass
        elif p.kind == "box" and len(p.n) >= 6 and p.n[2] - p.n[4] / 2 < 1.5:
            solids.append((x - p.n[3] / 2, y - p.n[5] / 2, x + p.n[3] / 2, y + p.n[5] / 2))
        elif p.kind == "cyl" and p.n[2] - p.n[5] < 1.5:
            r = max(p.n[3], p.n[4]); solids.append((x - r, y - r, x + r, y + r))
    for i, ln in enumerate(lines):
        for a, b in HAND_SWAPS:
            if ln.strip() == a: edits[i] = ["#nw98r " + ln, b]
        if ln.strip() in HAND_DROPS: edits[i] = ["#nw98d " + ln]
    rng = np.random.RandomState(1998)
    nic = icicles(rng); ncd = conduits(prims); floodlights(); signs()
    ndr = drifts(rng, starts, picks, solids); slush(); manholes(rng, starts, picks, solids)
    make_glow_texture()
    out = []
    for i, ln in enumerate(lines):
        out.extend(edits.get(i, [ln]))
    s_lines, s_tris = write_cells(STRUCT, "s", 0)
    d_lines, d_tris = write_cells(DETAIL, "d", 120)
    block = [BEGIN,
             "# '98 look: %d brushes drawn as models (kept as flags=16 collision proxies), %d decoration-only brushes dropped," % (STATS["conv"], STATS["drop"]),
             "# %d icicles, %d conduit runs, %d drifts, %d glow colours. Structure %d tris in %d batches, detail %d tris in %d batches (maxdist 120)." %
             (nic, ncd, ndr, len(GLOW_CELLS), s_tris, len(s_lines), d_tris, len(d_lines)),
             "# Converted hand lines are kept as '#nw98p/#nw98d/#nw98r <original>'; `--remove` restores them."] + s_lines + d_lines + [END, ""]
    text = "\n".join(out)
    assert LIGHTS_MARK in text, "Lights header not found"
    text = text.replace(LIGHTS_MARK, "\n".join(block) + "\n" + LIGHTS_MARK, 1)
    with open(WORLD_FILE, "w", encoding="utf-8", newline="") as f: f.write(text.replace("\n", eol))
    print("northwind98: %d converted, %d dropped, %d kept brushes; %d icicles, %d conduits, %d drifts; structure %d tris / %d GLBs, detail %d tris / %d GLBs"
          % (STATS["conv"], STATS["drop"], STATS["keep"], nic, ncd, ndr, s_tris, len(s_lines), d_tris, len(d_lines)))

if __name__ == "__main__":
    main()
