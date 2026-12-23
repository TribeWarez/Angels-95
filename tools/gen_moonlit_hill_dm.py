#!/usr/bin/env python3
"""Moonlit_Hill_DM - the deathmatch cut of Moonlit Hill (its own world; Moonlit_Hill itself is the campaign sanctuary).

    python3 tools/gen_moonlit_hill_dm.py [repo_root]           # rewrites GameData/Worlds/Moonlit_Hill_DM
    Angels95 --world Moonlit_Hill_DM --bake-lightmap 1.0      # re-bake the ground lightmap after a geometry change

It drives tools/gen_moonlit_hill.py (the base showcase generator - NOT gen_moonlit_sanctuary.py) as a library, so the
look is the same night hill: violet sky, moon, stone-ringed plateau, manor, hedge labyrinth, graveyard, standing
stones, windmill, firs.  For deathmatch it then:

  * Drops the five temple districts and their long paths (they made the map 400 x 400 - far too big for 12 players);
    the forest grows back over their sites and is now the backdrop outside the arena.
  * Walls the arena in: 186 x 192 units (x -84..102, y -80..112) with a dry-stone field wall that follows the ground
    and an invisible collision fence over it (flags=16), so nobody wanders into the backdrop.  Trees and rocks are
    cleared off the wall line.
  * Ruined walls as extra cover in the open meadows (with collision), placed off the paths and away from the pads.
  * The southern forest inside the arena is thinned (~45 %, grove ring and path avenues kept) and every fir inside the
    arena gets a collision trunk, so trees are real cover instead of walk-through scenery.
  * Spawns: 16 pads over every area (hill, meadow, stones, grove, windmill, manor, maze, graveyard and the four
    copses), each 8+ units from the next and facing open ground.
  * Weapons: one per area - rifle on the plateau (long sightlines, exposed), shotgun in the graveyard, smg in the grove,
    automag in the manor, flux carbine at the windmill, etheral waver in the stone circle, selenite blade at the
    spawn meadow junction - and the Powerup in the labyrinth centre (60 s).  Health/ammo spread over the copses.
  * No NPCs (the RPG hub defs are bound to world `Moonlit_Hill`), no portals, no quest anchors.
  * Own sky-zone def (skyzone_moonlit_hill_dm.ozls, zone `moonlit_hill_dm_sky`), own textures and models (the world
    packs on its own), per-area ambience without the temples, levelinfo: 12 players, 3 s respawn, 10 minutes, 30 frags.

The `lightmap` line survives a re-run as long as oztex/lightmap.png exists.
"""
import os, sys, math, shutil, glob, importlib.util
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ARGS = [a for a in sys.argv[1:] if not a.startswith("--")]
ROOT = os.path.abspath(ARGS[0]) if ARGS else os.path.abspath(os.path.join(HERE, ".."))
_argv = sys.argv[:]
sys.argv = [sys.argv[0], ROOT]
_spec = importlib.util.spec_from_file_location("gen_moonlit_hill_dmlib", os.path.join(HERE, "gen_moonlit_hill.py"))
M = importlib.util.module_from_spec(_spec); sys.modules[_spec.name] = M; _spec.loader.exec_module(M)
sys.argv = _argv

WORLD = "Moonlit_Hill_DM"
SRC = os.path.join(ROOT, "GameData", "Worlds", "Moonlit_Hill")
WDIR = os.path.join(ROOT, "GameData", "Worlds", WORLD)
M.WORLD_NAME = WORLD
M.WDIR = WDIR
M.TEXDIR = os.path.join(WDIR, "oztex")
M.TILEDIR = os.path.join(M.TEXDIR, "tileset")
M.HMDIR = os.path.join(M.TEXDIR, "heightmaps")
M.MODELDIR = os.path.join(WDIR, "Models")
M.WREL = "GameData/Worlds/" + WORLD
M.TEXSRC = {k: M.TILEDIR for k in M.TEXSRC}
for d in (M.TILEDIR, M.HMDIR, M.MODELDIR, os.path.join(WDIR, "Music")):
    os.makedirs(d, exist_ok=True)

# ---- no temple districts: the extension keeps its meshes/textures registered but builds nothing ----------------------
EXT = M.EXT
EXT.build = lambda *_a, **_k: None
EXT.PATHS[:] = []
EXT.CLEAR[:] = []
EXT.ENT[:] = []
EXT.in_site = lambda x, y, extra=0.0: False

ARENA = (-84.0, -80.0, 102.0, 112.0)            # x0, y0, x1, y1 (inside of the boundary wall)
SKY = "moonlit_hill_dm_sky"

def dm_ambience():
    out = []
    def z(name, x0, y0, z0, x1, y1, z1, n, vol):
        out.append("zone sound %.1f %.1f %.1f %.1f %.1f %.1f 1 name=%s ambience=%s volume=%.2f" % (x0, y0, z0, x1, y1, z1, name, M.AMB % n, vol))
    z("moonlit_dm_amb_outdoor", -205, -205, -10, 205, 205, 90, 1, 1.6)
    gx, gy = M.GY; z("moonlit_dm_amb_graveyard", gx - 16, gy - 16, -10, gx + 16, gy + 16, 40, 2, 1.8)
    mx, my = M.MAZE; h = 9 * 4.5 / 2 + 1.0; z("moonlit_dm_amb_labyrinth", mx - h, my - h, -10, mx + h, my + h, 30, 3, 1.4)
    ox, oy = M.HOUSE; z("moonlit_dm_amb_manor", ox - 6.6, oy - 4.6, -2, ox + 6.6, oy + 4.6, 10.5, 3, 1.0)
    bx, by = M.HILL_B; z("moonlit_dm_amb_stones", bx - 12, by - 12, -10, bx + 12, by + 12, 40, 2, 1.5)
    return out
M.ambience_zone_lines = dm_ambience

# =================================================================================================================
def wall_dist(x, y):
    x0, y0, x1, y1 = ARENA
    return min(abs(x - x0), abs(x - x1), abs(y - y0), abs(y - y1)) if (x0 - 6 < x < x1 + 6 and y0 - 6 < y < y1 + 6) else 99.0

def filter_instances(drop):
    keep = [not drop(i) for i in M.INST]
    n = len(keep)
    M.INST[:] = [M.INST[k] for k in range(n) if keep[k]]
    M.WORLD_LINES["mesh"][:] = [M.WORLD_LINES["mesh"][k] for k in range(n) if keep[k]]
    return n - sum(keep)

SOLID = set(M.HARD_R) | set(M.STRUCT_R) | set(getattr(M, "COLLIDER_CYL", {})) | set(getattr(M, "COLLIDER_BOX", {}))

def inside(x, y, pad=0.0):
    x0, y0, x1, y1 = ARENA
    return x0 - pad < x < x1 + pad and y0 - pad < y < y1 + pad

FIR_TRUNK = {"fir_small": (5.5, 2.0), "fir_mid": (9.0, 3.0), "fir_tall": (14.0, 4.2)}    # (h, rmax) as gen_moonlit_hill builds them
def trunk_colliders():
    """Firs inside the arena get a collision trunk (a fir is otherwise walk-through and gives no cover)."""
    n = 0
    for (nm, x, y, z, yaw, sc) in M.INST:
        if nm not in FIR_TRUNK or not inside(x, y): continue
        h, rmax = FIR_TRUNK[nm]
        r = max(0.35, rmax * 0.09 * sc + 0.08); top = z + h * 0.6 * sc
        M.WORLD_LINES["brush"].append("add cyl %.2f %.2f %.2f %.2f %.2f %.2f 6 0 flags=16" % (x, y, top, r, r, top - (z - 0.5)))
        n += 1
    return n

def boundary():
    """Dry-stone field wall along the four sides (visual pieces follow the ground) + collision fence boxes."""
    x0, y0, x1, y1 = ARENA
    sides = [((x0, y0), (x1, y0)), ((x1, y0), (x1, y1)), ((x1, y1), (x0, y1)), ((x0, y1), (x0, y0))]
    n = 0
    for (a, b) in sides:
        dx, dy = b[0] - a[0], b[1] - a[1]; L = math.hypot(dx, dy); ux, uy = dx / L, dy / L
        nx, ny = uy, -ux                                    # outward normal (sides run counter-clockwise)
        yaw = -math.degrees(math.atan2(uy, ux))
        k = int(L / 3.8) + 1
        for i in range(k):
            t = (i + 0.5) * L / k
            x, y = a[0] + ux * t + nx * 0.45, a[1] + uy * t + ny * 0.45
            M.place("stone_wall_straight_4m", x, y, yaw=yaw, scale=1.0, dz=-0.35); n += 1
        seg = 10.0; m = int(math.ceil(L / seg))
        for i in range(m):
            t0, t1 = i * L / m, (i + 1) * L / m; tm = (t0 + t1) / 2
            zs = [float(M.ground(a[0] + ux * t + nx * s, a[1] + uy * t + ny * s)) for t in np.linspace(t0, t1, 6) for s in (-3.0, 0.45, 2.0)]
            zlo, zhi = min(zs) - 2.0, max(zs) + 7.0
            cx, cy = a[0] + ux * tm + nx * 0.45, a[1] + uy * tm + ny * 0.45
            w, d = (abs(ux) * (t1 - t0) + abs(nx) * 1.2 + 0.4, abs(uy) * (t1 - t0) + abs(ny) * 1.2 + 0.4)
            M.WORLD_LINES["brush"].append("add box %.2f %.2f %.2f %.2f %.2f %.2f 0 flags=16" % (cx, cy, (zlo + zhi) / 2, w, zhi - zlo, d))
    for (cx, cy) in ((x0, y0), (x1, y0), (x1, y1), (x0, y1)):
        M.place("stone_wall_corner", cx + (0.45 if cx > 0 else -0.45), cy + (0.45 if cy > 0 else -0.45), yaw=0.0, dz=-0.3)
    return n

PADS = []    # (x, y, yaw)
PICKS = []   # (kind, x, y, respawn)

def dm_entities():
    E = M.WORLD_LINES["entity"]
    hx, hy = M.HC; bx, by = M.HILL_B; cx_, cy_ = M.HILL_C; gx, gy = M.GROVE; mx, my = M.MAZE; ox, oy = M.HOUSE
    # the labyrinth centre becomes the Powerup (risky, one way in and out)
    for i, ln in enumerate(E):
        t = ln.split()
        if t[0] == "pickup" and t[1] == "HealthVial" and abs(float(t[2]) - mx) < 0.01 and abs(float(t[3]) - my) < 0.01:
            E[i] = "pickup Powerup %s %s %s 60" % (t[2], t[3], t[4])
    for ln in E:
        t = ln.split()
        if t[0] == "playerstart": PADS.append((float(t[1]), float(t[2]), float(t[4])))
        if t[0] == "pickup": PICKS.append((t[1], float(t[2]), float(t[3]), int(t[5])))
    weapons = [("rifle_01", hx + 4.0, hy - 5.0), ("shotgun_01", 40.0, 94.5), ("smg_01", gx + 0.5, gy + 4.0),
               ("flux_carbine", cx_ + 4.0, cy_ - 6.0), ("etheral_waver", bx + 3.0, by - 3.0), ("selenite_blade", -24.0, 4.0)]
    for (k, x, y) in weapons:
        E.append("pickup %s %.1f %.1f %.2f 30" % (k, x, y, M.ground(x, y) + 1.0)); PICKS.append((k, x, y, 30))
    E.append("pickup automag %.1f %.1f %.2f 30" % (ox - 3.5, oy + 1.0, M.ground(ox, oy) + 0.7 + 1.0)); PICKS.append(("automag", ox - 3.5, oy + 1.0, 30))
    extra_pads = [(88.0, 6.0, 270), (60.0, -60.0, 0), (-70.0, -36.0, 90), (-50.0, 40.0, 90), (8.0, 100.0, 0)]
    for (x, y, yw) in extra_pads:
        E.append("playerstart %.1f %.1f %.2f %d" % (x, y, M.ground(x, y) + 0.6, yw)); PADS.append((x, y, yw))
    extra = [("Ammo", 86.0, 12.0), ("Medkit", 64.0, -66.0), ("Ammo", -66.0, -42.0), ("HealthVial", -46.0, 34.0),
             ("Ammo", 12.0, -6.0), ("HealthVial", 4.0, 104.0), ("ManaVial", 92.0, 60.0), ("Medkit", -78.0, 20.0)]
    for (k, x, y) in extra:
        E.append("pickup %s %.1f %.1f %.2f 30" % (k, x, y, M.ground(x, y) + 1.0)); PICKS.append((k, x, y, 30))

def ruins(rng):
    """Two-piece ruined walls (L-shaped) in the open meadows: cover with collision."""
    hx, hy = M.HC
    cands = [(-40.0, -22.0), (24.0, -38.0), (66.0, 22.0), (-58.0, 18.0), (28.0, 34.0), (-10.0, -24.0), (80.0, -30.0), (-6.0, 46.0)]
    placed = []
    for (x, y) in cands:
        if len(placed) >= 5: break
        if M.near_path(x, y, 5.5) or math.hypot(x - hx, y - hy) < 26: continue
        if any(math.hypot(x - px, y - py) < 9 for (px, py, _) in PADS) or any(math.hypot(x - qx, y - qy) < 5 for (_, qx, qy, _) in PICKS): continue
        if any(math.hypot(x - a, y - b) < 24 for (a, b) in placed): continue
        a = float(rng.uniform(0, 90))
        for (ox_, oy_, yaw) in ((0.0, 0.0, a), (2.2 * math.cos(math.radians(a)) - 1.6 * math.sin(math.radians(a)),
                                                 -2.2 * math.sin(math.radians(a)) - 1.6 * math.cos(math.radians(a)), a + 90)):
            px, py = x + ox_, y + oy_
            M.place("stone_wall_straight_4m", px, py, yaw=-yaw, dz=-0.3)
            c, s = abs(math.cos(math.radians(yaw))), abs(math.sin(math.radians(yaw)))
            ex, ey = 4.0 * c + 0.9 * s, 4.0 * s + 0.9 * c
            z0 = float(M.ground(px, py)) - 0.3
            M.WORLD_LINES["brush"].append("add box %.2f %.2f %.2f %.2f %.2f %.2f 0 flags=16" % (px, py, z0 + 1.4, ex, 2.8, ey))
        placed.append((x, y))
    return placed

def dm_env():
    env = M.WORLD_LINES["env"]
    for i, ln in enumerate(env):
        if ln.startswith("zone sky") and "name=moonlit_hill_sky" in ln:
            env[i] = ln.replace("name=moonlit_hill_sky", "name=" + SKY)
        if ln.startswith("levelinfo "):
            t = ln.split()
            t[1:8] = ["7", "12", "3", "1", "10", "30", "0"]          # DM: 12 players, 3 s respawn, 10 min, 30 frags
            env[i] = " ".join(t)

def write_world_dm(placed_ruins, nwall):
    W = M.WORLD_LINES
    lm = ""
    old = os.path.join(WDIR, "World.ozone")
    if os.path.exists(os.path.join(M.TEXDIR, "lightmap.png")) and os.path.exists(old):
        for ln in open(old, encoding="utf-8"):
            if ln.startswith("lightmap "): lm = ln.strip()
    x0, y0, x1, y1 = ARENA
    out = ["# OZONE world: Moonlit_Hill_DM (deathmatch)",
           "# Format: ozone v1.0.  Generated by tools/gen_moonlit_hill_dm.py (drives tools/gen_moonlit_hill.py) - re-run it, do not hand edit.",
           "#",
           "# The deathmatch cut of Moonlit Hill: the night hill with the stone-ringed plateau, the manor, the hedge labyrinth,",
           "# the graveyard, the standing stones and the windmill, without the five temple districts.  Arena x %.0f..%.0f, y %.0f..%.0f," % (x0, x1, y0, y1),
           "# walled by a dry-stone field wall (%d pieces) with a collision fence over it; the forest beyond is backdrop." % nwall,
           "# %d pads, weapons one per area, Powerup in the labyrinth centre.  Ruined-wall cover at %s." %
           (len(PADS), ", ".join("(%.0f, %.0f)" % p for p in placed_ruins)),
           "# Sky zone `%s` is mirrored in skyzone_moonlit_hill_dm.ozls - keep the two in step." % SKY,
           "",
           "# --- brushes: moon billboards, plinth, terrain, boundary fence, ruin colliders ----"] + W["brush"] + \
          ["", "# --- entities --------------------------------------------------------------------"] + W["entity"] + \
          ["", "# --- lights, wind, zones, level rules ---------------------------------------------"] + W["env"] + \
          ["", "# --- static meshes: wall ring, props, forest -------------------------------------"] + W["mesh"] + \
          ([("# Baked ground lightmap (AngelEd Tools > Build Lightmap, or Angels95 --bake-lightmap)"), lm] if lm else []) + [""]
    with open(old, "w", newline="\n", encoding="utf-8") as f:
        f.write("\n".join(out))
    sky = M.WREL + "/oztex/sky_moonlit_clouds.png"
    ozls = '''// Moonlit_Hill_DM - world sky zone (name=%s in World.ozone).
// The entity name must match the OZONE zone's name= exactly: the registry scopes world defs by name and zone.enter is
// dispatched on that key.  Same night as Moonlit_Hill (moon 0.42, fill 0.11, indigo fog 0.0038, blue-violet ambient).
entity "%s" : skyzone {
    fog_color = (0.055, 0.055, 0.15)
    fog_density = 0.0038
    ambient_light = (0.095, 0.105, 0.23)
    skybox = "%s"
    actions {
        on_enter {
            set_fog 0.055 0.055 0.15 0.0038
            set_ambient 0.095 0.105 0.23
            set_skybox "%s"
            say "Moonlit Hill - deathmatch"
        }
        on_exit {
            restore_fog
            restore_skybox
        }
    }
}
''' % (SKY, SKY, sky, sky)
    with open(os.path.join(WDIR, "skyzone_moonlit_hill_dm.ozls"), "w", newline="\n", encoding="utf-8") as f:
        f.write(ozls)

def prune_models():
    text = open(os.path.join(WDIR, "World.ozone"), encoding="utf-8").read()
    n = 0
    for g in glob.glob(os.path.join(M.MODELDIR, "*.glb")):
        if "/Models/" + os.path.basename(g) not in text:
            try: os.remove(g); n += 1
            except OSError: pass
    return n

def main():
    M.make_textures()
    M.make_heightmap()
    st = M.build_all_meshes()
    M.assemble_world()
    rng = np.random.RandomState(1995)
    dm_entities()
    pts = [(x, y) for (x, y, _) in PADS] + [(x, y) for (_, x, y, _) in PICKS]
    nd = filter_instances(lambda i: (i[1] != 0.0 or i[2] != 0.0) and (
        (wall_dist(i[1], i[2]) < 3.2 and i[0] in SOLID | {"fern", "grass_tuft", "grass_clump", "bush"}) or
        (i[0] in SOLID and any(math.hypot(i[1] - x, i[2] - y) < 2.4 for (x, y) in pts))))
    # thin the southern forest inside the arena (sightlines and room to move); the grove ring and path avenues stay
    gx, gy = M.GROVE
    nd += filter_instances(lambda i: i[0].startswith("fir_") and inside(i[1], i[2]) and i[2] < -28 and
                           math.hypot(i[1] - gx, i[2] - gy) > 26 and not M.near_path(i[1], i[2], 8.0) and rng.rand() < 0.45)
    nwall = boundary()
    placed = ruins(rng)
    nd += filter_instances(lambda i: i[0] in M.HARD_R and any(math.hypot(i[1] - x, i[2] - y) < 5.0 for (x, y) in placed))
    dm_env()
    M.add_prop_colliders()
    ntr = trunk_colliders()
    M.batch_plants()
    write_world_dm(placed, nwall)
    music = os.path.join(SRC, "Music", "Main.mp3")
    if os.path.exists(music): shutil.copyfile(music, os.path.join(WDIR, "Music", "Main.mp3"))
    npr = prune_models()
    print("Moonlit_Hill_DM: %d pads, %d pickups, %d wall pieces, %d ruins, %d props cleared, %d fir trunk colliders, %d unused models pruned"
          % (len(PADS), len(PICKS), nwall, len(placed), nd, ntr, npr))

if __name__ == "__main__":
    main()
