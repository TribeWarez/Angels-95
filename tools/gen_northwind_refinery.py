#!/usr/bin/env python3
"""Northwind_Refinery detail / atmosphere / playability pass (deterministic, idempotent).

Run from anywhere:  python3 -I tools/gen_northwind_refinery.py [repo_root]

What it does to GameData/Worlds/Northwind_Refinery/:
  oztex/tileset/*.png   regenerates tileset slots 01-04, 06-08 at 128 px (same material meaning as before;
                        slot 05 - the tech panel - was already 128 px and is left alone) and adds
                        oztex/hazard_stripe.png.
  World.ozone           the hand-authored layout is NEVER edited.  Everything generated lives between
                        `# >>> GENERATED` / `# <<< GENERATED` markers (geometry block before the Lights
                        section, gameplay block at the very end so pickup / spawn ids stay stable) and is
                        rebuilt on every run.  No original line is edited (the moon stays at its measured 0.20).
  Music/Main.mp3        synthesised industrial night ambience (furnace rumble, wind, hum, clanks, bell).

Needs numpy + Pillow (+ ffmpeg for the ambience; skipped with a note if missing).
"""
import math, os, random, re, shutil, subprocess, sys, tempfile, wave
import numpy as np
from PIL import Image

_args = [a for a in sys.argv[1:] if not a.startswith("--")]
ROOT = os.path.abspath(_args[0]) if _args else os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
WNAME = "Northwind_Refinery"
WDIR = os.path.join(ROOT, "GameData", "Worlds", WNAME)
TILEDIR = os.path.join(WDIR, "oztex", "tileset")
WREL = "GameData/Worlds/" + WNAME
WORLD = os.path.join(WDIR, "World.ozone")
rng = random.Random(95)

# =============================================================================================
# TEXTURES
# =============================================================================================
def _vn(n, g, seed):
    r = np.random.RandomState(seed); lat = r.rand(g + 1, g + 1); lat[g, :] = lat[0, :]; lat[:, g] = lat[:, 0]
    xs = np.linspace(0, g, n, endpoint=False); xi = xs.astype(int); f = xs - xi; f = f * f * (3 - 2 * f)
    a = lat[np.ix_(xi, xi)]; b = lat[np.ix_(xi, xi + 1)]; c = lat[np.ix_(xi + 1, xi)]; d = lat[np.ix_(xi + 1, xi + 1)]
    fx = f[:, None]; fy = f[None, :]
    return (a * (1 - fx) + c * fx) * (1 - fy) + (b * (1 - fx) + d * fx) * fy

def fbm(n, g, octs, seed):
    out = np.zeros((n, n)); amp = 1.0; tot = 0.0
    for o in range(octs):
        out += amp * _vn(n, g * (2 ** o), seed + o * 17); tot += amp; amp *= 0.5
    return out / tot

BAYER = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]) / 16.0 - 0.5

def finish(rgb, bits=5):
    n = rgb.shape[0]; lv = (1 << bits) - 1
    d = np.tile(BAYER, (n // 4 + 1, n // 4 + 1))[:n, :n, None] / lv
    return (np.clip(np.round(np.clip(rgb + d * 0.8, 0, 1) * lv) / lv, 0, 1) * 255).astype(np.uint8)

def mix(a, b, t): return a + (b - a) * t[..., None]

def save(path, arr): Image.fromarray(arr).save(path)

def tex_snow(n=128, seed=1, drift=False):
    base = np.array([205, 222, 235]) / 255.0; shade = np.array([150, 175, 205]) / 255.0
    f = fbm(n, 4, 5, seed); X, Y = np.meshgrid(np.arange(n), np.arange(n), indexing="ij")
    ripple = 0.5 + 0.5 * np.sin((X * 0.55 + Y * 0.25) * (2 * math.pi / n) * 6 + f * 9)          # wind ripples
    t = np.clip(0.30 * f + 0.28 * ripple * (1 if not drift else 1.5) - 0.10, 0, 1)
    rgb = mix(base[None, None, :] * np.ones((n, n, 1)), shade[None, None, :] * np.ones((n, n, 1)), t * (0.55 if not drift else 0.8))
    r = np.random.RandomState(seed + 3); sp = r.rand(n, n) > 0.994                                   # ice glints
    rgb[sp] = rgb[sp] * 0.4 + 0.6
    return finish(rgb)

def tex_concrete(n=128, seed=3, joints=True, stain=0.35):
    f = fbm(n, 6, 5, seed); g = fbm(n, 24, 2, seed + 9)
    base = np.array([124, 133, 134]) / 255.0
    rgb = base[None, None, :] * (0.80 + 0.35 * f[..., None] + 0.10 * (g[..., None] - 0.5))
    st = np.clip(fbm(n, 3, 4, seed + 31) - 0.55, 0, 1) * 3.0 * stain                              # oily / rust runs
    rgb = mix(rgb, np.broadcast_to(np.array([70, 62, 56]) / 255.0, rgb.shape), np.clip(st, 0, 0.7))
    r = np.random.RandomState(seed); pits = r.rand(n, n) > 0.985; rgb[pits] *= 0.55
    if joints:
        h = n // 2
        for k in (0, h):
            rgb[k:k + 2, :] *= 0.55; rgb[:, k:k + 2] *= 0.55
        cr = np.zeros((n, n)); x = r.randint(10, n - 10); y = r.randint(10, n // 2 - 10)
        for _ in range(40):
            cr[y % n, x % n] = 1; y += 1; x += r.choice([-1, 0, 0, 1])
        rgb[cr > 0] *= 0.5
    return finish(rgb)

def tex_ceiling(n=128, seed=6):
    f = fbm(n, 5, 4, seed)
    rgb = (np.array([134, 136, 128]) / 255.0)[None, None, :] * (0.82 + 0.3 * f[..., None])
    for k in (0, n // 2):
        rgb[k:k + 2, :] *= 0.55; rgb[:, k:k + 2] *= 0.55
    for cx in (n // 4, 3 * n // 4):                                                                # bolt heads
        for cy in (n // 4, 3 * n // 4):
            rgb[cy - 1:cy + 2, cx - 1:cx + 2] *= 0.6
    st = np.clip(fbm(n, 3, 4, seed + 5) - 0.6, 0, 1) * 2.5
    rgb = mix(rgb, np.broadcast_to(np.array([90, 84, 70]) / 255.0, rgb.shape), np.clip(st, 0, 0.6))
    return finish(rgb)

def tex_rust_panel(n=128, seed=2):
    f = fbm(n, 4, 5, seed); g = fbm(n, 16, 3, seed + 4)
    rgb = (np.array([112, 78, 58]) / 255.0)[None, None, :] * (0.7 + 0.55 * f[..., None])
    blue = np.clip(fbm(n, 3, 3, seed + 21) - 0.45, 0, 1) * 3.0                                     # blue-grey paint left over
    rgb = mix(rgb, np.broadcast_to(np.array([96, 112, 130]) / 255.0, rgb.shape), np.clip(blue, 0, 0.8) * (0.4 + 0.6 * g))
    X, Y = np.meshgrid(np.arange(n), np.arange(n), indexing="ij")
    streak = (fbm(n, 2, 2, seed + 8) > 0.5) * (0.25 + 0.5 * (_vn(n, 12, seed + 2)))
    rgb *= (1 - 0.35 * streak[..., None] * (Y > n * 0.1)[..., None].astype(float))
    half = n // 2
    rgb[:, half - 1:half + 1] *= 0.4                                                               # two plates
    for px in (0, half):
        rgb[:, px:px + 1] *= 0.55
    for cx in (6, half - 7, half + 6, n - 7):                                                      # rivet columns
        for cy in range(6, n, 16):
            rgb[cy - 1:cy + 2, cx - 1:cx + 2] = np.array([160, 120, 85]) / 255.0 * 0.85
            rgb[cy + 1:cy + 3, cx:cx + 2] *= 0.5
    r = np.random.RandomState(seed + 5)
    for _ in range(26):                                                                            # scratches
        x = r.randint(0, n); y = r.randint(0, n); ln = r.randint(6, 22); dx = r.choice([-1, 1])
        for k in range(ln): rgb[(y + k) % n, (x + dx * (k // 4)) % n] *= 1.22
    return finish(rgb)

def tex_grate(n=128, seed=4):
    rgb = np.zeros((n, n, 3)) + np.array([30, 22, 18]) / 255.0
    f = fbm(n, 5, 3, seed); cell = n // 8
    for i in range(0, n, cell):
        rgb[i:i + 3, :] = np.array([128, 86, 58]) / 255.0 * (0.8 + 0.4 * f[i:i + 3, :, None])
        rgb[:, i:i + 3] = np.array([128, 86, 58]) / 255.0 * (0.8 + 0.4 * f[:, i:i + 3, None])
    rgb[:5, :] = np.array([150, 104, 70]) / 255.0; rgb[-5:, :] = rgb[:5, :]; rgb[:, :5] = rgb[:5, :5].mean(0)
    rgb[:, -5:] = rgb[:, :5]
    for i in range(0, n, n // 2):
        rgb[i:i + 5, :] = np.array([105, 72, 50]) / 255.0; rgb[:, i:i + 5] = np.array([105, 72, 50]) / 255.0
    return finish(rgb)

def tex_checker(n=128, seed=7):
    f = fbm(n, 6, 4, seed); k = n // 8
    X, Y = np.meshgrid(np.arange(n) // k, np.arange(n) // k, indexing="ij"); chk = ((X + Y) % 2).astype(float)
    light = np.array([150, 135, 120]) / 255.0; dark = np.array([58, 52, 50]) / 255.0
    rgb = mix(np.broadcast_to(dark, (n, n, 3)).copy(), np.broadcast_to(light, (n, n, 3)).copy(), chk) * (0.7 + 0.55 * f[..., None])
    rust = np.clip(fbm(n, 4, 4, seed + 2) - 0.5, 0, 1) * 2.4
    rgb = mix(rgb, np.broadcast_to(np.array([140, 84, 48]) / 255.0, rgb.shape), np.clip(rust, 0, 0.7))
    edge = ((np.arange(n) % k) < 2)[None, :] | ((np.arange(n) % k) < 2)[:, None]
    rgb[edge] *= 0.7
    return finish(rgb)

def tex_hazard(n=128):
    X, Y = np.meshgrid(np.arange(n), np.arange(n), indexing="ij"); band = (((X + Y) // 16) % 2).astype(float)
    rgb = mix(np.broadcast_to(np.array([34, 32, 30]) / 255.0, (n, n, 3)).copy(), np.broadcast_to(np.array([226, 176, 36]) / 255.0, (n, n, 3)).copy(), band)
    f = fbm(n, 5, 4, 99); rgb *= (0.62 + 0.5 * f[..., None])
    wear = np.clip(fbm(n, 4, 3, 77) - 0.55, 0, 1) * 3; rgb = mix(rgb, np.broadcast_to(np.array([110, 104, 98]) / 255.0, rgb.shape), np.clip(wear, 0, 0.6))
    return finish(rgb)

def make_textures():
    os.makedirs(TILEDIR, exist_ok=True)
    save(os.path.join(TILEDIR, "01_floor_snow.png"), tex_snow(128, 1))
    save(os.path.join(TILEDIR, "02_wall_metal.png"), tex_rust_panel(128, 2))
    save(os.path.join(TILEDIR, "03_floor_concrete.png"), tex_concrete(128, 3))
    save(os.path.join(TILEDIR, "04_wall_vent.png"), tex_grate(128, 4))
    save(os.path.join(TILEDIR, "06_ceil_concrete.png"), tex_ceiling(128, 6))
    save(os.path.join(TILEDIR, "07_wall_checker.png"), tex_checker(128, 7))
    save(os.path.join(TILEDIR, "08_floor_snow_b.png"), tex_snow(128, 8, drift=True))
    save(os.path.join(WDIR, "oztex", "hazard_stripe.png"), tex_hazard(128))

# =============================================================================================
# WORLD PARSING (read-only view of the hand-authored layout)
# =============================================================================================
GEN_A = "# >>> GENERATED"
GEN_B = "# <<< GENERATED"

def strip_generated(text):
    out = []; skip = False; drop_blank = False
    for ln in text.split("\n"):
        if ln.startswith(GEN_A): skip = True; continue
        if ln.startswith(GEN_B): skip = False; drop_blank = True; continue
        if skip: continue
        if drop_blank and ln == "": drop_blank = False; continue          # the blank line we wrote after each block
        drop_blank = False; out.append(ln)
    while out and out[-1] == "": out.pop()                                  # trailing blanks before the gameplay block
    return "\n".join(out) + "\n"

class Solid:
    __slots__ = ("kind", "cx", "cy", "x0", "y0", "x1", "y1", "z0", "z1", "r", "line")
    def __init__(s, kind, cx, cy, hx, hy, z0, z1, line):
        s.kind = kind; s.cx = cx; s.cy = cy; s.x0 = cx - hx; s.x1 = cx + hx; s.y0 = cy - hy; s.y1 = cy + hy
        s.z0 = z0; s.z1 = z1; s.r = max(hx, hy); s.line = line

def parse_solids(text):
    out = []
    for ln in text.split("\n"):
        p = ln.split()
        if len(p) < 9 or p[0] != "add" or p[1] not in ("box", "cyl"): continue
        try:
            v = [float(x) for x in p[2:10] if "=" not in x]
        except ValueError:
            continue
        if p[1] == "box":
            cx, cy, cz, w, h, d = v[:6]
            out.append(Solid("box", cx, cy, w / 2, d / 2, cz - h / 2, cz + h / 2, ln))
        else:
            cx, cy, zt, rt, rb, h = v[:6]
            r = max(rt, rb); out.append(Solid("cyl", cx, cy, r, r, zt - h, zt, ln))
    return [s for s in out if s.z1 > 0.06]

def pts(text, key):
    res = []
    for ln in text.split("\n"):
        p = ln.split()
        if p and p[0] == key:
            try: res.append((float(p[1]), float(p[2])))
            except (ValueError, IndexError): pass
    return res

def rect_dist(px, py, s):
    dx = max(s.x0 - px, 0, px - s.x1); dy = max(s.y0 - py, 0, py - s.y1)
    return math.hypot(dx, dy)

# =============================================================================================
# GEOMETRY HELPERS - every helper returns text lines; `add box` order is  cx cy cz  w  VERTICAL  d
# =============================================================================================
def f2(v): return "%.2f" % v

def B(cx, cy, cz, w, h, d, slot=2, extra=""):
    return "add box %s %s %s %s %s %s 0 %d%s" % (f2(cx), f2(cy), f2(cz), f2(w), f2(h), f2(d), slot, extra)

def C(cx, cy, ztop, rt, rb, h, slot=2, seg=12, extra=""):
    return "add cyl %s %s %s %s %s %s %d 0 %d%s" % (f2(cx), f2(cy), f2(ztop), f2(rt), f2(rb), f2(h), seg, slot, extra)

def GLOW(cx, cy, cz, w, h, d, col):
    return "add box %s %s %s %s %s %s 0 0 flags=16384 surfGlow=(%s,%s,%s)" % (f2(cx), f2(cy), f2(cz), f2(w), f2(h), f2(d), f2(col[0]), f2(col[1]), f2(col[2]))

def BULB(cx, cy, cz, col, r=0.13):
    return "add sph %s %s %s %s 6 flags=16384 surfGlow=(%s,%s,%s)" % (f2(cx), f2(cy), f2(cz), f2(r), f2(col[0]), f2(col[1]), f2(col[2]))

def DECAL(cx, cy, w, d, zc=0.02, th=0.04, tile=3.0, tex="hazard_stripe.png"):
    su = max(w, d) / tile / 16.0
    return "add box %s %s %s %s %s %s 0 texPath=%s/oztex/%s texScaleU=%.4f texScaleV=%.4f" % (f2(cx), f2(cy), f2(zc), f2(w), f2(th), f2(d), WREL, tex, su, su)

XMAS = [(1.0, 0.22, 0.16), (0.25, 1.0, 0.4), (1.0, 0.82, 0.3), (0.35, 0.55, 1.0)]

# yard interiors (inside the perimeter walls) and their identity colours
YARDS = {
    "N": dict(x0=-44, x1=44, y0=51, y1=119, c=(0, 85), col=(0.30, 0.80, 1.00)),
    "S": dict(x0=-44, x1=44, y0=-119, y1=-51, c=(0, -85), col=(1.00, 0.50, 0.15)),
    "W": dict(x0=-119, x1=-51, y0=-44, y1=44, c=(-85, 0), col=(0.40, 1.00, 0.55)),
    "E": dict(x0=51, x1=119, y0=-44, y1=44, c=(85, 0), col=(1.00, 0.35, 0.65)),
}
# lanes that must stay open: corridor mouths, trench doors, boiler door (x0,y0,x1,y1)
LANES = [(-8, 49, 8, 64), (-8, -64, 8, -49), (-64, -8, -49, 8), (49, -8, 64, 8),
         (30, 92, 46, 108), (-46, -108, -30, -92), (-64, -28, -48, -12), (62, 33, 78, 46), (-78, -46, -62, -33)]

# =============================================================================================
# BUILD
# =============================================================================================
def build():
    text = strip_generated(open(WORLD, encoding="utf-8").read())
    solids = parse_solids(text)
    starts = pts(text, "playerstart"); picks = pts(text, "pickup")
    new_solids = []                                     # (Solid) of things we place, so later pieces keep clear of them
    G = []                                              # geometry block lines
    P = []                                              # particle block
    L = []                                              # lights
    GP = []                                             # gameplay block (pickups) appended at file end

    def is_covered(s):
        for o in solids:
            if o is s: continue
            if o.z0 <= s.z1 + 0.05 and o.z1 > s.z1 + 0.05 and o.x0 <= s.cx <= o.x1 and o.y0 <= s.cy <= o.y1: return True
        return False

    def in_hall_or_boiler(s):
        if abs(s.cx) < 30.5 and abs(s.cy) < 30.5 and s.z1 < 14.5: return True
        if -50 < s.cx < -30 and -30 < s.cy < -6 and s.z1 < 10.5: return True
        return False

    def free(px, py, R, margin=2.4, extra=None):
        for s in solids + new_solids:
            if rect_dist(px, py, s) < R + margin: return False
        for (sx, sy) in starts:
            if math.hypot(px - sx, py - sy) < R + 4.0: return False
        for (sx, sy) in picks:
            if math.hypot(px - sx, py - sy) < R + 2.6: return False
        for (x0, y0, x1, y1) in LANES:
            if px + R > x0 and px - R < x1 and py + R > y0 and py - R < y1: return False
        return True

    def reg(kind, cx, cy, hx, hy, z1):
        new_solids.append(Solid(kind, cx, cy, hx, hy, 0, z1, ""))

    # ---------------------------------------------------------------- 1. snow on everything that would hold snow
    G.append("# --- Snow: a cap on every roof, wall top and tank (decorative; they sit above anything reachable) ---")
    ncap = 0
    for s in solids:
        w = s.x1 - s.x0; d = s.y1 - s.y0
        if in_hall_or_boiler(s) or is_covered(s): continue
        wall = (min(w, d) <= 1.01 and s.z1 >= 9.9 and s.z1 <= 10.1 and max(w, d) >= 6)
        if s.kind == "box":
            if not (wall or (min(w, d) >= 1.9 and s.z1 >= 1.4 and s.z1 <= 45)): continue
            if s.z1 > 20 and not (wall or s.z1 > 14 ): continue
            ex = 0.6 if wall else 0.25
            G.append(B(s.cx, s.cy, s.z1 + 0.14, w + ex, 0.28, d + ex, 1)); ncap += 1
        else:
            if s.r < 1.5 or s.z1 < 2 or s.z1 > 30 or s.r > 9: continue
            G.append(C(s.cx, s.cy, s.z1 + 0.26, s.r + 0.15, s.r + 0.15, 0.26, 1, 16)); ncap += 1

    # ---------------------------------------------------------------- 2. yard perimeter: buttresses + lamp poles + colour plates
    G.append("# --- Yard perimeter: buttress pilasters every ~14u, hazard thresholds, colour-coded door plates ---")
    walls = [s for s in solids if s.kind == "box" and abs((s.z0 + s.z1) / 2 - 5) < 0.01 and (s.z1 - s.z0) == 10 and min(s.x1 - s.x0, s.y1 - s.y0) <= 1.01 and max(s.x1 - s.x0, s.y1 - s.y0) >= 14]
    for wsl in walls:
        if in_hall_or_boiler(wsl): continue
        yd = min(YARDS.values(), key=lambda y: math.hypot(wsl.cx - y["c"][0], wsl.cy - y["c"][1]))
        horiz = (wsl.x1 - wsl.x0) > (wsl.y1 - wsl.y0)                        # wall runs along x
        n = int((wsl.x1 - wsl.x0 if horiz else wsl.y1 - wsl.y0) // 14)
        for i in range(n):
            t = -(n - 1) * 7 + i * 14
            if horiz:
                px = wsl.cx + t; sgn = 1 if yd["c"][1] > wsl.cy else -1; py = wsl.cy + sgn * 1.1
            else:
                py = wsl.cy + t; sgn = 1 if yd["c"][0] > wsl.cx else -1; px = wsl.cx + sgn * 1.1
            ok = True
            for o in solids + new_solids:
                if o is wsl: continue
                if rect_dist(px, py, o) < 2.0 and o.z0 < 10: ok = False; break
            for (x0, y0, x1, y1) in LANES:
                if x0 - 1 < px < x1 + 1 and y0 - 1 < py < y1 + 1: ok = False
            if not (yd["x0"] - 1 <= px <= yd["x1"] + 1 and yd["y0"] - 1 <= py <= yd["y1"] + 1): ok = False
            for (sx, sy) in starts:
                if math.hypot(px - sx, py - sy) < 3.2: ok = False
            if ok:
                G.append(B(px, py, 4.9, 1.3, 9.8, 1.3, 2)); G.append(B(px, py, 9.95, 1.7, 0.3, 1.7, 3))
                new_solids.append(Solid("box", px, py, 0.65, 0.65, 0, 10, ""))

    # door colour plates (yard side + hall side) and hazard thresholds
    doors = {"N": ((0, 50.62), (0, 29.38), 0, 1), "S": ((0, -50.62), (0, -29.38), 0, -1), "W": ((-50.62, 0), (-29.38, 0), 1, 0), "E": ((50.62, 0), (29.38, 0), 1, 0)}
    for k, (outer, inner, alongx, _s) in doors.items():
        col = YARDS[k]["col"]
        # yard side of the lintel strip (z 8.8..10 at the yard wall)
        if k in "NS":
            G.append(GLOW(outer[0], outer[1], 9.45, 11.0, 0.7, 0.16, col))
            G.append(GLOW(inner[0], inner[1], 11.4, 11.0, 1.0, 0.16, col))
            G.append(DECAL(0, outer[1] + (4.0 if k == "N" else -4.0), 12, 1.4))
        else:
            G.append(GLOW(outer[0] + (-0.0), 0, 9.45, 0.16, 0.7, 11.0, col))
            G.append(GLOW(inner[0], 0, 11.4, 0.16, 1.0, 11.0, col))
            G.append(DECAL(outer[0] + (4.0 if k == "E" else -4.0), 0, 1.4, 12))

    # lamp poles under the six yard lamps (the lights were floating); the pole top is at the light
    lamps = [(-40, 60), (40, 110), (-40, -110), (40, -60), (-110, 0), (110, 0)]
    for (lx, ly) in lamps:
        G.append(C(lx, ly, 8.3, 0.28, 0.4, 8.3, 2, 8))              # pole; the head sits just UNDER the light (z 9) so the lamp is not buried
        G.append(B(lx, ly, 8.55, 0.6, 0.3, 0.6, 2))
        G.append(GLOW(lx, ly, 8.72, 0.8, 0.14, 0.8, (1.0, 0.82, 0.55)))
        reg("cyl", lx, ly, 0.45, 0.45, 9)

    # ---------------------------------------------------------------- 3. cover clusters (playability)
    G.append("# --- Cover: jersey barriers, drum stacks, crate stacks, pipe bundles and snow berms in the empty middle of each yard ---")
    def snow_top(cx, cy, w, d, ztop): return B(cx, cy, ztop + 0.07, w + 0.14, 0.14, d + 0.14, 1)

    def t_barriers(cx, cy):
        o = rng.choice([0, 1]); ln = []
        for k in (-1, 1):
            if o == 0: ln += [B(cx, cy + k * 1.6, 0.55, 4.0, 1.1, 0.9, 3), snow_top(cx, cy + k * 1.6, 4.0, 0.9, 1.1)]
            else: ln += [B(cx + k * 1.6, cy, 0.55, 0.9, 1.1, 4.0, 3), snow_top(cx + k * 1.6, cy, 0.9, 4.0, 1.1)]
        return ln, 3.6, [(cx, cy, 2.6, 2.6, 1.2)]
    def t_barrier_L(cx, cy):
        s = rng.choice([-1, 1]); ln = [B(cx, cy, 0.55, 4.5, 1.1, 0.9, 3), snow_top(cx, cy, 4.5, 0.9, 1.1),
                                       B(cx + s * 1.8, cy + 2.2, 0.55, 0.9, 1.1, 3.6, 3), snow_top(cx + s * 1.8, cy + 2.2, 0.9, 3.6, 1.1)]
        return ln, 3.8, [(cx + s * 0.9, cy + 1.1, 3.0, 3.0, 1.2)]
    def t_drums(cx, cy):
        ln = []
        for (dx, dy) in ((-0.55, -0.4), (0.55, -0.4), (0.0, 0.55)):
            ln.append(C(cx + dx, cy + dy, 1.15, 0.5, 0.5, 1.15, 2, 10))
        ln.append(C(cx, cy - 0.0, 2.25, 0.5, 0.5, 1.1, 2, 10, "")) if rng.random() < 0.5 else None
        ln = [x for x in ln if x]
        return ln, 1.9, [(cx, cy, 1.5, 1.5, 2.3)]
    def t_crates(cx, cy):
        ln = [B(cx, cy, 1.0, 2.0, 2.0, 2.0, 7), snow_top(cx, cy, 2.0, 2.0, 2.0)]
        if rng.random() < 0.6:
            ln += [B(cx + 2.0, cy + 0.2, 0.8, 1.6, 1.6, 1.6, 7), snow_top(cx + 2.0, cy + 0.2, 1.6, 1.6, 1.6)]
        return ln, 3.0, [(cx + 0.9, cy + 0.1, 2.9, 1.6, 2.2)]
    def t_pipes(cx, cy):
        o = rng.choice([0, 1]); ln = []
        w, d = (6.0, 1.2) if o == 0 else (1.2, 6.0)
        ln += [B(cx, cy, 0.5, w, 1.0, d, 2), B(cx, cy, 1.15, w * (0.9 if o == 0 else 1), 0.3, d * (1 if o == 0 else 0.9), 4)]
        ln.append(snow_top(cx, cy, w, d, 1.3))
        return ln, 3.4, [(cx, cy, w / 2, d / 2, 1.4)]
    def t_berm(cx, cy):
        o = rng.choice([0, 1]); w, d = (8.0, 2.4) if o == 0 else (2.4, 8.0)
        return [B(cx, cy, 0.45, w, 0.9, d, 8)], 4.4, [(cx, cy, w / 2, d / 2, 0.9)]
    TEMPL = [t_barriers, t_barriers, t_barrier_L, t_drums, t_drums, t_crates, t_crates, t_pipes, t_berm]
    placed_by_yard = {k: [] for k in YARDS}
    for k, yd in YARDS.items():
        cells = []
        step = 11.0
        gx = yd["x0"] + 7
        while gx < yd["x1"] - 5:
            gy = yd["y0"] + 7
            while gy < yd["y1"] - 5:
                cells.append((gx + rng.uniform(-3, 3), gy + rng.uniform(-3, 3))); gy += step
            gx += step
        rng.shuffle(cells)
        count = 0
        for (px, py) in cells:
            if count >= 11: break
            tf = rng.choice(TEMPL)
            ln, R, fp = tf(px, py)
            if not free(px, py, R, 3.0): continue
            # keep 6.5 clear of the other new cover so lanes between pieces stay wide
            if any(math.hypot(px - o.cx, py - o.cy) < R + o.r + 4.2 for o in new_solids if o.z1 < 5): continue
            G += ln
            for (fx, fy, hx, hy, zt) in fp: reg("box", fx, fy, hx, hy, zt)
            placed_by_yard[k].append((px, py, R)); count += 1
        G.append("# %s yard: %d cover pieces" % (k, count))

    # ---------------------------------------------------------------- 4. hall: trusses, ribs, hazard frames, lamp shades, ceiling light
    G.append("# --- Central hall: roof trusses, wall ribs, hazard floor frames, hanging lamp shades ---")
    for x in (-24, -16, -8, 8, 16, 24):
        G.append(B(x, 0, 13.68, 0.7, 0.64, 55, 2))
    for yy in (-24, -12, 12, 24):
        G.append(B(0, yy, 13.74, 56, 0.52, 0.5, 2))
    for sy in (-1, 1):
        for x in (-22, -16, -10, 10, 16, 22):
            G.append(B(x, sy * 29.1, 6.5, 0.7, 13.0, 0.7, 2))
    # hazard frames: round the central machine block and under the two catwalk stair feet
    G += [DECAL(0, 6.6, 17, 1.0), DECAL(0, -6.6, 17, 1.0), DECAL(8.5, 0, 1.0, 12.2), DECAL(-8.5, 0, 1.0, 12.2)]
    # ceiling lamp housings above the 7.0 bridges (bottom at 13.2: the bridge rails at 7.7 keep >5.05 headroom)
    for (lx, ly) in ((-20, -20), (20, -20), (-20, 20), (20, 20)):
        G.append(C(lx, ly, 13.95, 0.55, 1.4, 0.7, 2, 10))
        G.append(GLOW(lx, ly, 13.22, 1.8, 0.08, 1.8, (1.0, 0.84, 0.6)))
    G.append(GLOW(0, 0, 3.12, 13.4, 0.1, 9.4, (0.18, 0.30, 0.20)))       # dim status panel on the machine-block top
    # status lights on the machinery (red/green)
    for (px, py, pz, c) in ((-14, 12, 2.15, (1, 0.2, 0.15)), (14, -12, 2.15, (0.25, 1, 0.4)), (-20, -10, 2.15, (1, 0.8, 0.3)), (8, -13, 2.15, (0.35, 0.55, 1))):
        G.append(BULB(px, py, pz, c, 0.18))

    # ---------------------------------------------------------------- 5. corridors: floor edge hazard, conduit, ceiling light strips
    G.append("# --- Corridors: hazard edge lines, ceiling conduit, colour-coded light strips ---")
    for k, (axis, c0, c1) in {"N": ("y", 31, 49), "S": ("y", -49, -31), "W": ("x", -49, -31), "E": ("x", 31, 49)}.items():
        col = YARDS[k]["col"]; mid = (c0 + c1) / 2; ln = c1 - c0
        for s in (-1, 1):
            if axis == "y":
                G.append(DECAL(s * 5.0, mid, 0.8, ln, 0.02, 0.04, 3.0)); G.append(B(s * 5.25, mid, 7.35, 0.3, 0.3, ln, 2))
            else:
                G.append(DECAL(mid, s * 5.0, ln, 0.8, 0.02, 0.04, 3.0)); G.append(B(mid, s * 5.25, 7.35, ln, 0.3, 0.3, 2))
        for i in range(4):
            t = c0 + 3 + i * 4.2
            if axis == "y": G.append(GLOW(0, t, 7.86, 0.7, 0.14, 2.6, col))
            else: G.append(GLOW(t, 0, 7.86, 2.6, 0.14, 0.7, col))

    # ---------------------------------------------------------------- 6. landmarks: stack bands, furnace slits, tower rings
    G.append("# --- Landmarks ---")
    for z in (22, 26, 30, 34):
        G.append(C(0, -95, z + 2.0, 3.2, 3.5, 2.0, 7 if z in (26, 34) else 3, 16))
    G.append(C(0, -95, 41.2, 3.4, 3.2, 1.2, 2, 16)); G.append(BULB(0, -95, 41.9, (1.0, 0.1, 0.08), 0.6))
    for i in range(4):
        G.append(GLOW(-12.92, -83 + i * 2.1, 4.2, 0.16, 1.2, 1.3, (1.0, 0.46, 0.1)))
    G.append(GLOW(-22, -73.92, 3.0, 5.2, 4.0, 0.16, (1.0, 0.40, 0.08)))                  # furnace mouth on the house's court face
    G.append(DECAL(-22, -72.5, 5.2, 1.6, 0.03))                                           # hazard apron at the furnace mouth
    for z in (4, 9, 13):
        G.append(C(30, -110, z + 0.5, 5.2 + (16 - z) * 0.18, 5.2 + (16 - z) * 0.18, 0.5, 3, 16))   # tower hoop bands
    G.append(GLOW(64, -12, 20.3, 5.4, 0.3, 5.4, (1.0, 0.2, 0.15)))                       # column warning light

    # ---------------------------------------------------------------- 7. string lights (the plant 'closed for Christmas')
    G.append("# --- String lights along the gantry, catwalk rails, dock canopy and pipe racks ---")
    def string(x0, y0, x1, y1, z, spacing, sag=0.35):
        n = max(2, int(math.hypot(x1 - x0, y1 - y0) / spacing))
        for i in range(n + 1):
            t = i / n; x = x0 + (x1 - x0) * t; y = y0 + (y1 - y0) * t
            G.append(BULB(x, y, z - sag * 4 * t * (1 - t), XMAS[i % 4]))
    string(-30, 62, 30, 62, 7.85, 2.6)                      # north-yard gantry
    string(-106, -37.5, -64, -37.5, 6.7, 2.8, 0.0); string(-106, -22.5, -64, -22.5, 6.7, 2.8, 0.0)   # dock canopy edges (bulb bottoms stay > 5.05 above the 1.0 dock)
    string(-26, -21.15, 26, -21.15, 7.9, 2.2); string(-26, 24.15, 26, 24.15, 7.9, 2.2)    # hall ring (outer rails)
    string(75.5, -34, 104.5, -34, 7.1, 2.4)                    # exchanger header

    # ---------------------------------------------------------------- 8. particles
    P.append("# --- Particles: stack smoke, tower steam, pipe leaks, furnace embers, hall vents ---")
    def smoke(x, y, z, rate, life, speed, spread, s0, s1, c0, c1, grav=-0.2, rad=0.5, dx=0.2):
        P.append("ParticleEmitter smoke %s %s %s %d %s %s %d %s %s %d %d %d %d %d %d %s %s %s 0 1 0" % (f2(x), f2(y), f2(z), rate, life, speed, spread, s0, s1, c0[0], c0[1], c0[2], c1[0], c1[1], c1[2], grav, rad, dx))
    smoke(0, -95, 41.4, 12, 9, 2.4, 9, 2.0, 10.0, (78, 76, 92), (38, 38, 54), -0.25, 1.4, 0.35)
    smoke(-22, -80, 16.4, 8, 6, 1.8, 10, 1.0, 5.0, (110, 96, 92), (46, 42, 56), -0.2, 1.0, 0.3)
    smoke(30, -110, 16.8, 14, 8, 2.0, 14, 3.0, 13.0, (190, 196, 215), (110, 118, 150), -0.15, 4.0, 0.15)
    smoke(64, -12, 20.6, 8, 6, 1.6, 12, 0.8, 4.0, (200, 205, 222), (110, 116, 146), -0.2, 1.2, 0.2)
    smoke(0, 100, 12.8, 6, 5, 1.2, 12, 0.6, 3.0, (200, 205, 222), (120, 126, 155), -0.2, 0.9, 0.1)
    smoke(70, 90, 6.2, 9, 2.2, 2.6, 14, 0.4, 2.3, (210, 214, 230), (130, 136, 165), -0.1, 0.5, 0.0)
    smoke(-68, -90, 6.2, 9, 2.2, 2.6, 14, 0.4, 2.3, (210, 214, 230), (130, 136, 165), -0.1, 0.5, 0.0)
    smoke(0, 0, 3.3, 5, 4.5, 1.2, 16, 0.5, 2.6, (180, 186, 200), (96, 100, 128), -0.1, 0.8, 0.0)
    smoke(-14, 12, 2.3, 4, 3.5, 1.0, 18, 0.4, 1.8, (180, 186, 200), (96, 100, 128), -0.1, 0.5, 0.0)
    smoke(-43, -25, 4.3, 5, 4.0, 1.0, 14, 0.5, 2.2, (150, 120, 104), (70, 60, 70), -0.1, 0.6, 0.0)
    smoke(90, -34, 6.9, 5, 3.5, 1.5, 12, 0.5, 2.4, (200, 205, 222), (110, 116, 146), -0.1, 0.6, 0.0)
    P.append("ParticleEmitter fire -8.00 -108.00 0.50 16 1.8 3.2 28 0.35 0.0 255 150 50 140 30 12 0.6 3.0 0 1 0 0")        # quench pit embers
    P.append("ParticleEmitter fire -22.00 -74.60 3.00 10 1.4 2.4 30 0.3 0.0 255 130 40 130 30 10 0.5 1.5 0 1 0 0")         # furnace mouth sparks
    P.append("ParticleEmitter fire -43.00 -25.00 4.40 6 1.2 1.6 20 0.25 0.0 255 160 70 150 40 20 0.4 1.0 0 1 0 0")         # boiler glow
    # hall dust / haze in the lamp light
    P.append("ParticleEmitter mist 0.00 0.00 6.00 4 8 0.3 90 1.2 4.0 120 130 160 60 66 90 0.0 24 0 0 1 0")
    P.append("ParticleEmitter mist -85.00 0.00 3.00 4 9 0.4 90 1.5 5.0 110 140 130 60 78 80 0.0 36 0 0 1 0")
    P.append("ParticleEmitter mist 85.00 0.00 3.00 4 9 0.4 90 1.5 5.0 130 110 140 78 62 84 0.0 36 0 0 1 0")

    # ---------------------------------------------------------------- 9. lights
    L.append("# --- Lights: one identity colour per yard (north, west, east); the originals above are untouched. 21 of 24 in all ---")
    L.append("light point 0 80 8 76 204 255 0.55 42 effect=4")
    L.append("light point -85 4 8 102 255 140 0.5 42 effect=4")
    L.append("light point 85 4 8 255 90 166 0.5 42 effect=4")
    # (The furnace-yard orange, the stack beacon and the hall fill were dropped for the 24-light budget: the furnace
    #  glow light already floods that court, the beacon is a glowing bulb only, and the four hall lamps cover the hall.)

    # ---------------------------------------------------------------- 10. gameplay block: pickups beside new cover, appended LAST
    GP.append("# Pickups beside the new cover: every yard gets a reason to cross it. Appended - never inserted - so the")
    GP.append("# network id (file order) of every pickup above is unchanged.")
    kinds = {"N": ["Ammo", "ManaVial", "HealthVial"], "S": ["HealthVial", "Ammo"], "W": ["HealthVial", "Ammo", "ManaVial"], "E": ["Ammo", "ManaVial", "HealthVial"]}
    npk = 0
    for k, pl in placed_by_yard.items():
        pl2 = sorted(pl, key=lambda a: -math.hypot(a[0] - YARDS[k]["c"][0], a[1] - YARDS[k]["c"][1]))
        want = list(kinds[k])
        for (px, py, R) in pl2:
            if not want: break
            cxn, cyn = YARDS[k]["c"]; ang = math.atan2(cyn - py, cxn - px)
            for da in (0, 1.2, -1.2, 2.4, -2.4):
                qx = px + math.cos(ang + da) * (R + 1.6); qy = py + math.sin(ang + da) * (R + 1.6)
                okp = all(rect_dist(qx, qy, o) > 1.6 for o in solids + new_solids if o.z0 < 3) and not any(
                    x0 - 1 < qx < x1 + 1 and y0 - 1 < qy < y1 + 1 for (x0, y0, x1, y1) in LANES) and \
                    YARDS[k]["x0"] + 3 < qx < YARDS[k]["x1"] - 3 and YARDS[k]["y0"] + 3 < qy < YARDS[k]["y1"] - 3 and \
                    all(math.hypot(qx - sx, qy - sy) > 4.0 for (sx, sy) in starts) and all(math.hypot(qx - sx, qy - sy) > 6.0 for (sx, sy) in picks)
                if okp:
                    GP.append("pickup %s %s %s 1.2 30" % (want.pop(0), f2(qx), f2(qy))); picks.append((qx, qy)); npk += 1; break
    # DM weapon spread: the three game weapons the plant lacked, one on each long route, all on open floor.
    GP.append("# DM weapon spread: one weapon per flank route - pipe trench corner, slag trench corner, west gatehouse.")
    GP.append("pickup flux_carbine 70.00 100.00 1.2 30")
    GP.append("pickup selenite_blade -70.00 -100.00 1.2 30")
    GP.append("pickup automag -114.00 -12.00 1.2 30")
    npk += 3
    return text, G, P, L, GP, ncap, npk

# =============================================================================================
# WORLD WRITE
# =============================================================================================
def write_world():
    text, G, P, L, GP, ncap, npk = build()
    marker = "# ============================================================================\n# Lights\n"
    assert marker in text, "Lights header not found"
    blk = [GEN_A + " geometry (tools/gen_northwind_refinery.py) - do not edit by hand; re-run the generator ---"] + G + [GEN_B + " geometry ---", ""]
    text = text.replace(marker, "\n".join(blk) + "\n" + marker, 1)
    # particles + lights go right after the original light block, before the Zones header
    zmark = "# ============================================================================\n# Zones\n"
    assert zmark in text, "Zones header not found"
    blk2 = [GEN_A + " atmosphere ---"] + L + P + [GEN_B + " atmosphere ---", ""]
    text = text.replace(zmark, "\n".join(blk2) + "\n" + zmark, 1)
    text = text.rstrip("\n") + "\n\n" + GEN_A + " gameplay ---\n" + "\n".join(GP) + "\n" + GEN_B + " gameplay ---\n"
    open(WORLD, "w", encoding="utf-8", newline="\n").write(text)
    return len(G), len(P), len(L), ncap, npk

# =============================================================================================
# AMBIENCE
# =============================================================================================
def make_ambience():
    SR = 32000; T = 64.0; XF = 3.0; r = np.random.RandomState(11)
    N = int((T + XF) * SR); t = np.arange(N) / SR
    def bn(lo, hi):
        sp = np.fft.rfft(r.randn(N)); f = np.fft.rfftfreq(N, 1 / SR)
        g = np.exp(-((np.log(np.maximum(f, 1.0)) - np.log(np.sqrt(lo * hi))) / (0.5 * np.log(hi / lo))) ** 2)
        x = np.fft.irfft(sp * g, N); return x / np.max(np.abs(x))
    def slow(p, ph=0.0, dp=0.5): return 1 - dp + dp * (0.5 + 0.5 * np.sin(2 * np.pi * t / p + ph))
    Lc = np.zeros(N); Rc = np.zeros(N)
    for ch, buf in enumerate((Lc, Rc)):
        buf += bn(60, 500) * slow(11.0 + 2 * ch, ch * 1.3, 0.8) * 0.26 + bn(500, 2200) * slow(6.0 + ch, 1.0 + ch, 0.9) * 0.05      # snow wind
        buf += bn(35, 110) * slow(17.0, ch * 0.7, 0.35) * 0.30                                                                      # furnace roar
    for f, a, ph in ((50.0, 0.10, 0.0), (100.0, 0.05, 1.0), (150.0, 0.025, 2.0), (66.0, 0.04, 0.4)):                                 # transformer hum
        s = np.sin(2 * np.pi * f * t) * a * slow(21.0, ph, 0.3); Lc += s; Rc += s * 0.95
    def add_at(buf, t0, sig):
        i = int(t0 * SR); n = min(len(sig), len(buf) - i)
        if n > 0: buf[i:i + n] += sig[:n]
    def clank(t0, f, pan, amp=0.06):
        tt = np.arange(int(2.2 * SR)) / SR
        s = (np.sin(2 * np.pi * f * tt) + 0.6 * np.sin(2 * np.pi * f * 2.4 * tt) + 0.4 * np.sin(2 * np.pi * f * 3.9 * tt)) * np.exp(-tt * 4.5) * amp
        for dl, g in ((0, 1.0), (0.31, 0.35), (0.66, 0.15)): add_at(Lc, t0 + dl, s * g * (1 - pan)); add_at(Rc, t0 + dl, s * g * pan)
    for t0, f, p in ((9.0, 210, 0.3), (17.5, 340, 0.7), (29.0, 180, 0.4), (41.0, 260, 0.6), (52.5, 150, 0.35)): clank(t0, f, p)
    def hiss(t0, d, pan, amp=0.05):
        tt = np.arange(int(d * SR)) / SR; s = r.randn(len(tt)) * np.sin(np.pi * tt / d) ** 2 * amp
        s = np.convolve(s, np.ones(6) / 6, mode="same"); add_at(Lc, t0, s * (1 - pan)); add_at(Rc, t0, s * pan)
    for t0, p in ((6.0, 0.2), (23.0, 0.8), (37.0, 0.5), (47.0, 0.3), (58.0, 0.7)): hiss(t0, 2.4, p)
    def bell(t0, f, pan, amp=0.04):
        tt = np.arange(int(5.0 * SR)) / SR
        s = (np.sin(2 * np.pi * f * tt) + 0.4 * np.sin(2 * np.pi * f * 2.76 * tt) + 0.2 * np.sin(2 * np.pi * f * 5.4 * tt)) * np.exp(-tt * 1.0) * amp
        for dl, g in ((0, 1.0), (0.5, 0.4), (1.0, 0.18)): add_at(Lc, t0 + dl, s * g * (1 - pan)); add_at(Rc, t0 + dl, s * g * pan)
    for t0, f, p in ((14.0, 523.3, 0.4), (14.9, 659.3, 0.5), (15.8, 784.0, 0.6), (44.0, 392.0, 0.5)): bell(t0, f, p)         # a far carol fragment
    def loopify(x):
        n = int(T * SR); xf = int(XF * SR); y = x[:n].copy(); fd = np.linspace(0, 1, xf); y[:xf] = y[:xf] * fd + x[n:n + xf] * (1 - fd); return y
    st = np.stack([loopify(Lc), loopify(Rc)], 1); st = st / np.max(np.abs(st)) * 0.55
    out = os.path.join(WDIR, "Music"); os.makedirs(out, exist_ok=True)
    wav = os.path.join(tempfile.mkdtemp(), "amb.wav")
    with wave.open(wav, "wb") as w:
        w.setnchannels(2); w.setsampwidth(2); w.setframerate(SR); w.writeframes((st * 32767).astype("<i2").tobytes())
    mp3 = os.path.join(out, "Main.mp3")
    if shutil.which("ffmpeg"):
        subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-i", wav, "-codec:a", "libmp3lame", "-b:a", "112k", mp3], check=True)
        print("wrote", mp3, os.path.getsize(mp3) // 1024, "KiB")
    else:
        print("ffmpeg missing - ambience skipped")
    os.remove(wav)

if __name__ == "__main__":
    make_textures()
    print("world: %d geometry lines, %d particles, %d lights, %d snow caps, %d pickups" % write_world())
    if "--no-audio" not in sys.argv: make_ambience()
