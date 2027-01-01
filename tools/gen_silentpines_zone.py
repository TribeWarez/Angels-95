#!/usr/bin/env python3
"""Sektor_01_SilentPines - regional zone BLOCKOUT (1600 x 1000 units) around the hand-authored gorge.

    python3 tools/gen_silentpines_zone.py [repo_root]            # (re)write the zone block
    python3 tools/gen_silentpines_zone.py [repo_root] --remove   # strip it again (gorge back to the closed map)

Run order: `gen_silentpines.py` (gorge detail pass) first, then this.  Each script owns one marked block in
World.ozone and strips only its own, so either can be re-run alone.  This script also makes three idempotent edits
to hand-authored lines: the north/south masonry walls get a gap at the river (x 4..30), and the `silentpines_sky`
zone is grown to the whole zone.  `--remove` undoes all three.

The gorge (x -118..92, y -80..80) keeps every coordinate.  Around it:
  * HEIGHTMAP terrain over x -1000..600, y -500..500 (321 x 201 samples, 5 u cells), highland at ~24-45 that steps
    down to the gorge rim, a ring of border mountains, the Greyhorn massif (NE) and a crag wall (NW).
  * The gorge opens three ways: the WEST GATE behind the Ranger Outpost (plateau level, z 18) and the two RIVER
    MOUTHS (gorge floor, z 0).  The river continues north and south in valleys: flat 11 u banks, then walkable ~36-degree slopes.
  * The Scar's rooms sit in a crater (floor -2, walkable slopes): an outdoor area around the closed complex, reached
    from the east highland.  Terrain never rises above a playable floor anywhere (gorge, Scar, cave, hall), which also
    keeps client projectiles alive: the projectile sweep kills any shot that is below the heightmap surface.
  * GREYHORN CAVE: three brush chambers inside the massif.  A heightmap cannot overhang, so the terrain is sunk
    below the floor under every cell a cave interior touches, and each room is a solid "plug" block (10 u walls,
    ceiling filled up to the surrounding ground) that hides the terrain's climb and sits flush with the slope.  CHOIR HALL: dungeon entrance facade + antechamber in
    the NW crag (sealed; the dungeon world does not exist yet).
  * Seven open enemy areas on flattened ground, trails between everything, cave/hall lights and ambience zones.
  * PANDORA GROVE (SW, hidden): a bowl in a ring of hills with two gaps, great trees hung with glowing vines,
    floating islands, glowing undergrowth, mist and fireflies, three hovering wisps and a reward in the glade.

Engine rules this layout relies on (see Wiki/Constraints.md):
  * Ground = highest of heightmap / brush tops at or below feet + 1.0, so terrain under a brush floor (gorge -3,
    plateau) is never stood on, and a brush cave under the massif keeps its own floor.
  * A heightmap has NO lateral collision.  Every slope here is <= ~48 degrees (climbable) except the crag wall, the
    cave trench sides and the border mountains: those are fenced with collision-only proxies (`flags=16`, no draw).
  * Co-op: the server moves NPCs in x/z only and keeps their spawn height, so every enemy area is FLAT (radius 26+).
"""
import os, sys, math, importlib.util
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ARGS = [a for a in sys.argv[1:] if not a.startswith("--")]
ROOT = os.path.abspath(ARGS[0]) if ARGS else os.path.abspath(os.path.join(HERE, ".."))
REMOVE = "--remove" in sys.argv

# ---- the gorge generator (and through it the Moonlit library) --------------------------------------------------
_argv = sys.argv[:]
sys.argv = [sys.argv[0], ROOT]
_spec = importlib.util.spec_from_file_location("gen_silentpines_lib", os.path.join(HERE, "gen_silentpines.py"))
SP = importlib.util.module_from_spec(_spec); _spec.loader.exec_module(SP)
sys.argv = _argv
M = SP.M
smoothstep = M.smoothstep
sys.path.insert(0, HERE)
import spz_models as KIT                       # landmark / dressing models (GLB + materials)
KIT.init(M, SP)
import spz_art98 as A98                        # the '98 look: painted 256 px textures, smooth shading, alpha cards
A98.init(M, SP)
import spz_sites98 as S98                      # buildings and props as models (Choir Hall, Greyhorn outpost, cascades)
S98.init(M, SP, A98)
_R98 = {"zcliff": "r98rock", "zmoss": "r98moss", "zsnow": "r98snow"}
for _fn in ("build_cliff_wall", "build_snowcap", "build_rock_cluster", "build_cave_arch"):
    setattr(KIT, _fn, (lambda f: (lambda *a, **k: A98.upgrade(f(*a, **k), _R98)))(getattr(KIT, _fn)))

WORLD_FILE = SP.WORLD_FILE
HMREL = "oztex/heightmaps/spz_zone_hm.png"
TERRAIN_TEX = "spz98_grass_256.png"
BEGIN = "# >>> GENERATED zone blockout (tools/gen_silentpines_zone.py) - do not edit by hand; re-run the generator ---"
END = "# <<< GENERATED zone blockout ---"

# ================================================================================================================
# ZONE FRAME
# ================================================================================================================
X0, X1, Y0, Y1 = -1000.0, 600.0, -500.0, 500.0
CELL = 5.0
NX, NY = int((X1 - X0) / CELL) + 1, int((Y1 - Y0) / CELL) + 1          # 321 x 201
ZMIN, ZRANGE = -12.0, 152.0                                            # 8-bit heights: 0.6 u per step
PROXY_IN = 58.0                                                        # border fence, inset from the edge

GORGE = (-118.0, -80.0, 92.0, 80.0)          # shell incl. cliff band (hand-authored + gorge pass)
INTERIOR = (-113.0, -71.0, 86.0, 71.0)       # floored by brushes: terrain sunk to -3 underneath
GATE_Y = SP.GATE_Y                           # west gate opening (y), shared with the gorge pass
MOUTH_WALL = (4.0, 30.0)                     # masonry wall gap at the river
PLATEAU_Z = SP.PLATEAU_Z
GATE_SLAB = (-125.0, GATE_Y[0], -111.0, GATE_Y[1])     # brush floor through the west cliffs, top = plateau
CRATER = (90.0, -44.0, 138.0, 40.0)          # the Scar's rooms sit on z -1..0 here
CRATER_E = (90.0, -46.0, 176.0, 42.0)        # the Scar's full crater floor (rooms in the west part, the rift east)
RIFT = [(147.0, -40.0), (152.0, -25.0), (160.0, -12.0), (157.0, 2.0), (163.0, 16.0), (158.0, 30.0), (163.0, 44.0)]
RIFT_DEPTH = 5.0                             # rift floor at -7; 45 degree sides, so a player who drops in walks out

RIVER_N = [(17, 60), (17, 120), (38, 185), (32, 255), (-15, 325), (-40, 395), (-28, 460), (-20, 530)]
RIVER_S = [(17, -60), (17, -125), (-8, -195), (2, -275), (42, -345), (62, -425), (70, -530)]

MASSIF = (235.0, 255.0)                      # Greyhorn
RIDGES = [  # (polyline, height, half-width)
    ([(-1000, 150), (-820, 185), (-690, 165), (-580, 120)], 30.0, 70.0),     # Westfold ridge, north of the far-west road
    ([(-300, -110), (-410, -200), (-400, -330), (-330, -460)], 26.0, 65.0),  # Shale ridge between the south road and Stonefall
    ([(270, 90), (410, 40), (600, 70)], 28.0, 70.0),                         # Greyhorn spur, between the massif and the bluffs
]
CAVE_Z = 38.0
CAVE_T = 10.0                # wall thickness: the terrain's climb from below the floor to the mountain happens inside it
# Interiors (x0, y0, x1, y1, height).  Terrain is sunk below the floor under every 5 u cell that touches one of these,
# so no terrain face can cross a room; walls and ceilings are solid up to the surrounding ground ("plug" rooms).
CAVE_TUNNEL = (139.0, 245.0, 181.0, 255.0, 7.0)
CAVE_A = (181.0, 235.0, 211.0, 265.0, 12.0)
CAVE_AB = (191.0, 265.0, 201.0, 293.0, 7.0)
CAVE_B = (176.0, 293.0, 216.0, 329.0, 14.0)
CAVE_AC = (211.0, 245.0, 237.0, 253.0, 6.0)
CAVE_C = (237.0, 240.0, 255.0, 258.0, 9.0)
CAVE_INTERIORS = [CAVE_TUNNEL, CAVE_A, CAVE_AB, CAVE_B, CAVE_AC, CAVE_C]
SCAR_VAULT = (102.0, 26.0, 112.0, 34.0)      # the Scar's sunken vault: floor at -4, below the crater floor
CAVE_TRENCH = ((96.0, 250.0), (140.0, 250.0), 6.0)      # flattened approach cut into the massif's west face
HALL = (-740.0, 330.0)                       # Choir Hall courtyard centre
RAVINES = [  # (polyline, depth): the painting's cracks east of the Choir Hall; ends ramp out (walkable)
    ([(-706.0, 294.0), (-668.0, 283.0), (-628.0, 280.0), (-590.0, 265.0), (-558.0, 246.0)], 11.0),
    ([(-664.0, 238.0), (-626.0, 226.0), (-598.0, 204.0)], 8.0),
]
HALL_Z = None                                # courtyard level: the terrain at HALL (set by make_heightmap)
FACADE_Y = 359.0                             # front of the Choir Hall piers; the fence runs along it
HALL_BACK = 393.0                            # back wall of the antechamber: the crag rises behind it
CRAG_Y = 396.0                               # the crag wall rises north of this line

# Pandora Grove (hidden area, SW between Far West Watch and Stonefall): a bowl in low hills, two gaps in the ring
GROVE = (-790.0, -320.0)
GROVE_FLOOR_R = 58.0
GATE_BOX = (-812.0, -262.0, -764.0, -198.0)    # Pandora Grove gateway (canopy tunnel over the north path)
PORTAL = (-790.0, -360.0)                       # Pandora portal gate at the far end of the glade (faces north)
GROVE_Z = None                               # floor level: the terrain at GROVE minus 2 (set by make_heightmap)
GROVE_GAPS = ((86.0, 38.0), (12.0, 34.0))    # (direction in degrees from +x, width): north to the road, east to Stonefall
GROVE_ISLANDS = [(-818.0, -296.0, 30.0, 6.0, 401), (-760.0, -300.0, 24.0, 3.5, 402), (-800.0, -350.0, 36.0, 4.5, 403),
                 (-770.0, -270.0, 19.0, 2.6, 404), (-742.0, -342.0, 28.0, 3.0, 405)]

# Enemy areas: name, centre, flat radius, enemies, pickups, blurb.  Flat height = terrain at the centre.
AREAS = [
    ("West Meadow", (-330.0, 30.0), 38.0, ["Walker"] * 4 + ["Skaarj"] * 2, ["HealthVial", "Ammo"],
     "open meadow on the road west, first fights outside the gorge"),
    ("North Ridge", (-430.0, 290.0), 34.0, ["Skaarj"] * 3 + ["Walker"] * 2 + ["Floater"], ["ManaVial", "Coin"],
     "high ground on the way to the Choir Hall"),
    ("Stonefall", (-600.0, -280.0), 36.0, ["Walker"] * 3 + ["Skaarj"] * 2 + ["Brute"], ["Medkit", "Ammo"],
     "south-west basin"),
    ("Far West Watch", (-840.0, -60.0), 30.0, ["Walker"] * 3 + ["Skaarj"], ["HealthVial", "Coin"],
     "the zone's western end"),
    ("East Bluffs", (420.0, -160.0), 38.0, ["Skaarj"] * 3 + ["Walker"] * 2 + ["Brute"], ["ManaVial", "Ammo"],
     "raised table land east of the crater"),
]
FORDS = [   # enemies on the flat valley floor (river banks, z 0)
    ("South Ford", (2.0, -275.0), ["Walker"] * 3 + ["Skaarj"] * 2, ["HealthVial"], "the southern river crossing"),
    ("North Bank", (34.0, 225.0), ["Walker"] * 2, ["Ammo"], "valley floor below the cave approach"),
]

# ================================================================================================================
# HEIGHT FIELD
# ================================================================================================================
def rect_dist(x, y, r):
    x0, y0, x1, y1 = r
    dx = np.maximum(np.maximum(x0 - x, 0), x - x1); dy = np.maximum(np.maximum(y0 - y, 0), y - y1)
    return np.hypot(dx, dy)

def poly_dist(x, y, pts):
    d = np.full(np.shape(x), 1e9)
    for (ax, ay), (bx, by) in zip(pts[:-1], pts[1:]):
        vx, vy = bx - ax, by - ay
        t = np.clip(((x - ax) * vx + (y - ay) * vy) / (vx * vx + vy * vy), 0, 1)
        d = np.minimum(d, np.hypot(x - ax - t * vx, y - ay - t * vy))
    return d

def blend(h, target, w): return h * (1 - w) + target * w

def flat_disc(h, x, y, c, r, fall, z):
    return blend(h, z, 1 - smoothstep(r, r + fall, np.hypot(x - c[0], y - c[1])))

def base_field(x, y):
    u = (x - X0) / (X1 - X0); v = (y - Y0) / (Y1 - Y0)
    h = (36.0 + 5.0 * np.sin(x * 0.009 + 0.7) * np.cos(y * 0.012 - 0.4) + 3.0 * np.sin(x * 0.023 + y * 0.017)
         + 30.0 * (M.fbm_at(u, v, 4, 3, 3, 1995) - 0.5) + 9.0 * (M.fbm_at(u, v, 14, 9, 3, 77) - 0.5))
    def bump(cx, cy, a, r): return a * np.exp(-(np.hypot(x - cx, y - cy) / r) ** 2)
    h = h + bump(-430, 300, 14, 150) + bump(420, -160, 9, 140) - bump(-600, -280, 8, 120) + bump(-200, -380, 10, 120)
    # East Bluffs: a raised mesa (the painting's bluffs) with ramps where the two roads come up
    bx, by = AREAS[4][1]; br = np.hypot(x - bx, y - by); ba = np.degrees(np.arctan2(y - by, x - bx))
    ramp = np.zeros_like(br)
    for a0 in (140.0, 184.0):
        ramp = np.maximum(ramp, 1 - smoothstep(10.0, 22.0, np.abs(((ba - a0 + 180.0) % 360.0) - 180.0)))
    edge = (1 - ramp) * smoothstep(100.0, 80.0, br) + ramp * smoothstep(140.0, 60.0, br)    # ~39 deg cliffs, ~13 deg ramps
    h = h + 16.0 * edge
    for pts, a, w in RIDGES:                     # long hills between the regions (<= ~40 degrees, walkable)
        h = h + a * smoothstep(w, 0, poly_dist(x, y, pts)) ** 1.5
    # step down to the gorge rim (the cliff band tops, 26-34, stand above it) and to the west gate (plateau level)
    h = blend(h, 24.0, 1 - smoothstep(8, 110, rect_dist(x, y, GORGE)))
    gate = np.hypot(np.minimum(x - GORGE[0], 0), np.maximum(np.abs(y) - 12, 0))
    h = blend(h, PLATEAU_Z - 0.15, (1 - smoothstep(10, 150, gate)) * (x < GORGE[0] + 1))
    # mountains
    edge = np.minimum(np.minimum(x - X0, X1 - x), np.minimum(y - Y0, Y1 - y))
    h = h + 92.0 * smoothstep(140, 10, edge) ** 1.4
    h = h + 80.0 * smoothstep(135, 35, np.hypot(x - MASSIF[0], y - MASSIF[1]))
    crag = smoothstep(0, 12, y - CRAG_Y) * (1 - smoothstep(70, 115, np.abs(x - HALL[0])))
    return h + 82.0 * crag

def height(x, y):
    h = base_field(x, y)
    # flattened enemy areas and sites (height taken from the unflattened field at the centre)
    for _n, c, r, *_ in AREAS:
        h = flat_disc(h, x, y, c, r, 22.0, float(base_field(np.array([c[0]]), np.array([c[1]]))[0]))
    gx, gy = x - GROVE[0], y - GROVE[1]; gr = np.hypot(gx, gy); ga = np.degrees(np.arctan2(gy, gx))
    gap = np.zeros_like(gr)
    for a0, w in GROVE_GAPS:
        gap = np.maximum(gap, 1 - smoothstep(w * 0.5, w, np.abs(((ga - a0 + 180.0) % 360.0) - 180.0)))
    h = h + 20.0 * np.exp(-((gr - 94.0) / 22.0) ** 2) * (1 - gap)          # the hills that hide the grove
    h = flat_disc(h, x, y, GROVE, GROVE_FLOOR_R, 20.0, GROVE_Z)
    h = flat_disc(h, x, y, HALL, 30.0, 26.0, HALL_Z)
    hall = (HALL[0] - 16, FACADE_Y - 8, HALL[0] + 16, HALL_BACK + 1)       # the building stands on level ground
    h = blend(h, HALL_Z, 1 - smoothstep(0.0, 2.5, rect_dist(x, y, hall)))
    for pts, depth in RAVINES:                   # floor 8 wide, near-vertical sides, tapering out at both ends
        d = poly_dist(x, y, pts)
        ends = np.minimum(np.hypot(x - pts[0][0], y - pts[0][1]), np.hypot(x - pts[-1][0], y - pts[-1][1]))
        h = h - depth * smoothstep(0.0, 45.0, ends) * (1 - smoothstep(4.0, 8.5, d))
    (ax, ay), (bx, by), hw = CAVE_TRENCH
    h = blend(h, CAVE_Z, 1 - smoothstep(hw, hw + 3.0, poly_dist(x, y, [(ax - 20, ay), (bx, by)])))
    # river valleys: bed -1.6 (18 wide), flat banks at 0 out to 22, then 0.72 rise (~36 degrees)
    d = np.minimum(poly_dist(x, y, RIVER_N), poly_dist(x, y, RIVER_S))
    valley = np.where(d < 9.0, -1.6, np.where(d < 11.0, -1.6 + (d - 9.0) * 0.8, np.maximum(0.0, (d - 22.0) * 0.72)))
    h = np.minimum(h, valley)
    # the Scar: a scorched crater round the rooms with a rift torn through its eastern floor. Walls ~42 degrees and
    # broken up (the dress pass clads the steep parts with rock), the rift a 5 deep trench with 45 degree sides.
    dc = rect_dist(x, y, CRATER_E)
    rugged = (0.9 * np.sin(x * 0.21 + 1.3) * np.sin(y * 0.17 + 0.4) + 0.6 * np.sin((x + y) * 0.33)) * smoothstep(2.0, 8.0, dc)
    crater = -2.0 + dc * 0.9 + rugged
    dr = poly_dist(x, y, RIFT)
    crater = crater - RIFT_DEPTH * (1 - smoothstep(5.5, 10.5, dr)) * (1 - smoothstep(0.0, 3.0, dc)) * smoothstep(138.0, 144.0, x)
    h = np.where(x > INTERIOR[2], np.minimum(h, crater), h)
    # west gate opening: plateau level right through the cliff band (the slab covers x -125..-111)
    h = np.where((x >= -140) & (x < INTERIOR[0]) & (np.abs(y) <= 10.0), PLATEAU_Z - 0.15, h)
    # gorge interior: everything here is floored by brushes
    inside = (x > INTERIOR[0]) & (x < INTERIOR[2]) & (np.abs(y) < INTERIOR[3])
    h = np.where(inside, -3.0, h)
    return np.clip(h, ZMIN, ZMIN + ZRANGE - 0.05)

HQ = None
def make_heightmap():
    global HQ, HALL_Z, GROVE_Z
    HALL_Z = round(float(base_field(np.array([HALL[0]]), np.array([HALL[1]]))[0]), 1)
    GROVE_Z = round(float(base_field(np.array([GROVE[0]]), np.array([GROVE[1]]))[0]) - 2.0, 1)
    xs = X0 + np.arange(NX) * CELL; ys = Y0 + np.arange(NY) * CELL
    X, Y = np.meshgrid(xs, ys)                                   # rows -> OZONE y, cols -> OZONE x
    Hgrid = height(X, Y)
    for x0, y0, x1, y1, _h in CAVE_INTERIORS:                 # cells touching a cave interior: below the floor
        i0, i1 = int(math.floor((x0 - X0) / CELL)), int(math.ceil((x1 - X0) / CELL))
        j0, j1 = int(math.floor((y0 - Y0) / CELL)), int(math.ceil((y1 - Y0) / CELL))
        Hgrid[j0:j1 + 1, i0:i1 + 1] = np.minimum(Hgrid[j0:j1 + 1, i0:i1 + 1], CAVE_Z - 1.4)
    x0, y0, x1, y1 = SCAR_VAULT                                 # same rule for the vault (rooms around it cover the slope)
    i0, i1 = int(math.floor((x0 - X0) / CELL)), int(math.ceil((x1 - X0) / CELL))
    j0, j1 = int(math.floor((y0 - Y0) / CELL)), int(math.ceil((y1 - Y0) / CELL))
    Hgrid[j0:j1 + 1, i0:i1 + 1] = np.minimum(Hgrid[j0:j1 + 1, i0:i1 + 1], -5.4)
    img = np.round((Hgrid - ZMIN) / ZRANGE * 255).astype(np.uint8)
    os.makedirs(os.path.join(SP.WDIR, "oztex", "heightmaps"), exist_ok=True)
    M.save_png(os.path.join(SP.WDIR, HMREL), img, "L")
    HQ = img.astype(float) / 255.0 * ZRANGE + ZMIN
    return HQ

def _cell(x, y):
    fx = min(max((x - X0) / CELL, 0), NX - 1.001); fy = min(max((y - Y0) / CELL, 0), NY - 1.001)
    i, j = int(fx), int(fy)
    return i, j, fx - i, fy - j

def hm_bilinear(x, y):
    """What the engine's ground clamp reads (SampleHeightmapY)."""
    i, j, u, v = _cell(x, y)
    return float((HQ[j, i] * (1 - u) + HQ[j, i + 1] * u) * (1 - v) + (HQ[j + 1, i] * (1 - u) + HQ[j + 1, i + 1] * u) * v)

def hm_mesh(x, y):
    """What is drawn: the mesh splits each cell along v00-v11."""
    i, j, u, v = _cell(x, y)
    h00, h10, h01, h11 = HQ[j, i], HQ[j, i + 1], HQ[j + 1, i], HQ[j + 1, i + 1]
    if u >= v: return float(h00 + u * (h10 - h00) + v * (h11 - h10))
    return float(h00 + v * (h01 - h00) + u * (h11 - h01))

def in_rect(x, y, r): return r[0] <= x <= r[2] and r[1] <= y <= r[3]

def ground(x, y):
    """Walkable floor (Z-up) anywhere in the zone: brushes inside the gorge, the heightmap outside."""
    if in_rect(x, y, GATE_SLAB) or in_rect(x, y, (-112.0, -70.0, -70.0, 70.0)): return PLATEAU_Z
    if in_rect(x, y, INTERIOR): return 0.0
    return max(hm_bilinear(x, y), hm_mesh(x, y))

# ================================================================================================================
# LINES
# ================================================================================================================
L = {"brush": [], "entity": [], "light": [], "zone": [], "mesh": [], "env": [], "note": []}
AREA_INFO = []      # (name, x, y, z, blurb) for the header and the overview map

def brush(cx, cy, z0, sx, sy, sz, fn="sp_cliff_128.png", tile=4.0, flags=0):
    SP.LINES["brush"].clear()
    SP.brush(cx, cy, z0, sx, sy, sz, fn, tile=tile, flags=flags)
    L["brush"].append(SP.LINES["brush"][0])

def box_xy(x0, y0, x1, y1, z0, z1, fn="sp_cliff_128.png", tile=4.0, flags=0):
    if x1 - x0 <= 0.01 or y1 - y0 <= 0.01: return
    brush((x0 + x1) / 2, (y0 + y1) / 2, z0, x1 - x0, y1 - y0, z1 - z0, fn, tile, flags)

def proxy(x0, y0, x1, y1, z0, z1):
    """Collision-only wall (flags=16): blocks, is never drawn, costs no draw call."""
    L["brush"].append("add box %.2f %.2f %.2f %.2f %.2f %.2f 0 flags=16" %
                      ((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2, x1 - x0, z1 - z0, y1 - y0))

def room(x0, y0, x1, y1, z, h, openings=None, t=1.0, wall="sp_cliff_128.png", floor="sp_stone_128.png"):
    """Closed room: floor, ceiling and four walls, each wall split around its openings [(a, b, height)]."""
    openings = openings or {}
    box_xy(x0 - t, y0 - t, x1 + t, y1 + t, z - 1.0, z, floor, tile=4.0)
    box_xy(x0 - t, y0 - t, x1 + t, y1 + t, z + h, z + h + 1.0, wall, tile=4.0)
    for side in ("S", "N", "W", "E"):
        lo, hi = (x0 - t, x1 + t) if side in "SN" else (y0, y1)
        cuts = sorted(openings.get(side, []))
        a = lo
        def seg(p, q, za, zb):
            if side == "S": box_xy(p, y0 - t, q, y0, za, zb, wall)
            elif side == "N": box_xy(p, y1, q, y1 + t, za, zb, wall)
            elif side == "W": box_xy(x0 - t, p, x0, q, za, zb, wall)
            else: box_xy(x1, p, x1 + t, q, za, zb, wall)
        for (p, q, oh) in cuts:
            seg(a, p, z, z + h)
            if oh < h: seg(p, q, z + oh, z + h)             # lintel over the opening
            a = q
        seg(a, hi, z, z + h)

def light(x, y, z, rgb, inten, radius, effect=None, corona=False):
    """corona: the engine draws an additive halo billboard at the light (DrawLightFlares) - for lamps, crystals,
    glowing plants and fires, where the source itself should read as glowing."""
    L["light"].append("light point %.1f %.1f %.1f %d %d %d %.2f %.1f%s%s" %
                      (x, y, z, rgb[0], rgb[1], rgb[2], inten, radius, " effect=%d" % effect if effect else "",
                       " corona=1" if corona else ""))

def npc(kind, x, y, z): L["entity"].append("npc %s %.1f %.1f %.2f" % (kind, x, y, z))
def pickup(kind, x, y, z, respawn=30): L["entity"].append("pickup %s %.1f %.1f %.2f %d" % (kind, x, y, z + 0.7, respawn))

def ring(n, r, phase=0.0):
    return [(r * math.cos(phase + 2 * math.pi * k / n), r * math.sin(phase + 2 * math.pi * k / n)) for k in range(n)]

# ================================================================================================================
# CONTENT
# ================================================================================================================
def gate_and_mouths():
    # west gate: a plateau-level floor through the opening the gorge pass leaves in the west cliffs and rim
    box_xy(GATE_SLAB[0], GATE_SLAB[1], GATE_SLAB[2], GATE_SLAB[3], 12.0, PLATEAU_Z, "sp_stone_128.png")
    # river beyond the mouths: shallow (no swim zone) translucent sheets over the valley bed, same look as the gorge
    for pts, sgn in ((RIVER_N, 1), (RIVER_S, -1)):
        segs = [p for p in pts if abs(p[1]) >= 60]
        segs = [(17.0, sgn * 69.0)] + [p for p in segs if abs(p[1]) > 69.0]
        for (ax, ay), (bx, by) in zip(segs[:-1], segs[1:]):
            ln = math.hypot(bx - ax, by - ay) + 6.0
            rot = math.degrees(math.atan2(bx - ax, by - ay))
            river_layers((ax + bx) / 2, (ay + by) / 2, ln, rot, -1.45)
    # the gorge's own river and pool (hand-authored sheets in the header): crystal layers under and over them
    river_layers(17.0, 0.0, 140.0, 0.0, -1.15)
    river_layers(80.0, 0.0, 24.0, 0.0, -1.15, w=12.0)

WATER_TEX = "GameData/Worlds/Sektor_01_SilentPines/oztex/spz98_water_256.png"
def river_layers(cx, cy, ln, rot, bed_top, w=18.0):
    """Unreal-style crystal water: the clear cyan surface (translucent, unlit, scrolling downstream) and a
    counter-scrolling caustic web.  The old opaque pebble-bed boxes are gone: build_riverbanks() replaces them
    with a generated riverbed + pebble/grass bank ribbon that covers the box edges and blends into the terrain."""
    oz = "GameData/Worlds/Sektor_01_SilentPines/oztex/"
    L["brush"].append("add box %.2f %.2f -0.55 %.2f 0.3 %.2f %.1f texPath=%s texScaleU=%.3f texScaleV=%.3f "
                      "flags=526464 panV=0.10 surfAlpha=0.78" % (cx, cy, w, ln, rot, WATER_TEX, w / 16.0 / 5.0, ln / 16.0 / 5.0))
    L["brush"].append("add box %.2f %.2f -0.33 %.2f 0.06 %.2f %.1f texPath=%sspz98_caustic_256.png texScaleU=%.3f texScaleV=%.3f "
                      "flags=264320 panU=0.04 panV=-0.05 surfAlpha=0.35" % (cx, cy, w * 0.98, ln, rot, oz, w / 16.0 / 3.5, ln / 16.0 / 3.5))

def riverbank_materials():
    # Brighter painted pebbles than the old dark spz98_pebbles_256.png (which was pre-compensated with the
    # default 1.9 gamma): this is the visible riverbed through the translucent water, so keep the stones legible.
    tex = A98._precomp(A98.tex_pebbles98(256, seed=994), 1.38)
    M.save_png(os.path.join(SP.TEXDIR, "spz98_riverbed_256.png"), tex)
    M.MATS.update({"r98rbed": ("spz98_riverbed_256.png", (1, 1, 1, 1), "OPAQUE", False)})

def _river_segment(mb, cx, cy, ln, rot, bed_top, w, seed):
    """One straight river segment (matching the water box's exact centre/length/rotation): a full-width pebble
    riverbed plus both banks, swept from submerged pebble shoal up through wet pebbles and a grass lip to a
    buried grass toe (z -0.12) so the bank merges into the terrain.  Widths/heights are jittered per vertex."""
    hw = w * 0.5
    rng = np.random.RandomState(seed)
    ar = math.radians(rot)
    dx, dy = math.sin(ar), math.cos(ar)
    nx, ny = math.cos(ar), -math.sin(ar)
    zb = (seed % 17) * 0.0012                      # tiny per-segment lift so overlapping bends never z-fight
    # (offset from centreline, height, kind); symmetric left -> right across the river (17 columns, 16 bands)
    prof = [
        (-(hw + 2.60), -0.12, "grass"),
        (-(hw + 1.55), 0.05, "grass"),
        (-(hw + 1.05), -0.06, "bed"),
        (-(hw + 0.45), -0.27, "bed"),
        (-(hw - 0.05), -0.42, "bed"),
        (-(hw - 0.55), bed_top + 0.55, "bed"),
        (-(hw - 1.20), bed_top + 0.05, "bed"),
        (-(hw * 0.55), bed_top + 0.03, "bed"),
        (0.0, bed_top + 0.02, "bed"),
        (+(hw * 0.55), bed_top + 0.03, "bed"),
        (+(hw - 1.20), bed_top + 0.05, "bed"),
        (+(hw - 0.55), bed_top + 0.55, "bed"),
        (+(hw - 0.05), -0.42, "bed"),
        (+(hw + 0.45), -0.27, "bed"),
        (+(hw + 1.05), -0.06, "bed"),
        (+(hw + 1.55), 0.05, "grass"),
        (+(hw + 2.60), -0.12, "grass"),
    ]
    nt = max(3, int(round(ln / 2.4)))
    rows = []
    for ti in range(nt):
        t = -ln / 2.0 + ln * ti / (nt - 1)
        row = []
        for j, (s0, z0, kind) in enumerate(prof):
            s = s0; z = z0
            if 2 <= j <= 14:
                s += 0.16 * math.sin(t * 0.55 + j * 1.3 + seed) + rng.uniform(-0.08, 0.08)
                z += 0.035 * math.sin(t * 0.9 + j * 0.7 + seed) + rng.uniform(-0.02, 0.02)
            elif j not in (0, 16):
                s += 0.28 * math.sin(t * 0.45 + j * 1.1 + seed) + rng.uniform(-0.10, 0.10)
                z += 0.025 * math.sin(t * 0.8 + seed)
            x = cx + dx * t + nx * s; y = cy + dy * t + ny * s
            row.append(M.V(x, y, z + zb))
        rows.append(row)
    def uv(p, mat):
        sc = 8.0 if mat == "g98grass" else 3.0
        return (p[0] / sc, p[1] / sc)
    for i in range(nt - 1):
        for j in range(len(prof) - 1):
            mat = "g98grass" if prof[j][2] == "grass" else "r98rbed"
            a, b, c, d = rows[i][j], rows[i][j + 1], rows[i + 1][j + 1], rows[i + 1][j]
            mb.tri(mat, a, b, c, uv(a, mat), uv(b, mat), uv(c, mat))
            mb.tri(mat, a, c, d, uv(a, mat), uv(c, mat), uv(d, mat))

def build_riverbanks():
    """Generated riverbed + pebble/grass bank models for the zone rivers (N/S) and the hand gorge river/pool."""
    riverbank_materials()
    for tag, pts, sgn in (("n", RIVER_N, 1), ("s", RIVER_S, -1)):
        mb = M.MB("spz_riverbanks_" + tag)
        segs = [p for p in pts if abs(p[1]) >= 60]
        segs = [(17.0, sgn * 69.0)] + [p for p in segs if abs(p[1]) > 69.0]
        k = 0
        for (ax, ay), (bx, by) in zip(segs[:-1], segs[1:]):
            ln = math.hypot(bx - ax, by - ay) + 6.0
            rot = math.degrees(math.atan2(bx - ax, by - ay))
            _river_segment(mb, (ax + bx) / 2.0, (ay + by) / 2.0, ln, rot, -1.45, 18.0,
                           3300 + k * 37 + (0 if tag == "n" else 1000))
            k += 1
        M.reg("spz_riverbanks_" + tag, mb)
        L["mesh"].append("Mesh.Static %s 0 0 0 0.0 scale=1.00" % M.mpath("spz_riverbanks_" + tag))
    mb = M.MB("spz_riverbanks_gorge")
    _river_segment(mb, 17.0, 0.0, 140.0, 0.0, -1.15, 18.0, 3801)
    _river_segment(mb, 80.0, 0.0, 24.0, 0.0, -1.15, 12.0, 3802)
    M.reg("spz_riverbanks_gorge", mb)
    L["mesh"].append("Mesh.Static %s 0 0 0 0.0 scale=1.00" % M.mpath("spz_riverbanks_gorge"))
    print("riverbanks: 3 riverbed/bank models (zone N/S + gorge river/pool)")

def plateau_cracks():
    """The plateau box ends at y=+-70 and the masonry wall starts at +-71: a 1 u slot the terrain now floors."""
    for sgn in (1, -1):
        box_xy(-112.0, min(sgn * 70.0, sgn * 71.0), -70.0, max(sgn * 70.0, sgn * 71.0), -1.0, PLATEAU_Z, "sp_cliff_128.png")

def borders():
    zlo, zhi = -20.0, 200.0
    a = PROXY_IN
    proxy(X0, Y1 - a - 4, X1, Y1 - a, zlo, zhi); proxy(X0, Y0 + a, X1, Y0 + a + 4, zlo, zhi)
    proxy(X0 + a, Y0, X0 + a + 4, Y1, zlo, zhi); proxy(X1 - a - 4, Y0, X1 - a, Y1, zlo, zhi)

PLUGS = []          # (x0, y0, x1, y1, top) of every cave block, for the rock cladding

def ring_top(x0, y0, x1, y1, lo, hi=CAVE_T + 1.0, sides="SNWE"):
    """Highest terrain vertex in the ring lo < dist <= hi around a rect: the top a plug block must reach.
    A block with walls on two sides only (a tunnel segment) only has to match the terrain beside those walls."""
    ii = np.arange(int((x0 - hi - X0) / CELL) - 1, int((x1 + hi - X0) / CELL) + 2)
    jj = np.arange(int((y0 - hi - Y0) / CELL) - 1, int((y1 + hi - Y0) / CELL) + 2)
    best = -1e9
    for j in jj:
        for i in ii:
            if 0 <= i < NX and 0 <= j < NY:
                vx, vy = X0 + i * CELL, Y0 + j * CELL
                if sides == "SN" and not (x0 <= vx <= x1): continue
                if sides == "WE" and not (y0 <= vy <= y1): continue
                d = float(rect_dist(vx, vy, (x0, y0, x1, y1)))
                if lo < d <= hi: best = max(best, HQ[j, i])
    return best

def plug(x0, y0, x1, y1, z, h, openings=None, t=CAVE_T, sides="SNWE"):
    """Solid block with a room hollowed out of it: floor slab, ceiling block and thick walls, all reaching the
    surrounding terrain (so the top sits flush with the slope above), walls split around openings [(a, b, height)]."""
    top = max(z + h + 1.5, math.ceil(ring_top(x0, y0, x1, y1, 0.0, sides=sides if len(sides) == 2 else "SNWE") + 0.5))
    t = CAVE_T
    PLUGS.append((x0 - (t if "W" in sides else 0), y0 - (t if "S" in sides else 0),
                  x1 + (t if "E" in sides else 0), y1 + (t if "N" in sides else 0), top))
    openings = openings or {}
    box_xy(x0, y0, x1, y1, z - 1.0, z, "sp_stone_128.png")
    box_xy(x0, y0, x1, y1, z + h, top)
    for side in sides:
        lo, hi = (x0 - t, x1 + t) if side in "SN" else (y0, y1)
        def seg(p, q, za, zb):
            if side == "S": box_xy(p, y0 - t, q, y0, za, zb)
            elif side == "N": box_xy(p, y1, q, y1 + t, za, zb)
            elif side == "W": box_xy(x0 - t, p, x0, q, za, zb)
            else: box_xy(x1, p, x1 + t, q, za, zb)
        a = lo
        for (p, q, oh) in sorted(openings.get(side, [])):
            seg(a, p, z - 1.0, top)
            seg(p, q, z + oh, top)                       # lintel over the opening, through the whole wall
            a = q
        seg(a, hi, z - 1.0, top)
    return top

def greyhorn_cave():
    """Three chambers inside the massif, entered through a trench cut into its west face."""
    z = CAVE_Z
    (ax, ay), (bx, by), hw = CAVE_TRENCH
    proxy(ax + 2, ay - hw - 3, bx - 1, ay - hw, z - 2, z + 40)      # trench sides: the cut walls are steep terrain
    proxy(ax + 2, ay + hw, bx - 1, ay + hw + 3, z - 2, z + 40)
    box_xy(136.0, 245.0, 139.0, 255.0, z - 1.0, z, "sp_stone_128.png")
    tops = []
    x0, y0, x1, y1, h = CAVE_TUNNEL
    xs = np.linspace(x0, CAVE_A[0] - CAVE_T, 7)                                      # tunnel in 6 blocks, each
    for a, b in zip(xs[:-1], xs[1:]):                                                 # only as tall as its slope
        tops.append(plug(a, y0, b, y1, z, h, sides="SN"))
    tops.append(plug(*CAVE_A[:4], z, CAVE_A[4], {"W": [(245.0, 255.0, 7.0)], "N": [(191.0, 201.0, 7.0)], "E": [(245.0, 253.0, 6.0)]}))
    tops.append(plug(CAVE_AB[0], CAVE_A[3] + CAVE_T, CAVE_AB[2], CAVE_B[1] - CAVE_T, z, CAVE_AB[4], sides="WE"))
    tops.append(plug(*CAVE_B[:4], z, CAVE_B[4], {"S": [(191.0, 201.0, 7.0)]}))
    tops.append(plug(CAVE_A[2] + CAVE_T, CAVE_AC[1], CAVE_C[0] - CAVE_T, CAVE_AC[3], z, CAVE_AC[4], sides="SN"))
    tops.append(plug(*CAVE_C[:4], z, CAVE_C[4], {"W": [(245.0, 253.0, 6.0)]}))
    light(160.0, 250.0, z + 5.0, (255, 170, 90), 0.6, 18, effect=2, corona=True)
    light(196.0, 250.0, z + 9.0, (170, 190, 255), 0.6, 24)
    light(196.0, 311.0, z + 10.0, (150, 230, 210), 0.7, 28)
    light(246.0, 249.0, z + 6.0, (120, 255, 200), 0.8, 14, corona=True)
    for kind, x, y in (("Walker", 190, 243), ("Walker", 203, 258), ("Skaarj", 205, 241),
                       ("Brute", 196, 318), ("Skaarj", 185, 302), ("Skaarj", 208, 304), ("Floater", 196, 312)):
        npc(kind, x, y, z if kind != "Floater" else z + 5.0)
    pickup("EnergyCrystal", 246, 252, z, 60); pickup("Powerup", 250, 245, z, 90); pickup("HealthVial", 183, 260, z)
    L["zone"].append("zone sound 135 233 %.1f 257 331 %.1f 1 name=spz_amb_cave ambience=GameData/Audio/Ambience/Music_Atmo_3.wav volume=1.70" % (z - 2, z + 16))
    AREA_INFO.append(("Greyhorn Cave", 196.0, 280.0, z, "three chambers inside the massif; the grotto holds the reward"))
    return tops

def choir_hall():
    """Dungeon entrance: a temple built against the NW crag - courtyard, facade, antechamber, sealed gate.
    The building stands free of the terrain (its roof is visible); the crag face rises right behind it."""
    cx, cy, z = HALL[0], HALL[1], HALL_Z
    fy = FACADE_Y
    door = (cx - 5.0, cx + 5.0)
    first = len(L["brush"])
    # nothing north of the facade line is walkable: fence it either side of the building
    proxy(cx - 120, fy + 2, cx - 14, fy + 4, z - 4, z + 90)
    proxy(cx + 14, fy + 2, cx + 120, fy + 4, z - 4, z + 90)
    # steps, two piers, lintel, cornice, buttresses
    for y0, y1, h in ((fy - 6, fy - 3, 0.9), (fy - 3, fy, 1.8)):
        box_xy(cx - 12, y0, cx + 12, y1, z - 1.0, z + h, "sp_stone_128.png")
    zf = z + 1.8
    box_xy(cx - 9, fy, door[0], fy + 6, zf, zf + 11.0, "sp_stone_128.png")
    box_xy(door[1], fy, cx + 9, fy + 6, zf, zf + 11.0, "sp_stone_128.png")
    box_xy(door[0], fy, door[1], fy + 6, zf + 8.0, zf + 11.0, "sp_stone_128.png")
    box_xy(cx - 11, fy - 1, cx + 11, fy + 6, zf + 11.0, zf + 12.5, "sp_stone_128.png")
    box_xy(cx - 14, fy - 2, cx - 9, fy + 6, z - 1.0, zf + 9.0, "sp_cliff_128.png")
    box_xy(cx + 9, fy - 2, cx + 14, fy + 6, z - 1.0, zf + 9.0, "sp_cliff_128.png")
    # antechamber behind the door, ending at a sealed gate
    room(cx - 12, fy + 6, cx + 12, HALL_BACK - 1, zf, 10.0, {"S": [(door[0], door[1], 8.0)]})
    gy = HALL_BACK - 5
    box_xy(cx - 6, gy, cx + 6, gy + 3, zf, zf + 8.0, "sp_iron.png", tile=2.0)                 # sealed gate
    for s in (-1, 1):
        box_xy(cx + s * 9 - 1, gy - 1, cx + s * 9 + 1, gy + 3, zf, zf + 9.5, "sp_stone_128.png")
        light(cx + s * 10.5, fy - 9, z + 2.5, (255, 150, 70), 0.8, 16, effect=2, corona=True)              # braziers outside
        brush(cx + s * 10.5, fy - 9, z, 1.6, 1.6, 1.6, "sp_iron.png", tile=2.0)
    light(cx, (fy + HALL_BACK) / 2, zf + 6.0, (190, 160, 255), 0.6, 18)
    # what the player sees is one textured model; the brushes above stay as its (invisible) collision
    mb = S98.brushes_to_model(L["brush"], first, "spz_choirhall", (cx, cy, 0.0),
                              {"sp_stone_128.png": "k98stone", "sp_cliff_128.png": "k98stone", "sp_iron.png": "k98iron"})
    tx0, ty0, tx1, ty1, tz0, tz1 = S98.choir_decor(mb, 0.0, fy - cy, zf, HALL_BACK - cy, np.random.RandomState(77))
    proxy(cx + tx0, cy + ty0, cx + tx1, cy + ty1, tz0, tz1)
    M.write_glb("spz_choirhall", mb)
    L["mesh"].append("Mesh.Static %s %.2f %.2f %.2f 0.0 scale=1.00" % (M.mpath("spz_choirhall"), cx, cy, 0.0))
    for kind, x, y in (("Brute", cx - 8, cy + 12), ("Brute", cx + 8, cy + 12), ("Skaarj", cx - 18, cy - 3), ("Skaarj", cx + 18, cy - 3)):
        npc(kind, x, y, z)
    pickup("Ammo", cx - 12, cy + 4, z); pickup("HealthVial", cx + 12, cy + 4, z)
    L["zone"].append("zone sound %.1f %.1f %.1f %.1f %.1f %.1f 1 name=spz_amb_choir ambience=GameData/Audio/Ambience/Music_Atmo_3.wav volume=1.50" %
                     (cx - 40, cy - 30, z - 4, cx + 40, HALL_BACK + 2, z + 24))
    L["note"].append("#   DUNGEON PORTAL SPOT: %.0f %.0f %.1f (in front of the sealed gate) - add `portal <DungeonWorld> ...` once that world exists." % (cx, gy - 2, zf))
    AREA_INFO.append(("Choir Hall (dungeon entrance)", cx, cy, z, "courtyard, temple facade and sealed antechamber against the crag"))

OUTPOST_X = 100.0                              # front line of the Greyhorn outpost (the bunkers face west, to the river)
CASCADES = [[(172.0, 206.0), (116.0, 206.0)], [(166.0, 293.0), (112.0, 293.0)]]

def greyhorn_outpost():
    """The painting's grey ruined-tech compound in front of Greyhorn Cave: two half-buried bunkers flanking the
    trench, a broken gate over it, power pylons, glowing cave mouth - and the cyan cascades off the massif."""
    models = {"spz_bunker_n": S98.build_bunker("spz_bunker_n", seed=3, broken=1),
              "spz_bunker_s": S98.build_bunker("spz_bunker_s", w=14.0, seed=4, broken=-1),
              "spz_gateway": S98.build_gateway("spz_gateway"), "spz_pylon": S98.build_pylon("spz_pylon")}
    for nm, mb in models.items(): M.write_glb(nm, mb)
    put = lambda nm, x, y, z, yaw: L["mesh"].append("Mesh.Static %s %.2f %.2f %.2f %.1f scale=1.00" % (M.mpath(nm), x, y, z, yaw))
    (ax, ay), _b, hw = CAVE_TRENCH
    for nm, y, w in (("spz_bunker_n", ay + hw + 3.0 + 8.0, 16.0), ("spz_bunker_s", ay - hw - 3.0 - 7.0, 14.0)):
        z = round(ground(OUTPOST_X, y) - 0.3, 2)
        put(nm, OUTPOST_X, y, z, 180.0)                       # local +x (the door) turned to face west
        proxy(OUTPOST_X, y - w / 2, OUTPOST_X + 12.0, y + w / 2, z - 1.0, z + 9.0)
        light(OUTPOST_X - 3.0, y, z + 4.0, (110, 230, 255), 0.7, 16, corona=True)
    gx = 112.0; gz = round(min(ground(gx, ay - 8.5), ground(gx, ay + 8.5)) - 0.2, 2)
    put("spz_gateway", gx, ay, gz, 180.0)
    for s_ in (-1, 1):
        proxy(gx - 1.6, ay + s_ * 8.5 - 1.6, gx + 1.6, ay + s_ * 8.5 + 1.6, gz - 1.0, gz + 12.0)
    for x, y in ((90.0, 214.0), (94.0, 300.0)):
        put("spz_pylon", x, y, round(ground(x, y) - 0.2, 2), 30.0)
        proxy(x - 1.7, y - 1.7, x + 1.7, y + 1.7, ground(x, y) - 1.0, ground(x, y) + 14.0)
    light(152.0, ay, CAVE_Z + 4.0, (90, 230, 255), 1.0, 22, corona=True)                     # the cave mouth glows (painting)
    # cascades: a ribbon over the terrain from high on the massif down to the bench, pool, spray and light
    for k, (p0, p1) in enumerate(CASCADES):
        prof = []
        for t in np.linspace(0.0, 1.0, 15):
            x, y = p0[0] + (p1[0] - p0[0]) * t, p0[1] + (p1[1] - p0[1]) * t
            prof.append((x - p1[0], y - p1[1], ground(x, y) - ground(*p1)))
        nm = "spz_cascade_%d" % k
        M.write_glb(nm, S98.build_cascade(nm, prof, w=9.0))
        z1 = round(ground(*p1), 2)
        put(nm, p1[0], p1[1], z1, 0.0)
        L["env"].append("ParticleEmitter mist %.1f %.1f %.1f 10 5.0 0.8 30 0.8 3.0 190 248 255 150 230 240 -0.05 6 0 0 1 0" % (p1[0], p1[1], z1 + 0.5))
        light(p1[0] - 3.0, p1[1], z1 + 3.0, (100, 230, 255), 0.6, 14, corona=True)
    AREA_INFO.append(("Greyhorn outpost", OUTPOST_X, ay, ground(OUTPOST_X, ay), "ruined tech bunkers and gate in front of the cave, cascades off the massif"))

def path_x(pts, y):
    """x of a trail polyline (running mostly along y) at height y."""
    for (ax, ay), (bx, by) in zip(pts[:-1], pts[1:]):
        if min(ay, by) <= y <= max(ay, by) and ay != by:
            return ax + (bx - ax) * (y - ay) / (by - ay)
    return pts[-1][0]

def gorge_walls():
    """The gorge's outer masonry walls (hand-authored, split at the river mouths) as the painting's ruined tech:
    stained concrete panels with broken tops, buttresses with light strips, a metal rail, sagging cables and rubble
    at the foot.  The brushes stay as the collision (edit_hand_lines flags them 16)."""
    rng = np.random.RandomState(2701)
    a = (-112.0 + MOUTH_WALL[0]) / 2; wa = MOUTH_WALL[0] + 112.0
    b = (MOUTH_WALL[1] + 112.0) / 2; wb = 112.0 - MOUTH_WALL[1]
    for y in (72.0, -72.0):
        inward = -1.0 if y > 0 else 1.0                                   # towards the gorge floor (y = 0)
        for k, (cx, w) in enumerate(((a, wa), (b, wb))):
            mb = M.MB("tmp"); x0, x1 = cx - w / 2, cx + w / 2
            # concrete panels, 6-9 wide, tops broken at different heights
            x = x0
            while x < x1 - 0.5:
                pw = min(rng.uniform(6.0, 9.0), x1 - x); top = 11.0 - (rng.uniform(0, 4.5) if rng.rand() < 0.4 else rng.uniform(0, 0.6))
                S98.cube(mb, "t98conc", x, -1.0, -1.5, x + pw - 0.08, 1.0, top)
                if top > 9.5:                                             # intact panel: cap rail
                    S98.cube(mb, "t98metal", x, -1.15, top, x + pw - 0.08, 1.15, top + 0.35)
                else:                                                     # broken: jagged chunks on top, rebar
                    for j in range(3):
                        cx_ = x + rng.uniform(0.5, pw - 0.5)
                        S98.cube(mb, "t98conc", cx_ - 0.7, -0.9, top, cx_ + 0.7, 0.9, top + rng.uniform(0.3, 1.2), yaw=rng.uniform(-20, 20), pivot=(cx_, 0))
                    for j in range(3):
                        rx = x + rng.uniform(0.4, pw - 0.4)
                        A98.trunk(mb, "t98metal", [M.V(rx, rng.uniform(-0.5, 0.5), top - 0.3), M.V(rx + rng.uniform(-0.6, 0.6), rng.uniform(-0.6, 0.6), top + rng.uniform(0.8, 2.0))],
                                  [0.05, 0.04], sides=4)
                x += pw
            # buttresses on the gorge side every ~14 u, a glowing strip on each
            for bx in np.arange(x0 + 5.0, x1 - 3.0, 14.0):
                d0, d1 = (-1.0 - 1.8, -1.0) if inward < 0 else (1.0, 1.0 + 1.8)
                S98.cube(mb, "t98conc", bx - 0.9, d0, -1.5, bx + 0.9, d1, 9.5)
                S98.cube(mb, "t98metal", bx - 1.0, d0 - 0.1, 9.5, bx + 1.0, d1 + 0.1, 10.0)
                gy = d0 - 0.02 if inward < 0 else d1 + 0.02
                S98.cube(mb, "t98glow", bx - 0.25, min(gy, gy + 0.04 * inward), 1.0, bx + 0.25, max(gy, gy + 0.04 * inward), 8.0)
            # sagging cable runs between buttresses, rubble at the foot
            for bx in np.arange(x0 + 5.0, x1 - 17.0, 14.0):
                yy = (-1.25 if inward < 0 else 1.25)
                pts = [M.V(bx + t * 14.0, yy, 7.6 - 1.4 * math.sin(math.pi * t)) for t in np.linspace(0, 1, 7)]
                A98.trunk(mb, "t98metal", pts, [0.08] * len(pts), sides=4, vrep=0.5)
            for j in range(int(w / 6)):
                rx = rng.uniform(x0 + 1, x1 - 1); ry = inward * rng.uniform(1.6, 3.4)
                S98.cube(mb, "t98conc", rx - 0.7, ry - 0.5, -0.6, rx + 0.7, ry + 0.5, rng.uniform(0.2, 0.9), yaw=rng.uniform(0, 90), pivot=(rx, ry))
            A98.project_uv(mb, ["t98conc", "t98metal"], 0.125)
            nm = "spz_gorgewall_%s_%d" % ("n" if y > 0 else "s", k)
            out = M.MB(nm); out.merge(mb)
            M.write_glb(nm, out)
            L["mesh"].append("Mesh.Static %s %.2f %.2f %.2f 0.0 scale=1.00" % (M.mpath(nm), 0.0, y, 0.0))

def grove_gate():
    """Pandora Grove's entrance: giant flared-root trees lean in over the north path until their crowns close into a
    canopy tunnel hung with glowing vines; mossy ruins and stone arches frame it; bioluminescent veins in the bark,
    luminous mushrooms, crystals and cyan-green ferns line the path; god-ray sheets, spores and baked shade give it
    depth.  At the far end of the glade stands the portal gate to the Pandorian forest (travel: later)."""
    rng = np.random.RandomState(2601)
    road = dict(TRAILS)["spz_road_grove"]
    meshes = {}
    for k, (sd, sc) in enumerate(((2611, 1.15), (2612, 1.0), (2613, 1.25))):
        meshes["spz_gate_tree_%d" % k] = A98.build_ancient98("spz_gate_tree_%d" % k, sd, sc, vines=6, lean_to=(7.5, rng.uniform(-1, 1)),
                                                             bark="b98gbarkglow", vine_len=(8, 16))
    meshes["spz_gate_arch"] = S98.build_stone_arch98("spz_gate_arch", 2621, span=9.0, h=8.0, w=1.3, depth=1.6)
    meshes["spz_gate_arch_small"] = S98.build_stone_arch98("spz_gate_arch_small", 2622, span=4.0, h=4.8, w=0.9, depth=1.0, broken=True)
    pil = {}
    for k in range(3):
        meshes["spz_gate_pillar_%d" % k], pil[k] = S98.build_ruin_pillar98("spz_gate_pillar_%d" % k, 2631 + k, h=rng.uniform(3.5, 6.5),
                                                                          broken=(k != 1))
    meshes["spz_portal_gate"] = S98.build_trilithon_portal98("spz_portal_gate", 2641)
    M.MESHES.update(meshes)
    for k in range(3): M.LOD_MESHES["spz_gate_tree_%d" % k] = A98.build_impostor98("spz_gate_tree_%d_lod" % k, "i98gtree", 38, 36)
    M.LOD_DROP.update({"spz_glowcap", "spz_gfern", "spz_gtuft", "spz_crys_a", "spz_crys_b"})
    M.LOD_DIST["spz_b_gate"] = 90.0
    M.BATCH = (("spz_b_gate", tuple(meshes) + ("spz_glowcap", "spz_gfern", "spz_gtuft", "spz_curls", "spz_crys_a", "spz_crys_b"), 200.0, 0.0),)
    # 1. the canopy tunnel: three pairs of leaning giants
    for i, y in enumerate((-211.0, -231.0, -251.0)):
        px = path_x(road, y)
        for side in (-1, 1):
            x = px + side * rng.uniform(10.5, 12.5); yy = y + rng.uniform(-2.5, 2.5)
            m = "spz_gate_tree_%d" % ((i + (side > 0)) % 3)
            gplace(m, x, yy, 0.0 if side < 0 else 180.0, 1.0, z=ground(x, yy) - 0.6)   # leans +x; turned for the east side
            trunk_proxy(x, yy, ground(x, yy), 3.1, 12.0)
            for k in range(3):                                           # crystals and glow fungi in the root flare
                a = rng.uniform(0, 2 * math.pi); r = rng.uniform(3.5, 6.0)
                cx_, cy_ = x + math.cos(a) * r, yy + math.sin(a) * r
                if abs(cx_ - px) < 3.5: continue
                gplace(rng.choice(["spz_crys_a", "spz_crys_b", "spz_glowcap"]), cx_, cy_, rng.uniform(0, 360), rng.uniform(0.9, 1.5), z=ground(cx_, cy_))
    # 2. stone arch over the path where the tunnel begins, ruined arches and pillars beside it
    ya = -203.0; pxa = path_x(road, ya); za = min(ground(pxa - 6, ya), ground(pxa + 6, ya)) - 0.4
    gplace("spz_gate_arch", pxa, ya, 0.0, 1.0, z=za)
    for sx in (-1, 1):
        x0 = pxa + sx * 4.5; x1 = pxa + sx * (4.5 + 1.3)
        proxy(min(x0, x1), ya - 0.8, max(x0, x1), ya + 0.8, za - 1.0, za + 7.5)
    for x, y, yaw in ((-806.0, -222.0, 90.0), (-769.0, -244.0, 80.0)):
        gplace("spz_gate_arch_small", x, y, yaw, 1.0, z=ground(x, y) - 0.3)
    for i, (dx, y) in enumerate(((-7.5, -207.0), (7.8, -216.0), (-8.2, -238.0), (8.0, -243.0), (-7.0, -257.0), (7.4, -199.0))):
        px = path_x(road, y); x = px + dx; k = i % 3
        gplace("spz_gate_pillar_%d" % k, x, y, rng.uniform(0, 360), 1.0, z=ground(x, y) - 0.3)
        trunk_proxy(x, y, ground(x, y), 0.95, pil[k])
    # 3. bioluminescent edging along the path
    for y in np.arange(-260.0, -197.0, 2.2):
        px = path_x(road, y)
        for side in (-1, 1):
            if rng.rand() < 0.35: continue
            x = px + side * rng.uniform(2.6, 5.5)
            kind = rng.choice(["spz_glowcap", "spz_gfern", "spz_gtuft", "spz_curls", "spz_gfern"])
            gplace(kind, x, y + rng.uniform(-1, 1), rng.uniform(0, 360), rng.uniform(0.9, 1.6), z=ground(x, y))
    M.batch_plants()
    L["mesh"].extend(M.WORLD_LINES["mesh"]); M.WORLD_LINES["mesh"].clear()
    # 4. mossy forest floor under the canopy (terrain-following cut-out patches, off the path itself)
    pools = []
    for y in np.arange(-258.0, -199.0, 6.0):
        px = path_x(road, y)
        for side in (-1, 1): pools.append((px + side * rng.uniform(6.5, 10.0), y + rng.uniform(-2, 2), rng.uniform(5.0, 7.5)))
    gx0, gy0 = path_x(road, -230.0), -230.0
    M.write_glb("spz_gate_moss", A98.build_shade_pools("spz_gate_moss", pools, ground, (gx0, gy0, 0.0), mat="f98moss", lift=0.05))
    L["mesh"].append("Mesh.Static %s %.2f %.2f %.2f 0.0 scale=1.00 maxdist=220" % (M.mpath("spz_gate_moss"), gx0, gy0, 0.0))
    # 5. god rays through the canopy: translucent, unlit, two-sided and NOT solid (SURF_NO_BSP_CUTS)
    ray_flags = (1 << 7) | (1 << 10) | (1 << 11) | (1 << 28)
    tex = "GameData/Worlds/Sektor_01_SilentPines/oztex/spz98_godray_256.png"
    for k in range(7):
        y = rng.uniform(-255.0, -205.0); px = path_x(road, y); x = px + rng.uniform(-5.0, 5.0)
        zb = ground(x, y) + 0.5; h = rng.uniform(17.0, 23.0); wd = rng.uniform(4.0, 7.0)
        L["brush"].append("add box %.2f %.2f %.2f 0.06 %.2f %.2f %.1f texPath=%s texScaleU=0.0625 texScaleV=0.0625 flags=%d surfAlpha=%.2f"
                          % (x, y, zb + h / 2, h, wd, rng.uniform(-40, 40), tex, ray_flags, rng.uniform(0.5, 0.65)))
    # 6. spores, low mist and two soft cyan-emerald lights
    for y in (-210.0, -232.0, -252.0):
        px = path_x(road, y); z = ground(px, y)
        L["env"].append("ParticleEmitter fly %.1f %.1f %.1f 6 6 0.25 30 0.22 0.1 150 255 210 210 255 170 -0.01 8 0 0 1 0" % (px, y, z + 2.5))
        L["env"].append("ParticleEmitter mist %.1f %.1f %.1f 3 5.0 0.7 22 0.6 3.0 116 172 152 84 150 134 -0.05 5 0 0 1 0" % (px, y, z + 0.2))
        L["env"].append("ParticleEmitter mist %.1f %.1f %.1f 3 7.0 0.4 40 1.4 3.6 24 66 60 8 28 28 0.0 6 0 0 1 0 glow=1" % (px, y, z + 1.2))
    for y, c in ((-220.0, (110, 255, 200)), (-246.0, (90, 230, 255))):
        px = path_x(road, y); light(px, y, ground(px, y) + 3.0, c, 0.75, 18, corona=True)
    AREA_INFO.append(("Pandora Grove gateway", gx0, gy0, ground(gx0, gy0), "canopy tunnel of leaning giants, ruins and arches on the north path"))
    # 7. portal gate to the Pandorian forest (the trip itself comes later: a trigger marks the spot)
    qx, qy = PORTAL; qz = ground(qx, qy)
    M.write_glb("spz_portal_gate", meshes["spz_portal_gate"])
    L["mesh"].append("Mesh.Static %s %.2f %.2f %.2f 0.0 scale=1.00" % (M.mpath("spz_portal_gate"), qx, qy, qz - 0.2))
    for sx in (-1, 1):
        x0, x1 = (qx + 3.5, qx + 5.1) if sx > 0 else (qx - 5.1, qx - 3.5)
        proxy(x0, qy - 1.0, x1, qy + 1.0, qz - 1.5, qz + 10.8)
    portal_flags = (1 << 7) | (1 << 10) | (1 << 11) | (1 << 18) | (1 << 19) | (1 << 28)
    L["brush"].append("add box %.2f %.2f %.2f 7.0 8.8 0.12 0 texPath=GameData/Worlds/Sektor_01_SilentPines/oztex/spz98_portal_256.png "
                      "texScaleU=0.0625 texScaleV=0.0625 flags=%d panU=0.03 panV=0.08 surfAlpha=0.85" % (qx, qy, qz + 4.4, portal_flags))
    light(qx, qy + 2.5, qz + 4.0, (90, 255, 210), 1.0, 22, corona=True)
    L["env"].append("ParticleEmitter fly %.1f %.1f %.1f 6 4 0.25 30 0.22 0.1 150 255 220 220 255 200 -0.01 8 0 0 1 0" % (qx, qy + 1.0, qz + 3.0))
    L["entity"].append("trigger Trigger_PandoraPortal %.1f %.1f %.1f %.1f %.1f %.1f" % (qx - 3.4, qy - 1.2, qz, qx + 3.4, qy + 1.2, qz + 8.5))
    L["note"].append("#   PANDORA PORTAL: gate at %.0f %.0f %.1f, trigger Trigger_PandoraPortal - add `portal PandorianForest ...` once that world exists." % (qx, qy, qz))
    AREA_INFO.append(("Pandora portal gate", qx, qy, qz, "standing-stone gate with a swirling portal, to the Pandorian forest (travel later)"))

def bank_spots(pts, near, n, off=16.5, step=7.0):
    """n points on the flat river banks (z 0) around `near`, alternating sides."""
    best = None
    for (ax, ay), (bx, by) in zip(pts[:-1], pts[1:]):
        vx, vy = bx - ax, by - ay; L2 = vx * vx + vy * vy
        t = max(0.0, min(1.0, ((near[0] - ax) * vx + (near[1] - ay) * vy) / L2))
        px, py = ax + t * vx, ay + t * vy; d = math.hypot(near[0] - px, near[1] - py)
        if best is None or d < best[0]: best = (d, px, py, vx / math.sqrt(L2), vy / math.sqrt(L2))
    _, px, py, ux, uy = best
    out = []
    for k in range(n):
        a = (k // 2 - (n - 1) / 4.0) * step; side = 1 if k % 2 == 0 else -1
        out.append((px + ux * a - uy * off * side, py + uy * a + ux * off * side))
    return out

def enemy_areas():
    for name, c, r, enemies, picks, blurb in AREAS:
        z = round(ground(*c), 2)
        for (dx, dy), kind in zip(ring(len(enemies), r * 0.45, 0.4), enemies):
            npc(kind, c[0] + dx, c[1] + dy, z + (5.0 if kind == "Floater" else 0.0))
        for (dx, dy), kind in zip(ring(len(picks), r * 0.15, 1.1), picks):
            pickup(kind, c[0] + dx, c[1] + dy, z)
        AREA_INFO.append((name, c[0], c[1], z, blurb))
    for name, c, enemies, picks, blurb in FORDS:
        pts = RIVER_N if c[1] > 0 else RIVER_S
        spots = bank_spots(pts, c, len(enemies) + len(picks))
        for (x, y), kind in zip(spots, enemies): npc(kind, x, y, 0.0)
        for (x, y), kind in zip(spots[len(enemies):], picks): pickup(kind, x, y, 0.0)
        AREA_INFO.append((name, c[0], c[1], 0.0, blurb))

TRAILS = [
    ("spz_road_west", [(-92, 0), (-112, 0), (-130, 1), (-180, 6), (-250, 18), (-330, 30), (-420, 26), (-500, 20)]),
    ("spz_road_north", [(-500, 20), (-480, 120), (-450, 220), (-430, 290), (-520, 318), (-640, 326), (-740, 330), (-740, 351)]),
    ("spz_road_sw", [(-500, 20), (-540, -90), (-580, -190), (-600, -280)]),
    ("spz_road_far", [(-500, 20), (-640, -10), (-760, -45), (-840, -60)]),
    ("spz_road_cave", [(-250, 18), (-200, 120), (-120, 172), (-50, 205), (0, 228), (34, 236), (75, 247), (105, 250), (136, 250)]),
    ("spz_road_south", [(-180, 6), (-190, -110), (-120, -170), (-50, -230), (2, -275), (60, -250), (150, -200), (280, -170), (420, -160)]),
    ("spz_road_crater", [(420, -160), (300, -60), (200, -10), (150, -2), (128, 0)]),
    ("spz_road_grove", [(-760, -45), (-768, -110), (-782, -175), (-786, -225), (-790, -262), (-791, -300), (-786, -322)]),
    ("spz_road_grove_e", [(-786, -322), (-748, -316), (-700, -300), (-650, -288), (-600, -280)]),
    ("spz_road_mouth_n", [(28, 64), (28, 78), (33, 95), (37, 130), (51, 170), (52, 222)]),
    ("spz_road_mouth_s", [(5, -64), (5, -78), (1, -100), (1, -125), (-12, -160), (-24, -200), (-17, -255), (-15, -268)]),
]


# ================================================================================================================
# PANDORA GROVE
# ================================================================================================================
def tex_vine(w=16, h=32, seed=91):
    X, Y = M.grid(w, h)
    rgb = M.colorize(0.6 * Y + 0.4 * M.fbm_at(X, Y, 3, 6, 2, seed), [(0, (16, 96, 92)), (0.6, (44, 190, 170)), (1, (120, 250, 220))])
    rng = np.random.RandomState(seed); ys, xs = rng.randint(0, h, 26), rng.randint(0, w, 26)
    rgb[ys, xs] = np.array([200, 255, 240]) / 255.0
    return M.ps1(rgb, dither=False)

def tex_flat(c0, c1, n=16, seed=92):
    return M.ps1(M.colorize(M.fbm(n, n, 3, 3, 2, seed), [(0, c0), (1, c1)]), dither=False)

GROVE_TEX = {
    "spz_gleaf_64.png": lambda: SP.tex_leafy(64, 71, ((46, 98, 36), (84, 152, 54), (152, 204, 88))),
    "spz_gleaf2_64.png": lambda: SP.tex_leafy(64, 72, ((58, 94, 30), (106, 150, 50), (176, 200, 92))),
    "spz_gfern_32.png": lambda: SP.tex_leafy(32, 81, ((18, 84, 96), (40, 168, 168), (134, 242, 230))),
    "spz_vine.png": tex_vine,
    "spz_glow.png": lambda: tex_flat((70, 220, 210), (210, 255, 250)),
    "spz_purple.png": lambda: tex_flat((110, 56, 196), (226, 170, 255), seed=93),
}
M.MATS.update({
    "gleaf": ("spz_gleaf_64.png", (1, 1, 1, 1), "OPAQUE", False),
    "gleaf2": ("spz_gleaf2_64.png", (1, 1, 1, 1), "OPAQUE", False),
    "gfern": ("spz_gfern_32.png", (1, 1, 1, 1), "OPAQUE", True),
    "gvine": ("spz_vine.png", (1, 1, 1, 1), "OPAQUE", True),
    "gglow": ("spz_glow.png", (1, 1, 1, 1), "OPAQUE", True),
    "gpurple": ("spz_purple.png", (1, 1, 1, 1), "OPAQUE", True),
})

def remap(mb, mapping):
    out = M.MB(mb.name)
    for mat, (P, N, U) in mb.sub.items():
        P2, N2, U2 = out._s(mapping.get(mat, mat)); P2 += P; N2 += N; U2 += U
    return out

def flip_z(mb):
    """Mirror through z=0, keeping triangles facing outwards."""
    out = M.MB(mb.name); m = np.array([1.0, 1.0, -1.0])
    for mat, (P, N, U) in mb.sub.items():
        P2, N2, U2 = out._s(mat)
        for k in range(0, len(P), 3):
            for j in (0, 2, 1):
                P2.append(P[k + j] * m); N2.append(N[k + j] * m); U2.append(U[k + j])
    return out

def vine(mb, top, length, w, rng, segs=3):
    """Hanging glowing vine: a crossed pair of strips with a little sway."""
    pts = [np.array(top, float)]
    for i in range(segs):
        pts.append(pts[-1] + np.array([rng.uniform(-0.3, 0.3), rng.uniform(-0.3, 0.3), -length / segs]))
    for ax in (np.array([w, 0, 0]), np.array([0, w, 0])):
        for i in range(segs):
            a, b = pts[i], pts[i + 1]
            mb.quad("gvine", a - ax, b - ax * 0.7, b + ax * 0.7, a + ax, (0, i / segs), (1, (i + 1) / segs))

def build_ancient(name, seed, s=1.0, vines=3):
    """The grove's great trees: flared roots, a twisting trunk, a broad canopy hung with glowing vines."""
    mb = M.MB(name); rng = np.random.RandomState(seed); V = M.V
    M.tube(mb, "bark", V(0, 0, -0.6), V(0, 0, 14 * s), 2.6 * s, 1.9 * s, sides=9)
    M.tube(mb, "bark", V(0, 0, 13.4 * s), V(0.9 * s, 0.5 * s, 20 * s), 1.95 * s, 1.3 * s, sides=9)
    for k in range(7):
        a = 2 * math.pi * k / 7 + rng.uniform(-0.2, 0.2)
        M.tube(mb, "bark", V(math.cos(a) * 1.3 * s, math.sin(a) * 1.3 * s, 3.2 * s),
               V(math.cos(a) * 5.8 * s, math.sin(a) * 5.8 * s, -0.5), 1.15 * s, 0.35 * s, sides=6)
    blobs = []
    for k in range(6):
        a = 2 * math.pi * k / 6 + rng.uniform(-0.3, 0.3); h = rng.uniform(15, 19) * s; L = rng.uniform(7, 10) * s
        end = V(math.cos(a) * L, math.sin(a) * L, h + rng.uniform(4, 7) * s)
        M.tube(mb, "bark", V(math.cos(a) * 0.5 * s, math.sin(a) * 0.5 * s, h), end, 0.95 * s, 0.4 * s, sides=6)
        blobs.append((end, rng.uniform(5.0, 6.5) * s))
    for k in range(3):
        blobs.append((V(rng.uniform(-2, 2) * s, rng.uniform(-2, 2) * s, rng.uniform(25, 28) * s), rng.uniform(6.5, 7.5) * s))
    for k, (c, r) in enumerate(blobs):
        M.rock(mb, "gleaf", c, r, 0.55, seed * 10 + k, 1, False)
        for j in range(vines):
            a = rng.uniform(0, 2 * math.pi); rr = rng.uniform(0.3, 0.85) * r
            vine(mb, c + np.array([math.cos(a) * rr, math.sin(a) * rr, -r * 0.3]), rng.uniform(4, 13) * s, 0.22 * s, rng)
    return mb

def build_oak(name, seed, s=1.0, mat="gleaf2"):
    """Round broadleaf tree for the meadow around the grove."""
    mb = M.MB(name); rng = np.random.RandomState(seed); V = M.V
    M.tube(mb, "bark", V(0, 0, -0.3), V(0, 0, 6 * s), 0.6 * s, 0.42 * s, sides=7)
    for k in range(3):
        a = 2 * math.pi * k / 3 + rng.uniform(-0.4, 0.4)
        M.tube(mb, "bark", V(0, 0, 4.5 * s), V(math.cos(a) * 2.4 * s, math.sin(a) * 2.4 * s, 7.5 * s), 0.35 * s, 0.18 * s, sides=5)
    for k in range(5):
        a = rng.uniform(0, 2 * math.pi); r = rng.uniform(0.6, 2.4) * s
        M.rock(mb, mat, V(math.cos(a) * r, math.sin(a) * r, rng.uniform(7.5, 10) * s), rng.uniform(2.4, 3.3) * s, 0.8, seed * 10 + k, 1, False)
    return mb

def build_island(name, seed, r):
    """Floating rock: flat grassy top at z=0, a rock body hanging below, a small tree and trailing roots."""
    rng = np.random.RandomState(seed); V = M.V
    body = M.MB("tmp"); M.rock(body, "stone", V(0, 0, 0), r, 1.3, seed, 1, True)
    mb = M.MB(name); mb.merge(flip_z(body), offset=(0, 0, -0.455 * r))
    n = 10
    for k in range(n):
        a0, a1 = 2 * math.pi * k / n, 2 * math.pi * (k + 1) / n
        mb.tri("grass", V(0, 0, 0.08), V(math.cos(a0) * r * 0.85, math.sin(a0) * r * 0.85, 0.08),
               V(math.cos(a1) * r * 0.85, math.sin(a1) * r * 0.85, 0.08))
    mb.merge(build_oak("tmp", seed + 7, s=min(0.5, r / 8.0), mat="gleaf"), offset=(rng.uniform(-0.3, 0.3) * r, rng.uniform(-0.3, 0.3) * r, 0.0))
    for k in range(7):                                       # greenery over the rim: the island reads green from below
        a = 2 * math.pi * k / 7 + rng.uniform(-0.2, 0.2)
        M.rock(mb, "gleaf", V(math.cos(a) * r * 0.82, math.sin(a) * r * 0.82, 0.1), r * rng.uniform(0.28, 0.4), 0.7, seed * 10 + k, 1, False)
    for k in range(6):
        a = rng.uniform(0, 2 * math.pi); rr = rng.uniform(0.2, 0.6) * r
        vine(mb, V(math.cos(a) * rr, math.sin(a) * rr, -0.7 * r), rng.uniform(2.5, 6.0), 0.16, rng, segs=2)
    return mb

def build_curls(name, seed):
    """Glowing fiddlehead spirals."""
    mb = M.MB(name); rng = np.random.RandomState(seed); V = M.V
    for k in range(5):
        a = rng.uniform(0, 2 * math.pi); r = rng.uniform(0, 0.6); x, y = math.cos(a) * r, math.sin(a) * r
        h = rng.uniform(0.9, 1.8); face = rng.uniform(0, 2 * math.pi); d = np.array([math.cos(face), math.sin(face), 0.0])
        pts = [V(x, y, 0)]
        for i in range(1, 15):
            t = i / 14.0
            if t < 0.45: pts.append(V(x, y, h * t / 0.45))
            else:
                th = (t - 0.45) / 0.55 * 1.7 * 2 * math.pi; rho = 0.38 * (1 - (t - 0.45) / 0.55 * 0.8)
                c = V(x, y, h) + d * 0.38 - V(0, 0, 0.38)
                pts.append(c + d * (-math.cos(th) * rho) + V(0, 0, math.cos(th - math.pi / 2) * 0 + math.sin(th + math.pi / 2) * rho))
        for i in range(len(pts) - 1):
            M.tube(mb, "gglow", pts[i], pts[i + 1], 0.07 * (1 - i / 18.0), 0.07 * (1 - (i + 1) / 18.0), sides=4)
    return mb

def gplace(mesh, x, y, yaw=0.0, scale=1.0, z=None):
    zz = ground(x, y) if z is None else z
    M.WORLD_LINES["mesh"].append("Mesh.Static %s %.2f %.2f %.2f %.1f scale=%.2f" % (M.mpath(mesh), x, y, zz, yaw, scale))

def trunk_proxy(x, y, z, r, h):
    # starts 1.5 below the ground: on a bank or slope the cylinder must not leave a gap under its downhill side
    L["brush"].append("add cyl %.2f %.2f %.2f %.2f %.2f %.2f 8 0 flags=16" % (x, y, z + h, r, r, h + 1.5))

def pandora_grove():
    import glob
    for old in glob.glob(os.path.join(M.MODELDIR, "spz_b_*.glb")):        # batches from an earlier layout
        try: os.remove(old)
        except OSError: pass
    for fn, f in GROVE_TEX.items(): M.save_png(os.path.join(SP.TEXDIR, fn), f())
    meshes = {
        "spz_ancient_a": A98.build_ancient98("spz_ancient_a", 11, 1.35, 6), "spz_ancient_b": A98.build_ancient98("spz_ancient_b", 12, 1.35, 6),
        "spz_gtree_a": A98.build_ancient98("spz_gtree_a", 13, 0.55, 2), "spz_gtree_b": A98.build_ancient98("spz_gtree_b", 14, 0.6, 2),
        "spz_oak_a": A98.build_oak98("spz_oak_a", 21), "spz_oak_b": A98.build_oak98("spz_oak_b", 22, 1.25),
        "spz_oak_c": A98.build_oak98("spz_oak_c", 23, 0.8),
        "spz_curls": A98.build_plant98("spz_curls", "c98curl", 1.4, 1.5, 2, 31),
        "spz_gfern": A98.build_plant98("spz_gfern", "c98fern", 2.2, 1.7, 3, 44),
        "spz_gtuft": A98.build_plant98("spz_gtuft", "c98tuft", 1.3, 1.1, 3, 51),
        "spz_glowcap": A98.build_mush98("spz_glowcap", 61),
        "spz_gbloom": A98.build_plant98("spz_gbloom", "c98bloom", 1.2, 1.0, 2, 71),
        "spz_grass": A98.build_plant98("spz_grass", "c98grass", 1.2, 0.8, 3, 77), "spz_flowers": M.build_flowers("spz_flowers", 9),
    }
    for i, (_x, _y, _h, r, sd) in enumerate(GROVE_ISLANDS):
        meshes["spz_island_%d" % i] = A98.build_island98("spz_island_%d" % i, sd, r)
    M.MESHES.update(meshes)
    # distance LOD: trees become painted crossed cards, small plants drop out
    for k, (w, h) in {"spz_ancient_a": (46, 46.3), "spz_ancient_b": (46, 46.3), "spz_gtree_a": (19.2, 20), "spz_gtree_b": (20.5, 21.3)}.items():
        M.LOD_MESHES[k] = A98.build_impostor98(k + "_lod", "i98gtree", w, h)
    for k, sc in (("spz_oak_a", 1.0), ("spz_oak_b", 1.25), ("spz_oak_c", 0.8)):
        M.LOD_MESHES[k] = A98.build_impostor98(k + "_lod", "i98oak", 12.1 * sc, 13.0 * sc)
    M.LOD_DIST["spz_b_gtree"] = 70.0
    M.BATCH = (
        ("spz_b_gtree", tuple(k for k in meshes if k.startswith(("spz_ancient", "spz_gtree", "spz_oak", "spz_island"))), 120.0, 0.0),
        ("spz_b_gplant", ("spz_curls", "spz_gfern", "spz_gtuft", "spz_glowcap", "spz_gbloom", "spz_grass", "spz_flowers"), 48.0, 80.0),
    )
    gx, gy, z = GROVE[0], GROVE[1], GROVE_Z
    rng = np.random.RandomState(1995)
    path = []
    for name, pts in TRAILS:
        if name.startswith("spz_road_grove"):
            for (ax, ay), (bx, by) in zip(pts[:-1], pts[1:]):
                for t in np.linspace(0, 1, 12): path.append((ax + (bx - ax) * t, ay + (by - ay) * t))
    path = np.array(path)
    used = []                                               # (x, y, r) of solid things
    def ok(x, y, r, pad=3.0):
        if GATE_BOX[0] - r < x < GATE_BOX[2] + r and GATE_BOX[1] - r < y < GATE_BOX[3] + r: return False
        if math.hypot(x - PORTAL[0], y - PORTAL[1]) < r + 12.0: return False
        if float(np.min(np.hypot(path[:, 0] - x, path[:, 1] - y))) < r + pad: return False
        return all(math.hypot(x - ux, y - uy) > r + ur for ux, uy, ur in used)
    # the two great trees frame the trail where it enters the bowl; the glade lies behind them
    for mesh, x, y, yaw in (("spz_ancient_a", gx - 19, gy + 52, 20.0), ("spz_ancient_b", gx + 17, gy + 44, 200.0)):
        gplace(mesh, x, y, yaw); trunk_proxy(x, y, ground(x, y), 3.6, 19.0); used.append((x, y, 10.0))
        light(x + 3 * (1 if x > gx else -1), y - 6, ground(x, y) + 4.0, (90, 230, 210), 0.8, 22, corona=True)
    # smaller vine trees in a ring round the glade
    for k in range(9):
        a = 2 * math.pi * k / 9 + rng.uniform(-0.2, 0.2); r = rng.uniform(30, 48)
        x, y = gx + math.cos(a) * r, gy + math.sin(a) * r
        if not ok(x, y, 5.0): continue
        gplace(rng.choice(["spz_gtree_a", "spz_gtree_b"]), x, y, rng.uniform(0, 360)); trunk_proxy(x, y, ground(x, y), 1.5, 9.0); used.append((x, y, 5.0))
    # broadleaf trees on the meadow and the hills around the bowl, thicker on the hills (they hide the grove)
    n = 0
    while n < 46:
        a = rng.uniform(0, 2 * math.pi); r = rng.uniform(62, 150); x, y = gx + math.cos(a) * r, gy + math.sin(a) * r
        if not (X0 + PROXY_IN + 8 < x and Y0 + PROXY_IN + 8 < y): continue
        if r < 115 and rng.rand() < 0.35: continue
        if not ok(x, y, 3.5, 4.0): continue
        gplace(rng.choice(["spz_oak_a", "spz_oak_b", "spz_oak_c"]), x, y, rng.uniform(0, 360)); trunk_proxy(x, y, ground(x, y), 0.6, 6.0)
        used.append((x, y, 3.5)); n += 1
    # floating islands over the glade and the entrance
    for i, (x, y, h, r, _sd) in enumerate(GROVE_ISLANDS):
        gplace("spz_island_%d" % i, x, y, rng.uniform(0, 360), z=z + h)
    light(gx - 10, gy + 14, z + 16.0, (120, 240, 220), 0.7, 26)
    light(gx + 2, gy - 6, z + 5.0, (90, 230, 210), 0.9, 24, corona=True)
    # glowing undergrowth in the bowl, meadow grass and flowers on the way in
    for mesh, count, r0, r1, sc in (("spz_gfern", 70, 6, 56, (1.0, 1.7)), ("spz_curls", 40, 6, 52, (0.9, 1.5)),
                                    ("spz_gtuft", 60, 6, 56, (1.2, 2.0)), ("spz_glowcap", 34, 6, 54, (1.0, 1.8)),
                                    ("spz_gbloom", 50, 10, 60, (1.0, 1.4)), ("spz_grass", 420, 30, 150, (1.0, 1.8)),
                                    ("spz_flowers", 160, 30, 150, (1.0, 1.5))):
        k = tries = 0
        while k < count and tries < count * 30:
            tries += 1
            a = rng.uniform(0, 2 * math.pi); r = r0 + (r1 - r0) * math.sqrt(rng.rand()); x, y = gx + math.cos(a) * r, gy + math.sin(a) * r
            if not (X0 + PROXY_IN + 4 < x and Y0 + PROXY_IN + 4 < y): continue
            if float(np.min(np.hypot(path[:, 0] - x, path[:, 1] - y))) < 2.6: continue
            if any(math.hypot(x - ux, y - uy) < ur * 0.6 for ux, uy, ur in used): continue
            gplace(mesh, x, y, rng.uniform(0, 360), rng.uniform(*sc)); k += 1
    # No painted shadow pools under the trees: the baked lightmap shades the ground.  The old cut-out leaf discs
    # (spz_grove_shade) doubled that shade, read as flat bushes and flickered against the terrain 7 cm below them.
    M.batch_plants()
    L["mesh"].extend(M.WORLD_LINES["mesh"]); M.WORLD_LINES["mesh"].clear()
    # mist pooled in the bowl, fireflies
    for dx, dy in ((-20, 20), (18, 10), (-6, -22), (24, -18), (-30, -8), (2, 34), (-36, 22), (30, 30)):
        L["env"].append("ParticleEmitter mist %.1f %.1f %.1f 4 6.0 0.7 26 0.6 3.0 120 176 158 84 150 136 -0.05 6 0 0 1 0" % (gx + dx, gy + dy, z + 0.2))
        L["env"].append("ParticleEmitter mist %.1f %.1f %.1f 4 7.0 0.4 40 1.6 4.0 26 70 62 8 30 30 0.0 8 0 0 1 0 glow=1" % (gx + dx, gy + dy, z + 1.2))
    for dx, dy, hz in ((-10, 30, 3.0), (12, 2, 2.5), (-24, -16, 3.5), (20, 28, 4.0)):
        L["env"].append("ParticleEmitter fly %.1f %.1f %.1f 4 7 0.25 40 0.22 0.1 170 255 230 255 246 180 -0.01 9 0 0 1 0" % (gx + dx, gy + dy, z + hz))
    for k, (dx, dy) in enumerate(((0, 0), (-8, 6), (8, -4))):
        npc("Floater", gx + dx, gy + dy - 4, z + 5.0)
    pickup("Powerup", gx, gy - 6, z, 90); pickup("EnergyCrystal", gx - 3, gy - 9, z, 60); pickup("ManaVial", gx + 3, gy - 9, z)
    L["zone"].append("zone sound %.1f %.1f %.1f %.1f %.1f %.1f 1 name=spz_amb_grove ambience=GameData/Audio/Ambience/Music_Atmo_2.wav volume=1.60" %
                     (gx - 75, gy - 75, z - 4, gx + 75, gy + 75, z + 45))
    AREA_INFO.append(("Pandora Grove (hidden)", gx, gy, z, "glowing glade in a ring of hills; great trees, floating islands, wisps"))


# ================================================================================================================
# ART PASS - the painted region map (gfx/World/Silent Pines.jpeg, shipped as the map window's image) drives the
# scatter: every 8 u cell is warped onto the painting with the same thin-plate spline the map window uses
# (worldmap.txt points) and the painted colour decides what grows there - pine forest, rock, crystals or meadow.
# Landmarks the painting shows are placed by hand: bridges, the Far West watchtower, Stonefall's standing stones,
# rune monoliths and great vine trees.
# ================================================================================================================
REGION_PNG = os.path.join(ROOT, "GameData", "Tex", "UI", "Maps", "SilentPines_Region.png")
WORLDMAP_TXT = os.path.join(SP.WDIR, "worldmap.txt")

RIM_RUINS = (-80.0, 132.0)                                     # the ruins the painting shows on the gorge's north rim
BRIDGES = [(34.0, 236.0), (2.0, -275.0)]                       # North Bank and South Ford crossings
WATCHTOWER = (-862.0, -44.0)
STONEFALL = (-600.0, -280.0)
LANDMARK_MONOLITHS = [(-300.0, 75.0), (-372.0, 52.0), (-190.0, 235.0), (-405.0, -45.0), (-120.0, -205.0), (300.0, 10.0)]
LANDMARK_VINES = [(-790.0, 365.0, "spz_vine_big"), (-690.0, 360.0, "spz_vine_big"), (-760.0, 300.0, "spz_vine_mid"),
                  (-164.0, 198.0, "spz_vine_big"), (-470.0, -75.0, "spz_vine_big"), (-560.0, 210.0, "spz_vine_mid")]

class TPS:
    def __init__(self, pts, lam=0.0005):
        P = np.array([p for p, _ in pts], float) / 1000.0; T = np.array([t for _, t in pts], float); n = len(P)
        K = self.phi(np.linalg.norm(P[:, None] - P[None], axis=2)) + lam * np.eye(n)
        Pm = np.hstack([np.ones((n, 1)), P]); A = np.zeros((n + 3, n + 3)); A[:n, :n] = K; A[:n, n:] = Pm; A[n:, :n] = Pm.T
        b = np.zeros((n + 3, 2)); b[:n] = T; self.P, self.sol = P, np.linalg.solve(A, b)
    @staticmethod
    def phi(r): return np.where(r > 1e-9, r * r * np.log(np.maximum(r, 1e-9)), 0.0)
    def __call__(self, x, y):
        q = np.stack([np.ravel(x), np.ravel(y)], 1) / 1000.0; n = len(self.P)
        k = self.phi(np.linalg.norm(q[:, None] - self.P[None], axis=2))
        return self.sol[n] + q @ self.sol[n + 1:n + 3] + k @ self.sol[:n]

def art_classes(step=8.0):
    """Painted class per cell: 0 none/label, 1 meadow, 2 forest, 3 rock, 4 crystal glow, 5 water/void."""
    from PIL import Image, ImageFilter
    pts = []
    for ln in open(WORLDMAP_TXT, encoding="utf-8"):
        t = ln.split("#")[0].split()
        if len(t) == 5 and t[0] == "point": pts.append(((float(t[1]), float(t[2])), (float(t[3]), float(t[4]))))
    art = Image.open(REGION_PNG).convert("RGB")
    blur = np.array(art.filter(ImageFilter.GaussianBlur(4))).astype(float); raw = np.array(art).astype(float)
    xs = np.arange(X0 + step / 2, X1, step); ys = np.arange(Y0 + step / 2, Y1, step)
    X, Y = np.meshgrid(xs, ys)
    uv = np.round(TPS(pts)(X, Y)).astype(int)
    u = np.clip(uv[:, 0], 0, art.width - 1); v = np.clip(uv[:, 1], 0, art.height - 1)
    r, g, b = blur[v, u].T; R, G, B = raw[v, u].T
    mx = np.maximum(np.maximum(r, g), b); mn = np.minimum(np.minimum(r, g), b); sat = (mx - mn) / (mx + 1e-6)
    c = np.zeros(len(u), np.uint8)
    c[g > r] = 1
    c[((g >= r) & (mx < 110)) | (mx < 70)] = 2
    c[(sat < 0.22) & (mx >= 70) & (mx <= 200)] = 3
    c[(b > r + 25) & (b > g)] = 5
    c[(G > 170) & (B > 150) & (R < 150)] = 4
    c[(mx > 200) & (sat < 0.18)] = 0                      # painted labels
    return X.ravel(), Y.ravel(), c

def build_crystals(name, seed):
    mb = M.MB(name); rng = np.random.RandomState(seed); V = M.V
    for k in range(rng.randint(4, 8)):
        a = rng.uniform(0, 2 * math.pi); r = rng.uniform(0, 0.7); x, y = math.cos(a) * r, math.sin(a) * r
        h = rng.uniform(0.8, 2.6); tilt = V(math.cos(a) * rng.uniform(0.1, 0.5), math.sin(a) * rng.uniform(0.1, 0.5), 1.0)
        tilt = tilt / np.linalg.norm(tilt); w = rng.uniform(0.12, 0.28)
        base = V(x, y, -0.2); top = base + tilt * h
        M.tube(mb, "gcrystal", base, top, w, w * 0.9, sides=6, cap1=False)
        M.tube(mb, "gcrystal", top, top + tilt * w * 2.2, w * 0.9, 0.01, sides=6, cap1=False)
    return mb

def build_monolith(name, seed, rune=True):
    """Tall standing stone; the rune kind has a glowing inlay down its face."""
    mb = M.MB(name); rng = np.random.RandomState(seed); V = M.V
    M.tube(mb, "stone", V(0, 0, -0.5), V(0, 0, 6.5), 1.2, 0.85, sides=4, rot=45.0)
    M.rock(mb, "stone", V(0, 0, 6.6), 0.95, 0.7, seed, 1, False)
    if rune:
        for z0 in (1.2, 2.6, 4.0):
            mb.quad("gglow", V(0.96, -0.25, z0), V(0.96, 0.25, z0), V(0.9, 0.25, z0 + 0.9), V(0.9, -0.25, z0 + 0.9))
    for k in range(3):
        a = rng.uniform(0, 2 * math.pi)
        M.rock(mb, "stone", V(math.cos(a) * 1.8, math.sin(a) * 1.8, 0.0), rng.uniform(0.4, 0.8), 0.6, seed + k + 1, 1, True)
    return mb

def bridge(x, y, length, z_deck=0.9, width=6.0):
    """Stone bridge on the x axis (the river runs about north-south at both crossings): model + flat deck proxy."""
    gplace("spz_bridge", x, y, 0.0, 1.0, z=0.0)
    proxy(x - length / 2, y - width / 2, x + length / 2, y + width / 2, z_deck - 0.8, z_deck)
    for sgn in (-1, 1):
        y0 = y + sgn * width / 2
        proxy(x - length / 2, min(y0, y0 - sgn * 0.6), x + length / 2, max(y0, y0 - sgn * 0.6), z_deck, z_deck + 1.1)

def watchtower(x, y):
    """Far West Watch: the timber tower model; collision proxies for footing, legs, platform and rail, ladder zone."""
    z = round(ground(x, y), 2)
    gplace("spz_watchtower", x, y, 0.0, 1.0, z=z)
    proxy(x - 4.5, y - 4.5, x + 4.5, y + 4.5, z - 2.0, z + 1.2)
    for dx, dy in ((-3.0, -3.0), (3.0, -3.0), (3.0, 3.0), (-3.0, 3.0)):
        proxy(x + dx - 0.45, y + dy - 0.45, x + dx + 0.45, y + dy + 0.45, z + 1.2, z + 15.6)
    proxy(x - 4.0, y - 4.0, x + 4.0, y + 4.0, z + 15.6, z + 16.2)
    for (a0, b0, a1, b1) in ((-4.0, 3.7, 4.0, 4.0), (-4.0, -3.7, -3.7, 3.7), (3.7, -3.7, 4.0, 3.7),
                             (-4.0, -4.0, -1.0, -3.7), (1.0, -4.0, 4.0, -3.7)):
        proxy(x + a0, y + b0, x + a1, y + b1, z + 16.2, z + 17.4)
    L["zone"].append("zone ladder %.1f %.1f %.1f %.1f %.1f %.1f 1 name=spz_watch_ladder ladder_speed=6" %
                     (x - 1.0, y - 5.4, z + 1.0, x + 1.0, y - 4.0, z + 16.6))
    pickup("rifle_01", x, y, z + 16.2, 60); pickup("Ammo", x + 2, y + 2, z + 16.2)
    light(x, y, z + 20.0, (255, 190, 110), 0.6, 16, effect=2, corona=True)
    return z

FORMATIONS = {}          # key -> (mesh, collision discs (local), lod mesh); built in main() after the textures

def make_formations():
    for k, (sd, L_, H_, mat, n) in {"a": (701, 18.0, 6.0, "r98moss", 7), "b": (702, 13.0, 4.5, "r98rock", 6),
                                    "c": (703, 24.0, 7.5, "r98moss", 9)}.items():
        mb, discs = A98.build_rock_formation98("spz_rockf_" + k, sd, L_, H_, mat, 1, n)
        FORMATIONS[k] = (mb, discs, A98.build_formation_lod98("spz_rockf_%s_lod" % k, sd, L_, H_, mat, n))

def rock_formations(pts, rng, free):
    """The painting's grey rock cells, grouped: points within ~22 u become ONE connected outcrop (long axis along
    the slope's contour), sunk into the ground, with collision discs.  Isolated points get a small boulder."""
    pts = list(pts); used = [False] * len(pts); n = 0
    order = rng.permutation(len(pts))
    for i in order:
        if used[i]: continue
        x0, y0 = pts[i]
        grp = [j for j in range(len(pts)) if not used[j] and math.hypot(pts[j][0] - x0, pts[j][1] - y0) < 22.0]
        for j in grp: used[j] = True
        cx = float(np.mean([pts[j][0] for j in grp])); cy = float(np.mean([pts[j][1] for j in grp]))
        if not free(cx, cy, 7.0): continue
        gxv = ground(cx + 2, cy) - ground(cx - 2, cy); gyv = ground(cx, cy + 2) - ground(cx, cy - 2)
        along = math.degrees(math.atan2(gxv, -gyv)) if abs(gxv) + abs(gyv) > 0.05 else rng.uniform(0, 360)   # contour
        if len(grp) >= 3 or (len(grp) == 2 and rng.rand() < 0.6):
            k = "c" if len(grp) >= 6 else ("a" if len(grp) >= 3 else "b")
            sc = rng.uniform(0.85, 1.2)
            mesh, discs, _lod = FORMATIONS[k]
            yaw = along + rng.uniform(-15, 15)
            zs = [ground(cx + math.cos(math.radians(-yaw)) * dx_ * sc, cy + math.sin(math.radians(-yaw)) * dx_ * sc)
                  for dx_ in np.linspace(-10, 10, 5)]
            gplace("spz_rockf_" + k, cx, cy, yaw, sc, z=min(zs) - 0.4)
            ca, sa = math.cos(math.radians(-yaw)), math.sin(math.radians(-yaw))
            if X0 + PROXY_IN < cx < X1 - PROXY_IN and Y0 + PROXY_IN < cy < Y1 - PROXY_IN:
                for lx, ly, r, h in sorted(discs, key=lambda d: -d[2])[:3]:   # the three big stones carry it
                    wx, wy = cx + (lx * ca - ly * sa) * sc, cy + (lx * sa + ly * ca) * sc
                    top = min(zs) - 0.4 + max(1.5, h * sc)
                    zb = ground(wx, wy) - 1.0                                  # from the ground under THIS stone:
                    if top - zb > 1.0: trunk_proxy(wx, wy, zb, r * sc, top - zb)  # no overhang to get stuck under
        elif rng.rand() < 0.5:
            k = rng.choice(["spz_rock_a", "spz_rock_b"])
            gplace(k, cx, cy, rng.uniform(0, 360), rng.uniform(1.4, 2.4), z=ground(cx, cy) - 0.7)
        else:
            continue
        n += 1
    return n

def art_pass():
    rng = np.random.RandomState(2026)
    for fn, f in {"spz_crystal.png": lambda: tex_flat((90, 170, 255), (220, 250, 255), seed=95)}.items():
        M.save_png(os.path.join(SP.TEXDIR, fn), f())
    M.MATS["gcrystal"] = ("spz_crystal.png", (1, 1, 1, 1), "OPAQUE", False)
    M.GLOW.update({"gcrystal": 0.45, "bloom": 0.3})                          # meadow crystals and flowers glow softly
    meshes = {
        "spz_pine_s": A98.build_pine98("spz_pine_s", 7.0, 2.4, 4, 111), "spz_pine_m": A98.build_pine98("spz_pine_m", 11.0, 3.2, 5, 112),
        "spz_pine_t": A98.build_pine98("spz_pine_t", 16.0, 4.0, 6, 113), "spz_pine_g": A98.build_pine98("spz_pine_g", 21.0, 4.8, 7, 114),
        "spz_rock_a": A98.build_boulder98("spz_rock_a", 121), "spz_rock_b": A98.build_boulder98("spz_rock_b", 122, 2.2, "r98rock"),
        "spz_rockf_a": FORMATIONS["a"][0], "spz_rockf_b": FORMATIONS["b"][0], "spz_rockf_c": FORMATIONS["c"][0],
        "spz_crys_a": build_crystals("spz_crys_a", 131), "spz_crys_b": build_crystals("spz_crys_b", 132),
        "spz_mono_rune": build_monolith("spz_mono_rune", 141), "spz_mono": build_monolith("spz_mono", 142, rune=False),
        "spz_vine_big": A98.build_ancient98("spz_vine_big", 15, 1.15, 4), "spz_vine_mid": A98.build_ancient98("spz_vine_mid", 16, 0.75, 3),
        "spz_aflowers": M.build_flowers("spz_aflowers", 17),
        "spz_watchtower": KIT.build_watchtower("spz_watchtower"), "spz_bridge": KIT.build_bridge("spz_bridge"),
    }
    M.MESHES.update(meshes)
    for k, (h, r) in {"spz_pine_s": (7.0, 2.4), "spz_pine_m": (11.0, 3.2), "spz_pine_t": (16.0, 4.0), "spz_pine_g": (21.0, 4.8)}.items():
        M.LOD_MESHES[k] = A98.build_impostor98(k + "_lod", "i98pine", r * 2.1, h * 1.02)
    M.LOD_MESHES["spz_vine_big"] = A98.build_impostor98("spz_vine_big_lod", "i98gtree", 31, 32)
    M.LOD_MESHES["spz_vine_mid"] = A98.build_impostor98("spz_vine_mid_lod", "i98gtree", 20, 21)
    for k in ("a", "b", "c"): M.LOD_MESHES["spz_rockf_" + k] = FORMATIONS[k][2]
    M.LOD_MESHES["spz_rock_a"] = A98.build_formation_lod98("spz_rock_a_lod", 121, 4.0, 2.6, pieces=3)
    M.LOD_MESHES["spz_rock_b"] = A98.build_formation_lod98("spz_rock_b_lod", 122, 3.5, 2.2, "r98rock", pieces=3)
    M.LOD_DROP.update({"spz_aflowers"})
    M.LOD_DIST.update({"spz_b_apine": 90.0, "spz_b_arock": 110.0})
    M.BATCH = (
        ("spz_b_apine", ("spz_pine_s", "spz_pine_m", "spz_pine_t", "spz_pine_g", "spz_vine_big", "spz_vine_mid"), 150.0, 420.0),
        ("spz_b_arock", ("spz_rock_a", "spz_rock_b", "spz_rockf_a", "spz_rockf_b", "spz_rockf_c", "spz_mono_rune", "spz_mono"), 200.0, 420.0),
        ("spz_b_aglow", ("spz_crys_a", "spz_crys_b", "spz_aflowers"), 160.0, 140.0),
        ("spz_b_aland", ("spz_watchtower", "spz_bridge"), 400.0, 0.0),
    )
    # keep-outs: hand-built places, the gorge and crater, the cave and hall, the grove, trails and enemy cores
    trail_pts = []
    for _n, pts in TRAILS:
        for (ax, ay), (bx, by) in zip(pts[:-1], pts[1:]):
            for t in np.linspace(0, 1, max(2, int(math.hypot(bx - ax, by - ay) / 4))): trail_pts.append((ax + (bx - ax) * t, ay + (by - ay) * t))
    trail_pts = np.array(trail_pts)
    boxes = [(-130, -90, 150, 90), (88, -62, 192, 58), (88, 225, 270, 340), (HALL[0] - 45, HALL[1] - 35, HALL[0] + 45, HALL_BACK + 10),
             (GATE_BOX[0] - 6, GATE_BOX[1] - 6, GATE_BOX[2] + 6, GATE_BOX[3] + 10)]
    discs = [(GROVE[0], GROVE[1], 112.0)] + [(c[0], c[1], r * 0.6) for _n, c, r, *_ in AREAS]
    discs += [(c[0], c[1], 9.0) for c in LANDMARK_MONOLITHS] + [(x, y, 12.0) for x, y, _m in LANDMARK_VINES]
    discs += [(WATCHTOWER[0], WATCHTOWER[1], 14.0), (STONEFALL[0], STONEFALL[1], 46.0)] + [(x, y, 22.0) for x, y in BRIDGES]
    discs += [(RIM_RUINS[0], RIM_RUINS[1], 30.0)]
    def free(x, y, pad):
        if any(b[0] <= x <= b[2] and b[1] <= y <= b[3] for b in boxes): return False
        if any(math.hypot(x - cx, y - cy) < r for cx, cy, r in discs): return False
        return float(np.min(np.hypot(trail_pts[:, 0] - x, trail_pts[:, 1] - y))) > pad
    X, Y, C = art_classes()
    counts = {}
    rock_pts = []
    for x, y, c in zip(X, Y, C):
        if not (X0 + 12 < x < X1 - 12 and Y0 + 12 < y < Y1 - 12): continue
        x += rng.uniform(-3.5, 3.5); y += rng.uniform(-3.5, 3.5)
        z = ground(x, y)
        if c == 2 and z > 1.0 and z < 100.0 and rng.rand() < 0.85 and free(x, y, 4.0):
            k = rng.choice(["spz_pine_s", "spz_pine_m", "spz_pine_t", "spz_pine_t", "spz_pine_g"])
            gplace(k, x, y, rng.uniform(0, 360), rng.uniform(0.85, 1.25), z=z - 0.2)
            if X0 + PROXY_IN < x < X1 - PROXY_IN and Y0 + PROXY_IN < y < Y1 - PROXY_IN: trunk_proxy(x, y, z, 0.55, 5.0)
        elif c == 3 and free(x, y, 6.0):
            rock_pts.append((x, y))                                   # grouped into formations below
        elif c == 4 and z > 0.5 and rng.rand() < 0.55 and free(x, y, 3.0):
            gplace(rng.choice(["spz_crys_a", "spz_crys_b"]), x, y, rng.uniform(0, 360), rng.uniform(0.9, 1.8), z=z)
        elif c == 1 and z > 0.5 and rng.rand() < 0.035 and free(x, y, 3.0):
            gplace("spz_aflowers", x, y, rng.uniform(0, 360), rng.uniform(1.0, 1.6), z=z)
        else: continue
        counts[c] = counts.get(c, 0) + 1
    counts[3] = rock_formations(rock_pts, rng, free)
    # landmarks the painting shows
    for x, y in BRIDGES: bridge(x, y, 30.0, z_deck=0.9)
    watchtower(*WATCHTOWER)
    cx, cy = STONEFALL                                                # Stonefall: a broken ring of standing stones
    for k in range(7):
        a = 2 * math.pi * k / 7 + 0.3; x, y = cx + math.cos(a) * 30.0, cy + math.sin(a) * 30.0
        sc = rng.uniform(1.0, 1.6); gplace("spz_mono", x, y, rng.uniform(0, 90), sc, z=ground(x, y) - 0.3)
        L["brush"].append("add box %.2f %.2f %.2f %.2f %.2f %.2f 0 flags=16" % (x, y, ground(x, y) + 3.5 * sc, 2.2 * sc, 7.0 * sc, 2.2 * sc))
    for x, y in LANDMARK_MONOLITHS:
        gplace("spz_mono_rune", x, y, rng.uniform(0, 360), 1.2, z=ground(x, y) - 0.3)
        L["brush"].append("add box %.2f %.2f %.2f 2.6 8.4 2.6 0 flags=16" % (x, y, ground(x, y) + 4.2))
    for x, y, m in LANDMARK_VINES:
        gplace(m, x, y, rng.uniform(0, 360), 1.0, z=ground(x, y) - 0.4); trunk_proxy(x, y, ground(x, y), 3.0 if m.endswith("big") else 2.0, 16.0)
    M.batch_plants()
    L["mesh"].extend(M.WORLD_LINES["mesh"]); M.WORLD_LINES["mesh"].clear()
    print("art pass:", {("none", "meadow", "forest", "rock", "crystal", "water")[k]: v for k, v in sorted(counts.items())})


# ================================================================================================================
# THE SCAR - the crater round the closed rooms, as the painting shows it: scorched ground torn by glowing violet
# fissures, a rift through the eastern floor with crystal spines and rocks hanging over it, upturned slabs on the
# rim, dead pines, smoke and embers.  The rooms keep their hand-built interiors: an outer shell model covers only
# the faces seen from outside (walls and roofs), and a ruin pass breaks their outline (buttresses, broken parapets,
# rubble, vines, conduits, rift veins).
# ================================================================================================================
V = M.V
SCAR_ENVELOPES = [   # (name, x0, x1, y0, y1, roof top): the room blocks as seen from outside (hand brushes, header)
    ("corridor", 86.0, 96.0, -6.5, 6.5, 8.0), ("hub", 96.0, 116.5, -12.5, 12.5, 14.0), ("crt", 116.5, 134.5, -8.5, 8.5, 10.0),
    ("link", 101.5, 108.5, 12.5, 22.0, 8.0), ("vault", 97.5, 126.5, 21.5, 38.5, 10.0), ("passage", 103.5, 122.5, -16.5, -12.5, 8.0),
    ("gallery", 103.5, 126.5, -32.5, -11.5, 35.0)]
SCAR_AIR = [   # room interiors (+ the open space under the gallery's upper floor): never covered by the shell
    (86.0, 96.0, -5.5, 5.5, 0.0, 7.0), (96.5, 115.5, -11.5, 11.5, 0.0, 13.0), (116.5, 133.5, -7.5, 7.5, 0.0, 9.0),
    (102.5, 107.5, 12.5, 21.5, 0.0, 7.0), (98.5, 125.5, 22.5, 37.5, -4.5, 9.0), (104.5, 121.5, -15.5, -12.5, 0.0, 7.0),
    (104.5, 117.5, -31.5, -16.5, 0.0, 26.0), (118.25, 121.75, -15.75, -12.25, 0.0, 26.0), (118.5, 125.5, -31.5, -12.5, 26.0, 33.0),
    (118.5, 126.5, -32.0, -12.0, 0.0, 25.0)]
F_GLOWB = 128 | 1024 | 2048 | (1 << 14) | (1 << 18) | (1 << 28)      # translucent, two-sided, unlit, glow, pan U, cosmetic

def tex_ash98(n=256, seed=1401):
    """Scorched crater floor: ash-grey and burnt-umber earth in soft patches, cinder grains, a few thin dark cracks
    (ridged noise, not cells - it must read as ground, not paving)."""
    X, Y = M.grid(n, n)
    t = 0.45 + 0.35 * (M.fbm_at(X, Y, 6, 6, 4, seed) - 0.5) + 0.2 * (M.fbm_at(X, Y, 48, 48, 2, seed + 1) - 0.5)
    rgb = M.colorize(t, [(0, (34, 28, 30)), (0.4, (66, 56, 54)), (0.7, (98, 84, 72)), (1, (128, 112, 96))])
    r = 1 - np.abs(M.fbm_at(X, Y, 5, 5, 3, seed + 2) * 2 - 1)
    crack = M.smoothstep(0.93, 0.985, r)
    hot = crack * (M.fbm_at(X, Y, 4, 4, 2, seed + 3) > 0.6)
    rgb = rgb * (1 - 0.55 * crack[..., None]) + hot[..., None] * np.array([0.30, 0.10, 0.42])
    return A98._u8(rgb)

def tex_fissure98(n=64):
    """Glowing fissure ribbon: violet core, magenta-purple edges, cut out at the sides."""
    X, Y = M.grid(n, n)
    w = 1.0 + 0.35 * np.sin(Y * 6.283 * 3 + 1.0)
    c = np.exp(-((X - 0.5) / (0.2 * w)) ** 2)
    rgb = np.array([0.34, 0.08, 0.56]) * c[..., None] + np.array([0.16, 0.12, 0.14]) * (c ** 6)[..., None]
    a = (c > 0.25).astype(np.uint8) * 255
    return np.dstack([A98._u8(rgb), a])

def tex_riftcrys98(n=128, seed=1403):
    X, Y = M.grid(n, n)
    t = 0.5 + 0.3 * np.sin(Y * 16 + 3 * M.fbm_at(X, Y, 3, 3, 2, seed)) * 0.5 + 0.25 * (M.fbm_at(X, Y, 9, 9, 3, seed + 1) - 0.5)
    t = t + 0.3 * (1 - np.abs(X - 0.5) * 2) ** 3
    return A98._u8(M.colorize(t, [(0, (40, 12, 70)), (0.45, (120, 40, 190)), (0.75, (200, 110, 255)), (1, (250, 225, 255))]))

def tex_rift98(n=128, seed=1404):
    """The rift's glowing depth: violet swirl with bright motes (brush texture, panned)."""
    X, Y = M.grid(n, n)
    sw = 0.5 + 0.5 * np.sin(X * 6.283 * 2 + 4 * M.fbm_at(X, Y, 4, 4, 3, seed))
    t = 0.2 + 0.55 * sw + 0.25 * (M.fbm_at(X, Y, 14, 14, 2, seed + 1) - 0.5)
    rgb = M.colorize(t, [(0, (10, 2, 22)), (0.45, (52, 10, 96)), (0.8, (130, 50, 210)), (1, (235, 190, 255))])
    motes = (M.fbm_at(X, Y, 40, 40, 1, seed + 2) > 0.86)[..., None]
    rgb = np.where(motes, np.array([1.0, 0.92, 1.0]), rgb)
    return np.dstack([A98._u8(rgb), np.full((n, n), 220, np.uint8)])

def tex_char98(n=128, seed=1405):
    """Charred bark: near-black with ember-brown cracks."""
    X, Y = M.grid(n, n)
    g = 0.5 + 0.5 * np.sin((X * 9 + 2 * M.fbm_at(X, Y, 3, 3, 3, seed)) * 6.283)
    return A98._u8(M.colorize(0.25 + 0.35 * g + 0.25 * M.fbm_at(X, Y, 20, 20, 2, seed + 1), [(0, (14, 12, 12)), (0.6, (40, 32, 28)), (1, (88, 62, 44))]))

SCAR_TEX = {"spz98_ash_256.png": tex_ash98, "spz98_fissure_64.png": tex_fissure98, "spz98_riftcrys_128.png": tex_riftcrys98,
            "spz98_rift_128.png": tex_rift98, "spz98_char_128.png": tex_char98}

def scar_bipyramid(mb, mat, c, r, h0, h1, sides=5, rot=0.0, lean=(0.0, 0.0)):
    c = np.array(c, float); top = c + V(lean[0], lean[1], h1)
    ring = [c + V(math.cos(rot + 2 * math.pi * i / sides) * r + lean[0] * h0 / h1, math.sin(rot + 2 * math.pi * i / sides) * r + lean[1] * h0 / h1, h0)
            for i in range(sides)]
    for i in range(sides):
        a, b = ring[i], ring[(i + 1) % sides]
        mb.tri(mat, a, b, top, (i / sides, 0.6), ((i + 1) / sides, 0.6), ((i + 0.5) / sides, 0.0))
        mb.tri(mat, b, a, c, ((i + 1) / sides, 0.6), (i / sides, 0.6), ((i + 0.5) / sides, 1.0))

def scar_shell(lines):
    """Cover every outward-facing piece of the rooms' structural brushes with a '98 skin, 4 cm proud of the brush:
    walls ashlar with a mossy foot, roofs moss.  A face cell is outward when the point 0.35 in front of it is in no
    brush and no room interior.  Interiors keep their Egypt-tile brushes untouched."""
    boxes = []
    for ln in lines:
        t = ln.split()
        if len(t) < 9 or t[0] != "add" or t[1] != "box" or "flags=" in ln or "Tileset/Egypt" not in ln: continue
        cx, cy, cz, w, h, d = map(float, t[2:8])
        if not (89.5 < cx <= 140 and -42 <= cy <= 42): continue
        if min(w, d) < 0.45 or w * d * h < 1.5: continue                     # trims and props stay interior detail
        boxes.append((cx - w / 2, cx + w / 2, cy - d / 2, cy + d / 2, cz - h / 2, cz + h / 2))
    def solid(p):
        x, y, z = p
        if any(b[0] < x < b[1] and b[2] < y < b[3] and b[4] < z < b[5] for b in boxes): return True
        return any(a[0] < x < a[1] and a[2] < y < a[3] and a[4] < z < a[5] for a in SCAR_AIR)
    mb = M.MB("spz_scar_shell"); cell = 1.6; o = 0.04
    for (x0, x1, y0, y1, z0, z1) in boxes:
        faces = [((1, 0, 0), x1, (y0, y1), (z0, z1)), ((-1, 0, 0), x0, (y0, y1), (z0, z1)),
                 ((0, 1, 0), y1, (x0, x1), (z0, z1)), ((0, -1, 0), y0, (x0, x1), (z0, z1)), ((0, 0, 1), z1, (x0, x1), (y0, y1))]
        for n, plane, (a0, a1), (b0, b1) in faces:
            na = max(1, int(math.ceil((a1 - a0) / cell))); nb = max(1, int(math.ceil((b1 - b0) / cell)))
            for i in range(na):
                for j in range(nb):
                    ua, ub = a0 + (a1 - a0) * i / na, a0 + (a1 - a0) * (i + 1) / na
                    va, vb = b0 + (b1 - b0) * j / nb, b0 + (b1 - b0) * (j + 1) / nb
                    um, vm = (ua + ub) / 2, (va + vb) / 2
                    if n[0]: c = (plane, um, vm)
                    elif n[1]: c = (um, plane, vm)
                    else: c = (um, vm, plane)
                    q = (c[0] + n[0] * 0.35, c[1] + n[1] * 0.35, c[2] + n[2] * 0.35)
                    if solid(q): continue
                    if not n[2] and c[2] < ground(c[0], c[1]) - 0.3: continue  # below the crater floor
                    if n[2]: mat = "k98moss"
                    else: mat = "k98moss" if c[2] < 1.4 else "k98stone"
                    P = []
                    for (u, v) in ((ua, va), (ub, va), (ub, vb), (ua, vb)):
                        if n[0]: P.append(V(plane + n[0] * o, u, v))
                        elif n[1]: P.append(V(u, plane + n[1] * o, v))
                        else: P.append(V(u, v, plane + o))
                    # winding: outward = n
                    e = np.cross(P[1] - P[0], P[2] - P[0])
                    if np.dot(e, np.array(n, float)) < 0: P = [P[0], P[3], P[2], P[1]]
                    mb.quad(mat, P[0], P[1], P[2], P[3])
    A98.project_uv(mb, ["k98stone", "k98moss"], 0.22)
    return mb

def scar_ruin(rng):
    """Break the boxes' outline: buttresses, broken parapets, rubble, vines, conduits, rift veins, violet crystals."""
    mb = M.MB("spz_scar_ruin")
    env = {e[0]: e for e in SCAR_ENVELOPES}
    def touching(x, y):
        return any(e[1] - 0.1 < x < e[2] + 0.1 and e[3] - 0.1 < y < e[4] + 0.1 for e in SCAR_ENVELOPES)
    for name, x0, x1, y0, y1, top in SCAR_ENVELOPES:
        sides = [((1, 0), x1, y0, y1), ((-1, 0), x0, y0, y1), ((0, 1), y1, x0, x1), ((0, -1), y0, x0, x1)]
        for (nx, ny), pl, a0, a1 in sides:
            L_ = a1 - a0
            for k in range(int(L_ / 1.25)):                                 # broken parapet along every roof edge
                a = a0 + 0.3 + k * 1.25
                if rng.rand() < 0.22: continue
                hgt = rng.uniform(0.35, 1.2) if rng.rand() < 0.75 else rng.uniform(0.1, 0.3)
                inner = (pl - 0.65, pl + 0.05) if (nx > 0 or ny > 0) else (pl - 0.05, pl + 0.65)
                if nx: bx0, bx1 = inner; by0, by1 = a, a + 1.0
                else: bx0, bx1 = a, a + 1.0; by0, by1 = inner
                S98.mossy_block(mb, bx0, by0, top, bx1, by1, top + hgt, rng, jit=0.08)
            # outside test: a point 1 u out from the middle of this side must not be inside another envelope
            mx, my = (pl + nx * 1.0, (a0 + a1) / 2) if nx else ((a0 + a1) / 2, pl + ny * 1.0)
            if touching(mx, my) or top < 7.5: continue
            for a in np.arange(a0 + 2.5, a1 - 1.5, 5.5):                     # buttresses, stepped
                if touching(*((pl + nx * 1.2, a) if nx else (a, pl + ny * 1.2))): continue
                for step, (dep, ht) in enumerate(((1.6, 0.45), (1.1, 0.75), (0.6, 0.98))):
                    z1 = top * ht - 0.3
                    if nx: S98.cube(mb, "k98stone", min(pl, pl + nx * dep), a - 0.55, -1.0, max(pl, pl + nx * dep), a + 0.55, z1)
                    else: S98.cube(mb, "k98stone", a - 0.55, min(pl, pl + ny * dep), -1.0, a + 0.55, max(pl, pl + ny * dep), z1)
                if nx: L["brush"].append("add box %.2f %.2f %.2f %.2f %.2f 1.2 0 flags=16" % (pl + nx * 0.8, a, top * 0.22, 1.6, top * 0.45 + 1))
                else: L["brush"].append("add box %.2f %.2f %.2f 1.2 %.2f 1.6 0 flags=16" % (a, pl + ny * 0.8, top * 0.22, top * 0.45 + 1))
            for k in range(int(L_ / 3)):                                     # vines from the parapet, rubble at the foot
                a = rng.uniform(a0 + 0.5, a1 - 0.5)
                p = V(pl + nx * 0.12, a, top - 0.1) if nx else V(a, pl + ny * 0.12, top - 0.1)
                if rng.rand() < 0.55: A98.strands(mb, "v98vine", p, rng.uniform(2.0, min(7.0, top - 1.0)), 0.6, rng, segs=2)
                rp = (pl + nx * rng.uniform(0.6, 2.5), a) if nx else (a, pl + ny * rng.uniform(0.6, 2.5))
                g = ground(*rp)
                if rng.rand() < 0.6: S98.mossy_block(mb, rp[0] - 0.5, rp[1] - 0.4, g - 0.4, rp[0] + 0.5, rp[1] + 0.4, g + rng.uniform(0.2, 0.8), rng, yaw=rng.uniform(0, 90), pivot=rp)
    # rift veins: violet glowing zig-zags up the walls that face the rift (east and south-east faces)
    for (x, y0, y1, top) in ((134.55, -8.0, 8.0, 10.0), (116.55, 8.5, 12.0, 14.0), (126.55, 22.0, 38.0, 10.0), (126.55, -32.0, -12.0, 35.0)):
        for k in range(int((y1 - y0) / 3.5)):
            yy = y0 + 1.0 + k * 3.5 + rng.uniform(-0.6, 0.6); zz = 0.0
            while zz < top - 1.5 and rng.rand() < 0.85:
                dz = rng.uniform(1.0, 2.2); dy = rng.uniform(-0.8, 0.8)
                A98.trunk(mb, "zfiss", [V(x, yy, zz), V(x, yy + dy, zz + dz)], [0.09, 0.07], sides=3)
                yy += dy; zz += dz
    # conduits along the crt block with glowing junction boxes
    for y in (-8.6, 8.6):
        A98.trunk(mb, "t98metal", [V(117.0, y, 6.2), V(134.0, y, 6.2)], [0.14, 0.14], sides=6, vrep=0.4)
        for x in np.arange(119.0, 134.0, 4.5):
            S98.cube(mb, "t98metal", x - 0.35, y - 0.25 if y < 0 else y - 0.05, 5.7, x + 0.35, y + 0.05 if y < 0 else y + 0.25, 6.7)
            S98.cube(mb, "t98glow", x - 0.2, y - 0.3 if y < 0 else y + 0.2, 5.95, x + 0.2, y - 0.25 if y < 0 else y + 0.3, 6.45)
    # a collapsed slab leaning on the hub's south-east corner and a fallen column
    S98.cube(mb, "k98stone", 112.0, -16.8, -0.5, 118.0, -15.6, 9.0, yaw=0.0)
    S98.mossy_block(mb, 108.0, -20.0, -0.8, 111.5, -18.0, 1.4, rng, yaw=25, pivot=(109.8, -19.0))
    A98.trunk(mb, "k98stone", [V(136.5, 12.0, -1.0), V(144.0, 19.5, -0.2)], [0.8, 0.75], sides=8)
    # violet crystals growing on the roofs
    for name, x0, x1, y0, y1, top in SCAR_ENVELOPES:
        for k in range(int((x1 - x0) * (y1 - y0) / 90)):
            x, y = rng.uniform(x0 + 1, x1 - 1), rng.uniform(y0 + 1, y1 - 1); hgt = rng.uniform(0.8, 2.2)
            ang = rng.uniform(0, 6.28); scar_bipyramid(mb, "zrcrys", (x, y, top), hgt * 0.18, hgt * 0.3, hgt, 5, ang, (math.cos(ang) * hgt * 0.3, math.sin(ang) * hgt * 0.3))
    A98.project_uv(mb, ["k98stone", "k98moss", "t98metal"], 0.22)
    return mb

def scar_floor_cells():
    """Heightmap cells of the crater floor and its lower walls (corner heights <= 3), outside the rooms."""
    cells = []
    for j in range(int((CRATER_E[1] - 30 - Y0) / CELL), int((CRATER_E[3] + 30 - Y0) / CELL) + 1):
        for i in range(int((CRATER_E[0] + 2 - X0) / CELL), int((CRATER_E[2] + 30 - X0) / CELL) + 1):
            if not (0 <= i < NX - 1 and 0 <= j < NY - 1): continue
            hs = (HQ[j, i], HQ[j, i + 1], HQ[j + 1, i + 1], HQ[j + 1, i])
            x, y = X0 + i * CELL, Y0 + j * CELL
            if max(hs) > 3.0 + 1.5 * math.sin(x * 0.37 + y * 0.23): continue
            cx, cy = x + CELL / 2, y + CELL / 2
            if any(e[1] - 0.5 < cx < e[2] + 0.5 and e[3] - 0.5 < cy < e[4] + 0.5 for e in SCAR_ENVELOPES): continue
            # the rift floor stays bare terrain: its glow strips are translucent brushes, which draw BEFORE meshes
            # without writing depth, so any mesh behind them (this skin) would paint over them
            if poly_dist(np.array([cx]), np.array([cy]), RIFT)[0] < 4.5: continue
            cells.append((i, j))
    return cells

def scar_floor(cells):
    """Scorched-earth skin on those cells, split along the same diagonal as the terrain mesh (v00-v11)."""
    mb = M.MB("spz_scar_floor")
    for i, j in cells:
        x, y = X0 + i * CELL, Y0 + j * CELL
        P = [V(x, y, HQ[j, i] + 0.05), V(x + CELL, y, HQ[j, i + 1] + 0.05), V(x + CELL, y + CELL, HQ[j + 1, i + 1] + 0.05), V(x, y + CELL, HQ[j + 1, i] + 0.05)]
        U = [(p[0] / 9.0, p[1] / 9.0) for p in P]
        mb.tri("zash", P[0], P[1], P[2], U[0], U[1], U[2]); mb.tri("zash", P[0], P[2], P[3], U[0], U[2], U[3])
    return mb

def scar_fissures(rng):
    """Glowing violet cracks from the rift across the floor, some climbing the crater walls (draped ribbons)."""
    mb = M.MB("spz_scar_fiss")
    starts = [RIFT[1], RIFT[2], RIFT[3], RIFT[4], RIFT[5]]
    for k in range(16):
        sx, sy = starts[k % len(starts)]
        a = rng.uniform(0, 2 * math.pi); pts = [(sx + math.cos(a) * 7, sy + math.sin(a) * 7)]
        for step in range(rng.randint(5, 11)):
            a += rng.uniform(-0.7, 0.7); L_ = rng.uniform(3.0, 6.0)
            pts.append((pts[-1][0] + math.cos(a) * L_, pts[-1][1] + math.sin(a) * L_))
        w0 = rng.uniform(0.7, 1.15)
        for i in range(len(pts) - 1):
            (ax, ay), (bx, by) = pts[i], pts[i + 1]
            if any(e[1] - 0.5 < (ax + bx) / 2 < e[2] + 0.5 and e[3] - 0.5 < (ay + by) / 2 < e[4] + 0.5 for e in SCAR_ENVELOPES): break
            d = math.hypot(bx - ax, by - ay); nx, ny = -(by - ay) / d, (bx - ax) / d
            wa, wb = w0 * (1 - i / len(pts)), w0 * (1 - (i + 1) / len(pts))
            za, zb = ground(ax, ay) + 0.1, ground(bx, by) + 0.1
            mb.quad("zfiss", V(ax + nx * wa, ay + ny * wa, za), V(ax - nx * wa, ay - ny * wa, za), V(bx - nx * wb, by - ny * wb, zb), V(bx + nx * wb, by + ny * wb, zb),
                    (0, i * 0.5), (1, (i + 1) * 0.5))
    return mb

def scar_rim(rng):
    """Upturned strata on the crater rim: slabs tilted outward as if the ground was punched up (world space)."""
    mb = M.MB("spz_scar_rim"); ex0, ey0, ex1, ey1 = CRATER_E
    cx, cy = (ex0 + ex1) / 2 + 12, (ey0 + ey1) / 2
    pts = []
    for k in range(46):
        a = 2 * math.pi * k / 46 + rng.uniform(-0.04, 0.04)
        if 2.2 < a < 4.1: continue                                            # the west side is the gorge wall
        dx, dy = math.cos(a), math.sin(a)
        # walk outward to where the crater wall reaches the highland
        r = 30.0
        while r < 120 and ground(cx + dx * r, cy + dy * r) < 13.0: r += 2.0
        if r >= 120: continue
        x, y = cx + dx * (r + rng.uniform(-2, 3)), cy + dy * (r + rng.uniform(-2, 3))
        if math.hypot(x - 200, y + 10) < 14 or abs(y - (-10 + (x - 200) * 0.16)) < 5 and x > 165: continue   # keep the crater road open
        g = ground(x, y); w, h, t = rng.uniform(3.5, 7.0), rng.uniform(3.0, 6.5), rng.uniform(1.0, 1.8)
        tilt = math.radians(rng.uniform(28, 55))
        body = M.MB("tmp"); S98.mossy_block(body, -w / 2, -t / 2, 0.0, w / 2, t / 2, h, rng, jit=0.25)
        # tilt outward about the slab's foot (local y = radial out), then turn to the angle
        for mat, (P, N, U) in body.sub.items():
            P2, N2, U2 = mb._s(mat if mat != "k98moss" else "r98moss")
            ca, sa = math.cos(tilt), math.sin(tilt)
            yaw = a - math.pi / 2; cyw, syw = math.cos(yaw), math.sin(yaw)
            for p, n_ in zip(P, N):
                q = V(p[0], p[1] * ca + p[2] * sa, -p[1] * sa + p[2] * ca)
                m_ = V(n_[0], n_[1] * ca + n_[2] * sa, -n_[1] * sa + n_[2] * ca)
                P2.append(V(x + q[0] * cyw - q[1] * syw, y + q[0] * syw + q[1] * cyw, g - 1.0 + q[2]))
                N2.append(V(m_[0] * cyw - m_[1] * syw, m_[0] * syw + m_[1] * cyw, m_[2]))
            U2.extend(U)
        pts.append((x, y, g, max(w, h) * 0.35))
    A98.smooth_normals(mb, ["r98moss"], 40.0); A98.project_uv(mb, ["r98moss"], 0.14)
    for x, y, g, r in pts: L["brush"].append("add cyl %.2f %.2f %.2f %.2f %.2f %.2f 8 0 flags=16" % (x, y, g + 4.0, r, r, 5.5))
    return mb

def scar_rift(rng):
    """Crystal spines along the rift edges, rocks hanging over it, the stone bridge for the crater road."""
    mb = M.MB("spz_scar_rift")
    sp = M.smooth_poly(RIFT, 2.0)
    for i in range(0, len(sp) - 1, 2):
        p, q = sp[i], sp[min(i + 1, len(sp) - 1)]
        d = q - p; dl = np.linalg.norm(d) + 1e-6; n = np.array([-d[1], d[0]]) / dl
        for side in (-1, 1):
            if rng.rand() < 0.55:
                off = rng.uniform(6.0, 9.5) * side; x, y = p[0] + n[0] * off, p[1] + n[1] * off
                z = ground(x, y)
                for k in range(rng.randint(2, 5)):
                    hgt = rng.uniform(1.2, 4.5); ang = math.atan2(n[1] * -side, n[0] * -side) + rng.uniform(-0.6, 0.6)
                    lean = (math.cos(ang) * hgt * 0.45, math.sin(ang) * hgt * 0.45)
                    scar_bipyramid(mb, "zrcrys", (x + rng.uniform(-0.8, 0.8), y + rng.uniform(-0.8, 0.8), z - 0.3), hgt * 0.17, hgt * 0.3, hgt, 5, ang, lean)
    # hanging rocks: inverted, smooth '98 boulders with crystal undersides
    hang = []
    for k, t in enumerate((0.12, 0.3, 0.47, 0.62, 0.8)):
        p = sp[int(t * (len(sp) - 1))]; z = rng.uniform(7.0, 15.0); r = rng.uniform(1.6, 3.4)
        body = M.MB("tmp"); M.rock(body, "r98rock", V(0, 0, 0), r, 0.8, 900 + k, 2, False)
        A98.smooth_normals(body, crease=70); A98.project_uv(body, ["r98rock"], 0.15)
        mb.merge(body, offset=(p[0], p[1], z))
        for j in range(4):
            ang = rng.uniform(0, 6.28); hgt = rng.uniform(0.8, 1.8)
            c = V(p[0] + math.cos(ang) * r * 0.4, p[1] + math.sin(ang) * r * 0.4, z - r * 0.55)
            scar_bipyramid(mb, "zrcrys", c, hgt * 0.2, -hgt * 0.3, -hgt, 5, ang)
        hang.append((p[0], p[1], z))
    # the bridge: a broken stone slab across the rift where the crater road crosses
    bx, by = 158.4, -3.6; ang = math.atan2(-10 - (-2), 200 - 150)
    ca, sa = math.cos(ang), math.sin(ang)
    for k, (u0, u1, zt) in enumerate(((-9.5, -3.0, -1.55), (-3.2, 3.2, -1.45), (3.0, 9.5, -1.55))):
        body = M.MB("tmp"); S98.cube(body, "k98stone", u0, -2.0, zt - 0.9, u1, 2.0, zt)
        S98.cube(body, "k98moss", u0, -2.05, zt - 0.05, u1, 2.05, zt + 0.06)
        for mat, (P, N, U) in body.sub.items():
            P2, N2, U2 = mb._s(mat)
            for p_, n_ in zip(P, N):
                P2.append(V(bx + p_[0] * ca - p_[1] * sa, by + p_[0] * sa + p_[1] * ca, p_[2])); N2.append(V(n_[0] * ca - n_[1] * sa, n_[0] * sa + n_[1] * ca, n_[2]))
            U2.extend(U)
    L["brush"].append("add box %.2f %.2f %.2f 19.0 0.9 4.6 %.1f flags=16" % (bx, by, -1.5 - 0.45, -math.degrees(ang)))
    A98.project_uv(mb, ["k98stone", "k98moss"], 0.22)
    return mb, hang

def scar_deadpine(name, seed):
    mb = M.MB(name); rng = np.random.RandomState(seed); h = rng.uniform(7.0, 11.0)
    A98.trunk(mb, "zchar", [V(0, 0, -0.5), V(0.2, 0.1, h * 0.5), V(0.4, -0.1, h)], [0.45, 0.3, 0.06], sides=7)
    for k in range(7):
        z = h * rng.uniform(0.3, 0.9); a = rng.uniform(0, 6.28); L_ = rng.uniform(0.8, 2.2) * (1 - z / h * 0.6)
        A98.trunk(mb, "zchar", [V(0.2, 0, z), V(math.cos(a) * L_, math.sin(a) * L_, z + rng.uniform(-0.4, 0.5))], [0.1, 0.02], sides=4)
    return mb

def scar_pass():
    rng = np.random.RandomState(1913)
    for fn, f in SCAR_TEX.items():
        M.save_png(os.path.join(SP.TEXDIR, fn), A98._precomp(f(), 1.0 if fn in ("spz98_fissure_64.png", "spz98_riftcrys_128.png", "spz98_rift_128.png") else A98.GAMMA_DEFAULT))
    M.MATS.update({"zash": ("spz98_ash_256.png", (1, 1, 1, 1), "OPAQUE", False),
                   "zfiss": ("spz98_fissure_64.png", (1, 1, 1, 1), "MASK", True),
                   "zrcrys": ("spz98_riftcrys_128.png", (1, 1, 1, 1), "OPAQUE", False),
                   "zchar": ("spz98_char_128.png", (1, 1, 1, 1), "OPAQUE", False)})
    M.GLOW.update({"zfiss": 0.9, "zrcrys": 0.75})
    text, _eol = read_world()
    hand = text.split("# >>> GENERATED")[0].split("\n")
    meshes = [("spz_scar_shell", scar_shell(hand)), ("spz_scar_ruin", scar_ruin(rng))]
    cells = scar_floor_cells()
    meshes += [("spz_scar_floor", scar_floor(cells)), ("spz_scar_fiss", scar_fissures(rng)), ("spz_scar_rim", scar_rim(rng))]
    rift, hang = scar_rift(rng)
    meshes.append(("spz_scar_rift", rift))
    for nm, mb in meshes:
        M.write_glb(nm, mb)
        L["mesh"].append("Mesh.Static %s 0.00 0.00 0.00 0.0 scale=1.00" % M.mpath(nm))
    # dead pines on the crater walls
    for k in range(3):
        nm = "spz_scar_dead_%d" % k; M.write_glb(nm, scar_deadpine(nm, 1950 + k))
    placed = 0
    for tries in range(400):
        x, y = rng.uniform(CRATER_E[0] + 20, CRATER_E[2] + 26), rng.uniform(CRATER_E[1] - 24, CRATER_E[3] + 24)
        if any(e[1] - 3 < x < e[2] + 3 and e[3] - 3 < y < e[4] + 3 for e in SCAR_ENVELOPES) or poly_dist(np.array([x]), np.array([y]), RIFT)[0] < 12: continue
        g = ground(x, y)
        if not (-1.0 < g < 12.0): continue
        L["mesh"].append("Mesh.Static %s %.2f %.2f %.2f %.1f scale=%.2f" % (M.mpath("spz_scar_dead_%d" % (placed % 3)), x, y, g, rng.uniform(0, 360), rng.uniform(0.8, 1.2)))
        trunk_proxy(x, y, g, 0.45, 6.0); placed += 1
        if placed >= 14: break
    # the rift's glowing depth: translucent, unlit, panning strips along the trench floor, with a glow halo
    sp = M.smooth_poly(RIFT, 5.0)
    for i in range(len(sp) - 1):
        (ax, ay), (bx, by) = sp[i], sp[i + 1]
        cx_, cy_ = (ax + bx) / 2, (ay + by) / 2; L_ = math.hypot(bx - ax, by - ay) + 1.2
        rot = -math.degrees(math.atan2(by - ay, bx - ax))
        z = min(ground(ax, ay), ground(bx, by), ground(cx_, cy_)) + 0.45
        L["brush"].append("add box %.2f %.2f %.2f %.2f 0.08 7.0 %.1f texPath=%s/oztex/spz98_rift_128.png texScaleU=%.4f texScaleV=0.18 flags=%d surfAlpha=0.82 panU=0.05 surfGlow=(0.6,0.2,0.95) surfGlowScale=1.0"
                          % (cx_, cy_, z, L_, rot, SP.WREL, L_ / 3.0 / 16.0, F_GLOWB))
    # lights with halos, embers and haze from the rift, smoke from vents, violet glow round the hanging rocks
    for t in (0.18, 0.5, 0.82):
        p = sp[int(t * (len(sp) - 1))]
        light(p[0], p[1], ground(p[0], p[1]) + 2.5, (200, 110, 255), 1.1, 26, effect=4, corona=True)
        z0 = ground(p[0], p[1])
        L["env"].append("ParticleEmitter sparks %.1f %.1f %.1f 6 3.5 0.9 25 0.22 0.06 230 150 255 140 60 255 -0.25 3.5 0 0 1 0 glow=1" % (p[0], p[1], z0 + 0.5))
        L["env"].append("ParticleEmitter mist %.1f %.1f %.1f 4 7.0 0.35 50 1.8 4.5 40 14 60 10 4 20 -0.05 5 0 0 1 0 glow=1" % (p[0], p[1], z0 + 1.0))
    for (x, y, z) in hang[::2]:
        L["env"].append("ParticleEmitter fly %.1f %.1f %.1f 4 5 0.2 60 0.25 0.1 220 160 255 150 90 255 0.02 3.5 0 0 1 0" % (x, y, z - 2.0))
    for (x, y) in ((140.0, -30.0), (168.0, 26.0), (150.0, 34.0), (172.0, -24.0)):
        L["env"].append("ParticleEmitter smoke %.1f %.1f %.1f 3 8 0.7 14 0.8 3.2 70 66 72 40 38 44 -0.2 1.2 0 0 1 0" % (x, y, ground(x, y) + 0.2))
    light(124.0, 0.0, 12.0, (150, 120, 255), 0.6, 20, corona=False)
    AREA_INFO.append(("The Scar", 132.0, 0.0, -2.0, "scorched crater round the sealed rooms: glowing rift with a bridge, crystal spines, hanging rocks"))
    print("scar: %d floor cells, %d dead pines, %d rift lights" % (len(cells), placed, 3))

# ================================================================================================================
# DRESSING PASS - models for the big shapes the painting shows: snow on Greyhorn and the border peaks, cliff bands on
# the ridges, the East Bluffs mesa rim, North Ridge's cliffs, rock over the cave blocks, the cave-mouth arch and the
# ruins on the gorge's north rim.  All visuals are models; collision stays with the terrain (and proxies for ruins).
# ================================================================================================================
def dress_pass():
    rng = np.random.RandomState(4242)
    meshes = {"spz_cliffw_%d" % k: KIT.build_cliff_wall("spz_cliffw_%d" % k, 500 + k) for k in range(4)}
    # light variant (7 x 5 grid, no boulders, ~1/5 the triangles) for stacked tiers and the far mountain walls
    meshes.update({"spz_cliffl_%d" % k: KIT.build_cliff_wall("spz_cliffl_%d" % k, 540 + k, nx=7, nz=5, boulders=False) for k in range(3)})
    meshes.update({"spz_snowcap_a": KIT.build_snowcap("spz_snowcap_a", 601, 22.0), "spz_snowcap_b": KIT.build_snowcap("spz_snowcap_b", 602, 14.0),
                   "spz_rockc_a": KIT.build_rock_cluster("spz_rockc_a", 611, 12.0), "spz_rockc_b": KIT.build_rock_cluster("spz_rockc_b", 612, 9.0),
                   "spz_cavearch": KIT.build_cave_arch("spz_cavearch", 621),
                   "spz_col_a": KIT.build_ruin_column("spz_col_a", 631), "spz_col_b": KIT.build_ruin_column("spz_col_b", 632),
                   "spz_col_whole": KIT.build_ruin_column("spz_col_whole", 633, broken=False), "spz_ruinblk": KIT.build_ruin_block("spz_ruinblk", 634)})
    M.MESHES.update(meshes)
    ultra = {"spz_cliffu_%d" % k: KIT.build_cliff_wall("spz_cliffu_%d" % k, 560 + k, nx=4, nz=3, boulders=False) for k in range(2)}
    for k in range(4): M.LOD_MESHES["spz_cliffw_%d" % k] = meshes["spz_cliffl_%d" % (k % 3)]
    for k in range(3): M.LOD_MESHES["spz_cliffl_%d" % k] = ultra["spz_cliffu_%d" % (k % 2)]
    M.LOD_MESHES["spz_snowcap_a"] = KIT.build_rock_cluster("spz_snowcap_a_lod", 601, 14.0, top="zsnow")
    M.LOD_DROP.update({"spz_crys_a", "spz_crys_b", "spz_col_a", "spz_col_b", "spz_col_whole", "spz_ruinblk"})
    M.LOD_DIST["spz_b_dress"] = 140.0
    M.BATCH = (("spz_b_dress", tuple(meshes) + ("spz_crys_a", "spz_crys_b"), 200.0, 0.0),)
    M.MESHES.update(meshes)
    cliffs = ["spz_cliffw_%d" % k for k in range(4)]
    lights = ["spz_cliffl_%d" % k for k in range(3)]
    def cliff(x, y, phi, hs=None, min_drop=4.0, base=None, stack=False, light_=False):
        """Cliff facing phi at (x, y), only where the ground really drops that way; its top meets the high side."""
        nx_, ny_ = math.cos(phi), math.sin(phi)
        z_hi = ground(x - nx_ * 5, y - ny_ * 5); z_lo = ground(x + nx_ * 7, y + ny_ * 7)
        if base is None:
            if z_hi - z_lo < min_drop: return False
            base = z_lo
            hs = max(0.55, min(1.8, (z_hi - z_lo + 3.0) / 11.5))
        gplace(rng.choice(lights if light_ else cliffs), x, y, KIT.face_yaw(phi), 1.0, z=base - 2.5)
        M.WORLD_LINES["mesh"][-1] = M.WORLD_LINES["mesh"][-1].replace("scale=1.00", "scale=%.2f" % hs)
        n[0] += 1
        if stack:                                   # a tall wall: climb the slope and stack more faces up to its top
            top = base + 13.0 * hs * 0.82
            px, py = x, y
            for _k in range(6):
                zmax = max(ground(px - nx_ * d, py - ny_ * d) for d in (6, 12, 20, 30))
                if zmax - top < 5.0: break
                for _s in range(40):                # walk uphill until the ground reaches the last face's top
                    if ground(px, py) >= top - 1.0: break
                    px, py = px - nx_ * 1.0, py - ny_ * 1.0
                hs2 = max(0.7, min(1.8, (zmax - top + 3.0) / 11.5))
                gplace(rng.choice(lights), px + nx_ * 1.5, py + ny_ * 1.5, KIT.face_yaw(phi + rng.uniform(-0.15, 0.15)), 1.0, z=top - 3.0)
                M.WORLD_LINES["mesh"][-1] = M.WORLD_LINES["mesh"][-1].replace("scale=1.00", "scale=%.2f" % hs2)
                n[0] += 1; top = top - 3.0 + 13.0 * hs2 * 0.82
        return True
    n = [0]
    # ridges: cliff walls on the downhill flank, stepping along the crest
    for pts, _a, hw in RIDGES:
        for (ax, ay), (bx, by) in zip(pts[:-1], pts[1:]):
            L_ = math.hypot(bx - ax, by - ay); ux, uy = (bx - ax) / L_, (by - ay) / L_
            for t in np.arange(10.0, L_, 24.0):
                cx, cy = ax + ux * t, ay + uy * t
                if not (X0 + PROXY_IN < cx < X1 - PROXY_IN and Y0 + PROXY_IN < cy < Y1 - PROXY_IN): continue
                for side in (1, -1):
                    nx_, ny_ = -uy * side, ux * side
                    px, py = cx + nx_ * 16.0, cy + ny_ * 16.0
                    if rng.rand() < 0.2: continue
                    cliff(px, py, math.atan2(ny_, nx_) + rng.uniform(-0.25, 0.25), min_drop=6.0)
    # mesa rims: East Bluffs all round, North Ridge on its north and east, Stonefall's basin edge on the west
    for (cx, cy), r, a0, a1 in ((AREAS[4][1], 90.0, 0, 360), (AREAS[1][1], 62.0, -30, 160), (AREAS[2][1], 70.0, 100, 250)):
        for a in np.arange(a0, a1, 13.0):
            ar = math.radians(a + rng.uniform(-3, 3)); px, py = cx + math.cos(ar) * r, cy + math.sin(ar) * r
            cliff(px, py, ar)
    # snow: Greyhorn's summit and the border peaks above the snowline
    gx, gy = MASSIF
    gplace("spz_snowcap_a", gx + 6, gy + 4, rng.uniform(0, 360), 1.3, z=ground(gx + 6, gy + 4) - 6.0)
    for k in range(3):
        a = rng.uniform(0, 2 * math.pi); x, y = gx + math.cos(a) * 26, gy + math.sin(a) * 26
        gplace("spz_snowcap_b", x, y, rng.uniform(0, 360), 1.0, z=ground(x, y) - 3.0)
    peaks = 0
    for x in np.arange(X0 + 20, X1 - 19, 70.0):
        for y in (Y0 + 22.0, Y1 - 22.0):
            if ground(x, y) > 100.0 and rng.rand() < 0.75:
                gplace(rng.choice(["spz_snowcap_a", "spz_snowcap_b"]), x + rng.uniform(-15, 15), y, rng.uniform(0, 360), rng.uniform(0.8, 1.2), z=ground(x, y) - 4.0); peaks += 1
    for y in np.arange(Y0 + 60, Y1 - 59, 70.0):
        for x in (X0 + 22.0, X1 - 22.0):
            if ground(x, y) > 100.0 and rng.rand() < 0.75:
                gplace(rng.choice(["spz_snowcap_a", "spz_snowcap_b"]), x, y + rng.uniform(-15, 15), rng.uniform(0, 360), rng.uniform(0.8, 1.2), z=ground(x, y) - 4.0); peaks += 1
    # cave: cliff faces on every exposed block side (never over the mouth), rock on the tops, rock arch at the mouth
    for x0, y0, x1, y1, top in PLUGS:
        for phi, mx, my, length in ((math.pi, x0, (y0 + y1) / 2, y1 - y0), (0.0, x1, (y0 + y1) / 2, y1 - y0),
                                    (-math.pi / 2, (x0 + x1) / 2, y0, x1 - x0), (math.pi / 2, (x0 + x1) / 2, y1, x1 - x0)):
            ox, oy = mx + math.cos(phi) * 3.0, my + math.sin(phi) * 3.0
            outside = max(ground(ox, oy), max((p[4] for p in PLUGS if p[0] - 0.5 <= ox <= p[2] + 0.5 and p[1] - 0.5 <= oy <= p[3] + 0.5), default=-99.0))
            exposed = top - outside
            if exposed < 2.0: continue
            mouth = abs(phi - math.pi) < 0.1 and x0 < 140.0                  # the tunnel's front face: keep the opening clear
            if mouth:                                                         # two faces flank the opening
                for yy in (y0 + 5.0, y1 - 5.0):
                    cliff(x0 - 0.8, yy, phi, hs=max(0.55, (top - outside + 3.0) / 11.5 * 0.6), base=outside)
            base = CAVE_Z + 8.5 if mouth else outside
            hs = max(0.6, (top - base + 3.0) / 11.5, length / 24.0)
            cliff(mx + math.cos(phi) * 0.6, my + math.sin(phi) * 0.6, phi, hs=hs, base=base)
        w, h = x1 - x0, y1 - y0
        if top - ground((x0 + x1) / 2, (y0 + y1) / 2) < -1.0: continue
        gplace("spz_rockc_a", (x0 + x1) / 2, (y0 + y1) / 2, rng.uniform(0, 360), max(w, h) / 22.0, z=top - 1.2)
    gplace("spz_cavearch", 137.5, 250.0, 0.0, 1.0, z=CAVE_Z - 0.3)
    for dy in (-4.6, 4.6):                                                    # glowing crystals in the cave mouth
        gplace(rng.choice(["spz_crys_a", "spz_crys_b"]), 141.0, 250.0 + dy, rng.uniform(0, 360), 1.6, z=CAVE_Z)
    # ravines by the Choir Hall: rock faces down both sides, boulders and blue crystals on the floor
    for pts, depth in RAVINES:
        for (ax, ay), (bx, by) in zip(pts[:-1], pts[1:]):
            L_ = math.hypot(bx - ax, by - ay); ux, uy = (bx - ax) / L_, (by - ay) / L_
            for t in np.arange(4.0, L_, 11.0):
                cx_, cy_ = ax + ux * t, ay + uy * t
                for side in (1, -1):
                    nx_, ny_ = -uy * side, ux * side                          # outward normal of this bank
                    z_lo = ground(cx_, cy_); z_hi = ground(cx_ + nx_ * 11.0, cy_ + ny_ * 11.0)
                    if z_hi - z_lo < 3.0: continue
                    cliff(cx_ + nx_ * 6.0, cy_ + ny_ * 6.0, math.atan2(-ny_, -nx_) + rng.uniform(-0.12, 0.12),
                          hs=max(0.3, (z_hi - z_lo - 1.2) / 10.7), base=z_lo + 0.5)    # top sits just under the grass rim
                if rng.rand() < 0.45:
                    gplace(rng.choice(["spz_crys_a", "spz_crys_b"]), cx_ + rng.uniform(-2, 2), cy_ + rng.uniform(-2, 2),
                           rng.uniform(0, 360), rng.uniform(1.0, 1.6), z=ground(cx_, cy_))
    # Rim Ruins: a broken colonnade on the gorge's north rim, glowing crystals in the rubble
    rx, ry = RIM_RUINS
    for k in range(8):
        a = math.radians(k * 45.0 + 10); x, y = rx + math.cos(a) * 14.0, ry + math.sin(a) * 9.0
        if k == 5: continue
        kind = "spz_col_whole" if k in (0, 4) else rng.choice(["spz_col_a", "spz_col_b"])
        gplace(kind, x, y, rng.uniform(0, 360), 1.0, z=ground(x, y))
        proxy(x - 1.3, y - 1.3, x + 1.3, y + 1.3, ground(x, y) - 0.5, ground(x, y) + 4.5)
    for dx, dy in ((-4, 2), (5, -3), (0, 12)):
        gplace("spz_ruinblk", rx + dx, ry + dy, rng.uniform(0, 360), 1.0, z=ground(rx + dx, ry + dy))
    for dx, dy in ((2, 3), (-6, -4), (8, 6), (-10, 5)):
        gplace(rng.choice(["spz_crys_a", "spz_crys_b"]), rx + dx, ry + dy, rng.uniform(0, 360), 1.5, z=ground(rx + dx, ry + dy))
    # the crag behind the Choir Hall: a continuous stacked rock wall along its foot (the painting's grey cliffs)
    for x in np.arange(HALL[0] - 112.0, HALL[0] + 113.0, 15.0):
        if abs(x - HALL[0]) < 20: continue                                    # the hall itself stands against it
        cliff(x + rng.uniform(-2, 2), CRAG_Y - 1.0, -math.pi / 2 + rng.uniform(-0.15, 0.15), min_drop=3.0, stack=True)
    # rock on every steep slope (the crag behind the Choir Hall, the mountain walls, the massif): grass only where
    # it could grow - the Unreal-canyon depth.  Cells steeper than ~42 deg get a cliff face turned downhill.
    steep = 0
    G = HQ; gyy, gxx = np.gradient(G, CELL)
    slope = np.hypot(gxx, gyy)
    cand = []
    for j in range(2, NY - 2, 3):
        for i in range(2, NX - 2, 3):
            if slope[j, i] < 0.9: continue
            x, y = X0 + i * CELL, Y0 + j * CELL
            if math.hypot(x - MASSIF[0], y - MASSIF[1]) < 60 and slope[j, i] < 1.3: continue   # the cave cladding covers it
            cand.append((slope[j, i], x, y, math.atan2(-gyy[j, i], -gxx[j, i])))
    rng2 = np.random.RandomState(99)
    rng2.shuffle(cand)
    taken = []
    for sl, x, y, phi in cand:
        if any(abs(x - tx) < 17 and abs(y - ty) < 17 for tx, ty in taken): continue
        far = not (X0 + PROXY_IN + 20 < x < X1 - PROXY_IN - 20 and Y0 + PROXY_IN + 20 < y < Y1 - PROXY_IN - 20)
        if cliff(x + rng2.uniform(-2, 2), y + rng2.uniform(-2, 2), phi + rng2.uniform(-0.2, 0.2), min_drop=5.0, stack=True, light_=far):
            taken.append((x, y)); steep += 1
        if steep >= 520: break
    M.batch_plants()
    L["mesh"].extend(M.WORLD_LINES["mesh"]); M.WORLD_LINES["mesh"].clear()
    print("dress pass: %d steep-slope rock faces" % steep)
    AREA_INFO.append(("Rim Ruins", rx, ry, ground(rx, ry), "broken colonnade on the gorge's north rim"))
    print("dress pass: %d cliff walls, %d border snowcaps, %d cave blocks clad" % (n[0], peaks, len(PLUGS)))

def trails():
    mb = M.MB("spz_trails")
    for k, (name, pts) in enumerate(TRAILS):
        part, _sp = M.build_path_strip(name, pts, width=2.0, seed=200 + k)
        mb.merge(part)
    M.reg("spz_trails", mb)
    L["mesh"].append("Mesh.Static %s 0 0 0 0.0 scale=1.00" % M.mpath("spz_trails"))

def zones():
    L["zone"].append("zone sound %.0f %.0f -20 %.0f %.0f 200 1 name=spz_amb_highland ambience=GameData/Audio/Ambience/Music_Atmo_1.wav volume=1.40" % (X0, Y0, X1, Y1))

# ================================================================================================================
# WORLD FILE
# ================================================================================================================
WALL_N = "add box 0 72 5 224 12 2 0 "
WALL_S = "add box 0 -72 5 224 12 2 0 "
SKY_OLD = "zone sky -122 -82 -12 160 82 52 1 name=silentpines_sky"
SKY_NEW = "zone sky %.0f %.0f -40 %.0f %.0f 200 1 name=silentpines_sky" % (X0, Y0, X1, Y1)

def split_wall(ln, y):
    rest = ln.split(" ", 9)[9] if ln.count(" ") >= 9 else ""
    a = (-112.0 + MOUTH_WALL[0]) / 2; wa = MOUTH_WALL[0] + 112.0
    b = (MOUTH_WALL[1] + 112.0) / 2; wb = 112.0 - MOUTH_WALL[1]
    return [("add box %.1f %d 5 %.1f 12 2 0 %s" % (a, y, wa, rest)).rstrip(),
            ("add box %.1f %d 5 %.1f 12 2 0 %s" % (b, y, wb, rest)).rstrip()]

def split_prefixes():
    a = (-112.0 + MOUTH_WALL[0]) / 2; wa = MOUTH_WALL[0] + 112.0
    b = (MOUTH_WALL[1] + 112.0) / 2; wb = 112.0 - MOUTH_WALL[1]
    return ["add box %.1f %d 5 %.1f 12 2 0" % (c, y, w) for y in (72, -72) for c, w in ((a, wa), (b, wb))]

def read_world():
    with open(WORLD_FILE, encoding="utf-8", newline="") as f: text = f.read()
    eol = "\r\n" if "\r\n" in text else "\n"
    text = text.replace("\r\n", "\n")
    if BEGIN in text:
        a = text.index(BEGIN); b = text.index(END, a) + len(END)
        tail = text[b:].lstrip("\n")
        text = text[:a].rstrip("\n") + ("\n\n" + tail if tail.strip() else "\n")
    return text, eol

HAND_WATER = [("GameData/Global/EFX/water_pool.png", "GameData/Worlds/Sektor_01_SilentPines/oztex/spz98_water_256.png"),
              ("GameData/Global/EFX/waterfall_streaks.png", "GameData/Worlds/Sektor_01_SilentPines/oztex/spz98_waterfall_256.png"),
              # relight: a warm sun raking across the hills (~38 deg, from the SSE, so the long shadows fall away
              # from the plains and the Choir Hall facade is lit) and a weak, cool, high sky fill from the north
              ("light directional 60 40 90 255 240 205 0.85", "light directional 30 -62 55 255 234 196 1.25"),
              ("light directional -45 -30 55 165 185 220 0.35", "light directional -30 50 85 150 176 226 0.22"),
              # the gorge floor's grass matches the meadow outside
              ("GameData/Worlds/EngineTest/oztex/tileset/05_grass_jungle_256.png", "GameData/Worlds/Sektor_01_SilentPines/oztex/spz98_grass_256.png")]

def edit_hand_lines(text, restore=False):
    out, merged = [], set()
    for ln in text.split("\n"):
        s = ln.strip()
        if not restore:
            if s.startswith(WALL_N) or s == WALL_N.strip(): out += [l + " flags=16" for l in split_wall(s, 72)]; continue
            if s.startswith(WALL_S) or s == WALL_S.strip(): out += [l + " flags=16" for l in split_wall(s, -72)]; continue
            # the split walls are collision only: gorge_walls() draws them as ruined-tech models
            if any(s == p or s.startswith(p + " ") for p in split_prefixes()) and "flags=16" not in s:
                out.append(ln.rstrip() + " flags=16"); continue
            if s.startswith(SKY_OLD): ln = ln.replace(SKY_OLD, SKY_NEW)
            for a_, b_ in HAND_WATER: ln = ln.replace(a_, b_)          # the gorge river/falls get the crystal water
        else:
            for a_, b_ in HAND_WATER: ln = ln.replace(b_, a_)
            if any(s == p or s.startswith(p + " ") for p in split_prefixes()):
                y = int(s.split()[3]); rest = s.split(" ", 9)[9].strip() if s.count(" ") >= 9 else ""
                rest = rest.replace(" flags=16", "").replace("flags=16", "").strip()
                if y not in merged:
                    merged.add(y); out.append(("add box 0 %d 5 224 12 2 0 %s" % (y, rest)).rstrip())
                continue
            if s.startswith(SKY_NEW): ln = ln.replace(SKY_NEW, SKY_OLD)
        out.append(ln)
    return "\n".join(out)

def write_world(text, eol, block):
    text = text.rstrip("\n") + "\n" + ("\n" + "\n".join(block) + "\n" if block else "")
    with open(WORLD_FILE, "w", encoding="utf-8", newline="") as f: f.write(text.replace("\n", eol))

def header():
    h = [BEGIN,
         "# Regional zone blockout: %d x %d units (x %.0f..%.0f, y %.0f..%.0f), heightmap %dx%d at %.0f u, z %.0f..%.0f." %
         (X1 - X0, Y1 - Y0, X0, X1, Y0, Y1, NX, NY, CELL, ZMIN, ZMIN + ZRANGE),
         "# Openings into the gorge: west gate (x -125..-111, y %.0f..%.0f, z 18), river mouths (x %.0f..%.0f, y +-72), crater slopes around the Scar." %
         (GATE_Y[0], GATE_Y[1], MOUTH_WALL[0], MOUTH_WALL[1]),
         "# Areas:"]
    for n, x, y, z, b in AREA_INFO: h.append("#   %-30s %7.1f %7.1f %6.1f  %s" % (n, x, y, z, b))
    h += L["note"]
    h.append("# Co-op: the server keeps NPC spawn heights, so every enemy group stands on flattened ground.")
    return h

def main():
    text, eol = read_world()
    if REMOVE:
        write_world(edit_hand_lines(text, restore=True), eol, None)
        print("zone blockout removed"); return
    text = edit_hand_lines(text)
    make_heightmap()
    KIT.make_textures()
    A98.make_textures()                        # includes the terrain grass (TERRAIN_TEX)
    make_formations()
    S98.make_textures()
    M.ground = ground
    gate_and_mouths(); build_riverbanks(); plateau_cracks(); borders(); greyhorn_cave(); greyhorn_outpost(); choir_hall(); enemy_areas(); pandora_grove(); art_pass(); grove_gate(); gorge_walls(); scar_pass(); dress_pass(); trails(); zones()
    terrain = "heightmap %s oztex/%s %.1f %.1f %.1f 1 %.0f %.0f %.0f" % (HMREL, TERRAIN_TEX, (X0 + X1) / 2, (Y0 + Y1) / 2, ZMIN,
                                                                     X1 - X0, ZRANGE, Y1 - Y0)
    block = header() + [terrain] + L["brush"] + L["mesh"] + L["light"] + L["entity"] + L["env"] + L["zone"] + [END]
    write_world(text, eol, block)
    nb = sum(1 for b in L["brush"] if "flags=16" not in b)
    print("zone blockout: %d lines, %d drawn brushes, %d proxies, %d npcs, %d pickups, %d lights" %
          (len(block), nb, len(L["brush"]) - nb, sum(1 for e in L["entity"] if e.startswith("npc")),
           sum(1 for e in L["entity"] if e.startswith("pickup")), len(L["light"])))

if __name__ == "__main__":
    main()
