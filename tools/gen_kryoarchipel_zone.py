#!/usr/bin/env python3
"""KryoArchipel_Severny - regional snow/ice zone BLOCKOUT (1600 x 1000 units) around Dusk Falls.

    python3 tools/gen_kryoarchipel_zone.py [repo_root]            # (re)write the zone block
    python3 tools/gen_kryoarchipel_zone.py [repo_root] --remove   # strip it again (Dusk Falls closed map)

The hand-authored Dusk Falls terraces (three levels 16 -> 8 -> 0, two cascades, aqueduct, pools, portal) keep
every coordinate.  This script appends everything it makes between the `# >>> GENERATED zone blockout` markers
and rewrites that block on every run.  It also makes two idempotent edits to hand-authored lines (undone by
--remove): the east end ridge gets a gate gap at y 20..36, and `duskfalls_sky` is grown to the whole zone.

Run order: nothing else needed - this script is self-contained.  It loads the Moonlit library (through
gen_silentpines.py for the shared terrain/painting helpers) and the Silent Pines '98 kits as libraries, writes
its own snow/ice textures, heightmap and models, and reuses existing assets where it can:
  * reused textures copied into this world's oztex/ when missing (spz98_snow_256, rock/ruin/site textures and
    the Silent Pines sp_*.png shared prop textures)
  * reused World_endless_snow GLBs (pines, bushes, rocks, log/stump) placed directly in the zone
  * reused Silent Pines prop GLBs (sp_tent, sp_campfire, sp_crate, sp_barrel, sp_logpile, sp_cairn, ...) as the
    snowbound camp dressing

What the zone adds around Dusk Falls:
  * HEIGHTMAP terrain over x -1000..600, y -500..500 (321 x 201 samples, 5 u cells, z -12..140): rolling snow
    highland at ~28-45, a ring of border mountains, three massifs (NW/NE/SW) and walkable ridges.
  * Two gates out of Dusk Falls: the WEST GATE at upper terrace level (z 16, opening in the west ridge at
    y -8..8, a brush floor slab to x -132) and the EAST GATE at lower terrace level (z 0, gap in the east ridge
    at y 20..36, slab to x 132).  The Dusk Falls interior stays brush-floored; heightmap cells inside it are
    sunk to -3 so terrain never rises through the terraces.
  * FROZEN MERE (SE): a painted ice sheet over a flattened basin, a rock islet with a glowing crystal beacon,
    ice motes and mist, enemies on the ice and a reward at the islet.
  * FROST RELAY (NE): abandoned hydrosis relay station - two '98 concrete bunkers, a checkpoint gateway and
    pylons, cyan tech lights.
  * FROSTSPIRE RUINS (NW): broken '98 stone arch, ring of snow-dusted columns, rune monoliths and crystals.
  * PINE HOLLOW (SW): snowbound hunter camp (reused Silent Pines tent/campfire/crates/logpile props) in a dense
    snow-pine basin.
  * WESTFOLD WATCH (W): timber watchtower (reused model kit) with ladder zone, deck reward and a warm lamp.
  * Seven open/site enemy groups on flattened ground (co-op keeps spawn height), 50+ enemies, ~40 pickups,
    trails connecting every area, snow cliffs on the steep slopes and rim, snowcaps on the peaks, snow pines /
    frosted plants / snow-capped boulders and glowing ice crystals scattered and batched per cell with LODs.
  * Per-area ambience zones, dusk snowfall (`particles`), waterfall/campfire/tech/crystal lights, mist and
    motes.  World map: GameData/Tex/UI/Maps/KryoArchipel_Region.png + worldmap.txt.

Engine rules this layout relies on (same as Sektor_01_SilentPines):
  * Ground = highest of heightmap / brush tops at or below feet + 1.0; terrain under brush floors is never stood on.
  * Heightmaps have NO lateral collision.  Walkable slopes stay under ~50 degrees; the border mountains and the
    Dusk Falls basin rim are fenced / hidden by collision proxies and cliffs.
  * Co-op: the server moves NPCs in x/z only and keeps their spawn height, so every enemy group stands on a
    flattened disc (radius 30+).
"""
import os, sys, math, glob, shutil, importlib.util
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ARGS = [a for a in sys.argv[1:] if not a.startswith("--")]
ROOT = os.path.abspath(ARGS[0]) if ARGS else os.path.abspath(os.path.join(HERE, ".."))
REMOVE = "--remove" in sys.argv

# ---- shared libraries: gen_silentpines (Moonlit library + sp_ textures), '98 art kit, sites, models --------
_argv = sys.argv[:]
sys.argv = [sys.argv[0], ROOT]
_spec = importlib.util.spec_from_file_location("gen_silentpines_lib", os.path.join(HERE, "gen_silentpines.py"))
SP = importlib.util.module_from_spec(_spec); _spec.loader.exec_module(SP)
sys.argv = _argv
M = SP.M
smoothstep = M.smoothstep
sys.path.insert(0, HERE)
import spz_models as KIT
import spz_art98 as A98
import spz_sites98 as S98

WORLD = "KryoArchipel_Severny"
WDIR = os.path.join(ROOT, "GameData", "Worlds", WORLD)
TEXDIR = os.path.join(WDIR, "oztex")
MODELDIR = os.path.join(WDIR, "Models")
HMDIR = os.path.join(TEXDIR, "heightmaps")
WREL = "GameData/Worlds/" + WORLD
SPW_DIR = os.path.join(ROOT, "GameData", "Worlds", "Sektor_01_SilentPines")
SPW_TEX = os.path.join(SPW_DIR, "oztex")
SPW_MODELS = "GameData/Worlds/Sektor_01_SilentPines/Models"
SNOW_MODELS = "GameData/Worlds/World_endless_snow/Models"
for d in (TEXDIR, MODELDIR, HMDIR):
    os.makedirs(d, exist_ok=True)

# ---- redirect the shared kit state to this world (SP import configured Silent Pines) ----------------------
M.WORLD_NAME = WORLD
for mod in (M, SP):
    mod.WDIR, mod.TEXDIR, mod.MODELDIR, mod.WREL = WDIR, TEXDIR, MODELDIR, WREL
SP.WORLD = WORLD
M.TILEDIR = TEXDIR
M.TEXSRC = {}
M.TEX_BYTES.clear(); M.MESHES.clear(); M.INST.clear()
for _k in M.WORLD_LINES: M.WORLD_LINES[_k].clear()
M.LOD_MESHES.clear(); M.LOD_DROP.clear(); M.LOD_DIST.clear()
M.GLOW.clear()
M.MATS = {}
KIT.init(M, SP)
A98.init(M, SP)
S98.init(M, SP, A98)
# the Silent Pines prop material set (reused by the watchtower builder and copied textures)
M.MATS.update({
    "needles": ("sp_needles.png", (1, 1, 1, 1), "OPAQUE", False),
    "bark": ("sp_bark.png", (1, 1, 1, 1), "OPAQUE", False),
    "stone": ("sp_stone_128.png", (1, 1, 1, 1), "OPAQUE", False),
    "wood": ("sp_wood.png", (1, 1, 1, 1), "OPAQUE", False),
    "planks": ("sp_planks_128.png", (1, 1, 1, 1), "OPAQUE", False),
    "shingle": ("sp_shingle.png", (1, 1, 1, 1), "OPAQUE", True),
    "cloth": ("sp_canvas.png", (1, 1, 1, 1), "OPAQUE", True),
    "iron": ("sp_iron.png", (1, 1, 1, 1), "OPAQUE", False),
    "ash": ("sp_ash.png", (1, 1, 1, 1), "OPAQUE", False),
    "bed": ("sp_bed.png", (1, 1, 1, 1), "OPAQUE", False),
    "paper": ("sp_paper.png", (1, 1, 1, 1), "OPAQUE", True),
    "lamp": ("sp_lamp.png", (1, 1, 1, 1), "OPAQUE", False),
})
M.SMOOTH_PREFIX = tuple(set(M.SMOOTH_PREFIX) | {"krz_", "spz_"})
M.SHARED_TEX_PREFIX = tuple(set(M.SHARED_TEX_PREFIX) | {"krz_", "spz_"})

V = M.V
WORLD_FILE = os.path.join(WDIR, "World.ozone")
HMREL = "oztex/heightmaps/krz_zone_hm.png"
TERRAIN_TEX = "spz98_snow_256.png"
BEGIN = "# >>> GENERATED zone blockout (tools/gen_kryoarchipel_zone.py) - do not edit by hand; re-run the generator ---"
END = "# <<< GENERATED zone blockout ---"

# ================================================================================================================
# ZONE FRAME
# ================================================================================================================
X0, X1, Y0, Y1 = -1000.0, 600.0, -500.0, 500.0
CELL = 5.0
NX, NY = int((X1 - X0) / CELL) + 1, int((Y1 - Y0) / CELL) + 1          # 321 x 201
ZMIN, ZRANGE = -12.0, 152.0                                            # 8-bit heights: 0.6 u per step
PROXY_IN = 58.0                                                        # border fence, inset from the edge

# Dusk Falls hand-authored footprint (terraces + end ridges); terrain sunk under the interior.
DF = (-91.0, -58.0, 91.0, 60.0)
DF_SINK = (-93.0, -60.0, 93.0, 62.0)
WEST_GATE_Z = 16.0
EAST_GATE_Z = 0.0
WEST_SLAB = (-132.0, -8.0, -90.0, 8.0)          # x0, y0, x1, y1 ; top = WEST_GATE_Z
EAST_SLAB = (90.0, 20.0, 132.0, 36.0)           # x0, y0, x1, y1 ; top = EAST_GATE_Z
WEST_COR = (-148.0, -8.0, -91.0, 8.0)           # flattened corridor (fall 18) outside the west gate
EAST_COR = (91.0, 20.0, 146.0, 36.0)            # flattened corridor (fall 36) outside the east gate

# Frozen Mere (SE basin): painted ice sheet inside a flat snow basin.
LAKE_C = (240.0, -250.0)
LAKE_R = 92.0
LAKE_FALL = 28.0
LAKE_R_ICE = 80.0

# Walkable ridges between the regions (polyline, height, half-width)
RIDGES = [
    ([(-480.0, 330.0), (-380.0, 370.0), (-240.0, 360.0)], 22.0, 65.0),      # north, between Frostspire and Rimefield
    ([(120.0, 150.0), (140.0, 220.0), (110.0, 290.0)], 20.0, 55.0),        # east of Dusk Falls (west of the relay road)
    ([(-420.0, -360.0), (-330.0, -390.0), (-240.0, -380.0)], 20.0, 60.0),  # south of White Pass
    ([(455.0, 60.0), (470.0, 160.0), (455.0, 260.0)], 20.0, 55.0),         # far east rim behind the relay
]

# Flattened enemy areas (open fields): name, centre, flat radius, enemies, pickups, blurb
AREAS = [
    ("Frostveil Approach", (-270.0, 0.0), 34.0, ["Walker"] * 3 + ["Skaarj"] * 2, ["HealthVial", "Ammo", "Coin"],
     "open snowfield west of the gate, first fights outside Dusk Falls"),
    ("Rimefield", (-120.0, 260.0), 32.0, ["Walker"] * 3 + ["Skaarj"] * 2 + ["Floater"], ["ManaVial", "Ammo", "Coin"],
     "rimed field north of Dusk Falls under the northern ridge"),
    ("White Pass", (-150.0, -300.0), 32.0, ["Walker"] * 3 + ["Skaarj"] * 2 + ["Brute"], ["Medkit", "Ammo"],
     "south pass between Pine Hollow and the Frozen Mere"),
    ("Glacier Steps", (220.0, 75.0), 30.0, ["Walker"] * 3 + ["Floater"], ["HealthVial", "Coin", "ManaVial"],
     "ice-rimed steps east of the lower gate"),
    ("Mere Shore", (395.0, -240.0), 30.0, ["Skaarj"] * 3 + ["Walker"] * 2, ["ManaVial", "Ammo", "HealthVial"],
     "east bank of the Frozen Mere"),
]

# Flattened landmark sites (own passes place props + enemies)
SITES = [
    ("Frostspire Ruins", (-650.0, 270.0), 36.0),
    ("Pine Hollow", (-560.0, -260.0), 36.0),
    ("Westfold Watch", (-840.0, 120.0), 30.0),
    ("Frost Relay", (360.0, 250.0), 34.0),
]

LANDMARK_MONOLITHS = [(-360.0, 42.0), (-430.0, -50.0), (-300.0, 190.0), (-520.0, -120.0), (-720.0, 200.0),
                      (-880.0, -10.0), (40.0, 280.0), (140.0, -140.0), (300.0, 150.0), (260.0, 330.0),
                      (450.0, 40.0), (470.0, -120.0)]

ICE_STREAM = [(160.0, 4.0), (172.0, -8.0), (182.0, -32.0), (191.0, -72.0), (201.0, -112.0), (215.0, -148.0),
              (230.0, -172.0), (242.0, -182.0)]

# Trails: every area + site connects to the gates and each other.
TRAILS = [
    ("krz_road_west", [(-134.0, 0.0), (-170.0, 0.0), (-220.0, 0.0), (-270.0, 0.0), (-330.0, 10.0), (-400.0, 60.0),
                       (-470.0, 110.0), (-550.0, 170.0), (-610.0, 230.0), (-640.0, 262.0)]),
    ("krz_road_north", [(-400.0, 60.0), (-330.0, 130.0), (-240.0, 200.0), (-170.0, 240.0), (-120.0, 260.0)]),
    ("krz_road_spire", [(-470.0, 110.0), (-560.0, 100.0), (-660.0, 105.0), (-760.0, 115.0), (-840.0, 120.0)]),
    ("krz_road_hollow", [(-330.0, 10.0), (-380.0, -70.0), (-450.0, -150.0), (-510.0, -210.0), (-560.0, -260.0)]),
    ("krz_road_westloop", [(-610.0, 230.0), (-640.0, 120.0), (-690.0, 40.0), (-760.0, 0.0), (-840.0, 40.0),
                           (-840.0, 120.0)]),
    ("krz_road_south", [(-560.0, -260.0), (-470.0, -285.0), (-370.0, -300.0), (-260.0, -300.0), (-150.0, -300.0),
                        (-40.0, -290.0), (80.0, -275.0), (180.0, -292.0), (270.0, -350.0), (360.0, -350.0),
                        (392.0, -300.0), (395.0, -240.0)]),
    ("krz_road_lake_e", [(395.0, -240.0), (390.0, -170.0), (370.0, -100.0), (330.0, -20.0), (270.0, 40.0),
                         (220.0, 75.0)]),
    ("krz_road_east", [(136.0, 28.0), (170.0, 42.0), (220.0, 75.0), (270.0, 130.0), (310.0, 190.0),
                       (340.0, 225.0), (360.0, 250.0)]),
    ("krz_road_relay", [(360.0, 250.0), (390.0, 190.0), (400.0, 120.0), (415.0, 40.0), (430.0, -50.0),
                        (430.0, -140.0), (410.0, -200.0), (395.0, -240.0)]),
    ("krz_road_lake_nw", [(220.0, 75.0), (200.0, 0.0), (185.0, -70.0), (190.0, -120.0), (204.0, -160.0)]),
]

# ================================================================================================================
# HEIGHT FIELD
# ================================================================================================================
def rect_dist(x, y, r):
    x0, y0, x1, y1 = r
    dx = np.maximum(np.maximum(x0 - x, 0), x - x1); dy = np.maximum(np.maximum(y0 - y, 0), y - y1)
    return np.hypot(dx, dy)

def poly_dist(x, y, pts):
    d = np.full(np.shape(x), 1e9, dtype=float)
    for (ax, ay), (bx, by) in zip(pts[:-1], pts[1:]):
        vx, vy = bx - ax, by - ay
        t = np.clip(((x - ax) * vx + (y - ay) * vy) / (vx * vx + vy * vy), 0, 1)
        d = np.minimum(d, np.hypot(x - ax - t * vx, y - ay - t * vy))
    return d

def blend(h, target, w): return h * (1 - w) + target * w

def flat_disc(h, x, y, c, r, fall, z):
    return blend(h, z, 1 - smoothstep(r, r + fall, np.hypot(x - c[0], y - c[1])))

def base_field(x, y):
    x = np.asarray(x, dtype=float); y = np.asarray(y, dtype=float)
    u = (x - X0) / (X1 - X0); v = (y - Y0) / (Y1 - Y0)
    h = (28.0 + 4.0 * np.sin(x * 0.009 + 0.6) * np.cos(y * 0.011 - 0.4)
         + 2.5 * np.sin(x * 0.021 + y * 0.017)
         + 26.0 * (M.fbm_at(u, v, 4, 3, 3, 1995) - 0.5)
         + 8.0 * (M.fbm_at(u, v, 14, 9, 3, 77) - 0.5))
    def bump(cx, cy, a, r): return a * np.exp(-(np.hypot(x - cx, y - cy) / r) ** 2)
    h = h + bump(-420.0, 90.0, 8.0, 150.0) + bump(60.0, -140.0, 7.0, 140.0) + bump(260.0, 300.0, 7.0, 140.0)
    for pts, a, w in RIDGES:
        h = h + a * smoothstep(w, 0, poly_dist(x, y, pts)) ** 1.5
    # step down to the Dusk Falls basin rim. 11 is the height of the hand-authored end ridges (z -1..11):
    # matching their TOP means the heightmap drops to the sunk interior *under* the masonry walls instead of
    # cutting through them with a snow/rock cliff inside the basin (the old rim of 15 poked through the walls).
    h = blend(h, 11.0, 1 - smoothstep(6.0, 90.0, rect_dist(x, y, DF)))
    # border mountains
    edge = np.minimum(np.minimum(x - X0, X1 - x), np.minimum(y - Y0, Y1 - y))
    h = h + 82.0 * smoothstep(140.0, 10.0, edge) ** 1.4
    # massifs (NW behind Frostspire, NE behind the relay, SW behind Pine Hollow)
    h = h + 58.0 * smoothstep(170.0, 45.0, np.hypot(x + 760.0, y - 340.0))
    h = h + 54.0 * smoothstep(165.0, 45.0, np.hypot(x - 430.0, y - 345.0))
    h = h + 44.0 * smoothstep(160.0, 45.0, np.hypot(x + 760.0, y + 340.0))
    return h

FLATS = [(n, c, r) for n, c, r, *_ in AREAS] + SITES
FLAT_Z = {n: round(float(base_field(np.array([c[0]]), np.array([c[1]]))[0]), 2) for n, c, r in FLATS}
LAKE_Z = round(float(base_field(np.array([LAKE_C[0]]), np.array([LAKE_C[1]]))[0]) - 7.0, 1)
print("flat heights:", {n: z for n, z in FLAT_Z.items()}, "lake", LAKE_Z)

def height(x, y):
    h = base_field(x, y)
    for name, c, r in FLATS:
        h = flat_disc(h, x, y, c, r, 22.0, FLAT_Z[name])
    h = flat_disc(h, x, y, LAKE_C, LAKE_R, LAKE_FALL, LAKE_Z)
    # gate corridors (0.15 below the slab tops; slabs cover x -132..-90 and 90..132)
    h = blend(h, WEST_GATE_Z - 0.15, 1 - smoothstep(0.0, 18.0, rect_dist(x, y, WEST_COR)))
    h = blend(h, EAST_GATE_Z - 0.15, 1 - smoothstep(0.0, 36.0, rect_dist(x, y, EAST_COR)))
    # Dusk Falls interior: brush-floored, terrain sunk below every floor
    inside = (x > DF_SINK[0]) & (x < DF_SINK[2]) & (y > DF_SINK[1]) & (y < DF_SINK[3])
    h = np.where(inside, -3.0, h)
    return np.clip(h, ZMIN, ZMIN + ZRANGE - 0.05)

HQ = None
def make_heightmap():
    global HQ
    xs = X0 + np.arange(NX) * CELL; ys = Y0 + np.arange(NY) * CELL
    X, Y = np.meshgrid(xs, ys)
    Hgrid = height(X, Y)
    img = np.round((Hgrid - ZMIN) / ZRANGE * 255).astype(np.uint8)
    M.save_png(os.path.join(WDIR, HMREL), img, "L")
    HQ = img.astype(float) / 255.0 * ZRANGE + ZMIN
    return HQ

def _cell(x, y):
    fx = min(max((x - X0) / CELL, 0), NX - 1.001); fy = min(max((y - Y0) / CELL, 0), NY - 1.001)
    i, j = int(fx), int(fy)
    return i, j, fx - i, fy - j

def hm_bilinear(x, y):
    i, j, u, v = _cell(x, y)
    return float((HQ[j, i] * (1 - u) + HQ[j, i + 1] * u) * (1 - v) + (HQ[j + 1, i] * (1 - u) + HQ[j + 1, i + 1] * u) * v)

def hm_mesh(x, y):
    i, j, u, v = _cell(x, y)
    h00, h10, h01, h11 = HQ[j, i], HQ[j, i + 1], HQ[j + 1, i], HQ[j + 1, i + 1]
    if u >= v: return float(h00 + u * (h10 - h00) + v * (h11 - h10))
    return float(h00 + v * (h01 - h00) + u * (h11 - h01))

def ground(x, y):
    """Walkable floor (Z-up) anywhere in the zone: the heightmap outside the Dusk Falls basin."""
    return max(hm_bilinear(x, y), hm_mesh(x, y))

# ================================================================================================================
# LINES / HELPERS
# ================================================================================================================
L = {"brush": [], "entity": [], "light": [], "zone": [], "mesh": [], "env": [], "note": []}
AREA_INFO = []      # (name, x, y, z, blurb) for the header

def brush(cx, cy, z0, sx, sy, sz, fn="sp_stone_128.png", tile=4.0, flags=0):
    su = max(sx, sy) / tile / 16.0; sv = sz / tile / 16.0
    line = "add box %.2f %.2f %.2f %.2f %.2f %.2f 0 texPath=%s/oztex/%s texScaleU=%.4f texScaleV=%.4f" % (
        cx, cy, z0 + sz / 2.0, sx, sz, sy, WREL, fn, max(su, 0.004), max(sv, 0.004))
    if flags: line += " flags=%d" % flags
    L["brush"].append(line)

def box_xy(x0, y0, x1, y1, z0, z1, fn="sp_stone_128.png", tile=4.0, flags=0):
    if x1 - x0 <= 0.01 or y1 - y0 <= 0.01: return
    brush((x0 + x1) / 2.0, (y0 + y1) / 2.0, z0, x1 - x0, y1 - y0, z1 - z0, fn, tile, flags)

def proxy(x0, y0, x1, y1, z0, z1):
    """Collision-only wall (flags=16): blocks, is never drawn, costs no draw call."""
    L["brush"].append("add box %.2f %.2f %.2f %.2f %.2f %.2f 0 flags=16" %
                      ((x0 + x1) / 2.0, (y0 + y1) / 2.0, (z0 + z1) / 2.0, x1 - x0, z1 - z0, y1 - y0))

def cyl_proxy(x, y, z0, r, h):
    L["brush"].append("add cyl %.2f %.2f %.2f %.2f %.2f %.2f 8 0 flags=16" % (x, y, z0 + h, r, r, h))

def light(x, y, z, rgb, inten, radius, effect=None, corona=False):
    L["light"].append("light point %.1f %.1f %.1f %d %d %d %.2f %.1f%s%s" %
                      (x, y, z, rgb[0], rgb[1], rgb[2], inten, radius, " effect=%d" % effect if effect else "",
                       " corona=1" if corona else ""))

def npc(kind, x, y, z): L["entity"].append("npc %s %.1f %.1f %.2f" % (kind, x, y, z))
def pickup(kind, x, y, z, respawn=30): L["entity"].append("pickup %s %.1f %.1f %.2f %d" % (kind, x, y, z + 0.7, respawn))

def ring(n, r, phase=0.0):
    return [(r * math.cos(phase + 2 * math.pi * k / n), r * math.sin(phase + 2 * math.pi * k / n)) for k in range(n)]

def gplace(mesh, x, y, yaw=0.0, scale=1.0, z=None):
    zz = ground(x, y) if z is None else z
    M.WORLD_LINES["mesh"].append("Mesh.Static %s %.2f %.2f %.2f %.1f scale=%.2f" % (M.mpath(mesh), x, y, zz, yaw, scale))

def raw_mesh(path, x, y, z, yaw=0.0, scale=1.0, extra=""):
    L["mesh"].append("Mesh.Static %s %.2f %.2f %.2f %.1f scale=%.2f%s" % (path, x, y, z, yaw, scale, (" " + extra) if extra else ""))

def trunk_proxy(x, y, z, r, h):
    # starts 1.5 below the ground so slopes leave no gap under the trunk
    L["brush"].append("add cyl %.2f %.2f %.2f %.2f %.2f %.2f 8 0 flags=16" % (x, y, z + h, r, r, h + 1.5))

# ================================================================================================================
# TEXTURES - own snow/ice set + copied reused assets
# ================================================================================================================
def copy_reused_textures():
    """Copy the shared sp_*/spz_* textures our reused materials and prop GLBs reference into this world's oztex."""
    names = set()
    for mat, spec in M.MATS.items():
        tfile = spec[0]
        if tfile and not tfile.startswith("krz_"):
            names.add(tfile)
    # reused Silent Pines prop GLBs resolve their shared oztex relative to the world
    for fn in os.listdir(SPW_TEX):
        if fn.startswith("sp_") and fn.endswith(".png"):
            names.add(fn)
    copied = 0
    for fn in sorted(names):
        src = os.path.join(SPW_TEX, fn); dst = os.path.join(TEXDIR, fn)
        if os.path.exists(src):
            shutil.copyfile(src, dst); copied += 1
    print("reused textures: %d copied from Silent Pines" % copied)

def tex_ice(n=256, seed=2401):
    X, Y = M.grid(n, n)
    base = 0.55 + 0.25 * (M.fbm_at(X, Y, 4, 4, 3, seed) - 0.5) + 0.15 * (M.fbm_at(X, Y, 12, 12, 2, seed + 1) - 0.5)
    rgb = M.colorize(base, [(0, (84, 124, 166)), (0.42, (146, 192, 222)), (0.74, (204, 231, 244)), (1, (242, 250, 255))])
    crack = np.abs(M.fbm_at(X, Y, 3, 3, 3, seed + 2) - 0.5) < 0.016
    rgb = np.where(crack[..., None], rgb * 0.55 + np.array([52, 92, 132]) / 255.0 * 0.25, rgb)
    facet = M.smoothstep(0.58, 0.82, M.fbm_at(X, Y, 6, 6, 2, seed + 3))[..., None]
    rgb = rgb + facet * np.array([0.11, 0.11, 0.09])
    snow = M.smoothstep(0.62, 0.82, M.fbm_at(X, Y, 8, 3, 3, seed + 4))[..., None]
    rgb = rgb * (1 - 0.55 * snow) + np.array([230, 240, 250]) / 255.0 * 0.55 * snow
    return A98._u8(np.clip(rgb, 0, 1))

def tex_snowpath(n=64, seed=2451):
    X, Y = M.grid(n, n)
    t = 0.46 + 0.34 * (M.fbm_at(X, Y, 5, 5, 3, seed) - 0.5) + 0.24 * (M.fbm_at(X, Y, 14, 14, 2, seed + 1) - 0.5)
    rgb = M.colorize(t, [(0, (126, 142, 160)), (0.42, (176, 192, 208)), (0.78, (220, 230, 240)), (1, (247, 251, 255))])
    rng = np.random.RandomState(seed + 3)
    for _ in range(20):                                              # footprints / pebbles
        cx, cy = rng.randint(0, n), rng.randint(0, n)
        rgb[(cy + np.arange(-1, 2)) % n, (cx + np.arange(-1, 2)) % n] *= 0.82
    return A98._u8(np.clip(rgb, 0, 1))

def tex_crystal(n=64, seed=2471):
    X, Y = M.grid(n, n)
    t = 0.5 + 0.35 * (M.fbm_at(X, Y, 4, 4, 2, seed) - 0.5) + 0.25 * (1 - np.abs(X + Y - 1.0)) * 0.5
    rgb = M.colorize(np.clip(t, 0, 1), [(0, (32, 132, 214)), (0.45, (112, 214, 248)), (0.8, (206, 244, 255)), (1, (244, 254, 255))])
    return A98._u8(np.clip(rgb, 0, 1))

def tex_water(n=256, seed=2511):
    """Seamless Dusk Falls pool water: cold slate-blue with soft rolling ripple bands and pale crests.
    Built entirely from periodic noise/voronoi so opposite edges meet exactly -> tiles and pans with no seam."""
    X, Y = M.grid(n, n)
    wx = M.fbm_at(X, Y, 3, 3, 3, seed + 1) - 0.5
    wy = M.fbm_at(X, Y, 3, 3, 3, seed + 2) - 0.5
    Xs = (X + 0.09 * wx) % 1.0; Ys = (Y + 0.09 * wy) % 1.0
    ripple = M.fbm_at(Xs, Ys, 4, 8, 4, seed + 3)
    fine = M.fbm_at(Xs, Ys, 12, 20, 3, seed + 4)
    f1, f2, cid, vec = A98._voronoi(n, 18, seed + 5, 1.0)
    t = 0.46 + 0.42 * (ripple - 0.5) + 0.20 * (fine - 0.5)
    rgb = M.colorize(np.clip(t, 0, 1),
                     [(0, (8, 24, 40)), (0.40, (18, 48, 72)), (0.72, (38, 82, 110)), (1, (92, 140, 164))])
    crest = (1 - M.smoothstep(0.0, 0.013, f2 - f1)) * M.smoothstep(0.42, 0.72, M.fbm_at(X, Y, 4, 4, 2, seed + 6))
    rgb = rgb + crest[..., None] * np.array([0.09, 0.11, 0.10])
    return A98._u8(np.clip(rgb, 0, 1))

def tex_foam(n=256, seed=2521):
    """Seamless soft churn foam: wispy whitecaps that fade to transparent, no hard speckled dots."""
    X, Y = M.grid(n, n)
    wx = M.fbm_at(X, Y, 4, 4, 2, seed + 1) - 0.5
    wy = M.fbm_at(X, Y, 4, 4, 2, seed + 2) - 0.5
    Xs = (X + 0.10 * wx) % 1.0; Ys = (Y + 0.10 * wy) % 1.0
    broad = M.fbm_at(Xs, Ys, 4, 7, 4, seed + 3)
    detail = M.fbm_at(Xs, Ys, 14, 22, 3, seed + 4)
    ridge = 1.0 - np.abs(M.fbm_at(Ys, Xs, 6, 10, 3, seed + 5) * 2.0 - 1.0)
    t = 0.55 * broad + 0.25 * detail + 0.20 * ridge
    alpha = M.smoothstep(0.40, 0.70, t) * (1.0 - 0.35 * M.smoothstep(0.74, 0.92, t))
    rgb = M.colorize(np.clip(0.55 + 0.45 * t, 0, 1),
                     [(0, (120, 170, 190)), (0.5, (188, 220, 232)), (1, (244, 252, 255))])
    return np.dstack([A98._u8(rgb), (np.clip(alpha, 0, 1) * 205).astype(np.uint8)])

def tex_waterfall(w=128, h=256, seed=2531):
    """Seamless falling-water curtain: long translucent vertical streaks with soft foam highlights."""
    X, Y = np.meshgrid(np.arange(w) / w, np.arange(h) / h)
    s = (0.55 * M.fbm_at(X, Y, 16, 3, 4, seed) + 0.30 * M.fbm_at(X, Y, 6, 2, 3, seed + 1) +
         0.15 * M.fbm_at(X, Y, 32, 5, 2, seed + 2))
    t = np.clip((s - 0.28) / 0.46, 0, 1)
    rgb = M.colorize(0.25 + 0.75 * t,
                     [(0, (70, 128, 156)), (0.45, (132, 186, 208)), (0.8, (202, 232, 242)), (1, (250, 254, 255))])
    alpha = M.smoothstep(0.16, 0.60, s) * (0.55 + 0.45 * t)
    return np.dstack([A98._u8(rgb), (np.clip(alpha, 0, 1) * 255).astype(np.uint8)])

def masonry_tex(n=256, seed=2541):
    """Seamless warm-grey ashlar wall: 8 running-bond courses, recessed mortar, frost dusting.
    One texture repeat maps to 4 world units -> one course is 0.5 u high, so wall/stair UVs can be
    generated straight from world coordinates and courses line up across every piece."""
    rng = np.random.RandomState(seed)
    rows = 8; rh = n // rows
    yy, xx = np.mgrid[0:n, 0:n]
    grain = M.fbm_at(xx / n, yy / n, 48, 48, 3, seed + 1)
    stain = M.fbm_at(xx / n, yy / n, 4, 4, 3, seed + 2)
    tone_row = np.zeros((rows, n)); ex_row = np.zeros((rows, n))
    for r in range(rows):
        widths = []; total = 0
        while total < n:
            w = int(rng.randint(46, 86))
            if n - (total + w) < 40: w = n - total
            widths.append(w); total += w
        cur = int((r * 37 + (rh // 2 if r % 2 else 0)) % n)
        for w in widths:
            t = rng.uniform(0.34, 0.64)
            idx = (np.arange(cur, cur + w)) % n
            tone_row[r, idx] = t
            lx = np.arange(w)
            ex_row[r, idx] = np.minimum(lx, w - 1 - lx)
            cur += w
    ex = ex_row[yy // rh, xx]
    ey = np.minimum(yy % rh, rh - 1 - (yy % rh))
    tone = tone_row[yy // rh, xx]
    mortar = np.minimum(ex, ey) + 1.7 * (grain - 0.5) < 1.5
    t = tone + 0.15 * (stain - 0.5) + 0.20 * (grain - 0.5) + 0.07 * (0.5 - (yy % rh) / rh)
    t = t + 0.06 * np.clip((np.minimum(ex, ey) - 1.5) / 5.0, 0.0, 1.0)
    rgb = M.colorize(np.clip(t, 0, 1),
                     [(0, (46, 42, 40)), (0.34, (100, 92, 80)), (0.68, (150, 140, 122)), (1, (208, 198, 180))])
    mortar_rgb = np.array([32, 32, 38]) / 255.0 * (0.75 + 0.5 * grain[..., None])
    rgb = np.where(mortar[..., None], mortar_rgb, rgb)
    # frost caught on the upper part of each course
    frost = M.smoothstep(0.50, 0.78, M.fbm_at(xx / n, yy / n, 10, 14, 3, seed + 3)) * \
            M.smoothstep(2.0, 5.0, ey) * (1.0 - M.smoothstep(10.0, 26.0, ey)) * 0.34
    rgb = rgb * (1 - frost[..., None]) + np.array([210, 222, 234]) / 255.0 * frost[..., None]
    return A98._u8(np.clip(rgb, 0, 1))

def tex_snowpine_impostor(w=128, h=256, seed=2431):
    """A frosted fir painted on one card (LOD stand-in for the snow pines)."""
    from PIL import Image, ImageDraw
    S = 2; rng = np.random.RandomState(seed)
    img = Image.new("RGBA", (w * S, h * S), (24, 40, 52, 0)); d = ImageDraw.Draw(img)
    W, H = w * S, h * S; cx = W / 2
    d.rectangle([cx - 5 * S, H * 0.78, cx + 5 * S, H], fill=(66, 58, 58, 255))
    tiers = 6
    for k in range(tiers):
        f = k / (tiers - 1)
        y0 = H * (0.86 - 0.78 * f); y1 = y0 - H * (0.30 - 0.1 * f)
        r = W * 0.49 * (1 - 0.78 * f)
        for j in range(60):
            t = j / 59.0; x = cx - r + 2 * r * t
            yb = y0 + rng.uniform(-4, 10) * S
            lit = 1.0 - t * 0.55
            c = (int(40 + 80 * lit), int(74 + 96 * lit), int(92 + 106 * lit), 255) if rng.rand() < 0.72 else (232, 242, 250, 255)
            d.polygon([(x - 6 * S, yb), (x + 6 * S, yb), (cx + (x - cx) * 0.12, y1)], fill=c)
    a = np.array(img.resize((w, h), Image.LANCZOS)); a[..., 3] = np.where(a[..., 3] > 110, 255, 0).astype(np.uint8)
    return a

def make_textures():
    def save(fn, arr, gamma=None):
        if gamma is not None:
            arr = A98._precomp(arr, gamma)
        M.save_png(os.path.join(TEXDIR, fn), arr)
    # painted snow rock (cool grey-blue, no moss)
    def rock_tex():
        return A98.tex_rock98(256, seed=2421, pal=((56, 64, 80), (100, 110, 130), (154, 166, 186), (216, 224, 236)),
                              moss=0.0)
    save("krz_rock_256.png", rock_tex(), 1.55)
    save("krz_ice_256.png", tex_ice(), 1.5)
    save("krz_pathtrack.png", tex_snowpath(), 1.35)
    save("krz_crystal.png", tex_crystal(), None)
    # seamless Dusk Falls water set (pool surface, cascade curtain, impact foam)
    save("krz_water_256.png", tex_water(), None)
    save("krz_waterfall_256.png", tex_waterfall(), None)
    save("krz_foam_256.png", tex_foam(), None)
    save("krz_masonry_256.png", masonry_tex(), None)
    # warm sandstone/rock slabs for the Dusk Falls pool coping (matches eg_mainstone without its bricks)
    def poolstone_tex():
        return A98.tex_rock98(256, seed=2481, pal=((64, 56, 48), (112, 98, 80), (166, 150, 122), (224, 212, 188)),
                              moss=0.0, cells=18, strata=0.40, aniso=1.8)
    save("krz_poolstone_256.png", poolstone_tex(), 1.5)
    save("krz_bark_256.png", A98.tex_bark98(128, 256, seed=2411,
         pal=((24, 22, 26), (58, 50, 54), (104, 90, 90), (158, 146, 140)), moss=0.0), 1.9)
    save("krz_snowpine_256.png", A98.tex_needles98(256, seed=2412,
         pal=((20, 38, 50), (48, 82, 100), (124, 162, 180), (234, 246, 252))), 1.55)
    save("krz_pineimp_256.png", tex_snowpine_impostor(), None)
    save("krz_frost_128.png", A98.tex_plant98("grass", 128, seed=2441,
         pal=((36, 58, 74), (110, 148, 170), (218, 234, 246)), glow=(238, 248, 255)), 1.5)
    save("krz_frostfern_128.png", A98.tex_plant98("fern", 128, seed=2442,
         pal=((40, 62, 78), (116, 156, 178), (224, 238, 250)), glow=(238, 248, 255)), 1.5)
    # materials (names unique to this world; "path" is what gen_moonlit_hill.build_path_strip samples)
    M.MATS.update({
        "krzrock": ("krz_rock_256.png", (1, 1, 1, 1), "OPAQUE", False),
        "krzsnow": ("spz98_snow_256.png", (1, 1, 1, 1), "OPAQUE", False),
        "krzice": ("krz_ice_256.png", (1, 1, 1, 1), "OPAQUE", False),
        "krzneed": ("krz_snowpine_256.png", (1, 1, 1, 1), "MASK", True),
        "krzbark": ("krz_bark_256.png", (1, 1, 1, 1), "OPAQUE", False),
        "krzcrystal": ("krz_crystal.png", (1, 1, 1, 1), "OPAQUE", False),
        "krzimp": ("krz_pineimp_256.png", (1, 1, 1, 1), "MASK", True),
        "krzfrost": ("krz_frost_128.png", (1, 1, 1, 1), "MASK", True),
        "krzfrostfern": ("krz_frostfern_128.png", (1, 1, 1, 1), "MASK", True),
        "krzpoolstone": ("krz_poolstone_256.png", (1, 1, 1, 1), "OPAQUE", False),
        "krzmasonry": ("krz_masonry_256.png", (1, 1, 1, 1), "OPAQUE", False),
        "path": ("krz_pathtrack.png", (1, 1, 1, 1), "OPAQUE", False),
    })
    M.GLOW.update({"krzcrystal": 0.55, "krzfrost": 0.22, "krzfrostfern": 0.22})

# ================================================================================================================
# MODELS - reused kit builders with a snow remap + custom snow/ice models
# ================================================================================================================
_REMAP_SNOW = {"zcliff": "krzrock", "zmoss": "krzsnow", "zsnow": "krzsnow"}

def remap_mats(mb, mapping):
    out = M.MB(mb.name)
    for mat, (P, N, U) in mb.sub.items():
        s = out._s(mapping.get(mat, mat))
        s[0].extend(P); s[1].extend(N); s[2].extend(U)
    return out

def snow_cliff(name, seed, **kw):
    return A98.upgrade(KIT.build_cliff_wall(name, seed, **kw), _REMAP_SNOW)

def snow_cap(name, seed, r=20.0):
    return A98.upgrade(KIT.build_snowcap(name, seed, r), _REMAP_SNOW)

def snow_rockcluster(name, seed, r=12.0):
    return A98.upgrade(KIT.build_rock_cluster(name, seed, r, top="krzsnow"), _REMAP_SNOW)

def snow_pine(name, h, rmax, tiers, seed):
    return remap_mats(A98.build_pine98(name, h, rmax, tiers, seed), {"p98need": "krzneed", "b98bark": "krzbark"})

def build_snow_formation(name, seed, length=18.0, height=6.0, pieces=7, sub=1):
    """Snow-capped rock outcrop along local x (top material snow, sides painted rock). Returns (mesh, discs)."""
    rng = np.random.RandomState(seed); mb = M.MB(name); discs = []
    for k in range(pieces):
        t = (k / max(1, pieces - 1)) - 0.5
        bulge = math.cos(t * math.pi)
        r = (0.32 + 0.22 * bulge) * height * rng.uniform(0.85, 1.15)
        x = t * length + rng.uniform(-1.0, 1.0); y = rng.uniform(-0.18, 0.18) * length * 0.35
        zc = r * 0.15 - 0.6
        KIT.rock_split(mb, V(x, y, zc), r, rng.uniform(0.7, 0.95), seed * 10 + k, "krzsnow", "krzrock", 0.56, False, sub)
        if sub >= 1: discs.append((x, y, r * 0.8, zc + r * 0.85))
    for k in range(pieces // 2):
        x = rng.uniform(-0.55, 0.55) * length; y = rng.choice([-1, 1]) * rng.uniform(0.25, 0.45) * height
        KIT.rock_split(mb, V(x, y, -0.3), rng.uniform(0.5, 1.1), 0.7, seed * 20 + k, "krzsnow", "krzrock", 0.56, True,
                       max(0, sub - 1))
    A98.smooth_normals(mb, crease=75); A98.project_uv(mb, ["krzrock", "krzsnow"], 0.11)
    return mb, discs

def build_snow_boulder(name, seed, r=2.6):
    mb = M.MB(name)
    for k, (dx, dy, dz, rr, sq) in enumerate(((0, 0, 0.5, 1.0, 0.75), (0.85, 0.3, 0.2, 0.6, 0.8), (-0.6, -0.5, 0.0, 0.5, 0.9))):
        KIT.rock_split(mb, V(dx * r, dy * r, dz * r * 0.4), rr * r, sq, seed + k, "krzsnow", "krzrock", 0.58, True, 1)
    A98.smooth_normals(mb, crease=75); A98.project_uv(mb, ["krzrock", "krzsnow"], 0.16)
    return mb

def build_crystals(name, seed):
    mb = M.MB(name); rng = np.random.RandomState(seed)
    for k in range(rng.randint(5, 9)):
        a = rng.uniform(0, 2 * math.pi); r = rng.uniform(0, 0.8); x, y = math.cos(a) * r, math.sin(a) * r
        h = rng.uniform(1.0, 3.2)
        tilt = V(math.cos(a) * rng.uniform(0.08, 0.45), math.sin(a) * rng.uniform(0.08, 0.45), 1.0)
        tilt = tilt / np.linalg.norm(tilt); w = rng.uniform(0.14, 0.32)
        base = V(x, y, -0.2); top = base + tilt * h
        M.tube(mb, "krzcrystal", base, top, w, w * 0.88, sides=6, cap1=False)
        M.tube(mb, "krzcrystal", top, top + tilt * w * 2.2, w * 0.88, 0.01, sides=6, cap1=False)
    return mb

def build_monolith(name, seed, rune=True):
    mb = M.MB(name); rng = np.random.RandomState(seed)
    M.tube(mb, "krzrock", V(0, 0, -0.5), V(0, 0, 6.5), 1.15, 0.82, sides=4, rot=45.0)
    KIT.rock_split(mb, V(0, 0, 6.55), 0.9, 0.7, seed, "krzsnow", "krzrock", 0.5, False, 1)
    if rune:
        for z0 in (1.2, 2.6, 4.0):
            mb.quad("krzcrystal", V(0.93, -0.22, z0), V(0.93, 0.22, z0), V(0.86, 0.22, z0 + 0.95), V(0.86, -0.22, z0 + 0.95))
            mb.quad("krzcrystal", V(-0.93, 0.22, z0), V(-0.93, -0.22, z0), V(-0.86, -0.22, z0 + 0.95), V(-0.86, 0.22, z0 + 0.95))
    for k in range(3):
        a = rng.uniform(0, 2 * math.pi)
        KIT.rock_split(mb, V(math.cos(a) * 1.8, math.sin(a) * 1.8, 0.0), rng.uniform(0.4, 0.8), 0.6, seed + k + 1,
                       "krzsnow", "krzrock", 0.55, True, 1)
    A98.smooth_normals(mb, crease=75); A98.project_uv(mb, ["krzrock", "krzsnow"], 0.16)
    return mb

CLIFF_FULL = ["krz_cliffw_%d" % k for k in range(4)]
CLIFF_LIGHT = ["krz_cliffl_%d" % k for k in range(3)]
CLIFF_ULTRA = ["krz_cliffu_%d" % k for k in range(2)]
PINE_NAMES = ["krz_pine_s", "krz_pine_m", "krz_pine_t", "krz_pine_g"]
ROCK_NAMES = ["krz_rock_a", "krz_rock_b", "krz_rockf_a", "krz_rockf_b", "krz_rockf_c", "krz_rockc_a", "krz_rockc_b",
              "krz_rockc_c"]
GLOW_NAMES = ["krz_crys_a", "krz_crys_b"]
PLANT_NAMES = ["krz_frost_a", "krz_frost_b"]
DRESS_NAMES = CLIFF_FULL + CLIFF_LIGHT + ["krz_snowcap_a", "krz_snowcap_b"]
FORMATIONS = {}

def build_models():
    # cliffs (full / light / ultra LOD tiers) - reused KIT cliff walls re-skinned in snow rock
    cliff = {k: snow_cliff(k, 500 + i) for i, k in enumerate(CLIFF_FULL)}
    light = {k: snow_cliff(k, 540 + i, nx=7, nz=5, boulders=False) for i, k in enumerate(CLIFF_LIGHT)}
    ultra = {k: snow_cliff(k, 560 + i, nx=4, nz=3, boulders=False) for i, k in enumerate(CLIFF_ULTRA)}
    M.MESHES.update(cliff); M.MESHES.update(light)
    for i, k in enumerate(CLIFF_FULL): M.LOD_MESHES[k] = light[CLIFF_LIGHT[i % 3]]
    for i, k in enumerate(CLIFF_LIGHT): M.LOD_MESHES[k] = ultra[CLIFF_ULTRA[i % 2]]

    # snowcaps and rock clusters (cliffs/summit dressing)
    snowcaps = {"krz_snowcap_a": snow_cap("krz_snowcap_a", 601, 22.0), "krz_snowcap_b": snow_cap("krz_snowcap_b", 602, 13.0)}
    rockcs = {"krz_rockc_a": snow_rockcluster("krz_rockc_a", 611, 11.0), "krz_rockc_b": snow_rockcluster("krz_rockc_b", 612, 8.0),
              "krz_rockc_c": snow_rockcluster("krz_rockc_c", 613, 4.5)}
    M.MESHES.update(snowcaps); M.MESHES.update(rockcs)
    for k, sd, r in (("krz_snowcap_a", 601, 22.0), ("krz_snowcap_b", 602, 13.0)):
        M.LOD_MESHES[k] = build_snow_formation(k + "_lod", sd, r * 0.9, r * 0.35, 5, sub=0)[0]
    for k, sd, r in (("krz_rockc_a", 611, 11.0), ("krz_rockc_b", 612, 8.0), ("krz_rockc_c", 613, 4.5)):
        M.LOD_MESHES[k] = build_snow_formation(k + "_lod", sd, r * 0.9, r * 0.35, 4, sub=0)[0]

    # rock outcrops (snow-capped formations + boulders)
    for k, (sd, L_, H_, n) in {"a": (701, 18.0, 6.0, 7), "b": (702, 13.0, 4.5, 6), "c": (703, 24.0, 7.5, 9)}.items():
        mb, discs = build_snow_formation("krz_rockf_" + k, sd, L_, H_, n, sub=1)
        lod = build_snow_formation("krz_rockf_%s_lod" % k, sd, L_, H_, max(3, n // 2), sub=0)[0]
        FORMATIONS[k] = (mb, discs, lod)
    boulders = {"krz_rock_a": build_snow_boulder("krz_rock_a", 721), "krz_rock_b": build_snow_boulder("krz_rock_b", 722)}
    M.MESHES.update({"krz_rockf_a": FORMATIONS["a"][0], "krz_rockf_b": FORMATIONS["b"][0], "krz_rockf_c": FORMATIONS["c"][0]})
    M.MESHES.update(boulders)
    for k in ("a", "b", "c"): M.LOD_MESHES["krz_rockf_" + k] = FORMATIONS[k][2]
    M.LOD_MESHES["krz_rock_a"] = build_snow_formation("krz_rock_a_lod", 721, 4.0, 2.6, 3, sub=0)[0]
    M.LOD_MESHES["krz_rock_b"] = build_snow_formation("krz_rock_b_lod", 722, 3.5, 2.2, 3, sub=0)[0]

    # snow pines (s/m/t/g) + crossed-card LOD impostors
    pines = {"krz_pine_s": snow_pine("krz_pine_s", 7.0, 2.4, 4, 111),
             "krz_pine_m": snow_pine("krz_pine_m", 11.0, 3.2, 5, 112),
             "krz_pine_t": snow_pine("krz_pine_t", 16.0, 4.0, 6, 113),
             "krz_pine_g": snow_pine("krz_pine_g", 21.0, 4.8, 7, 114)}
    M.MESHES.update(pines)
    for k, (h, r) in {"krz_pine_s": (7.0, 2.4), "krz_pine_m": (11.0, 3.2), "krz_pine_t": (16.0, 4.0), "krz_pine_g": (21.0, 4.8)}.items():
        M.LOD_MESHES[k] = A98.build_impostor98(k + "_lod", "krzimp", r * 2.1, h * 1.02)

    # frosted ground plants, ice crystals, rune monoliths
    M.MESHES.update({
        "krz_frost_a": A98.build_plant98("krz_frost_a", "krzfrost", 1.3, 1.05, 3, 91),
        "krz_frost_b": A98.build_plant98("krz_frost_b", "krzfrostfern", 1.6, 1.3, 3, 92),
        "krz_crys_a": build_crystals("krz_crys_a", 131), "krz_crys_b": build_crystals("krz_crys_b", 132),
        "krz_mono_rune": build_monolith("krz_mono_rune", 141), "krz_mono": build_monolith("krz_mono", 142, rune=False),
    })

    # site / landmark models: written as individual GLBs (few instances, not batched)
    M.reg("krz_watchtower", KIT.build_watchtower("krz_watchtower"))
    M.reg("krz_bunker_n", S98.build_bunker("krz_bunker_n", w=14.0, d=10.0, h=7.0, seed=301, broken=1))
    M.reg("krz_bunker_s", S98.build_bunker("krz_bunker_s", w=14.0, d=10.0, h=7.0, seed=302, broken=-1))
    M.reg("krz_gateway", S98.build_gateway("krz_gateway", span=15.0, h=10.5))
    M.reg("krz_pylon", S98.build_pylon("krz_pylon", h=13.0))
    M.reg("krz_arch", S98.build_stone_arch98("krz_arch", 901, span=7.0, h=6.2, w=1.2, depth=1.3, broken=True))
    M.reg("krz_col_a", KIT.build_ruin_column("krz_col_a", 631, h=7.0, broken=True))
    M.reg("krz_col_b", KIT.build_ruin_column("krz_col_b", 632, h=7.0, broken=True))
    M.reg("krz_col_whole", KIT.build_ruin_column("krz_col_whole", 633, h=7.0, broken=False))
    M.reg("krz_ruinblk", KIT.build_ruin_block("krz_ruinblk", 634))

    # batching + distance LOD configuration (one batch_plants() call at the end of the passes)
    M.LOD_DROP.update({"krz_mono_rune", "krz_mono"})
    M.LOD_DIST.update({"krz_b_pine": 90.0, "krz_b_rock": 110.0, "krz_b_dress": 140.0})
    # Coarser cells keep the placed-mesh count (and the per-world mesh cache) small: every placed
    # Mesh.Static is one cached GLB with its own GPU buffers, and a portal world change has to unload
    # them all synchronously. 240-260 u cells still batch hundreds of props per mesh.
    M.BATCH = (
        ("krz_b_pine", tuple(PINE_NAMES) + ("krz_mono_rune", "krz_mono"), 200.0, 420.0),
        ("krz_b_rock", tuple(ROCK_NAMES), 260.0, 420.0),
        ("krz_b_glow", tuple(GLOW_NAMES), 220.0, 150.0),
        ("krz_b_plant", tuple(PLANT_NAMES), 140.0, 85.0),
        ("krz_b_dress", tuple(DRESS_NAMES), 260.0, 0.0),
    )

# ================================================================================================================
# CONTENT PASSES
# ================================================================================================================
def gates_and_borders():
    # west gate: floor slab through the west ridge at upper terrace level z=16
    box_xy(WEST_SLAB[0], WEST_SLAB[1], WEST_SLAB[2], WEST_SLAB[3], 8.0, WEST_GATE_Z, "sp_stone_128.png", tile=4.0)
    # east gate: floor slab through the split east ridge at lower terrace level z=0
    box_xy(EAST_SLAB[0], EAST_SLAB[1], EAST_SLAB[2], EAST_SLAB[3], -8.0, EAST_GATE_Z, "sp_stone_128.png", tile=4.0)
    # The upper terrace (z 16) stands above the hand-authored low end ridges (top z 11): fence its open edges
    # (except the west gate opening y -8..8) so nobody steps down into the trough between ridge and rim terrain.
    proxy(-92.0, 58.0, -30.0, 60.2, 11.0, 21.0)           # north edge of T1
    proxy(-92.0, -58.2, -30.0, -56.0, 11.0, 21.0)         # south edge of T1
    proxy(-92.0, -59.0, -90.0, -9.0, 11.0, 21.0)          # west edge of T1, south of the gate
    proxy(-92.0, 9.0, -90.0, 59.0, 11.0, 21.0)            # west edge of T1, north of the gate
    # border collision fence 58 u inside each edge (flags=16, not drawn)
    zlo, zhi = -20.0, 200.0
    a = PROXY_IN
    proxy(X0, Y1 - a - 4, X1, Y1 - a, zlo, zhi); proxy(X0, Y0 + a, X1, Y0 + a + 4, zlo, zhi)
    proxy(X0 + a, Y0, X0 + a + 4, Y1, zlo, zhi); proxy(X1 - a - 4, Y0, X1 - a, Y1, zlo, zhi)

def build_icesheet():
    mb = M.MB("krz_icesheet"); segs = 72
    P, N, U = mb._s("krzice")
    def rim(k):
        a = 2 * math.pi * k / segs
        rr = LAKE_R_ICE * (1.0 + 0.07 * math.sin(3 * a + 0.6) + 0.035 * math.sin(7 * a + 1.3))
        return V(math.cos(a) * rr, math.sin(a) * rr, 0.0)
    for k in range(segs):
        a, b = rim(k), rim(k + 1)
        for p in (V(0, 0, 0), a, b):                              # CCW seen from +Z
            P.append(p); N.append(V(0, 0, 1)); U.append((p[0] / 16.0, p[1] / 16.0))
    return mb

def build_icestream():
    mb = M.MB("krz_icestream")
    sp = M.smooth_poly(ICE_STREAM, step=3.0)
    vacc = 0.0
    prev = None
    for i in range(len(sp) - 1):
        c0, c1 = sp[i], sp[i + 1]
        d = c1 - c0; Ld = float(np.linalg.norm(d)) + 1e-9
        nrm = np.array([-d[1], d[0]]) / Ld
        w0 = 1.55 + 0.35 * math.sin(i * 0.55); w1 = 1.55 + 0.35 * math.sin((i + 1) * 0.55)
        l0 = c0 - nrm * w0 * (1.0 + 0.24 * math.sin(i * 0.83)); r0 = c0 + nrm * w0 * (1.0 + 0.24 * math.sin(i * 0.61 + 1.7))
        l1 = c1 - nrm * w1 * (1.0 + 0.24 * math.sin((i + 1) * 0.83)); r1 = c1 + nrm * w1 * (1.0 + 0.24 * math.sin((i + 1) * 0.61 + 1.7))
        def up(p): return V(p[0], p[1], ground(p[0], p[1]) + 0.10)
        L0, R0, L1, R1 = up(l0), up(r0), up(l1), up(r1)
        v0, v1 = vacc / 8.0, (vacc + Ld) / 8.0; vacc += Ld
        mb.quad("krzice", L0, L1, R1, R0, (0.0, v0), (1.0, v1))
        prev = (L1, R1)
    return mb

def frozen_mere():
    cx, cy = LAKE_C
    M.reg("krz_icesheet", build_icesheet())
    raw_mesh(M.mpath("krz_icesheet"), cx, cy, LAKE_Z + 0.08, 0.0, 1.0)
    # rock islet with a crystal beacon
    gplace("krz_snowcap_b", cx - 1.0, cy + 2.0, 35.0, 0.50, z=LAKE_Z - 1.0)
    gplace("krz_rockc_c", cx + 4.6, cy - 2.6, 110.0, 0.70, z=LAKE_Z - 0.6)
    gplace("krz_rockc_c", cx - 4.4, cy + 5.2, 250.0, 0.60, z=LAKE_Z - 0.5)
    gplace("krz_crys_a", cx - 1.0, cy + 2.5, 20.0, 2.1, z=LAKE_Z + 2.0)
    gplace("krz_crys_b", cx + 3.0, cy + 5.0, 210.0, 1.25, z=LAKE_Z + 0.2)
    proxy(cx - 7.5, cy - 4.5, cx + 6.5, cy + 8.5, LAKE_Z - 1.0, LAKE_Z + 4.2)
    light(cx - 1.0, cy + 2.5, LAKE_Z + 6.2, (120, 200, 255), 0.85, 28, effect=4, corona=True)
    # shore boulders, crystals on the ice, driftwood
    for (dx, dy, mesh, sc, yaw) in [(-64, 44, "krz_rockc_a", 0.30, 20), (58, -58, "krz_rockc_a", 0.34, 140),
                                    (-30, -72, "krz_rockc_c", 0.45, 250), (70, 40, "krz_rockc_c", 0.50, 70),
                                    (18, 62, "krz_crys_b", 1.5, 10), (-52, -22, "krz_crys_b", 1.3, 190),
                                    (54, 10, "krz_crys_a", 1.2, 300), (-18, -52, "krz_crys_a", 1.0, 100)]:
        gplace(mesh, cx + dx, cy + dy, yaw, sc, z=LAKE_Z + (0.0 if mesh != "krz_rockc_a" else -0.4))
    # enemies on the ice, reward at the islet foot
    for (dx, dy), kind in zip(ring(5, 36.0, 0.6), ["Floater", "Skaarj", "Floater", "Skaarj", "Floater"]):
        npc(kind, cx + dx, cy + dy, LAKE_Z + (4.5 if kind == "Floater" else 0.0))
    for (dx, dy), kind, rs in [(ring(3, 13.0, 0.4)[0], "Powerup", 90), (ring(3, 13.0, 0.4)[1], "EnergyCrystal", 60),
                               (ring(3, 13.0, 0.4)[2], "ManaVial", 30), ((-52.0, 30.0), "HealthVial", 30)]:
        pickup(kind, cx + dx, cy + dy, LAKE_Z, rs)
    # mist and ice motes
    for dx, dy in ((-48, 20), (-20, 56), (34, 44), (58, -16), (30, -58), (-34, -46), (6, 8)):
        L["env"].append("ParticleEmitter mist %.1f %.1f %.1f 5 6.0 0.7 28 0.7 2.6 206 226 246 168 194 222 -0.05 6 0 0 1 0" %
                        (cx + dx, cy + dy, LAKE_Z + 0.25))
    for dx, dy, hz in ((-16, 26, 3.0), (22, 6, 2.5), (-6, -22, 3.5), (24, -30, 4.0), (-34, 4, 2.8)):
        L["env"].append("ParticleEmitter fly %.1f %.1f %.1f 4 7 0.25 36 0.20 0.10 170 226 255 228 244 255 -0.01 8 0 0 1 0" %
                        (cx + dx, cy + dy, LAKE_Z + hz))
    L["zone"].append("zone sound %.1f %.1f %.1f %.1f %.1f %.1f 1 name=krz_amb_mere ambience=GameData/Audio/Ambience/Music_Atmo_2.wav volume=1.55" %
                     (cx - 110, cy - 110, LAKE_Z - 6, cx + 110, cy + 110, LAKE_Z + 50))
    AREA_INFO.append(("Frozen Mere", cx, cy, LAKE_Z, "ice sheet, crystal islet beacon; enemies on the ice"))

def frostspire_ruins():
    name, (cx, cy), r = SITES[0]; z = round(ground(cx, cy), 2)
    # broken arch + colonnade ring
    gplace("krz_arch", cx, cy, 0.0, 1.0, z=z)
    proxy(cx - 4.9, cy - 0.9, cx - 3.3, cy + 0.9, z - 0.5, z + 4.4)      # arch piers (span 7, w 1.2)
    proxy(cx + 3.3, cy - 0.9, cx + 4.9, cy + 0.9, z - 0.5, z + 4.4)
    for k in range(8):
        a = 2 * math.pi * k / 8 + math.radians(22.5)
        x, y = cx + math.cos(a) * 12.5, cy + math.sin(a) * 12.5
        kind = "krz_col_whole" if k in (1, 5) else ("krz_col_a" if k % 2 else "krz_col_b")
        gplace(kind, x, y, math.degrees(a) + 40.0, 1.0, z=z - 0.2)
        proxy(x - 1.5, y - 1.5, x + 1.5, y + 1.5, z - 0.5, z + 6.6)
    # rune monoliths at the corners of the ring
    for k, ang in enumerate((15.0, 105.0, 195.0, 285.0)):
        a = math.radians(ang); x, y = cx + math.cos(a) * 21.0, cy + math.sin(a) * 21.0
        gplace("krz_mono_rune", x, y, ang + 20.0, 1.15, z=z - 0.3)
        proxy(x - 1.4, y - 1.4, x + 1.4, y + 1.4, z - 0.5, z + 7.2)
    # rubble, crystals, snow boulders
    for dx, dy, kind, yaw, sc in ((5.5, -2.5, "krz_ruinblk", 30, 1.0), (-6.0, 5.0, "krz_ruinblk", 200, 0.9),
                                  (2.5, 8.5, "krz_crys_a", 20, 1.7), (-8.0, -4.0, "krz_crys_b", 140, 1.3),
                                  (10.0, 6.5, "krz_crys_b", 260, 1.1), (-13.0, 10.0, "krz_rockc_c", 40, 0.45),
                                  (12.0, -12.0, "krz_rockc_c", 150, 0.50)):
        gplace(kind, cx + dx, cy + dy, yaw, sc, z=z - (0.25 if kind.startswith("krz_rock") else 0.0))
    # enemies outside the ruin ring (radius 28), pickups near the altar
    for i, (a, kind) in enumerate(zip((40.0, 75.0, 125.0, 160.0, 220.0, 320.0),
                                      ["Skaarj", "Walker", "Skaarj", "Walker", "Brute", "Skaarj"])):
        ar = math.radians(a); npc(kind, cx + math.cos(ar) * 28.0, cy + math.sin(ar) * 28.0, z)
    for (dx, dy), kind, rs in [((0.0, -5.0), "Powerup", 90), ((4.0, 3.5), "EnergyCrystal", 60),
                               ((-4.0, 2.5), "ManaVial", 30), ((-9.0, -2.0), "Coin", 60)]:
        pickup(kind, cx + dx, cy + dy, z, rs)
    light(cx + 2.5, cy + 8.5, z + 4.0, (110, 205, 255), 0.75, 22, effect=4, corona=True)
    light(cx - 8.0, cy - 4.0, z + 3.2, (150, 190, 255), 0.55, 18, effect=4, corona=True)
    for dx, dy, hz in ((2, 8, 2.5), (-8, -4, 2.2), (10, 6, 2.8)):
        L["env"].append("ParticleEmitter fly %.1f %.1f %.1f 3 6 0.25 30 0.22 0.1 160 224 255 226 244 255 -0.01 8 0 0 1 0" %
                        (cx + dx, cy + dy, z + hz))
    L["zone"].append("zone sound %.1f %.1f %.1f %.1f %.1f %.1f 1 name=krz_amb_spire ambience=GameData/Audio/Ambience/Music_Atmo_3.wav volume=1.55" %
                     (cx - r - 14, cy - r - 14, z - 6, cx + r + 14, cy + r + 14, z + 40))
    AREA_INFO.append(("Frostspire Ruins", cx, cy, z, "broken arch, column ring, rune monoliths and ice crystals"))

def pine_hollow():
    name, (cx, cy), r = SITES[1]; z = round(ground(cx, cy), 2)
    # snowbound camp: reused Silent Pines prop GLBs + a ring of big snow pines
    raw_mesh(SPW_MODELS + "/sp_tent.glb", cx - 4.5, cy + 4.0, z, 155.0, 1.0)
    raw_mesh(SPW_MODELS + "/sp_campfire.glb", cx + 2.0, cy - 1.0, z, 0.0, 1.0)
    raw_mesh(SPW_MODELS + "/sp_log.glb", cx + 2.6, cy - 3.6, z, 100.0, 1.0)
    raw_mesh(SPW_MODELS + "/sp_logpile.glb", cx - 8.5, cy - 4.0, z, 25.0, 1.0)
    raw_mesh(SPW_MODELS + "/sp_sawhorse.glb", cx + 7.0, cy + 4.5, z, 70.0, 1.0)
    raw_mesh(SPW_MODELS + "/sp_chopblock.glb", cx + 4.2, cy + 6.0, z, 40.0, 1.0)
    raw_mesh(SPW_MODELS + "/sp_crate.glb", cx - 8.0, cy + 2.5, z, 15.0, 1.0)
    raw_mesh(SPW_MODELS + "/sp_crate.glb", cx - 8.8, cy + 3.8, z, 75.0, 0.95)
    raw_mesh(SPW_MODELS + "/sp_barrel.glb", cx - 7.0, cy + 1.2, z, 0.0, 1.0)
    raw_mesh(SPW_MODELS + "/sp_table.glb", cx + 9.0, cy - 3.0, z, 200.0, 1.0)
    raw_mesh(SPW_MODELS + "/sp_stool.glb", cx + 8.4, cy - 4.7, z, 10.0, 1.0)
    raw_mesh(SPW_MODELS + "/sp_lantern.glb", cx + 9.0, cy - 3.0, z + 0.92, 0.0, 1.0)
    raw_mesh(SPW_MODELS + "/sp_signpost.glb", cx - 2.0, cy - 13.0, z, 340.0, 1.0)
    raw_mesh(SPW_MODELS + "/sp_hollow.glb", cx - 17.0, cy + 7.0, z, 80.0, 1.0)
    # collision proxies for tent, logpile, crates, hollow log, and big framing pines
    proxy(cx - 6.8, cy + 1.6, cx - 2.2, cy + 6.6, z - 0.5, z + 3.0)
    proxy(cx - 10.3, cy - 5.8, cx - 6.7, cy - 2.2, z - 0.5, z + 1.6)
    proxy(cx - 9.0, cy + 2.0, cx - 7.0, cy + 4.6, z - 0.4, z + 1.0)
    for (dx, dy, sc, yaw) in ((-15.0, -10.0, 1.0, 20), (15.0, -13.0, 1.0, 260), (-16.0, 12.0, 0.95, 300),
                              (9.0, 17.0, 1.0, 70)):
        x, y = cx + dx, cy + dy
        gplace("krz_pine_t", x, y, yaw, sc, z=z - 0.25)
        trunk_proxy(x, y, z, 0.6, 5.5)
    # campfire fire + smoke + warm light
    L["env"].append("ParticleEmitter fire %.1f %.1f %.1f 26 0.8 1.6 10 0.32 0.05 255 180 80 255 70 10 -1.5 0.7 0 0 1 0 glow=1" % (cx + 2.0, cy - 1.0, z + 0.45))
    L["env"].append("ParticleEmitter smoke %.1f %.1f %.1f 4 6 1.0 12 0.4 1.8 150 150 160 110 110 125 -0.3 0.6 0 0 1 0" % (cx + 2.0, cy - 1.0, z + 1.7))
    L["env"].append("ParticleEmitter sparks %.1f %.1f %.1f 5 1.4 1.4 40 0.1 0.04 255 220 140 255 120 40 0.2 0.6 0 0 1 0 glow=1" % (cx + 2.0, cy - 1.0, z + 0.7))
    light(cx + 2.0, cy - 1.0, z + 1.6, (255, 176, 88), 0.95, 15, effect=2, corona=True)
    # enemies around the camp + rewards
    for a, kind in zip((25.0, 70.0, 140.0, 200.0, 255.0, 315.0), ["Walker", "Skaarj", "Walker", "Walker", "Skaarj", "Walker"]):
        ar = math.radians(a); npc(kind, cx + math.cos(ar) * 25.0, cy + math.sin(ar) * 25.0, z)
    for (dx, dy), kind, rs in [((-7.5, 4.0), "rifle_01", 60), ((-6.5, 2.0), "Ammo", 30), ((-5.5, 5.8), "HealthVial", 30),
                               ((1.0, 4.5), "Medkit", 45), ((8.5, -5.5), "Ammo", 30), ((-16.0, 6.0), "Coin", 60)]:
        pickup(kind, cx + dx, cy + dy, z, rs)
    L["zone"].append("zone sound %.1f %.1f %.1f %.1f %.1f %.1f 1 name=krz_amb_hollow ambience=GameData/Audio/Ambience/Music_Atmo_2.wav volume=1.5" %
                     (cx - r - 18, cy - r - 18, z - 6, cx + r + 18, cy + r + 18, z + 42))
    AREA_INFO.append(("Pine Hollow", cx, cy, z, "snowbound camp in a pine basin (reused Silent Pines props)"))

def westfold_watch():
    name, (cx, cy), r = SITES[2]; z = round(ground(cx, cy), 2)
    gplace("krz_watchtower", cx, cy, 0.0, 1.0, z=z)
    # same collision proxies + ladder zone as the Silent Pines watchtower
    proxy(cx - 4.5, cy - 4.5, cx + 4.5, cy + 4.5, z - 2.0, z + 1.2)
    for dx, dy in ((-3.0, -3.0), (3.0, -3.0), (3.0, 3.0), (-3.0, 3.0)):
        proxy(cx + dx - 0.45, cy + dy - 0.45, cx + dx + 0.45, cy + dy + 0.45, z + 1.2, z + 15.6)
    proxy(cx - 4.0, cy - 4.0, cx + 4.0, cy + 4.0, z + 15.6, z + 16.2)
    for (a0, b0, a1, b1) in ((-4.0, 3.7, 4.0, 4.0), (-4.0, -3.7, -3.7, 3.7), (3.7, -3.7, 4.0, 3.7),
                             (-4.0, -4.0, -1.0, -3.7), (1.0, -4.0, 4.0, -3.7)):
        proxy(cx + a0, cy + b0, cx + a1, cy + b1, z + 16.2, z + 17.4)
    L["zone"].append("zone ladder %.1f %.1f %.1f %.1f %.1f %.1f 1 name=krz_watch_ladder ladder_speed=6" %
                     (cx - 1.0, cy - 5.4, z + 1.0, cx + 1.0, cy - 4.0, z + 16.6))
    pickup("rifle_01", cx, cy, z + 16.2, 60); pickup("Ammo", cx + 2.0, cy + 2.0, z + 16.2)
    light(cx, cy, z + 20.4, (255, 190, 112), 0.65, 17, effect=2, corona=True)
    for a, kind in zip((35.0, 110.0, 200.0, 300.0), ["Walker", "Skaarj", "Walker", "Skaarj"]):
        ar = math.radians(a); npc(kind, cx + math.cos(ar) * 18.0, cy + math.sin(ar) * 18.0, z)
    pickup("Coin", cx - 4.0, cy + 3.6, z); pickup("HealthVial", cx - 4.2, cy - 3.4, z)
    L["zone"].append("zone sound %.1f %.1f %.1f %.1f %.1f %.1f 1 name=krz_amb_watch ambience=GameData/Audio/Ambience/Music_Atmo_1.wav volume=1.3" %
                     (cx - r - 12, cy - r - 12, z - 6, cx + r + 12, cy + r + 12, z + 40))
    AREA_INFO.append(("Westfold Watch", cx, cy, z, "timber watchtower at the western rim; ladder zone up to the deck"))

def frost_relay():
    name, (cx, cy), r = SITES[3]; z = round(ground(cx, cy), 2)
    gplace("krz_bunker_n", cx - 8.0, cy - 13.0, 0.0, 1.0, z=z)
    gplace("krz_bunker_s", cx - 8.0, cy + 13.0, 0.0, 1.0, z=z)
    # bunker bodies: local x -10..0, y -7..7, front toward +x
    for by in (cy - 13.0, cy + 13.0):
        proxy(cx - 18.0, by - 7.0, cx - 8.0, by + 7.0, z - 1.5, z + 7.6)
    gplace("krz_gateway", cx + 16.0, cy, 0.0, 1.0, z=z)
    proxy(cx + 14.4, cy - 9.4, cx + 17.6, cy - 6.0, z - 0.5, z + 10.2)   # gateway pylons (span 15)
    proxy(cx + 14.4, cy + 6.0, cx + 17.6, cy + 9.4, z - 0.5, z + 10.2)
    for (px, py, yaw) in ((cx + 28.0, cy + 24.0, 30.0), (cx + 27.0, cy - 18.0, 120.0), (cx - 24.0, cy, 80.0)):
        gplace("krz_pylon", px, py, yaw, 1.0, z=z)
        proxy(px - 1.4, py - 1.4, px + 1.4, py + 1.4, z - 0.5, z + 12.0)
    for dx, dy, kind, yaw, sc in ((-16.0, 26.0, "krz_rockc_a", 20, 0.30), (20.0, 28.0, "krz_rockc_c", 160, 0.45),
                                  (-22.0, -24.0, "krz_rockc_c", 250, 0.50), (26.0, -28.0, "krz_crys_b", 70, 1.3)):
        gplace(kind, cx + dx, cy + dy, yaw, sc, z=z - 0.25)
    # cyan tech lights + sparks
    light(cx + 16.0, cy, z + 8.2, (90, 205, 255), 0.85, 24, effect=4, corona=True)
    light(cx - 7.6, cy - 13.0, z + 5.2, (110, 220, 255), 0.65, 16, effect=4, corona=True)
    light(cx - 7.6, cy + 13.0, z + 5.2, (110, 220, 255), 0.65, 16, effect=4, corona=True)
    for dx, dy, dz in ((16.0, 0.0, 2.0), (-7.0, -13.0, 7.8), (-7.0, 13.0, 7.8)):
        L["env"].append("ParticleEmitter sparks %.1f %.1f %.1f 6 1.2 0.6 28 0.06 0.03 120 226 255 70 160 255 0.05 1.6 0 0 1 0" % (cx + dx, cy + dy, z + dz))
    # enemies on the open east side, pickups around the gate and bunkers
    for a, kind in zip((5.0, 35.0, 65.0, 95.0, 125.0, 290.0), ["Skaarj", "Walker", "Skaarj", "Walker", "Skaarj", "Brute"]):
        ar = math.radians(a); npc(kind, cx + math.cos(ar) * 25.0, cy + math.sin(ar) * 25.0, z)
    for (dx, dy), kind, rs in [((-2.0, 0.0), "Medkit", 45), ((6.0, 10.5), "Ammo", 30), ((12.0, -9.5), "rifle_01", 60),
                               ((-12.0, -1.0), "ManaVial", 30), ((2.0, -6.0), "Coin", 60)]:
        pickup(kind, cx + dx, cy + dy, z, rs)
    L["zone"].append("zone sound %.1f %.1f %.1f %.1f %.1f %.1f 1 name=krz_amb_relay ambience=GameData/Audio/Ambience/Music_Atmo_3.wav volume=1.6" %
                     (cx - r - 14, cy - r - 14, z - 6, cx + r + 14, cy + r + 14, z + 44))
    AREA_INFO.append(("Frost Relay", cx, cy, z, "abandoned hydrosis relay: 2 bunkers, checkpoint gateway, pylons"))

def enemy_areas():
    for name, c, r, enemies, picks, blurb in AREAS:
        z = round(ground(c[0], c[1]), 2)
        for (dx, dy), kind in zip(ring(len(enemies), r * 0.45, 0.4), enemies):
            npc(kind, c[0] + dx, c[1] + dy, z + (5.0 if kind == "Floater" else 0.0))
        for (dx, dy), kind in zip(ring(len(picks), r * 0.16, 1.1), picks):
            pickup(kind, c[0] + dx, c[1] + dy, z)
        AREA_INFO.append((name, c[0], c[1], z, blurb))

def trail_points(step=4.0):
    pts = []
    for _n, line in TRAILS:
        for (ax, ay), (bx, by) in zip(line[:-1], line[1:]):
            for t in np.linspace(0.0, 1.0, max(2, int(math.hypot(bx - ax, by - ay) / step))):
                pts.append((ax + (bx - ax) * t, ay + (by - ay) * t))
    return np.array(pts)

def make_keepouts():
    """Discs/boxes the scatter and cliff passes must leave free: flats, lake, trails, gates, monoliths."""
    boxes = [(DF_SINK[0] - 8, DF_SINK[1] - 8, DF_SINK[2] + 8, DF_SINK[3] + 8),
             (WEST_COR[0] - 6, WEST_COR[1] - 8, WEST_COR[2] + 4, WEST_COR[3] + 8),
             (EAST_COR[0] - 4, EAST_COR[1] - 8, EAST_COR[2] + 8, EAST_COR[3] + 8)]
    discs = []
    for name, c, r in FLATS:
        discs.append((c[0], c[1], r + 1.5 if name in dict((s[0], s[1]) for s in SITES) else r * 0.70))
    discs.append((LAKE_C[0], LAKE_C[1], LAKE_R + 36.0))
    discs += [(x, y, 9.0) for x, y in LANDMARK_MONOLITHS]
    trail = trail_points()
    def free(x, y, pad):
        if any(b[0] <= x <= b[2] and b[1] <= y <= b[3] for b in boxes): return False
        if any(math.hypot(x - cx, y - cy) < r for cx, cy, r in discs): return False
        return float(np.min(np.hypot(trail[:, 0] - x, trail[:, 1] - y))) > pad
    return free

def rock_formations(pts, rng, free):
    pts = list(pts); used = [False] * len(pts); n = 0
    for i in rng.permutation(len(pts)):
        if used[i]: continue
        x0, y0 = pts[i]
        grp = [j for j in range(len(pts)) if not used[j] and math.hypot(pts[j][0] - x0, pts[j][1] - y0) < 22.0]
        for j in grp: used[j] = True
        cx = float(np.mean([pts[j][0] for j in grp])); cy = float(np.mean([pts[j][1] for j in grp]))
        if not free(cx, cy, 6.0): continue
        gxv = ground(cx + 2, cy) - ground(cx - 2, cy); gyv = ground(cx, cy + 2) - ground(cx, cy - 2)
        along = math.degrees(math.atan2(gxv, -gyv)) if abs(gxv) + abs(gyv) > 0.05 else rng.uniform(0, 360)
        if len(grp) >= 3 or (len(grp) == 2 and rng.rand() < 0.6):
            k = "c" if len(grp) >= 6 else ("a" if len(grp) >= 3 else "b")
            sc = rng.uniform(0.85, 1.2)
            yaw = along + rng.uniform(-15, 15)
            zs = [ground(cx + math.cos(math.radians(-yaw)) * d * sc, cy + math.sin(math.radians(-yaw)) * d * sc)
                  for d in np.linspace(-10, 10, 5)]
            gplace("krz_rockf_" + k, cx, cy, yaw, sc, z=min(zs) - 0.4)
            # No brush proxies for scatter rocks: each one is a GPU buffer the synchronous world
            # unload has to free on a portal transition (the trees/boulders are walk-through cover).
        elif rng.rand() < 0.55:
            k = rng.choice(["krz_rock_a", "krz_rock_b"])
            gplace(k, cx, cy, rng.uniform(0, 360), rng.uniform(1.3, 2.3), z=ground(cx, cy) - 0.7)
        else:
            continue
        n += 1
    return n

def art_pass():
    rng = np.random.RandomState(2026)
    free = make_keepouts()
    for x, y in LANDMARK_MONOLITHS:                          # rune monoliths beside the trails
        gplace("krz_mono_rune", x, y, rng.uniform(0, 360), 1.15, z=ground(x, y) - 0.3)
        proxy(x - 1.4, y - 1.4, x + 1.4, y + 1.4, ground(x, y) - 0.5, ground(x, y) + 7.2)
    xs = np.arange(X0 + 12.0, X1 - 11.0, 8.0); ys = np.arange(Y0 + 12.0, Y1 - 11.0, 8.0)
    X, Y = np.meshgrid(xs, ys)
    u = (X - X0) / (X1 - X0); v = (Y - Y0) / (Y1 - Y0)
    forest = M.fbm_at(u, v, 7, 5, 3, 4242); rockn = M.fbm_at(u, v, 6, 4, 2, 5151)
    crysn = M.fbm_at(u, v, 8, 5, 2, 6161); plantn = M.fbm_at(u, v, 10, 8, 2, 7171)
    counts = {"pine": 0, "rock": 0, "crystal": 0, "plant": 0}
    rock_pts = []
    for x0, y0, fo, rk, cr, pl in zip(X.ravel(), Y.ravel(), forest.ravel(), rockn.ravel(), crysn.ravel(), plantn.ravel()):
        x = x0 + rng.uniform(-3.5, 3.5); y = y0 + rng.uniform(-3.5, 3.5)
        z = ground(x, y)
        if z < 2.0 or z > 102.0: continue
        # snow pines: clustered by the forest noise, thinner on the high slopes, none on flats/water/trails
        dens = 0.21 if fo > 0.56 else (0.095 if fo > 0.48 else (0.026 if fo > 0.40 else 0.006))
        if z > 58.0: dens *= 0.35
        if rng.rand() < dens and free(x, y, 4.0) and counts["pine"] < 2200:
            kind = rng.choice(PINE_NAMES, p=[0.30, 0.34, 0.26, 0.10])
            sc = rng.uniform(0.85, 1.30)
            gplace(kind, x, y, rng.uniform(0, 360), sc, z=z - 0.25)
            # No per-tree brush proxies: 2100 collision cylinders tripled the brush count and made the
            # synchronous portal world load/unload freeze (Not Responding). Scatter trees are walk-through.
            counts["pine"] += 1
        elif rk > 0.68 and z < 98.0 and free(x, y, 5.0):
            rock_pts.append((x, y))
        elif cr > 0.76 and z > 4.0 and z < 96.0 and rng.rand() < 0.40 and free(x, y, 3.0) and counts["crystal"] < 130:
            gplace(rng.choice(GLOW_NAMES), x, y, rng.uniform(0, 360), rng.uniform(0.9, 1.7), z=z)
            counts["crystal"] += 1
        elif pl > 0.50 and z > 3.0 and z < 96.0 and rng.rand() < 0.11 and free(x, y, 2.6) and counts["plant"] < 750:
            gplace(rng.choice(PLANT_NAMES), x, y, rng.uniform(0, 360), rng.uniform(0.9, 1.5), z=z)
            counts["plant"] += 1
    counts["rock"] = rock_formations(rock_pts, rng, free)
    print("art pass:", counts)

def dress_pass():
    rng = np.random.RandomState(4242)
    lights = CLIFF_LIGHT
    n = [0]
    free = make_keepouts()
    def cliff(x, y, phi, hs=None, min_drop=4.0, base=None, stack=False, light_=False):
        if n[0] >= 300: return False
        nx_, ny_ = math.cos(phi), math.sin(phi)
        z_hi = ground(x - nx_ * 5, y - ny_ * 5); z_lo = ground(x + nx_ * 7, y + ny_ * 7)
        if base is None:
            if z_hi - z_lo < min_drop: return False
            base = z_lo
            hs = max(0.55, min(1.8, (z_hi - z_lo + 3.0) / 11.5))
        gplace(rng.choice(lights if light_ else CLIFF_FULL), x, y, KIT.face_yaw(phi), 1.0, z=base - 2.5)
        M.WORLD_LINES["mesh"][-1] = M.WORLD_LINES["mesh"][-1].replace("scale=1.00", "scale=%.2f" % hs)
        n[0] += 1
        if stack:
            top = base + 13.0 * hs * 0.82; px, py = x, y
            for _k in range(5):
                zmax = max(ground(px - nx_ * d, py - ny_ * d) for d in (6, 12, 20))
                if zmax - top < 5.0: break
                for _s in range(30):
                    if ground(px, py) >= top - 1.0: break
                    px, py = px - nx_ * 1.0, py - ny_ * 1.0
                hs2 = max(0.7, min(1.8, (zmax - top + 3.0) / 11.5))
                gplace(rng.choice(lights), px + nx_ * 1.5, py + ny_ * 1.5, KIT.face_yaw(phi + rng.uniform(-0.15, 0.15)), 1.0, z=top - 3.0)
                M.WORLD_LINES["mesh"][-1] = M.WORLD_LINES["mesh"][-1].replace("scale=1.00", "scale=%.2f" % hs2)
                n[0] += 1; top = top - 3.0 + 13.0 * hs2 * 0.82
        return True
    # ridge flanks: cliff walls on the downhill sides
    for pts, _a, hw in RIDGES:
        for (ax, ay), (bx, by) in zip(pts[:-1], pts[1:]):
            L_ = math.hypot(bx - ax, by - ay); ux, uy = (bx - ax) / L_, (by - ay) / L_
            for t in np.arange(10.0, L_, 24.0):
                cx, cy = ax + ux * t, ay + uy * t
                if not (X0 + PROXY_IN < cx < X1 - PROXY_IN and Y0 + PROXY_IN < cy < Y1 - PROXY_IN): continue
                for side in (1, -1):
                    nx_, ny_ = -uy * side, ux * side
                    px, py = cx + nx_ * 16.0, cy + ny_ * 16.0
                    if rng.rand() < 0.2 or not free(px, py, 3.0): continue
                    cliff(px, py, math.atan2(ny_, nx_) + rng.uniform(-0.25, 0.25), min_drop=5.0)
    # No explicit cliff walls around the Dusk Falls basin: the hand-authored masonry end ridges already meet the
    # heightmap rim (11 = ridge top) and snow terrain rises behind them; rock faces here used to poke through
    # the walls and terraces into the basin. Steep-slope cliffs below still dress the outer hills and border.
    # massif and border peaks: snowcaps
    peaks = 0
    for (mx, my, cnt) in ((-760.0, 340.0, 7), (430.0, 345.0, 6), (-760.0, -340.0, 5)):
        gplace("krz_snowcap_a", mx, my, rng.uniform(0, 360), 1.25, z=ground(mx, my) - 5.0); peaks += 1
        for k in range(cnt):
            a = rng.uniform(0, 2 * math.pi); r = rng.uniform(18.0, 46.0)
            x, y = mx + math.cos(a) * r, my + math.sin(a) * r
            z = ground(x, y)
            if z < 70.0: continue
            gplace(rng.choice(["krz_snowcap_a", "krz_snowcap_b"]), x, y, rng.uniform(0, 360), rng.uniform(0.7, 1.15), z=z - 3.5)
            peaks += 1
    for x in np.arange(X0 + 28.0, X1 - 27.0, 72.0):
        for y in (Y0 + 24.0, Y1 - 24.0):
            if ground(x, y) > 94.0 and rng.rand() < 0.75:
                gplace(rng.choice(["krz_snowcap_a", "krz_snowcap_b"]), x + rng.uniform(-14, 14), y + rng.uniform(-8, 8),
                       rng.uniform(0, 360), rng.uniform(0.75, 1.15), z=ground(x, y) - 4.0); peaks += 1
    for y in np.arange(Y0 + 64.0, Y1 - 63.0, 72.0):
        for x in (X0 + 24.0, X1 - 24.0):
            if ground(x, y) > 94.0 and rng.rand() < 0.75:
                gplace(rng.choice(["krz_snowcap_a", "krz_snowcap_b"]), x + rng.uniform(-8, 8), y + rng.uniform(-14, 14),
                       rng.uniform(0, 360), rng.uniform(0.75, 1.15), z=ground(x, y) - 4.0); peaks += 1
    # steep slopes (>= ~38 degrees): rock faces turned downhill, stacked on tall walls; bounded count
    steep = 0
    G = HQ; gyy, gxx = np.gradient(G, CELL); slope = np.hypot(gxx, gyy)
    cand = []
    for j in range(2, NY - 2, 3):
        for i in range(2, NX - 2, 3):
            if slope[j, i] < 0.78: continue
            x, y = X0 + i * CELL, Y0 + j * CELL
            if not (X0 + 16 < x < X1 - 16 and Y0 + 16 < y < Y1 - 16): continue
            if free(x, y, 6.0): cand.append((slope[j, i], x, y, math.atan2(-gyy[j, i], -gxx[j, i])))
    rng2 = np.random.RandomState(99); rng2.shuffle(cand)
    taken = []
    for sl, x, y, phi in cand:
        if any(abs(x - tx) < 16 and abs(y - ty) < 16 for tx, ty in taken): continue
        far = not (X0 + PROXY_IN + 20 < x < X1 - PROXY_IN - 20 and Y0 + PROXY_IN + 20 < y < Y1 - PROXY_IN - 20)
        if cliff(x + rng2.uniform(-2, 2), y + rng2.uniform(-2, 2), phi + rng2.uniform(-0.2, 0.2), min_drop=4.0,
                 stack=True, light_=far):
            taken.append((x, y)); steep += 1
        if steep >= 200 or n[0] >= 300: break
    print("dress pass: %d cliff faces, %d snowcaps, %d steep-slope faces" % (n[0], peaks, steep))

def trails():
    M.ground = ground
    mb = M.MB("krz_trails")
    for k, (name, pts) in enumerate(TRAILS):
        part, _sp = M.build_path_strip(name, pts, width=1.35, seed=300 + k)
        mb.merge(part)
    M.reg("krz_trails", mb)
    raw_mesh(M.mpath("krz_trails"), 0.0, 0.0, 0.0, 0.0, 1.0)

def ice_stream():
    M.reg("krz_icestream", build_icestream())
    raw_mesh(M.mpath("krz_icestream"), 0.0, 0.0, 0.0, 0.0, 1.0)

def snow_dressing():
    """A few reused World_endless_snow rock GLBs round the gates and basin rim (their embedded textures)."""
    rng = np.random.RandomState(808)
    spots = [(-166.0, 15.0, "rocks/SM_RP_Rock_4m_2.glb", 0.85), (-204.0, -15.0, "rocks/SM_RP_Rock_2m_1.glb", 0.95),
             (158.0, 12.0, "rocks/SM_RP_Rock_4m_0.glb", 0.85), (184.0, 54.0, "rocks/SM_RP_Rock_2m_3.glb", 1.0),
             (-98.0, 76.0, "rocks/SM_RP_Rock_4m_5.glb", 0.85), (102.0, 72.0, "rocks/SM_RP_Rock_2m_4.glb", 1.0),
             (-104.0, -70.0, "rocks/SM_RP_Rock_4m_1.glb", 0.8), (108.0, -66.0, "rocks/SM_RP_Rock_2m_0.glb", 1.0)]
    n = 0
    for (x, y, kind, sc) in spots:
        z = ground(x, y)
        raw_mesh(SNOW_MODELS + "/" + kind, x, y, z, rng.uniform(0, 360), sc)
        n += 1
    print("snow dressing: %d reused World_endless_snow props" % n)

def _rr_samples(cx, cy, hx, hy, off, r, step):
    """Closed CCW rounded-rectangle loop around a pool: points + outward normals, resampled by arc length."""
    HX, HY = hx + off, hy + off
    R = max(0.3, min(r, HX - 0.2, HY - 0.2))
    dense = []
    def add_line(p0, p1, n):
        L_ = math.hypot(p1[0] - p0[0], p1[1] - p0[1]); k = max(1, int(L_ / 0.35))
        for t in np.linspace(0.0, 1.0, k, endpoint=False):
            dense.append((np.array([cx + p0[0] * (1 - t) + p1[0] * t, cy + p0[1] * (1 - t) + p1[1] * t]),
                          np.array(n, dtype=float)))
    def add_arc(c, a0, a1):
        k = max(2, int(math.radians(abs(a1 - a0)) * R / 0.35))
        for t in np.linspace(a0, a1, k, endpoint=False):
            a = math.radians(t)
            dense.append((np.array([cx + c[0] + math.cos(a) * R, cy + c[1] + math.sin(a) * R]),
                          np.array([math.cos(a), math.sin(a)])))
    # CCW: bottom straight, bottom-right arc, right straight, top-right arc, top, top-left, left, bottom-left
    add_line((-(HX - R), -HY), (HX - R, -HY), (0, -1))
    add_arc((HX - R, -(HY - R)), -90, 0)
    add_line((HX, -(HY - R)), (HX, HY - R), (1, 0))
    add_arc((HX - R, HY - R), 0, 90)
    add_line((HX - R, HY), (-(HX - R), HY), (0, 1))
    add_arc((-(HX - R), HY - R), 90, 180)
    add_line((-HX, HY - R), (-HX, -(HY - R)), (-1, 0))
    add_arc((-(HX - R), -(HY - R)), 180, 270)
    P = np.array([d[0] for d in dense]); N = np.array([d[1] for d in dense])
    seg = np.linalg.norm(np.roll(P, -1, axis=0) - P, axis=1)
    cum = np.concatenate([[0.0], np.cumsum(seg)]); total = cum[-1]
    n = max(12, int(round(total / step)))
    out = []
    for k in range(n):
        s = total * k / n
        idx = int(np.searchsorted(cum, s, side="right") - 1) % len(P)
        t = (s - cum[idx]) / max(seg[idx], 1e-9)
        j = (idx + 1) % len(P)
        p = P[idx] * (1 - t) + P[j] * t
        nv = N[idx] * (1 - t) + N[j] * t
        ln = float(np.linalg.norm(nv)); nv = nv / ln if ln > 1e-9 else np.array([0.0, 1.0])
        out.append((p, nv))
    return out

def _run_without_gap(samples, gap):
    """Cut a contiguous gap (cascade mouth) out of a closed loop; returns (run, is_closed_loop)."""
    if gap is None: return samples, True
    flags = [gap(p) for p, _n in samples]
    if not any(flags): return samples, True
    if all(flags): return [], False
    start = 0
    for i in range(len(samples)):
        if flags[i] and not flags[(i + 1) % len(samples)]:
            start = (i + 1) % len(samples); break
    run = []; i = start
    while not flags[i % len(samples)] and len(run) < len(samples):
        run.append(samples[i % len(samples)]); i += 1
    return run, False

def _ribbon(mb, samples, z_water, z_floor, seed, snow_mult=None, loop=False, cap=True):
    """Pool rim cross-section swept along a sample path: stone inner toe + coping, then a snow bank
    that slopes down and buries itself just below z_floor so it blends into the snow terrain."""
    if len(samples) < 2: return
    rng = np.random.RandomState(seed)
    # (outward offset from the path, height, material kind, v coordinate)
    prof = [
        (-1.35, z_water - 0.55, "stone", 0.00),   # inner submerged toe (hides the water box edge)
        (-0.95, z_water + 0.17, "stone", 0.55),   # inner lip just above the water surface
        (-0.32, z_water + 0.27, "stone", 1.05),   # coping inner top
        (+0.42, z_water + 0.22, "stone", 1.50),   # coping outer top
        (+0.86, z_water + 0.06, "stone", 1.85),   # outer stone edge
        (+1.02, z_water + 0.11, "snow",  2.15),   # snow lip lapping over the stone edge
        (+1.85, z_floor + 0.03, "snow",  2.75),   # snow bank
        (+2.75, z_floor - 0.25, "snow",  3.35),   # buried toe (no seam against the snow floor)
    ]
    m = len(samples)
    seglens = [float(np.linalg.norm(samples[(i + 1) % m][0] - samples[i][0])) for i in range(m)]
    arc = [0.0]
    for i in range(m - 1): arc.append(arc[-1] + seglens[i])
    # keep quad winding outward/up regardless of whether the path's normal is to the right or left
    p0, n0 = samples[0]; p1, _n1 = samples[1]
    t = p1 - p0; tl = float(np.linalg.norm(t)); flip = False
    if tl > 1e-6:
        t = t / tl; flip = float(np.dot(n0, np.array([t[1], -t[0]]))) < 0.0
    grid = []
    for i, (p, n) in enumerate(samples):
        sn = 1.0 + 0.07 * math.sin(i * 0.71 + seed * 0.37) + rng.uniform(-0.04, 0.04)
        zn = rng.uniform(-0.035, 0.035)
        sw = 1.0 + 0.28 * math.sin(i * 0.53 + 1.7 + seed * 0.21) + rng.uniform(-0.10, 0.10)
        if snow_mult is not None: sw *= snow_mult(p)
        row = []
        for j, (s_off, z, kind, vp) in enumerate(prof):
            if j <= 4: s = s_off * sn; zz = z + (zn if j in (2, 3) else 0.0)
            elif j == 5: s = s_off * sn; zz = z + zn
            else: s = s_off * sw; zz = z + (zn * 0.6 if j == 6 else 0.0)
            P = p + n * s
            row.append((V(P[0], P[1], zz), "krzpoolstone" if kind == "stone" else "krzsnow", vp))
        grid.append(row)
    def quad(a, b, c, d, ua, ub, uc, ud, mat):
        if flip:
            mb.tri(mat, a, d, c, ua, ud, uc); mb.tri(mat, a, c, b, ua, uc, ub)
        else:
            mb.tri(mat, a, b, c, ua, ub, uc); mb.tri(mat, a, c, d, ua, uc, ud)
    nseg = m if loop else m - 1
    for i in range(nseg):
        i2 = (i + 1) % m
        u0 = arc[i] / 2.4; u1 = (arc[i] + seglens[i]) / 2.4
        for j in range(len(prof) - 1):
            mat = "krzpoolstone" if prof[j + 1][2] == "stone" else "krzsnow"
            vj, vj1 = prof[j][3], prof[j + 1][3]
            a, b, c, d = grid[i][j][0], grid[i][j + 1][0], grid[i2][j + 1][0], grid[i2][j][0]
            quad(a, b, c, d, (u0, vj), (u0, vj1), (u1, vj1), (u1, vj), mat)
    if cap and not loop:
        for i in (0, m - 1):                              # close the cut ends at a cascade mouth
            row = grid[i]
            for j in range(len(prof) - 1):
                mat = "krzpoolstone" if prof[j + 1][2] == "stone" else "krzsnow"
                a, b, cp = row[j][0], row[j + 1][0], row[0][0]
                ua, ub = (0.0, row[j][2] * 0.3), (0.0, row[j + 1][2] * 0.3)
                mb.tri(mat, cp, a, b, (0.4, 0.4), ua, ub)
                mb.tri(mat, cp, b, a, (0.4, 0.4), ub, ua)

def pool_rims():
    """Proper stone-ring + snow-bank models for the three hand-authored Dusk Falls pool areas.
    Each model frames the rectangular water volume with an irregular rounded stone coping (inner toe
    submerged, lip above the water) and an outer snow bank that slopes into the snow terrace, closing
    the cascade mouths with wing banks (plus a spillway channel from the upper pool to cascade 1)."""
    rng = np.random.RandomState(777)
    specs = [
        ("krz_pool_upper", (-54.0, -9.0, -34.0, 9.0), 16.35, 16.0, "E", 2.6,
         lambda p: 0.55 if p[0] < -44.0 else 1.0),                     # west bank stops before the T1 shelf edge x -58
        ("krz_pool_mid",   (-29.0, -9.0, -3.0, 9.0),   8.35, 8.0, "W", 2.6, None),
        ("krz_pool_basin", (31.0, -11.0, 57.0, 11.0),  0.35, 0.0, "W", 2.8, None),
    ]
    for name, (x0, y0, x1, y1), zw, zf, gap_side, rc, smult in specs:
        cx = (x0 + x1) / 2.0; cy = (y0 + y1) / 2.0; hx = (x1 - x0) / 2.0; hy = (y1 - y0) / 2.0
        mb = M.MB(name)
        samples = _rr_samples(cx, cy, hx, hy, 1.0, rc, 1.75)
        def gap(p, cx=cx, cy=cy, side=gap_side):
            if side == "E": return p[0] > cx and abs(p[1] - cy) < 8.05
            return p[0] < cx and abs(p[1] - cy) < 8.05
        run, is_loop = _run_without_gap(samples, gap)
        _ribbon(mb, run, zw, zf, 900 + sum(ord(c) for c in name) % 97, snow_mult=smult, loop=is_loop, cap=not is_loop)
        if name == "krz_pool_upper":
            # spillway wing banks and water channel from the upper pool east edge (x -34) to cascade 1 (x -29.9)
            for sgn in (-1, 1):
                wall = []
                for x in np.arange(-34.15, -29.66, 1.0):
                    wall.append((np.array([x, cy + sgn * 8.6]), np.array([0.0, float(sgn)])))
                _ribbon(mb, wall, zw, zf, 951 + (1 if sgn > 0 else 0), snow_mult=lambda p: 0.72, loop=False, cap=True)
            # top = 16.35, flush with the upper pool water surface
            L["brush"].append("add box -31.93 0 16.275 4.15 0.15 16 0 "
                              "texPath=GameData/Worlds/KryoArchipel_Severny/oztex/krz_water_256.png "
                              "texScaleU=0.15 texScaleV=0.5 flags=264320 surfAlpha=0.8 panU=0.04 panV=0.02")
        M.reg(name, mb)
        raw_mesh(M.mpath(name), 0.0, 0.0, 0.0, 0.0, 1.0)
    # snow-capped accent boulders sitting on the outer banks (batched with the rock scatter)
    bank_rocks = [(-56.0, 12.8, 0.42, 15.8), (-42.0, 13.2, 0.40, 15.8), (-35.2, 12.8, 0.44, 15.8),
                  (-54.0, -12.8, 0.40, 15.8), (-38.0, -13.2, 0.42, 15.8),
                  (-26.0, 13.2, 0.40, 7.8), (-15.0, 13.4, 0.38, 7.8), (-4.0, 13.0, 0.42, 7.8),
                  (-25.5, -13.2, 0.40, 7.8), (-12.5, -13.5, 0.44, 7.8), (-2.5, -13.0, 0.38, 7.8),
                  (33.0, 15.2, 0.42, -0.15), (43.5, 15.5, 0.38, -0.15), (55.0, 15.0, 0.44, -0.15),
                  (33.0, -15.2, 0.40, -0.15), (45.0, -15.4, 0.40, -0.15), (56.0, -15.0, 0.36, -0.15),
                  (61.0, 5.2, 0.34, -0.15), (61.2, -4.8, 0.34, -0.15)]
    for x, y, sc, z in bank_rocks:
        gplace("krz_rockc_c", x, y, rng.uniform(0, 360), sc, z=z)
    print("pool rims: 3 generated stone+snowbank models, upper spillway walls/channel, %d bank boulders" % len(bank_rocks))

# ================================================================================================================
# DUSK FALLS ARCHITECTURE - generated stair + outer-wall meshes with world-aligned masonry UVs
# ================================================================================================================
ARCH_UV = 4.0          # world units per masonry texture repeat (8 courses -> 0.5 u per course)

def _quad_uv(mb, mat, pts, uvs):
    mb.tri(mat, pts[0], pts[1], pts[2], uvs[0], uvs[1], uvs[2])
    mb.tri(mat, pts[0], pts[2], pts[3], uvs[0], uvs[2], uvs[3])

def aligned_box(mb, mat, x0, y0, z0, x1, y1, z1, uv=ARCH_UV):
    """Axis-aligned box whose faces project UVs straight from world coordinates."""
    faces = (
        ([(x1, y0, z0), (x1, y1, z0), (x1, y1, z1), (x1, y0, z1)], 1, 2),
        ([(x0, y1, z0), (x0, y0, z0), (x0, y0, z1), (x0, y1, z1)], 1, 2),
        ([(x1, y1, z0), (x0, y1, z0), (x0, y1, z1), (x1, y1, z1)], 0, 2),
        ([(x0, y0, z0), (x1, y0, z0), (x1, y0, z1), (x0, y0, z1)], 0, 2),
        ([(x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)], 0, 1),
        ([(x0, y1, z0), (x1, y1, z0), (x1, y0, z0), (x0, y0, z0)], 0, 1),
    )
    for pts, iu, iv in faces:
        _quad_uv(mb, mat, [V(*p) for p in pts], [(p[iu] / uv, p[iv] / uv) for p in pts])

def _sloped_wall(mb, mat, x0, x1, y0, y1, zt0, zt1, z_bot, uv=ARCH_UV):
    """Prism with flat bottom and a top sloping from zt0 at x0 to zt1 at x1."""
    slope = (zt1 - zt0) / (x1 - x0)
    def zt(x): return zt0 + slope * (x - x0)
    z0, z1 = zt(x0), zt(x1)
    pts = [V(x0, y0, z_bot), V(x1, y0, z_bot), V(x1, y0, z1), V(x0, y0, z0)]
    _quad_uv(mb, mat, pts, [(p[0] / uv, p[2] / uv) for p in pts])
    pts = [V(x1, y1, z_bot), V(x0, y1, z_bot), V(x0, y1, z0), V(x1, y1, z1)]
    _quad_uv(mb, mat, pts, [(p[0] / uv, p[2] / uv) for p in pts])
    top = [V(x0, y0, z0), V(x1, y0, z1), V(x1, y1, z1), V(x0, y1, z0)]
    _quad_uv(mb, mat, top, [(p[0] / uv, p[1] / uv) for p in top])
    end0 = [V(x0, y1, z_bot), V(x0, y0, z_bot), V(x0, y0, z0), V(x0, y1, z0)]
    _quad_uv(mb, mat, end0, [(p[1] / uv, p[2] / uv) for p in end0])
    end1 = [V(x1, y0, z_bot), V(x1, y1, z_bot), V(x1, y1, z1), V(x1, y0, z1)]
    _quad_uv(mb, mat, end1, [(p[1] / uv, p[2] / uv) for p in end1])

def _slope_cap(mb, mat, x0, x1, y0, y1, zt0, zt1, thick, uv=ARCH_UV):
    """Sloping slab of constant thickness whose top runs from zt0 at x0 to zt1 at x1."""
    pts = [V(x0, y0, zt0 - thick), V(x1, y0, zt1 - thick), V(x1, y0, zt1), V(x0, y0, zt0)]
    _quad_uv(mb, mat, pts, [(p[0] / uv, p[2] / uv) for p in pts])
    pts = [V(x1, y1, zt1 - thick), V(x0, y1, zt0 - thick), V(x0, y1, zt0), V(x1, y1, zt1)]
    _quad_uv(mb, mat, pts, [(p[0] / uv, p[2] / uv) for p in pts])
    top = [V(x0, y0, zt0), V(x1, y0, zt1), V(x1, y1, zt1), V(x0, y1, zt0)]
    _quad_uv(mb, mat, top, [(p[0] / uv, p[1] / uv) for p in top])
    end0 = [V(x0, y1, zt0 - thick), V(x0, y0, zt0 - thick), V(x0, y0, zt0), V(x0, y1, zt0)]
    _quad_uv(mb, mat, end0, [(p[1] / uv, p[2] / uv) for p in end0])
    end1 = [V(x1, y0, zt1 - thick), V(x1, y1, zt1 - thick), V(x1, y1, zt1), V(x1, y0, zt1)]
    _quad_uv(mb, mat, end1, [(p[1] / uv, p[2] / uv) for p in end1])

def _stair_riser(mb, x, z0, z1, y0, y1, face_plus_x, uv=ARCH_UV):
    if z1 - z0 < 1e-4: return
    if face_plus_x:
        pts = [V(x, y0, z0), V(x, y1, z0), V(x, y1, z1), V(x, y0, z1)]
    else:
        pts = [V(x, y1, z0), V(x, y0, z0), V(x, y0, z1), V(x, y1, z1)]
    _quad_uv(mb, "krzmasonry", pts, [(p[1] / uv, p[2] / uv) for p in pts])

def build_staircase(name, steps, y0, y1, z_high, z_low, cheek_w=0.42, cap_h=0.22, curb=0.55, uv=ARCH_UV):
    """Proper stone staircase: sandstone tread slabs, masonry risers aligned in world z so the
    courses run level and continuous across the whole flight, and sloped masonry cheek walls
    (with sandstone coping) closing both sides. steps = [(xa, xb, z_top), ...] high -> low."""
    mb = M.MB(name)
    yc0, yc1 = y0 + cheek_w, y1 - cheek_w
    c_first = 0.5 * (steps[0][0] + steps[0][1]); c_last = 0.5 * (steps[-1][0] + steps[-1][1])
    down_x = 1.0 if c_last > c_first else -1.0
    n = len(steps)
    for i, (xa, xb, zt) in enumerate(steps):
        t = [V(xa, yc0, zt), V(xb, yc0, zt), V(xb, yc1, zt), V(xa, yc1, zt)]
        _quad_uv(mb, "krzpoolstone", t, [(p[0] / uv, p[1] / uv) for p in t])
        x_edge = xb if down_x > 0 else xa
        z_below = steps[i + 1][2] if i + 1 < n else z_low
        _stair_riser(mb, x_edge, z_below, zt, yc0, yc1, down_x > 0, uv)
    x_hi = steps[0][0] if down_x > 0 else steps[0][1]
    _stair_riser(mb, x_hi, steps[0][2], z_high, yc0, yc1, down_x > 0, uv)
    x_low_edge = steps[-1][1] if down_x > 0 else steps[-1][0]
    x_hi_lo = x_hi - down_x * 0.35
    x_lo_lo = x_low_edge + down_x * 0.35
    zt_hi, zt_lo = z_high + curb, z_low + curb
    if down_x > 0:
        cx0, cx1, cz0, cz1 = x_hi_lo, x_lo_lo, zt_hi, zt_lo
    else:
        cx0, cx1, cz0, cz1 = x_lo_lo, x_hi_lo, zt_lo, zt_hi
    z_bot = z_low - 0.40
    for (cy0, cy1) in ((y0, y0 + cheek_w), (y1 - cheek_w, y1)):
        _sloped_wall(mb, "krzmasonry", cx0, cx1, cy0, cy1, cz0 - cap_h, cz1 - cap_h, z_bot, uv)
        _slope_cap(mb, "krzpoolstone", cx0 - 0.03, cx1 + 0.03, cy0 - 0.04, cy1 + 0.04,
                   cz0, cz1, cap_h, uv)
    return mb

def build_wall_segment(name, x0, y0, x1, y1, z0, z1, along, pilaster_step=9.0):
    """Masonry perimeter wall: world-aligned courses, a protruding sandstone coping slab and
    regular pilasters (masonry shafts with their own cap) that break up the long face."""
    mb = M.MB(name)
    cap_h = 0.50; over = 0.16
    body_top = z1 - cap_h
    aligned_box(mb, "krzmasonry", x0, y0, z0, x1, y1, body_top)
    if along == 'x':
        aligned_box(mb, "krzpoolstone", x0 - 0.10, y0 - over, body_top, x1 + 0.10, y1 + over, z1)
        a0, a1 = x0, x1
        length = a1 - a0
    else:
        aligned_box(mb, "krzpoolstone", x0 - over, y0 - 0.10, body_top, x1 + over, y1 + 0.10, z1)
        a0, a1 = y0, y1
        length = a1 - a0
    count = max(2, int(round(length / pilaster_step)) + 1)
    for k in range(count):
        c = a0 + 0.9 + (length - 1.8) * k / (count - 1)
        if along == 'x':
            aligned_box(mb, "krzmasonry", c - 0.65, y0 - 0.30, z0, c + 0.65, y1 + 0.30, body_top)
            aligned_box(mb, "krzpoolstone", c - 0.72, y0 - 0.36, body_top, c + 0.72, y1 + 0.36, z1 + 0.06)
        else:
            aligned_box(mb, "krzmasonry", x0 - 0.30, c - 0.65, z0, x1 + 0.30, c + 0.65, body_top)
            aligned_box(mb, "krzpoolstone", x0 - 0.36, c - 0.72, body_top, x1 + 0.36, c + 0.72, z1 + 0.06)
    return mb

def duskfalls_architecture():
    """Generated meshes for the Dusk Falls stairs and outer perimeter walls (replacing the old
    glyph-textured boxes, which stay as invisible collision proxies via edit_hand_lines)."""
    def stair_steps(x0, n, run, z_high):
        return [(x0 + run * i, x0 + run * (i + 1), z_high - 0.9 * (i + 1)) for i in range(n)]
    M.reg("krz_stairs_a", build_staircase("krz_stairs_a", stair_steps(-30.0, 8, 3.0, 16.0),
                                          46.0, 58.0, 16.0, 8.0))
    M.reg("krz_stairs_b", build_staircase("krz_stairs_b", stair_steps(30.0, 8, 3.0, 8.0),
                                          46.0, 58.0, 8.0, 0.0))
    M.reg("krz_stairs_lookout", build_staircase("krz_stairs_lookout",
                                               [(79.0, 80.0, 1.34), (78.0, 79.0, 0.67)],
                                               -2.0, 2.0, 2.0, 0.0, cheek_w=0.28))
    for name, mb in (
        ("krz_wall_n",  build_wall_segment("krz_wall_n",  -95.0, 58.0, 95.0, 60.0, -1.0, 11.0, 'x')),
        ("krz_wall_s",  build_wall_segment("krz_wall_s",  -95.0, -58.0, 95.0, -56.0, -1.0, 11.0, 'x')),
        ("krz_wall_w",  build_wall_segment("krz_wall_w",  -92.0, -59.0, -90.0, 59.0, -1.0, 11.0, 'y')),
        ("krz_wall_e1", build_wall_segment("krz_wall_e1", 90.0, -59.0, 92.0, 20.0, -1.0, 11.0, 'y')),
        ("krz_wall_e2", build_wall_segment("krz_wall_e2", 90.0, 36.0, 92.0, 59.0, -1.0, 11.0, 'y')),
    ):
        M.reg(name, mb)
    for name in ("krz_stairs_a", "krz_stairs_b", "krz_stairs_lookout",
                 "krz_wall_n", "krz_wall_s", "krz_wall_w", "krz_wall_e1", "krz_wall_e2"):
        raw_mesh(M.mpath(name), 0.0, 0.0, 0.0, 0.0, 1.0)
    print("duskfalls architecture: 3 stair meshes, 5 outer wall meshes")

def duskfalls_tree_replacements():
    """The hand-authored Dusk Falls dressing used flat World_endless_snow forest_pine/bush cards with a green
    override texture, which looked out of style beside the frosted snow pines. They were removed from the hand
    lines; this places tree-scale snow pines and frosted ground plants on the same terrace spots instead."""
    trees = [("krz_pine_t", -78.0, 28.0, 16.0, 1.05, 20.0), ("krz_pine_g", -68.0, -40.0, 16.0, 0.95, 110.0),
             ("krz_pine_t", -50.0, 40.0, 16.0, 1.00, 200.0), ("krz_pine_m", 10.0, 35.0, 8.0, 1.05, 60.0),
             ("krz_pine_t", 20.0, -40.0, 8.0, 0.95, 150.0)]
    for kind, x, y, z, sc, yaw in trees:
        gplace(kind, x, y, yaw, sc, z=z - 0.2)
    rng = np.random.RandomState(411)
    for bx, by, bz in [(-50.0, 15.0, 16.0), (-40.0, -15.0, 16.0), (0.0, 15.0, 8.0), (10.0, -15.0, 8.0),
                       (45.0, 18.0, 0.0), (55.0, -18.0, 0.0)]:
        for _ in range(3):
            gplace(rng.choice(PLANT_NAMES), bx + rng.uniform(-1.8, 1.8), by + rng.uniform(-1.8, 1.8),
                   rng.uniform(0.0, 360.0), rng.uniform(1.1, 1.7), z=bz)

def zones():
    L["zone"].append("zone sound %.0f %.0f -20 %.0f %.0f 200 1 name=krz_amb_highland ambience=GameData/Audio/Ambience/Music_Atmo_1.wav volume=1.35" %
                     (X0, Y0, X1, Y1))
    # dusk snowfall: type 1 = snow, density ~160/s (steady field ~1950 under the 3000 cap)
    L["env"].insert(0, "particles 1 160 2 240 246 255 0.6 0.2")

# ================================================================================================================
# WORLD MAP (region view in the M map window) - a procedural painted relief map at 1 px per world unit.
# ================================================================================================================
def make_worldmap():
    from PIL import Image, ImageDraw, ImageFont
    W, H = 1600, 1000
    xs = X0 + (np.arange(W) + 0.5) / W * (X1 - X0)
    ys = Y1 - (np.arange(H) + 0.5) / H * (Y1 - Y0)
    fi = np.clip((xs - X0) / CELL, 0, NX - 1.001); fj = np.clip((ys - Y0) / CELL, 0, NY - 1.001)
    i0 = fi.astype(int); j0 = fj.astype(int); fu = (fi - i0)[None, :]; fv = (fj - j0)[:, None]
    Ia = i0[None, :]; Ja = j0[:, None]
    Hh = ((HQ[Ja, Ia] * (1 - fu) + HQ[Ja, Ia + 1] * fu) * (1 - fv) +
          (HQ[Ja + 1, Ia] * (1 - fu) + HQ[Ja + 1, Ia + 1] * fu) * fv)
    # soften the 8-bit 0.6 u height quantisation before taking the slope for the hillshade
    def _blur(a, k=9):
        p = k // 2
        c = np.cumsum(np.pad(a, ((0, 0), (p, p)), mode="edge"), axis=1)
        out = (c[:, k - 1:] - np.hstack([np.zeros((a.shape[0], 1)), c[:, :-k]])) / k
        c = np.cumsum(np.pad(out, ((p, p), (0, 0)), mode="edge"), axis=0)
        return (c[k - 1:, :] - np.vstack([np.zeros((1, a.shape[1])), c[:-k, :]])) / k
    Hs = _blur(_blur(Hh, 9), 9)
    Xg, Yg = np.meshgrid(xs, ys)
    # hillshade from the height field (north up)
    dhdx = np.gradient(Hs, axis=1) / ((X1 - X0) / W)
    dhdy = -np.gradient(Hs, axis=0) / ((Y1 - Y0) / H)
    inv = 1.0 / np.sqrt(dhdx * dhdx + dhdy * dhdy + 1.0)
    Lx, Ly, Lz = -0.48, 0.44, 0.76
    shade = np.clip(0.88 + 1.0 * ((-dhdx * Lx - dhdy * Ly + Lz) * inv - 0.80), 0.60, 1.16)
    t = np.clip((Hh - 5.0) / 100.0, 0, 1)
    base = M.colorize(t, [(0, (148, 170, 198)), (0.28, (196, 212, 232)), (0.62, (230, 239, 248)), (1, (252, 253, 255))])
    # forest patches (same noise that drives the pine scatter)
    uu = (xs - X0) / (X1 - X0); vv = (ys - Y0) / (Y1 - Y0)
    cw, ch = 161, 101
    Uc, Vc = np.meshgrid(np.linspace(0, 1, cw), np.linspace(0, 1, ch))
    fo = M.fbm_at(Uc, Vc, 7, 5, 3, 4242)
    forest = np.asarray(Image.fromarray((np.clip(fo, 0, 1) * 255).astype(np.uint8)).resize((W, H), Image.BILINEAR)).astype(float) / 255.0
    fmask = np.clip((forest - 0.45) / 0.15, 0, 1)[..., None] * 0.34
    forest_col = np.array([126, 156, 162]) / 255.0
    rgb = base * (1 - fmask) + forest_col * fmask
    rgb = rgb * shade[..., None]
    # Frozen Mere ice sheet
    dl = np.hypot(Xg - LAKE_C[0], Yg - LAKE_C[1])
    ice = np.clip((LAKE_R_ICE + 2.0 - dl) / 6.0, 0, 1)[..., None]
    ice_col = np.array([150, 200, 232]) / 255.0 * (0.85 + 0.25 * shade[..., None] * 0.5)
    rgb = rgb * (1 - ice) + ice_col * ice
    img = Image.fromarray((np.clip(rgb, 0, 1) * 255).astype(np.uint8))
    d = ImageDraw.Draw(img)
    def P(x, y): return ((x - X0) / (X1 - X0) * W, (Y1 - y) / (Y1 - Y0) * H)
    # trails
    for _n, pts in TRAILS:
        d.line([P(x, y) for x, y in pts], fill=(112, 132, 152), width=2)
    # ice stream
    d.line([P(x, y) for x, y in ICE_STREAM], fill=(144, 196, 232), width=4)
    # Dusk Falls terraces + pools + aqueduct
    for (x0, y0, x1, y1), col in (((-90, -56, -30, 58), (176, 186, 202)), ((-30, -56, 30, 58), (190, 200, 214)),
                                  ((30, -56, 90, 58), (204, 212, 224))):
        (ax, ay), (bx, by) = P(x0, y0), P(x1, y1)
        d.rectangle([ax, by, bx, ay], fill=col, outline=(96, 112, 132))
    for (x0, y0, x1, y1), col in (((-54, -9, -34, 9), (96, 156, 190)), ((-29, -9, -3, 9), (96, 156, 190)),
                                  ((31, -11, 57, 11), (96, 156, 190))):
        (ax, ay), (bx, by) = P(x0, y0), P(x1, y1)
        d.rectangle([ax, by, bx, ay], fill=col)
    ax0, ay0 = P(-24, -13); ax1, ay1 = P(-24, 13)
    d.line([(ax0, ay0), (ax1, ay1)], fill=(146, 150, 152), width=3)
    # gate markers
    for (gx, gy) in ((-111, 0), (111, 28)):
        px, py = P(gx, gy); d.rectangle([px - 6, py - 6, px + 6, py + 6], fill=(255, 214, 140), outline=(70, 56, 40))
    # site markers and labels
    try: font = ImageFont.load_default(size=17)
    except Exception: font = ImageFont.load_default()
    labels = [("Frostspire Ruins", -650, 270, (140, 210, 255)), ("Frost Relay", 360, 250, (140, 220, 255)),
              ("Pine Hollow", -560, -260, (255, 206, 130)), ("Westfold Watch", -840, 120, (255, 206, 130)),
              ("Frozen Mere", 240, -250, (190, 232, 255)), ("Dusk Falls", 0, 92, (255, 255, 255)),
              ("Frostveil Approach", -270, 0, (235, 240, 250)), ("Rimefield", -120, 260, (235, 240, 250)),
              ("White Pass", -150, -300, (235, 240, 250)), ("Glacier Steps", 220, 75, (235, 240, 250)),
              ("Mere Shore", 395, -240, (235, 240, 250))]
    for name, x, y, col in labels:
        px, py = P(x, y)
        r = 5 if name not in ("Dusk Falls",) else 7
        d.ellipse([px - r, py - r, px + r, py + r], fill=col, outline=(28, 36, 52))
        d.text((px + 9, py - 9), name, fill=(255, 255, 255), font=font, stroke_width=2, stroke_fill=(20, 28, 44))
    # border frame
    d.rectangle([0, 0, W - 1, H - 1], outline=(64, 82, 108), width=4)
    out_png = os.path.join(ROOT, "GameData", "Tex", "UI", "Maps", "KryoArchipel_Region.png")
    os.makedirs(os.path.dirname(out_png), exist_ok=True)
    img.save(out_png, "PNG")
    # worldmap.txt: linear world -> pixel mapping (corners + landmarks all lie on it, so TPS is the identity)
    lines = ["# World map window (M) for KryoArchipel_Severny - see Source/UI/MapWindow.hpp.",
             "# Source art: procedural relief map generated by tools/gen_kryoarchipel_zone.py.",
             "image GameData/Tex/UI/Maps/KryoArchipel_Region.png",
             "title KryoArchipel - Severny (Dusk Falls)",
             "# point <OZONE x> <OZONE y> <pixel u> <pixel v>: linear map, 1 px per world unit."]
    for x, y in ((X0, Y1), (X1, Y1), (X1, Y0), (X0, Y0), (0.0, 0.0), (-650.0, 270.0), (360.0, 250.0),
                 (-560.0, -260.0), (240.0, -250.0), (-840.0, 120.0)):
        u, v = P(x, y)
        lines.append("point %8.1f %8.1f %8.1f %8.1f" % (x, y, u, v))
    with open(os.path.join(WDIR, "worldmap.txt"), "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
    print("world map: %s (%dx%d)" % (out_png, W, H))

# ================================================================================================================
# WORLD FILE
# ================================================================================================================
SKY_OLD = "zone sky -93 -59 -6 93 59 50 1 name=duskfalls_sky gravity=18 jump=9 terminal=60 water_gravity=8 water_drag=0.95 swim_up=5 ladder_speed=6 fly_mult=1.5"
SKY_NEW = "zone sky -1000 -500 -40 600 500 200 1 name=duskfalls_sky gravity=18 jump=9 terminal=60 water_gravity=8 water_drag=0.95 swim_up=5 ladder_speed=6 fly_mult=1.5"
EAST_RIDGE = "add box 91 0 5 2 12 118 0"
EAST_RIDGE_A = "add box 91 -19.5 5 2 12 79 0"
EAST_RIDGE_B = "add box 91 47.5 5 2 12 23 0"
# Hand-authored Dusk Falls brick pool rims: turned into invisible collision-only boxes (flags=16) because the
# generated krz_pool_* stone/snow-bank models now provide the visible coping that blends pools into the snow.
POOL_RIM_SIGS = [
    "add box -44 9.8 16.3 22 0.6 0.8 0", "add box -44 -9.8 16.3 22 0.6 0.8 0", "add box -54.8 0 16.3 0.8 0.6 19.6 0",
    "add box -16 9.8 8.3 28 0.6 0.8 0", "add box -16 -9.8 8.3 28 0.6 0.8 0", "add box -2.6 0 8.3 0.8 0.6 19.6 0",
    "add box 44 11.8 0.3 28 0.6 0.8 0", "add box 44 -11.8 0.3 28 0.6 0.8 0", "add box 57.4 0 0.3 0.8 0.6 23.6 0",
]

def read_world():
    with open(WORLD_FILE, encoding="utf-8", newline="") as f: text = f.read()
    eol = "\r\n" if "\r\n" in text else "\n"
    text = text.replace("\r\n", "\n")
    if BEGIN in text:
        a = text.index(BEGIN); b = text.index(END, a) + len(END)
        tail = text[b:].lstrip("\n")
        text = text[:a].rstrip("\n") + ("\n\n" + tail if tail.strip() else "\n")
    return text, eol

WATER_TEX = "GameData/Worlds/KryoArchipel_Severny/oztex/krz_water_256.png"
FALL_TEX = "GameData/Worlds/KryoArchipel_Severny/oztex/krz_waterfall_256.png"
FOAM_TEX = "GameData/Worlds/KryoArchipel_Severny/oztex/krz_foam_256.png"
# Hand-authored Dusk Falls water FX lines dropped/retextured by edit_hand_lines:
#  * churn-wall sheets: 0.3-wide waterfall_streaks boxes whose top face read as a pixel-dust strip;
#  * wall-hugging foam strips along the middle/basin pool edges (white speckles, looked like dust).
DROP_WATER_LINES = (
    "add box -29.6 0 9.4 0.3 2.4 12 0",
    "add box 30.4 0 1.4 0.3 2.4 12 0",
    "add box -3.2 0 8.35 0.8 0.2 18 0",
    "add box 56.8 0 0.35 0.8 0.2 22 0",
    # cascade mist emitters: 1.8-unit white glowing puffs read as floating dust/orbs, not spray.
    "ParticleEmitter mist -29 6 8.2",
    "ParticleEmitter mist -29 -6 8.2",
    "ParticleEmitter mist 31 6 0.2",
    "ParticleEmitter mist 31 -6 0.2",
)

# Hand-authored stair/outer-wall boxes: replaced visually by generated meshes (duskfalls_architecture)
# and kept only as invisible collision boxes (flags=16 appended by edit_hand_lines).
STAIR_HAND_SIGS = (
    "add box -28.5 52 11.55 3 7.1 12 0", "add box -25.5 52 11.1 3 6.2 12 0",
    "add box -22.5 52 10.65 3 5.3 12 0", "add box -19.5 52 10.2 3 4.4 12 0",
    "add box -16.5 52 9.75 3 3.5 12 0", "add box -13.5 52 9.3 3 2.6 12 0",
    "add box -10.5 52 8.85 3 1.7 12 0", "add box -7.5 52 8.4 3 0.8 12 0",
    "add box 31.5 52 3.55 3 7.1 12 0", "add box 34.5 52 3.1 3 6.2 12 0",
    "add box 37.5 52 2.65 3 5.3 12 0", "add box 40.5 52 2.2 3 4.4 12 0",
    "add box 43.5 52 1.75 3 3.5 12 0", "add box 46.5 52 1.3 3 2.6 12 0",
    "add box 49.5 52 0.85 3 1.7 12 0", "add box 52.5 52 0.4 3 0.8 12 0",
    "add box 78.5 0 0.34 1 0.67 4 0", "add box 79.5 0 0.67 1 1.34 4 0",
)
WALL_HAND_SIGS = (
    "add box 0 59 5 190 12 2 0", "add box 0 -57 5 190 12 2 0",
    "add box -91 0 5 2 12 118 0", "add box 91 -19.5 5 2 12 79 0", "add box 91 47.5 5 2 12 23 0",
)
ARCH_PROXY_SIGS = STAIR_HAND_SIGS + WALL_HAND_SIGS

def edit_hand_lines(text, restore=False):
    out = []
    for ln in text.split("\n"):
        s = ln.strip()
        if any(s.startswith(sig) for sig in DROP_WATER_LINES):
            continue
        # Water set: replace the shared low-res blurry water/foam/streak EFX textures with the world's
        # seamless krz_water/waterfall/foam textures and rescale the pool maps for 4x4 tiling.
        if "GameData/Global/EFX/water_pool.png" in ln:
            ln = ln.replace("GameData/Global/EFX/water_pool.png", WATER_TEX)
            ln = ln.replace("texScaleU=1.5 texScaleV=1.5", "texScaleU=0.5 texScaleV=0.5")
        if "GameData/Global/EFX/waterfall_streaks.png" in ln:
            ln = ln.replace("GameData/Global/EFX/waterfall_streaks.png", FALL_TEX)
            ln = ln.replace("texScaleU=1 texScaleV=1", "texScaleU=0.5 texScaleV=0.25")
            ln = ln.replace("surfAlpha=0.9 panV=-0.35", "surfAlpha=0.95 panV=-0.5")
        if "GameData/Global/EFX/foam.png" in ln:
            ln = ln.replace("GameData/Global/EFX/foam.png", FOAM_TEX)
            ln = ln.replace("texScaleU=0.35 texScaleV=0.55", "texScaleU=0.4 texScaleV=0.2")
            ln = ln.replace("surfAlpha=0.85 panU=0.5", "surfAlpha=0.7 panU=0.35")
        if not restore:
            if s.startswith(EAST_RIDGE) and "texPath=" in s:
                rest = s[len(EAST_RIDGE):].strip()
                for pre in (EAST_RIDGE_A, EAST_RIDGE_B):
                    out.append(pre + (" " + rest if rest else "") + " flags=16")
                continue
            if s.startswith(SKY_OLD): ln = ln.replace(SKY_OLD, SKY_NEW)
        else:
            if s.startswith(EAST_RIDGE_A) or s.startswith(EAST_RIDGE_B):
                if s.startswith(EAST_RIDGE_A):
                    rest = s[len(EAST_RIDGE_A):].strip().replace("flags=16", "").strip()
                    out.append(EAST_RIDGE + (" " + rest if rest else ""))
                continue
            if s.startswith(SKY_NEW): ln = ln.replace(SKY_NEW, SKY_OLD)
            if any(s.startswith(sig) for sig in tuple(POOL_RIM_SIGS) + ARCH_PROXY_SIGS) and "flags=16" in s:
                ln = ln.replace(" flags=16", "").replace("flags=16", "")
        if not restore and any(s.startswith(sig) for sig in tuple(POOL_RIM_SIGS) + ARCH_PROXY_SIGS) and "flags=16" not in s:
            ln = ln.rstrip() + " flags=16"
        out.append(ln)
    return "\n".join(out)

def write_world(text, eol, block):
    text = text.rstrip("\n") + "\n" + ("\n" + "\n".join(block) + "\n" if block else "")
    with open(WORLD_FILE, "w", encoding="utf-8", newline="") as f: f.write(text.replace("\n", eol))

def header():
    h = [BEGIN,
         "# Regional zone blockout: %d x %d units (x %.0f..%.0f, y %.0f..%.0f), heightmap %dx%d at %.0f u, z %.0f..%.0f." %
         (X1 - X0, Y1 - Y0, X0, X1, Y0, Y1, NX, NY, CELL, ZMIN, ZMIN + ZRANGE),
         "# Dusk Falls keeps its hand-authored terraces at the centre; heightmap cells inside it are sunk to -3.",
         "# Gates: west gate x -132..-90, y -8..8, z 16 (upper terrace); east gate x 90..132, y 20..36, z 0 (lower terrace).",
         "# Areas:"]
    for n, x, y, z, b in AREA_INFO:
        h.append("#   %-30s %7.1f %7.1f %6.1f  %s" % (n, x, y, z, b))
    h.append("# Co-op: the server keeps NPC spawn heights, so every enemy group stands on flattened ground.")
    return h

def main():
    text, eol = read_world()
    if REMOVE:
        write_world(edit_hand_lines(text, restore=True), eol, None)
        print("zone blockout removed"); return
    text = edit_hand_lines(text)
    make_heightmap()
    copy_reused_textures()
    make_textures()
    build_models()
    M.ground = ground
    gates_and_borders()
    frozen_mere()
    frostspire_ruins()
    pine_hollow()
    westfold_watch()
    frost_relay()
    enemy_areas()
    pool_rims()
    duskfalls_architecture()
    duskfalls_tree_replacements()
    art_pass()
    dress_pass()
    trails()
    ice_stream()
    snow_dressing()
    zones()
    make_worldmap()
    # batch the scatter/dress props once (old batch cells are cleaned first: batch_plants only globs batch_*.glb)
    for fn in glob.glob(os.path.join(TEXDIR, "..", "Models", "krz_b_*.glb")):
        try: os.remove(fn)
        except OSError: pass
    M.batch_plants()
    L["mesh"].extend(M.WORLD_LINES["mesh"]); M.WORLD_LINES["mesh"].clear()
    terrain = "heightmap %s oztex/%s %.1f %.1f %.1f 1 %.0f %.0f %.0f" % (
        HMREL, TERRAIN_TEX, (X0 + X1) / 2.0, (Y0 + Y1) / 2.0, ZMIN, X1 - X0, ZRANGE, Y1 - Y0)
    block = header() + [terrain] + L["brush"] + L["mesh"] + L["light"] + L["entity"] + L["env"] + L["zone"] + [END]
    write_world(text, eol, block)
    nb = sum(1 for b in L["brush"] if "flags=16" not in b)
    print("zone blockout: %d lines, %d drawn brushes, %d proxies, %d npcs, %d pickups, %d lights, %d mesh lines" %
          (len(block), nb, len(L["brush"]) - nb, sum(1 for e in L["entity"] if e.startswith("npc")),
           sum(1 for e in L["entity"] if e.startswith("pickup")), len(L["light"]), len(L["mesh"])))

if __name__ == "__main__":
    main()
