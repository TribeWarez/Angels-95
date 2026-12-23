#!/usr/bin/env python3
"""Generate the Moonlit_Hill showcase world for Angels95 (OZONE format).

Writes everything under GameData/Worlds/Moonlit_Hill/:
  World.ozone, skyzone_moonlit_hill.ozls
  oztex/            tileset slots, heightmap, sky, moon, prop textures (PNG)
  Models/           GLB props + terrain pieces (Y-up, textures embedded)

Pure Python (numpy + Pillow); deterministic (fixed seeds).  Re-run to rebuild:
    python3 tools/gen_moonlit_hill.py [repo_root]

Mesh authoring is done in OZONE space (Z-up).  The GLB writer applies the same
swap the engine applies to every Mesh.Static (x,y,z)->(x,z,y) and flips the
triangle winding to compensate for the reflection.
"""
import base64, io, json, math, os, struct, sys
import numpy as np
from PIL import Image
import importlib.util
_sp = importlib.util.spec_from_file_location("moonlit_extension", os.path.join(os.path.dirname(os.path.abspath(__file__)), "moonlit_extension.py"))
EXT = importlib.util.module_from_spec(_sp); _sp.loader.exec_module(EXT)      # five temple areas + their paths; see that file's header
_ME = sys.modules[__name__]

ROOT = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else \
    os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
WORLD_NAME = "Moonlit_Hill"
WDIR = os.path.join(ROOT, "GameData", "Worlds", WORLD_NAME)
TEXDIR = os.path.join(WDIR, "oztex")
TILEDIR = os.path.join(TEXDIR, "tileset")
HMDIR = os.path.join(TEXDIR, "heightmaps")
MODELDIR = os.path.join(WDIR, "Models")
WREL = "GameData/Worlds/" + WORLD_NAME          # path prefix used inside World.ozone
for d in (TILEDIR, HMDIR, MODELDIR):
    os.makedirs(d, exist_ok=True)

# ----------------------------------------------------------------------------
# noise / colour helpers
# ----------------------------------------------------------------------------
def smoothstep(a, b, x):
    t = np.clip((np.asarray(x, dtype=float) - a) / (b - a), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)

def lerp(a, b, t):
    return a + (b - a) * t

def vnoise_at(X, Y, gx, gy, seed):
    """Periodic value noise sampled at unit coords X,Y (arrays, wrap at 1)."""
    g = np.random.RandomState(seed).rand(gy, gx)
    xs = (X % 1.0) * gx
    ys = (Y % 1.0) * gy
    x0 = np.floor(xs).astype(int); y0 = np.floor(ys).astype(int)
    fx = xs - x0; fy = ys - y0
    sx = fx * fx * (3 - 2 * fx); sy = fy * fy * (3 - 2 * fy)
    x0 %= gx; y0 %= gy
    x1 = (x0 + 1) % gx; y1 = (y0 + 1) % gy
    a = g[y0, x0]; b = g[y0, x1]; c = g[y1, x0]; d = g[y1, x1]
    return lerp(lerp(a, b, sx), lerp(c, d, sx), sy)

def grid(w, h):
    X, Y = np.meshgrid(np.arange(w) / w, np.arange(h) / h)
    return X, Y

def fbm_at(X, Y, gx, gy, octaves, seed):
    tot = np.zeros_like(X); amp = 1.0; norm = 0.0
    for o in range(octaves):
        tot += amp * vnoise_at(X, Y, gx * (2 ** o), gy * (2 ** o), seed + 17 * o)
        norm += amp; amp *= 0.5
    return tot / norm

def fbm(w, h, gx, gy, octaves, seed):
    X, Y = grid(w, h)
    return fbm_at(X, Y, gx, gy, octaves, seed)

BAYER = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]) / 16.0 - 0.5

def ps1(rgb, bits=5, dither=True):
    """Quantise to PS1-ish 5 bits/channel with ordered dither; rgb float 0..1."""
    h, w = rgb.shape[:2]
    lv = (1 << bits) - 1
    out = rgb.copy()
    if dither:
        bay = np.tile(BAYER, (h // 4 + 1, w // 4 + 1))[:h, :w, None]
        out = out + bay / lv
    out = np.clip(np.round(np.clip(out, 0, 1) * lv) / lv, 0, 1)
    return (out * 255).astype(np.uint8)

def colorize(t, stops):
    """t array 0..1 -> rgb via list of (pos,(r,g,b)) stops (0..255)."""
    t = np.clip(t, 0, 1)
    out = np.zeros(t.shape + (3,))
    for i in range(len(stops) - 1):
        p0, c0 = stops[i]; p1, c1 = stops[i + 1]
        m = (t >= p0) & (t <= p1)
        f = ((t - p0) / max(p1 - p0, 1e-6))[..., None]
        seg = np.array(c0) + (np.array(c1) - np.array(c0)) * f
        out = np.where(m[..., None], seg, out)
    return out / 255.0

TEX_BYTES = {}   # file name -> png bytes (for GLB embedding)

def save_png(path, arr, mode=None):
    im = Image.fromarray(arr, mode) if mode else Image.fromarray(arr)
    buf = io.BytesIO(); im.save(buf, "PNG"); data = buf.getvalue()
    with open(path, "wb") as f:
        f.write(data)
    TEX_BYTES[os.path.basename(path)] = data
    return path

# ----------------------------------------------------------------------------
# TEXTURES
# ----------------------------------------------------------------------------
def tex_grass(n=64, seed=1):
    base = fbm(n, n, 4, 4, 3, seed)
    fine = fbm(n, n, 16, 16, 2, seed + 5)
    t = 0.55 * base + 0.45 * fine
    rgb = colorize(t, [(0, (16, 34, 20)), (0.45, (30, 58, 28)), (0.75, (44, 78, 34)), (1, (66, 98, 44))])
    rng = np.random.RandomState(seed)
    ys = rng.randint(0, n, 140); xs = rng.randint(0, n, 140)       # bright blades
    rgb[ys, xs] = np.minimum(1, rgb[ys, xs] * 1.55 + 0.03)
    ys = rng.randint(0, n, 90); xs = rng.randint(0, n, 90)         # dark pits
    rgb[ys, xs] *= 0.55
    return ps1(rgb)

def tex_stone_rough(n=64, seed=2):
    t = 0.6 * fbm(n, n, 4, 4, 4, seed) + 0.4 * fbm(n, n, 12, 12, 2, seed + 3)
    rgb = colorize(t, [(0, (30, 34, 40)), (0.5, (62, 70, 76)), (0.8, (88, 98, 100)), (1, (112, 122, 120))])
    moss = smoothstep(0.55, 0.85, fbm(n, n, 3, 3, 3, seed + 9))[..., None]
    rgb = rgb * (1 - 0.45 * moss) + np.array([30, 64, 34]) / 255.0 * 0.45 * moss
    return ps1(rgb)

def tex_stone_wall(n=64, seed=3):
    """Painted dry-stone block pattern (tileset slot, for brush walls)."""
    rng = np.random.RandomState(seed)
    rgb = np.zeros((n, n, 3))
    mortar = np.array([14, 16, 20]) / 255.0
    rows = 4; rh = n // rows
    noise = fbm(n, n, 8, 8, 3, seed + 1)
    for r in range(rows):
        x = int(rng.randint(0, 12)); widths = []
        tot = 0
        while tot < n:
            wb = int(rng.choice([14, 18, 22, 26])); wb = min(wb, n - tot)
            if n - tot - wb < 10: wb = n - tot
            widths.append(wb); tot += wb
        x = 0
        for wb in widths:
            tone = rng.uniform(0.75, 1.15)
            col = np.array([68, 78, 82]) / 255.0 * tone
            for yy in range(r * rh, (r + 1) * rh):
                for xx in range(x, x + wb):
                    edge = (yy - r * rh < 1) or (yy - r * rh >= rh - 1) or xx == x or xx == x + wb - 1
                    shade = 0.78 + 0.5 * (noise[yy, xx % n] - 0.5)
                    rgb[yy, xx % n] = mortar if edge else col * shade
            x += wb
    moss = smoothstep(0.6, 0.9, fbm(n, n, 3, 3, 2, seed + 7))[..., None]
    rgb = rgb * (1 - 0.35 * moss) + np.array([30, 62, 36]) / 255.0 * 0.35 * moss
    return ps1(rgb)

def tex_stone_cap(n=64, seed=4):
    t = fbm(n, n, 5, 5, 4, seed)
    rgb = colorize(t, [(0, (22, 44, 28)), (0.5, (40, 70, 40)), (0.8, (60, 90, 52)), (1, (80, 104, 70))])
    st = smoothstep(0.62, 0.8, fbm(n, n, 4, 4, 3, seed + 2))[..., None]
    rgb = rgb * (1 - 0.6 * st) + np.array([74, 82, 86]) / 255.0 * 0.6 * st
    return ps1(rgb)

def tex_dirt_path(n=64, seed=5):
    t = 0.6 * fbm(n, n, 5, 5, 3, seed) + 0.4 * fbm(n, n, 14, 14, 2, seed + 1)
    rgb = colorize(t, [(0, (44, 36, 34)), (0.5, (72, 62, 56)), (0.85, (96, 86, 74)), (1, (118, 106, 90))])
    rng = np.random.RandomState(seed)
    ys = rng.randint(0, n, 70); xs = rng.randint(0, n, 70)         # pebbles
    rgb[ys, xs] = np.minimum(1, rgb[ys, xs] * 1.4)
    return ps1(rgb)

def tex_fir(n=64, seed=6):
    t = 0.5 * fbm(n, n, 6, 6, 3, seed) + 0.5 * fbm(n, n, 18, 10, 2, seed + 4)
    rgb = colorize(t, [(0, (6, 18, 14)), (0.5, (16, 40, 28)), (0.85, (28, 62, 40)), (1, (44, 84, 54))])
    rng = np.random.RandomState(seed)
    for _ in range(160):                                            # needle flecks
        y = rng.randint(0, n); x = rng.randint(0, n)
        rgb[y, x] = np.minimum(1, rgb[y, x] * 1.7)
    return ps1(rgb)

def tex_bark_dead(w=32, h=64, seed=7):
    X, Y = grid(w, h)
    t = 0.7 * fbm_at(X, Y, 6, 2, 3, seed) + 0.3 * fbm_at(X, Y, 12, 4, 2, seed + 3)
    rgb = colorize(t, [(0, (14, 12, 16)), (0.5, (36, 30, 34)), (0.85, (62, 54, 56)), (1, (86, 78, 76))])
    return ps1(rgb)

def tex_iron(n=16, seed=8):
    t = fbm(n, n, 2, 2, 2, seed)
    rgb = colorize(t, [(0, (6, 6, 10)), (0.6, (14, 15, 22)), (1, (36, 40, 56))])
    return ps1(rgb)

def tex_wood(n=64, seed=9):
    X, Y = grid(n, n)
    t = 0.7 * fbm_at(X, Y, 2, 12, 3, seed) + 0.3 * fbm_at(X, Y, 4, 24, 2, seed + 1)
    rgb = colorize(t, [(0, (18, 14, 14)), (0.5, (44, 34, 30)), (0.85, (70, 56, 46)), (1, (92, 76, 62))])
    return ps1(rgb)

def tex_burlap(n=32, seed=10):
    X, Y = grid(n, n)
    weave = (np.sin(X * 2 * math.pi * 8) * np.sin(Y * 2 * math.pi * 8)) * 0.5 + 0.5
    t = 0.65 * fbm_at(X, Y, 4, 4, 2, seed) + 0.35 * weave
    rgb = colorize(t, [(0, (40, 30, 20)), (0.5, (80, 64, 40)), (1, (122, 100, 64))])
    return ps1(rgb)

def tex_grass_tuft(n=32, seed=11):
    rng = np.random.RandomState(seed)
    rgba = np.zeros((n, n, 4), np.uint8)
    for _ in range(9):                                              # blades
        x0 = rng.uniform(3, n - 3); lean = rng.uniform(-0.28, 0.28); hgt = rng.randint(n // 2, n - 2)
        wid = rng.uniform(1.0, 2.2)
        for y in range(hgt):
            f = y / max(hgt, 1)
            cx = x0 + lean * y; wy = max(0.35, wid * (1 - f))
            for xx in range(int(cx - wy), int(cx + wy) + 1):
                if 0 <= xx < n:
                    g = 40 + int(70 * f) + rng.randint(-8, 8)
                    rgba[n - 1 - y, xx] = (int(g * 0.55), g + 14, int(g * 0.45), 255)
    return rgba

def tex_grass_blade(n=16):
    t = np.linspace(1, 0, n)[:, None] * np.ones((1, n))        # row 0 = tip
    rgb = colorize(t, [(0, (14, 30, 18)), (0.5, (32, 62, 30)), (1, (96, 132, 66))])
    return ps1(rgb, dither=False)

def tex_lamp(n=8):
    rgb = np.zeros((n, n, 3)); rgb[...] = (np.array([255, 214, 140]) / 255.0)
    rgb[0::2, ...] *= 0.9
    return ps1(rgb, dither=False)

def tex_house_stone(n=64, seed=31):
    rng = np.random.RandomState(seed); rgb = np.zeros((n, n, 3)); mortar = np.array([26, 28, 26]) / 255.0
    noise = fbm(n, n, 8, 8, 3, seed + 1); rows = 4; rh = n // rows
    for r in range(rows):
        x = 0; widths = []; tot = 0
        while tot < n:
            wb = int(rng.choice([18, 22, 26, 30])); wb = min(wb, n - tot)
            if n - tot - wb < 12: wb = n - tot
            widths.append(wb); tot += wb
        for wb in widths:
            col = np.array([96, 98, 86]) / 255.0 * rng.uniform(0.78, 1.15)
            for yy in range(r * rh, (r + 1) * rh):
                for xx in range(x, x + wb):
                    edge = (yy - r * rh < 1) or (yy - r * rh >= rh - 1) or xx == x or xx == x + wb - 1
                    rgb[yy, xx % n] = mortar if edge else col * (0.8 + 0.45 * (noise[yy, xx % n] - 0.5))
            x += wb
    moss = smoothstep(0.55, 0.85, fbm(n, n, 4, 4, 3, seed + 7))[..., None]
    rgb = rgb * (1 - 0.5 * moss) + np.array([40, 82, 38]) / 255.0 * 0.5 * moss
    return ps1(rgb)

def tex_slate(n=64, seed=32):
    rng = np.random.RandomState(seed); rgb = np.zeros((n, n, 3)); rh = 8
    for r in range(n // rh):
        off = (r % 2) * 8
        for c in range(n // 16 + 1):
            x0 = c * 16 - off; col = np.array([58, 64, 80]) / 255.0 * rng.uniform(0.75, 1.2)
            for yy in range(r * rh, (r + 1) * rh):
                for xx in range(x0, x0 + 16):
                    edge = (yy - r * rh >= rh - 1) or xx == x0
                    rgb[yy, xx % n] = np.array([14, 16, 22]) / 255.0 if edge else col * (0.85 + 0.3 * (yy - r * rh) / rh)
    rgb = rgb * (0.9 + 0.2 * fbm(n, n, 6, 6, 2, seed)[..., None])
    return ps1(rgb)

def tex_hedge(n=64, seed=33):
    t = 0.55 * fbm(n, n, 8, 8, 3, seed) + 0.45 * fbm(n, n, 20, 20, 2, seed + 2)
    rgb = colorize(t, [(0, (10, 38, 14)), (0.45, (28, 84, 30)), (0.75, (52, 130, 40)), (1, (96, 178, 66))])
    rng = np.random.RandomState(seed)
    ys = rng.randint(0, n, 180); xs = rng.randint(0, n, 180); rgb[ys, xs] = np.minimum(1, rgb[ys, xs] * 1.5)
    ys = rng.randint(0, n, 120); xs = rng.randint(0, n, 120); rgb[ys, xs] *= 0.5
    return ps1(rgb)

def tex_window(n=32):
    yy, xx = np.mgrid[0:n, 0:n]; r = np.hypot(xx - n / 2, yy - n / 2) / (n / 2)
    rgb = colorize(1 - np.clip(r, 0, 1) * 0.6, [(0, (170, 110, 50)), (0.5, (240, 180, 90)), (1, (255, 232, 160))])
    frame = (xx < 3) | (xx >= n - 3) | (yy < 3) | (yy >= n - 3) | (np.abs(xx - n / 2) < 1.2) | (np.abs(yy - n / 2) < 1.2) | (np.abs(yy - n * 0.75) < 1.0)
    rgb[frame] = np.array([52, 36, 22]) / 255.0
    return ps1(rgb, dither=False)

def tex_ivy(n=16, seed=34):
    t = fbm(n, n, 3, 3, 2, seed)
    return ps1(colorize(t, [(0, (14, 40, 18)), (0.5, (34, 84, 34)), (1, (74, 130, 52))]), dither=False)

def tex_wrought(n=16, seed=35):
    t = fbm(n, n, 2, 2, 2, seed)
    return ps1(colorize(t, [(0, (120, 126, 142)), (0.6, (176, 182, 196)), (1, (222, 226, 236))]), dither=False)

def tex_moon(n=256, seed=12):
    yy, xx = np.mgrid[0:n, 0:n]
    cx = cy = (n - 1) / 2; r = np.hypot(xx - cx, yy - cy) / (n / 2 - 2)
    maria = smoothstep(0.52, 0.72, fbm(n, n, 3, 3, 4, seed))
    crater = smoothstep(0.7, 0.9, fbm(n, n, 10, 10, 2, seed + 4)) * 0.5
    lum = 0.93 - 0.30 * maria - 0.12 * crater - 0.06 * smoothstep(0.55, 1.0, r)
    rgb = np.stack([lum * 1.0, lum * 0.95, lum * 0.78], -1) * 0.93         # warm cream disc, not clipped white
    a = (1 - smoothstep(0.965, 1.0, r))
    img = np.zeros((n, n, 4), np.uint8)
    img[..., :3] = ps1(rgb, bits=6, dither=False)
    img[..., 3] = np.round(a * 255).astype(np.uint8)
    img[img[..., 3] == 0, :3] = (44, 40, 90)                                   # no white RGB behind transparent texels (filter bleed)
    return img

def tex_moon_glow(n=128):
    yy, xx = np.mgrid[0:n, 0:n]
    r = np.hypot(xx - (n - 1) / 2, yy - (n - 1) / 2) / (n / 2)
    a = np.clip(1 - r, 0, 1) ** 2.2
    img = np.zeros((n, n, 4), np.uint8)
    img[..., 0] = 190; img[..., 1] = 176; img[..., 2] = 170
    img[..., 3] = np.round(a * 105).astype(np.uint8)
    return img

def tex_sky(W=1024, H=512, seed=20):
    """Swirling moonlit cloud panorama: periodic in U, mirrored about the horizon."""
    X, Y = grid(W, H)
    t = 1 - np.abs(2 * Y - 1)                     # 0 at zenith/nadir rows, 1 at the horizon row
    t = np.where(Y < 0.5, 2 * Y, 2 * (1 - Y))     # 0 zenith .. 1 horizon (mirrored below)
    wx = (fbm_at(X, Y, 3, 3, 3, seed + 1) - 0.5) * 0.16
    wy = (fbm_at(X, Y, 4, 2, 3, seed + 2) - 0.5) * 0.20
    Xs = X + wx + 0.35 * t * np.sin(X * 2 * math.pi * 2 + 1.0) * 0.10
    Ys = Y + wy
    streak = fbm_at(Xs, Ys, 3, 22, 5, seed + 3)   # long horizontal streaks
    cloud = smoothstep(0.38, 0.78, streak)
    dark = smoothstep(0.55, 0.20, fbm_at(Xs, Ys, 4, 14, 4, seed + 9))
    grad = colorize(t, [(0.0, (14, 12, 38)), (0.35, (34, 28, 74)), (0.75, (46, 40, 92)), (1.0, (26, 24, 58))])
    cl_col = colorize(cloud * (0.35 + 0.65 * (1 - 0.5 * t)), [(0, (30, 26, 76)), (0.5, (66, 56, 120)), (1, (128, 112, 178))])
    rgb = grad * (1 - 0.8 * cloud[..., None]) + cl_col * 0.8 * cloud[..., None]
    rgb = rgb * (1 - 0.5 * dark[..., None])                               # inky gaps
    pk = np.exp(-(((((X - 0.60 + 0.5) % 1.0) - 0.5) / 0.16) ** 2 + ((t - 0.28) / 0.22) ** 2))
    rgb = rgb + (np.array([150, 82, 130]) / 255.0) * (pk * cloud * 0.55)[..., None]   # pink-violet patch
    zen = smoothstep(0.26, 0.04, t)[..., None]                            # flat zenith/nadir: no pole pinch with the ray-mapped cap
    rgb = rgb * (1 - zen) + (np.array([15, 13, 40]) / 255.0) * zen
    rng = np.random.RandomState(seed)
    for _ in range(260):                                                  # faint stars through gaps
        y = rng.randint(0, int(H * 0.30)); x = rng.randint(0, W)
        if cloud[y, x] < 0.35:
            rgb[y, x] = np.minimum(1, rgb[y, x] + 0.55)
    return ps1(rgb, bits=5, dither=True)

def voronoi(n, cells, seed):
    rng = np.random.RandomState(seed); pts = rng.rand(cells, 2) * n
    yy, xx = np.mgrid[0:n, 0:n].astype(float)
    best = np.full((n, n), 1e9); second = np.full((n, n), 1e9); idx = np.zeros((n, n), int)
    for i, (px, py) in enumerate(pts):
        d = np.full((n, n), 1e9)
        for ox in (-n, 0, n):
            for oy in (-n, 0, n):
                d = np.minimum(d, np.hypot(xx - px - ox, yy - py - oy))
        m1 = d < best; second = np.where(m1, best, np.minimum(second, d)); idx = np.where(m1, i, idx); best = np.where(m1, d, best)
    return best, second, idx

def moss_mix(rgb, n, seed, amt=0.5, lo=0.55):
    m = smoothstep(lo, lo + 0.25, fbm(n, n, 5, 5, 4, seed))[..., None]
    mc = colorize(fbm(n, n, 24, 24, 2, seed + 3), [(0, (22, 58, 24)), (0.5, (44, 96, 38)), (1, (84, 142, 60))])
    return rgb * (1 - amt * m) + mc * amt * m

def tex_stone_rough(n=128, seed=2):
    d1, d2, idx = voronoi(n, 30, seed); edge = d2 - d1; rng = np.random.RandomState(seed)
    tone = rng.uniform(0.7, 1.25, 64)[idx % 64][..., None]
    hue = rng.uniform(-0.06, 0.06, (64, 3))[idx % 64]
    base = np.array([66, 74, 80]) / 255.0 * tone * (1 + hue)
    grain = (0.55 * fbm(n, n, 10, 10, 4, seed + 1) + 0.45 * fbm(n, n, 40, 40, 2, seed + 2))[..., None]
    bevel = smoothstep(0.0, 7.0, edge)[..., None]
    rgb = base * (0.55 + 0.9 * grain) * (0.55 + 0.5 * bevel)
    X, Y = grid(n, n); rgb *= (1 + 0.12 * (0.5 - Y))[..., None]
    rgb = np.where((edge < 1.8)[..., None], np.array([12, 14, 18]) / 255.0 * (0.8 + 0.6 * grain), rgb)
    for _ in range(14):
        x, y = rng.randint(0, n), rng.randint(0, n); a = rng.uniform(0, 6.28)
        for k in range(rng.randint(8, 22)):
            rgb[int(y) % n, int(x) % n] *= 0.45; a += rng.uniform(-0.5, 0.5); x += math.cos(a); y += math.sin(a)
    rgb = moss_mix(rgb, n, seed + 9, 0.5, 0.6)
    return ps1(rgb)

def tex_bricks(n, rows, base_cols, seed, mortar_c, moss_amt):
    rng = np.random.RandomState(seed); rh = n // rows; rgb = np.zeros((n, n, 3)); mortar = np.array(mortar_c) / 255.0
    grain = (0.5 * fbm(n, n, 12, 12, 4, seed + 1) + 0.5 * fbm(n, n, 48, 48, 2, seed + 2))
    for r in range(rows):
        widths = []; tot = 0
        while tot < n:
            wb = min(int(rng.choice([n // 4 - 4, n // 4, n // 4 + 6, n // 3])), n - tot)
            if n - tot - wb < n // 6: wb = n - tot
            widths.append(wb); tot += wb
        x = 0
        for wb in widths:
            col = np.array(base_cols[rng.randint(len(base_cols))]) / 255.0 * rng.uniform(0.82, 1.18)
            chip = (rng.rand() < 0.25, rng.randint(2, 6))
            for yy in range(r * rh, (r + 1) * rh):
                for xx in range(x, x + wb):
                    ly = yy - r * rh; lx = xx - x
                    e = min(ly, rh - 1 - ly, lx, wb - 1 - lx)
                    if e < 1 or (chip[0] and lx < chip[1] and ly < chip[1] - 1):
                        rgb[yy, xx % n] = mortar * (0.7 + 0.8 * grain[yy, xx % n]); continue
                    bev = 1.0 + (0.28 if ly == 1 else 0) + (0.18 if lx == 1 else 0) - (0.3 if ly == rh - 2 else 0) - (0.2 if lx == wb - 2 else 0)
                    rgb[yy, xx % n] = col * bev * (0.62 + 0.8 * grain[yy, xx % n])
            x += wb
    rgb *= (1 - 0.18 * smoothstep(0.55, 1.0, fbm(n, n, 3, 6, 2, seed + 5)))[..., None]
    rng2 = np.random.RandomState(seed + 4)
    for _ in range(10):
        x, y = rng2.randint(0, n), rng2.randint(0, n); a = rng2.uniform(0, 6.28)
        for k in range(rng2.randint(6, 16)):
            rgb[int(y) % n, int(x) % n] *= 0.4; a += rng2.uniform(-0.6, 0.6); x += math.cos(a); y += math.sin(a)
    return ps1(moss_mix(rgb, n, seed + 8, moss_amt, 0.58))

def tex_house_stone(n=128, seed=31):
    return tex_bricks(n, 8, [(104, 98, 88), (92, 96, 88), (110, 100, 90), (84, 88, 84)], seed, (40, 40, 36), 0.55)

def tex_stone_wall(n=64, seed=3):
    return tex_bricks(64, 4, [(72, 80, 86), (62, 72, 80), (80, 84, 84)], seed, (14, 16, 20), 0.35)

def paint_leaves(n, count, lo, hi, cols, seed, bg):
    rng = np.random.RandomState(seed); rgb = np.zeros((n, n, 3)); rgb[...] = np.array(bg) / 255.0
    yy, xx = np.mgrid[0:n, 0:n].astype(float)
    for i in range(count):
        cx, cy = rng.uniform(0, n, 2); a = rng.uniform(0, math.pi); L = rng.uniform(lo, hi); W = L * 0.45
        shade = 0.55 + 0.7 * (i / count)
        col = np.array(cols[rng.randint(len(cols))]) / 255.0 * shade * rng.uniform(0.85, 1.15)
        for ox in (-n, 0, n):
            for oy in (-n, 0, n):
                if cx + ox < -L - 2 or cx + ox > n + L + 2 or cy + oy < -L - 2 or cy + oy > n + L + 2: continue
                dx = xx - cx - ox; dy = yy - cy - oy
                u = dx * math.cos(a) + dy * math.sin(a); v = -dx * math.sin(a) + dy * math.cos(a)
                inside = (np.abs(u) / L) ** 2 + (np.abs(v) / W) ** 2 < 1
                if not inside.any(): continue
                lit = 1.0 + 0.3 * np.clip(-v / W, -1, 1) - 0.25 * (np.abs(v) < 0.6)
                rgb[inside] = (col[None, :] * lit[inside][:, None])
    return rgb

def tex_hedge(n=128, seed=33):
    return ps1(paint_leaves(n, 520, 5.0, 9.0, [(34, 92, 36), (52, 120, 44), (24, 70, 30), (78, 150, 58)], seed, (6, 24, 10)))

def tex_ivy(n=32, seed=34):
    X, Y = grid(n, n); t = fbm(n, n, 3, 3, 2, seed)
    rgb = colorize(t, [(0, (16, 46, 20)), (0.5, (38, 94, 38)), (1, (84, 144, 56))])
    rib = np.exp(-((X - 0.5) / 0.04) ** 2) * 0.7 + np.exp(-((np.abs(X - 0.5) - 0.18 * (Y + 0.1) * 1.4) / 0.03) ** 2) * 0.35
    return ps1(np.minimum(1, rgb * (1 + rib[..., None] * 0.9)), dither=False)

def tex_grass_blade(n=32):
    X, Y = grid(n, n); t = 1 - Y
    rgb = colorize(t, [(0, (14, 30, 18)), (0.4, (30, 62, 30)), (1, (104, 142, 70))])
    rgb = rgb * (0.8 + 0.5 * np.exp(-((X - 0.5) / 0.1) ** 2))[..., None] * (0.9 + 0.2 * fbm(n, n, 6, 6, 2, 3)[..., None])
    return ps1(np.minimum(1, rgb), dither=False)

def tex_fern(n=32, seed=36):
    X, Y = grid(n, n); t = 1 - Y
    rgb = colorize(t, [(0, (16, 52, 30)), (0.5, (36, 100, 48)), (1, (90, 160, 80))])
    rgb = rgb * (0.75 + 0.5 * (np.sin(Y * 2 * math.pi * 5 + np.abs(X - 0.5) * 9) * 0.5 + 0.5))[..., None]
    return ps1(np.minimum(1, rgb * (1 + 0.8 * np.exp(-((X - 0.5) / 0.05) ** 2))[..., None]), dither=False)

def tex_hay(n=32, seed=51):
    X, Y = grid(n, n); t = 0.6 * fbm_at(X, Y, 3, 24, 3, seed) + 0.4 * fbm_at(X, Y, 6, 40, 2, seed + 1)
    return ps1(colorize(t, [(0, (70, 56, 26)), (0.5, (128, 104, 50)), (1, (176, 150, 84))]))

def tex_litter(n=16, seed=52):
    t = fbm(n, n, 4, 4, 2, seed)
    return ps1(colorize(t, [(0, (44, 28, 18)), (0.5, (96, 62, 28)), (1, (140, 100, 44))]), dither=False)

def tex_bloom(n=16, seed=53):
    X, Y = grid(n, n); r = np.hypot(X - 0.5, Y - 0.5) * 2
    return ps1(colorize(np.clip(1 - r, 0, 1), [(0, (72, 52, 150)), (0.6, (150, 120, 230)), (1, (236, 226, 255))]), dither=False)

def tex_mush(n=16, seed=54):
    X, Y = grid(n, n); t = fbm(n, n, 3, 3, 2, seed); rgb = colorize(t, [(0, (90, 150, 160)), (1, (190, 236, 226))])
    rng = np.random.RandomState(seed); ys = rng.randint(0, n, 12); xs = rng.randint(0, n, 12); rgb[ys, xs] *= 0.45
    return ps1(rgb, dither=False)

def make_textures():
    save_png(os.path.join(TEXDIR, "hay_straw.png"), tex_hay())
    save_png(os.path.join(TEXDIR, "leaf_litter.png"), tex_litter())
    save_png(os.path.join(TEXDIR, "bloom_violet.png"), tex_bloom())
    save_png(os.path.join(TEXDIR, "glow_mushroom.png"), tex_mush())
    save_png(os.path.join(TEXDIR, "fern_frond.png"), tex_fern())
    save_png(os.path.join(TEXDIR, "wall_stone_128.png"), tex_bricks(128, 4, [(78, 86, 92), (66, 76, 86), (86, 90, 90), (58, 68, 78)], 41, (14, 16, 20), 0.4))
    save_png(os.path.join(TILEDIR, "01_grass_night_64.png"), tex_grass())
    save_png(os.path.join(TILEDIR, "02_stone_wall_64.png"), tex_stone_wall())
    save_png(os.path.join(TILEDIR, "03_stone_cap_64.png"), tex_stone_cap())
    save_png(os.path.join(TILEDIR, "04_dirt_path_64.png"), tex_dirt_path())
    save_png(os.path.join(TEXDIR, "stone_rough.png"), tex_stone_rough())
    save_png(os.path.join(TEXDIR, "fir_needles_night.png"), tex_fir())
    save_png(os.path.join(TEXDIR, "bark_dead.png"), tex_bark_dead())
    save_png(os.path.join(TEXDIR, "iron_black.png"), tex_iron())
    save_png(os.path.join(TEXDIR, "wood_weathered.png"), tex_wood())
    save_png(os.path.join(TEXDIR, "burlap.png"), tex_burlap())
    save_png(os.path.join(TEXDIR, "grass_tuft.png"), tex_grass_tuft())      # optional alpha-card decal, not used by the GLBs
    save_png(os.path.join(TEXDIR, "grass_blade.png"), tex_grass_blade())
    save_png(os.path.join(TEXDIR, "lamp_glow.png"), tex_lamp())
    save_png(os.path.join(TEXDIR, "house_stone_128.png"), tex_house_stone())
    save_png(os.path.join(TEXDIR, "slate_roof_64.png"), tex_slate())
    save_png(os.path.join(TEXDIR, "hedge_leaf_128.png"), tex_hedge())
    save_png(os.path.join(TEXDIR, "window_lit_32.png"), tex_window())
    save_png(os.path.join(TEXDIR, "ivy_leaf.png"), tex_ivy())
    save_png(os.path.join(TEXDIR, "wrought_pale.png"), tex_wrought())
    save_png(os.path.join(TEXDIR, "moon_disc.png"), tex_moon())
    save_png(os.path.join(TEXDIR, "moon_glow.png"), tex_moon_glow())
    save_png(os.path.join(TEXDIR, "sky_moonlit_clouds.png"), tex_sky())
    EXT.make_textures(_ME)

# ----------------------------------------------------------------------------
# MESH LIBRARY  (author in OZONE Z-up, CCW-outward triangles, flat shaded)
# ----------------------------------------------------------------------------
def V(x, y, z): return np.array([x, y, z], dtype=float)

class MB:
    """Mesh builder: submeshes keyed by material name."""
    def __init__(self, name):
        self.name = name
        self.sub = {}          # mat -> (pos list, nrm list, uv list)
    def _s(self, mat):
        return self.sub.setdefault(mat, ([], [], []))
    def tri(self, mat, a, b, c, ua=(0, 0), ub=(1, 0), uc=(0, 1)):
        n = np.cross(b - a, c - a); L = np.linalg.norm(n)
        if L < 1e-12: return
        n = n / L
        P, N, U = self._s(mat)
        for p, u in ((a, ua), (b, ub), (c, uc)):
            P.append(p); N.append(n); U.append(u)
    def quad(self, mat, a, b, c, d, u0=(0, 0), u1=(1, 1)):
        """a,b,c,d CCW seen from outside."""
        self.tri(mat, a, b, c, (u0[0], u0[1]), (u1[0], u0[1]), (u1[0], u1[1]))
        self.tri(mat, a, c, d, (u0[0], u0[1]), (u1[0], u1[1]), (u0[0], u1[1]))
    def merge(self, other, offset=(0, 0, 0), yaw=0.0, scale=1.0):
        c, s = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
        R = np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])
        for mat, (P, N, U) in other.sub.items():
            P2, N2, U2 = self._s(mat)
            for p in P: P2.append(R @ (p * scale) + np.array(offset))
            for n in N: N2.append(R @ n)
            U2.extend(U)

def rotz(v, deg):
    c, s = math.cos(math.radians(deg)), math.sin(math.radians(deg))
    return V(v[0] * c - v[1] * s, v[0] * s + v[1] * c, v[2])

def box(mb, mat, c, size, yaw=0.0, jit=0.0, rng=None, uvs=(1, 1)):
    """Hexahedron; jit perturbs corners (stone look). c = centre."""
    sx, sy, sz = size[0] / 2, size[1] / 2, size[2] / 2
    corners = []
    for dz in (-1, 1):
        for dy in (-1, 1):
            for dx in (-1, 1):
                p = V(dx * sx, dy * sy, dz * sz)
                if jit and rng is not None:
                    p = p + (rng.rand(3) - 0.5) * 2 * jit * np.array([1, 1, 1])
                corners.append(rotz(p, yaw) + np.array(c))
    # index = dx + 2*dy + 4*dz  (dx,dy,dz in {0,1})
    q = lambda i, j, k, l: mb.quad(mat, corners[i], corners[j], corners[k], corners[l], (0, 0), uvs)
    q(1, 3, 7, 5)   # +x
    q(2, 0, 4, 6)   # -x
    q(3, 2, 6, 7)   # +y
    q(0, 1, 5, 4)   # -y
    q(4, 5, 7, 6)   # +z
    q(2, 3, 1, 0)   # -z

def frame(axis):
    axis = axis / np.linalg.norm(axis)
    t = V(1, 0, 0) if abs(axis[0]) < 0.9 else V(0, 1, 0)
    u = np.cross(axis, t); u /= np.linalg.norm(u)
    w = np.cross(axis, u)
    return u, w

def tube(mb, mat, p0, p1, r0, r1, sides=5, cap0=False, cap1=True, vrep=1.0, rot=0.0):
    p0 = np.array(p0, float); p1 = np.array(p1, float)
    ax = p1 - p0; L = np.linalg.norm(ax)
    if L < 1e-9: return
    u, w = frame(ax)
    ring0 = []; ring1 = []
    for i in range(sides):
        a = 2 * math.pi * i / sides + rot
        d = u * math.cos(a) + w * math.sin(a)
        ring0.append(p0 + d * r0); ring1.append(p1 + d * r1)
    for i in range(sides):
        j = (i + 1) % sides
        mb.quad(mat, ring0[i], ring0[j], ring1[j], ring1[i],
                (i / sides, 0), ((i + 1) / sides, vrep * L / 4.0))
    if cap1:
        for i in range(sides):
            mb.tri(mat, p1, ring1[i], ring1[(i + 1) % sides], (0.5, 0.5), (0, 0), (1, 0))
    if cap0:
        for i in range(sides):
            mb.tri(mat, p0, ring0[(i + 1) % sides], ring0[i], (0.5, 0.5), (1, 0), (0, 0))

def frustum_ring(mb, mat, c, z0, z1, r0, r1, sides, jit=0.0, rng=None, rot=0.0, bottom_cap=False, vrep=1.0):
    """Vertical frustum around centre c (x,y); bottom ring optionally star-jittered."""
    cx, cy = c
    ring0 = []; ring1 = []
    for i in range(sides):
        a = 2 * math.pi * i / sides + rot
        rr0 = r0 * (1 - jit * (i % 2)) if jit else r0
        ring0.append(V(cx + math.cos(a) * rr0, cy + math.sin(a) * rr0, z0))
        ring1.append(V(cx + math.cos(a) * r1, cy + math.sin(a) * r1, z1))
    for i in range(sides):
        j = (i + 1) % sides
        if r1 < 1e-6:
            mb.tri(mat, ring0[i], ring0[j], V(cx, cy, z1), (i / sides, 0), ((i + 1) / sides, 0), ((i + 0.5) / sides, vrep))
        else:
            mb.quad(mat, ring0[i], ring0[j], ring1[j], ring1[i], (i / sides, 0), ((i + 1) / sides, vrep))
    if bottom_cap:
        for i in range(sides):
            mb.tri(mat, V(cx, cy, z0), ring0[(i + 1) % sides], ring0[i], (0.5, 0.5), (1, 0), (0, 0))

def rock(mb, mat, c, radius, squash=0.7, seed=0, sub=1, flat_bottom=True):
    """Displaced icosphere (1 subdivision)."""
    rng = np.random.RandomState(seed)
    t = (1 + 5 ** 0.5) / 2
    vs = [V(-1, t, 0), V(1, t, 0), V(-1, -t, 0), V(1, -t, 0), V(0, -1, t), V(0, 1, t), V(0, -1, -t),
          V(0, 1, -t), V(t, 0, -1), V(t, 0, 1), V(-t, 0, -1), V(-t, 0, 1)]
    vs = [v / np.linalg.norm(v) for v in vs]
    fs = [(0, 11, 5), (0, 5, 1), (0, 1, 7), (0, 7, 10), (0, 10, 11), (1, 5, 9), (5, 11, 4), (11, 10, 2), (10, 7, 6),
          (7, 1, 8), (3, 9, 4), (3, 4, 2), (3, 2, 6), (3, 6, 8), (3, 8, 9), (4, 9, 5), (2, 4, 11), (6, 2, 10),
          (8, 6, 7), (9, 8, 1)]
    cache = {}
    def mid(a, b):
        k = (min(a, b), max(a, b))
        if k not in cache:
            m = (vs[a] + vs[b]) / 2; vs.append(m / np.linalg.norm(m)); cache[k] = len(vs) - 1
        return cache[k]
    for _ in range(sub):
        nf = []
        for a, b, c2 in fs:
            ab, bc, ca = mid(a, b), mid(b, c2), mid(c2, a)
            nf += [(a, ab, ca), (b, bc, ab), (c2, ca, bc), (ab, bc, ca)]
        fs = nf; cache.clear()
    disp = [1 + (rng.rand() - 0.5) * 0.45 for _ in vs]
    pts = []
    for v, d in zip(vs, disp):
        p = v * d * radius
        p[2] *= squash
        if flat_bottom and p[2] < -radius * squash * 0.35: p[2] = -radius * squash * 0.35
        pts.append(p + np.array(c))
    for a, b, c2 in fs:
        pa, pb, pc = pts[a], pts[b], pts[c2]
        mb.tri(mat, pa, pb, pc, (0, 0), (1, 0), (0.5, 1))

def pyramid(mb, mat, c, half, h, yaw=0.0):
    base = [rotz(V(-half, -half, 0), yaw), rotz(V(half, -half, 0), yaw),
            rotz(V(half, half, 0), yaw), rotz(V(-half, half, 0), yaw)]
    base = [b + np.array(c) for b in base]
    apex = np.array(c) + V(0, 0, h)
    for i in range(4):
        mb.tri(mat, base[i], base[(i + 1) % 4], apex, (0, 0), (1, 0), (0.5, 1))

# ----------------------------------------------------------------------------
# GLB WRITER
# ----------------------------------------------------------------------------
MATS = {   # name -> (texture file or None, base colour, alphaMode, doubleSided)
    "needles": ("fir_needles_night.png", (1, 1, 1, 1), "OPAQUE", False),
    "bark": ("bark_dead.png", (1, 1, 1, 1), "OPAQUE", False),
    "stone": ("stone_rough.png", (1, 1, 1, 1), "OPAQUE", False),
    "grass": ("01_grass_night_64.png", (1, 1, 1, 1), "OPAQUE", False),
    "cap": ("03_stone_cap_64.png", (1, 1, 1, 1), "OPAQUE", False),
    "path": ("04_dirt_path_64.png", (1, 1, 1, 1), "OPAQUE", False),
    "iron": ("iron_black.png", (1, 1, 1, 1), "OPAQUE", False),
    "wood": ("wood_weathered.png", (1, 1, 1, 1), "OPAQUE", False),
    "burlap": ("burlap.png", (1, 1, 1, 1), "OPAQUE", False),
    "hstone": ("house_stone_128.png", (1, 1, 1, 1), "OPAQUE", False),
    "wallstone": ("wall_stone_128.png", (1, 1, 1, 1), "OPAQUE", False),
    "winlit": ("window_lit_32.png", (1, 1, 1, 1), "OPAQUE", False),
    "windroof": ("slate_roof_64.png", (1, 1, 1, 1), "OPAQUE", True),
    "cloth": ("burlap.png", (1, 1, 1, 1), "OPAQUE", True),
    "hay": ("hay_straw.png", (1, 1, 1, 1), "OPAQUE", False),
    "litter": ("leaf_litter.png", (1, 1, 1, 1), "OPAQUE", True),
    "bloom": ("bloom_violet.png", (1, 1, 1, 1), "OPAQUE", True),
    "mush": ("glow_mushroom.png", (1, 1, 1, 1), "OPAQUE", True),
    "hedge": ("hedge_leaf_128.png", (1, 1, 1, 1), "OPAQUE", False),
    "slate": ("slate_roof_64.png", (1, 1, 1, 1), "OPAQUE", False),
    "ivy": ("ivy_leaf.png", (1, 1, 1, 1), "OPAQUE", True),
    "wrought": ("wrought_pale.png", (1, 1, 1, 1), "OPAQUE", False),
    "lamp": ("lamp_glow.png", (1, 1, 1, 1), "OPAQUE", False),
    "fern": ("fern_frond.png", (1, 1, 1, 1), "OPAQUE", True),
    "blade": ("grass_blade.png", (1, 1, 1, 1), "OPAQUE", True),
}
TEXSRC = {"01_grass_night_64.png": TILEDIR, "03_stone_cap_64.png": TILEDIR, "04_dirt_path_64.png": TILEDIR}

def tex_bytes(fn):
    if fn not in TEX_BYTES:
        with open(os.path.join(TEXSRC.get(fn, TEXDIR), fn), "rb") as f:
            TEX_BYTES[fn] = f.read()
    return TEX_BYTES[fn]

SMOOTH_PREFIX = ()   # GLB name prefixes painted for smooth, mipmapped sampling (the Silent Pines '98 kit adds "spz_")

SHARED_TEX_PREFIX = ()   # GLB name prefixes that reference shared texture files instead of embedding them

GLOW = {}                # material name -> emissive scale: the engine adds the diffuse back as emission ("oz_glow")

def write_glb(name, mb, weld=False):
    shared = name.startswith(tuple(SHARED_TEX_PREFIX))
    bin_chunks = []; views = []; accs = []; prims = []; mats = []; images = []; textures = []
    img_index = {}; mat_index = {}
    off = 0
    def add_view(data):
        nonlocal off
        pad = (-len(data)) % 4
        views.append({"buffer": 0, "byteOffset": off, "byteLength": len(data)})
        bin_chunks.append(data + b"\0" * pad); off += len(data) + pad
        return len(views) - 1
    for matname, (P, N, U) in mb.sub.items():
        if not P: continue
        n = len(P)
        pos = np.array(P, dtype=np.float32); nrm = np.array(N, dtype=np.float32); uv = np.array(U, dtype=np.float32)
        pos = pos[:, [0, 2, 1]]; nrm = nrm[:, [0, 2, 1]]                      # engine swap (x,y,z)->(x,z,y)
        idx = np.arange(n, dtype=np.uint32).reshape(-1, 3)[:, [0, 2, 1]].reshape(-1)  # flip winding
        if weld:                                                              # one copy of each identical vertex
            _, first, inv = np.unique(np.hstack([pos, nrm, uv]).round(4), axis=0, return_index=True, return_inverse=True)
            pos, nrm, uv = pos[first], nrm[first], uv[first]; idx = inv.ravel()[idx]; n = len(first)
        itype, icomp = (np.uint16, 5123) if n < 65535 else (np.uint32, 5125)
        idx = idx.astype(itype)
        a_pos = len(accs); accs.append({"bufferView": add_view(pos.tobytes()), "componentType": 5126, "count": n, "type": "VEC3",
                                        "min": pos.min(0).tolist(), "max": pos.max(0).tolist()})
        a_nrm = len(accs); accs.append({"bufferView": add_view(nrm.tobytes()), "componentType": 5126, "count": n, "type": "VEC3"})
        a_uv = len(accs); accs.append({"bufferView": add_view(uv.tobytes()), "componentType": 5126, "count": n, "type": "VEC2"})
        a_idx = len(accs); accs.append({"bufferView": add_view(idx.tobytes()), "componentType": icomp, "count": int(idx.size), "type": "SCALAR"})
        if matname not in mat_index and shared:
            # shared texture: the material names a world-relative file; the engine loads each file once
            # (Mesh.cpp SharedTexture) instead of every GLB embedding and uploading its own copy
            tfile, col, amode, dbl = MATS[matname]
            tex_dir = os.path.join(MODELDIR, "..", "oztex")
            tp = os.path.join(tex_dir, tfile)
            data = tex_bytes(tfile)
            if not os.path.exists(tp) or os.path.getsize(tp) != len(data):
                os.makedirs(tex_dir, exist_ok=True)
                with open(tp, "wb") as f: f.write(data)
            m = {"name": matname, "alphaMode": amode, "doubleSided": dbl, "extras": {"oz_tex": "oztex/" + tfile},
                 "pbrMetallicRoughness": {"baseColorFactor": list(col), "metallicFactor": 0.0, "roughnessFactor": 1.0}}
            if amode == "MASK": m["alphaCutoff"] = 0.5
            if matname in GLOW: m["extras"]["oz_glow"] = GLOW[matname]
            mat_index[matname] = len(mats); mats.append(m)
        if matname not in mat_index:
            tfile, col, amode, dbl = MATS[matname]
            if tfile not in img_index:
                img_index[tfile] = len(images)
                images.append({"name": tfile, "mimeType": "image/png",
                               "uri": "data:image/png;base64," + base64.b64encode(tex_bytes(tfile)).decode()})
                textures.append({"sampler": 0, "source": img_index[tfile], "name": tfile})
            m = {"name": matname, "alphaMode": amode, "doubleSided": dbl,
                 "pbrMetallicRoughness": {"baseColorTexture": {"index": img_index[tfile]},
                                          "baseColorFactor": list(col), "metallicFactor": 0.0, "roughnessFactor": 1.0}}
            if amode == "MASK": m["alphaCutoff"] = 0.5
            if matname in GLOW: m["extras"] = {"oz_glow": GLOW[matname]}
            mat_index[matname] = len(mats); mats.append(m)
        prims.append({"attributes": {"POSITION": a_pos, "NORMAL": a_nrm, "TEXCOORD_0": a_uv}, "indices": a_idx,
                      "material": mat_index[matname], "mode": 4})
    blob = b"".join(bin_chunks)
    smooth = name.startswith(tuple(SMOOTH_PREFIX))
    gltf = {"asset": {"version": "2.0", "generator": "gen_moonlit_hill.py"}, "scene": 0,
            "scenes": [{"name": "Scene", "nodes": [0]}], "nodes": [{"name": name, "mesh": 0}],
            "meshes": [{"name": name, "primitives": prims}], "materials": mats, "images": images, "textures": textures,
            "samplers": [{"magFilter": 9729, "minFilter": 9987, "wrapS": 10497, "wrapT": 10497} if smooth else
                         {"magFilter": 9728, "minFilter": 9728, "wrapS": 10497, "wrapT": 10497}],
            "accessors": accs, "bufferViews": views, "buffers": [{"byteLength": len(blob)}]}
    if smooth: gltf["asset"]["extras"] = {"oz_filter": "trilinear"}     # engine: skip the prop point filter (Mesh.cpp)
    if not images:                                                       # all-shared: no image/texture/sampler arrays
        for k in ("images", "textures", "samplers"): gltf.pop(k, None)
    js = json.dumps(gltf, separators=(",", ":")).encode()
    js += b" " * ((-len(js)) % 4)
    total = 12 + 8 + len(js) + 8 + len(blob)
    out = struct.pack("<III", 0x46546C67, 2, total) + struct.pack("<II", len(js), 0x4E4F534A) + js + \
          struct.pack("<II", len(blob), 0x004E4942) + blob
    path = os.path.join(MODELDIR, name + ".glb")
    with open(path, "wb") as f: f.write(out)
    tris = sum(len(P) // 3 for P, _, _ in mb.sub.values())
    return tris

# ----------------------------------------------------------------------------
# PROP / TERRAIN-PIECE BUILDERS  (units = OZONE units; player is 3 tall)
# ----------------------------------------------------------------------------
def build_fir(name, h, rmax, tiers, seed):
    rng = np.random.RandomState(seed); mb = MB(name)
    trunk_h = h * 0.22
    tube(mb, "bark", V(0, 0, -0.3), V(0, 0, trunk_h + 0.5), rmax * 0.09, rmax * 0.05, sides=5)
    for i in range(tiers):
        f = i / tiers
        z0 = h * (0.12 + 0.70 * f); z1 = z0 + h * (0.30 - 0.04 * i * 0.2)
        r0 = rmax * (1.0 - 0.80 * f)
        frustum_ring(mb, "needles", (0, 0), z0, z1, r0, r0 * 0.05, 8, jit=0.28, rng=rng,
                     rot=rng.uniform(0, 1), bottom_cap=True, vrep=1.5)
    frustum_ring(mb, "needles", (0, 0), h * 0.86, h, rmax * 0.16, 0.0, 6, bottom_cap=False)
    return mb

def build_dead_tree(name, seed=4):
    rng = np.random.RandomState(seed); mb = MB(name)
    # root flare
    for i in range(5):
        a = i * 2 * math.pi / 5 + rng.uniform(-0.3, 0.3)
        tube(mb, "bark", V(0, 0, 1.0), V(math.cos(a) * 1.6, math.sin(a) * 1.6, -0.3), 0.40, 0.14, 5)
    trunk = [V(0, 0, 0)]
    pts = [V(0, 0, -0.3), V(0.1, 0.0, 2.2), V(-0.25, 0.1, 4.4), V(0.15, -0.1, 6.4)]
    radii = [0.95, 0.72, 0.52, 0.34]
    for i in range(3):
        tube(mb, "bark", pts[i], pts[i + 1], radii[i], radii[i + 1], 6, vrep=1.2)
    def branch(p, d, length, rad, depth):
        if depth == 0 or length < 0.5: return
        d = d / np.linalg.norm(d)
        q = p + d * length
        tube(mb, "bark", p, q, rad, rad * 0.62, 5)
        n = 2 if depth > 1 else 1
        if depth >= 3 and rng.rand() < 0.5: n = 3
        for _ in range(n):
            ax = np.cross(d, V(rng.randn(), rng.randn(), 0.2)); ax /= np.linalg.norm(ax) + 1e-9
            ang = math.radians(rng.uniform(22, 58))
            nd = d * math.cos(ang) + ax * math.sin(ang) + V(0, 0, 0.25)   # reaches up a little
            branch(q, nd, length * rng.uniform(0.62, 0.78), rad * 0.62, depth - 1)
    top = pts[3]
    branch(top, V(0.15, 0.1, 1), 2.6, 0.32, 4)
    branch(pts[2], V(1.0, 0.2, 0.55), 3.4, 0.30, 4)       # long arm
    branch(pts[2], V(-0.8, -0.5, 0.65), 2.8, 0.26, 4)
    branch(pts[1], V(-0.9, 0.5, 0.45), 2.6, 0.26, 3)
    branch(pts[3] - V(0, 0, 0.5), V(0.4, -0.9, 0.7), 2.2, 0.22, 3)
    return mb

def build_scarecrow(name):
    mb = MB(name); rng = np.random.RandomState(31)
    tube(mb, "wood", V(0, 0, 0), V(0, 0, 6.6), 0.13, 0.11, 5)                   # post
    tube(mb, "wood", V(0, -2.7, 4.9), V(0, 2.7, 4.9), 0.10, 0.09, 5, cap0=True)  # arms, outstretched
    box(mb, "burlap", V(0, 0, 4.2), (0.9, 0.55, 1.7), jit=0.04, rng=rng)           # torso
    rock(mb, "burlap", V(0, 0, 5.75), 0.46, squash=1.05, seed=3, sub=1, flat_bottom=False)  # head
    tube(mb, "wood", V(0, 0, 6.05), V(0, 0, 6.12), 0.95, 0.95, 8, cap0=True)    # hat brim
    frustum_ring(mb, "wood", (0, 0), 6.1, 7.15, 0.55, 0.12, 7)                   # hat crown
    for s in (-1, 1):
        box(mb, "burlap", V(0, s * 0.22, 2.7), (0.34, 0.3, 1.5), jit=0.03, rng=rng)      # legs
        for k in range(4):                                                      # straw / tatters on arms
            y = s * (0.9 + 0.5 * k)
            box(mb, "burlap", V(0, y, 4.55), (0.05, 0.12, 0.7 + 0.15 * (k % 2)), jit=0.02, rng=rng)
    return mb

def build_stone_wall_straight(name, length=4.0, height=3.0, thick=0.9, seed=5):
    rng = np.random.RandomState(seed); mb = MB(name)
    rows = int(round(height / 0.75))
    for r in range(rows):
        z0 = r * height / rows; z1 = (r + 1) * height / rows
        x = -length / 2; off = rng.uniform(0.0, 0.5)
        x += off * (r % 2)
        while x < length / 2 - 0.12:
            w = min(rng.uniform(0.8, 1.35), length / 2 - x)
            if length / 2 - (x + w) < 0.45: w = length / 2 - x
            if w > 0.1:
                inset = (rows - 1 - r) * 0.05                                 # batter: lower rows stick out
                box(mb, "stone", V(x + w / 2, -inset * 0.5, (z0 + z1) / 2), (w * 0.99, thick - inset, (z1 - z0) * 0.98),
                    jit=0.045, rng=rng, uvs=(w / 1.2, (z1 - z0) / 1.2))
            x += w
        x = -length / 2
    box(mb, "cap", V(0, 0, height + 0.12), (length, thick + 0.1, 0.26), jit=0.03, rng=rng, uvs=(length / 2, 0.6))
    return mb

def build_stone_wall_arc(name, r_in=16.3, r_out_top=17.5, r_out_bot=18.7, z0=4.6, z1=13.15, span=12.0, seed=6):
    """One continuous curved wall surface (no per-block quads): arc-length / height UVs, exactly one texture repeat per wedge
    horizontally so neighbouring wedges join without a seam.  Wedge is centred on the mesh origin, +-span/2 degrees around +X."""
    mb = MB(name); nseg = 8; nrow = 4
    def ro(z): return lerp(r_out_bot, r_out_top, (z - z0) / (z1 - z0))
    def P(rad, a, z): return V(rad * math.cos(a), rad * math.sin(a), z)
    A = [math.radians(-span / 2 + span * k / nseg) for k in range(nseg + 1)]
    Z = [z0 + (z1 - z0) * k / nrow for k in range(nrow + 1)]
    vz = lambda z: (z - z0) / 1.8
    for k in range(nseg):
        u0, u1 = k / nseg, (k + 1) / nseg
        for r in range(nrow):
            za, zb = Z[r], Z[r + 1]
            mb.quad("wallstone", P(ro(za), A[k], za), P(ro(za), A[k + 1], za), P(ro(zb), A[k + 1], zb), P(ro(zb), A[k], zb), (u0, vz(za)), (u1, vz(zb)))   # outer
            mb.quad("wallstone", P(r_in, A[k + 1], za), P(r_in, A[k], za), P(r_in, A[k], zb), P(r_in, A[k + 1], zb), (u1, vz(za)), (u0, vz(zb)))          # inner
        mb.quad("cap", P(ro(z1), A[k], z1), P(ro(z1), A[k + 1], z1), P(r_in, A[k + 1], z1), P(r_in, A[k], z1), (u0 * 2, 0), (u1 * 2, 0.8))               # coping
    for a, sg in ((A[0], 1), (A[-1], -1)):                                                                                                                  # end faces (visible at the ramp gap)
        ea, eb = (P(ro(z0), a, z0), P(r_in, a, z0)), (P(ro(z1), a, z1), P(r_in, a, z1))
        if sg > 0: mb.quad("wallstone", ea[1], ea[0], eb[0], eb[1], (0, 0), (0.7, 4.7))
        else: mb.quad("wallstone", ea[0], ea[1], eb[1], eb[0], (0, 0), (0.7, 4.7))
    return mb

def build_stone_wall_corner(name, seed=7):
    mb = MB(name); a = build_stone_wall_straight("a", 4.0, 3.0, 0.9, seed)
    mb.merge(a, (-0.0, 0, 0), 0)
    b = build_stone_wall_straight("b", 4.0, 3.0, 0.9, seed + 1)
    mb.merge(b, (2.0 - 0.45, 2.0 - 0.45, 0), 90)
    rng = np.random.RandomState(seed)
    box(mb, "stone", V(2.0, 0, 1.6), (1.05, 1.05, 3.3), jit=0.05, rng=rng, uvs=(1, 2))
    box(mb, "cap", V(2.0, 0, 3.38), (1.2, 1.2, 0.26), jit=0.03, rng=rng)
    return mb

def build_iron_fence(name, length=4.0, height=3.4):
    mb = MB(name)
    n = 9; step = length / (n - 1)
    for s in (-1, 1):                                                         # end posts + finials
        px = s * length / 2
        box(mb, "iron", V(px, 0, height / 2), (0.22, 0.22, height), uvs=(1, 4))
        pyramid(mb, "iron", V(px, 0, height), 0.16, 0.34)
    xs = [-length / 2 + i * step for i in range(n)]
    for x in xs[1:-1]:
        box(mb, "iron", V(x, 0, height / 2 - 0.1), (0.07, 0.07, height - 0.2), uvs=(1, 4))
        pyramid(mb, "iron", V(x, 0, height - 0.2), 0.07, 0.3)
    for z in (0.45, height * 0.62):
        box(mb, "iron", V(0, 0, z), (length, 0.09, 0.09), uvs=(8, 1))
    for i in range(n - 1):                                                    # scroll hoops between bars
        xc = (xs[i] + xs[i + 1]) / 2; rr = step / 2
        prev = None
        for k in range(0, 9):
            a = math.pi * k / 8
            p = V(xc + math.cos(a) * rr, 0, height * 0.62 + math.sin(a) * rr * 1.1)
            if prev is not None: tube(mb, "iron", prev, p, 0.035, 0.035, 4, cap1=False)
            prev = p
    return mb

def build_iron_post(name):
    mb = MB(name)
    box(mb, "iron", V(0, 0, 1.9), (0.3, 0.3, 3.8)); pyramid(mb, "iron", V(0, 0, 3.8), 0.21, 0.45)
    box(mb, "iron", V(0, 0, 0.1), (0.5, 0.5, 0.2))
    return mb

def build_wood_fence(name, length=4.0):
    mb = MB(name); rng = np.random.RandomState(12)
    for s in (-1, 1):
        tube(mb, "wood", V(s * length / 2, 0, -0.3), V(s * length / 2 + 0.03, 0, 2.3), 0.14, 0.11, 5)
    for z in (0.7, 1.55):
        a = V(-length / 2, 0.0, z + rng.uniform(-0.1, 0.1)); b = V(length / 2, 0.0, z + rng.uniform(-0.1, 0.1))
        tube(mb, "wood", a, b, 0.08, 0.07, 4, cap0=True, vrep=2.0)
    return mb

def _blade(mb, mat, bx, by, h, w, ang, lean):
    perp = V(-math.sin(ang), math.cos(ang), 0) * w; d = V(math.cos(ang), math.sin(ang), 0)
    b1 = V(bx, by, 0) + perp; b2 = V(bx, by, 0) - perp
    mid = V(bx, by, h * 0.55) + d * (lean * 0.3); m1 = mid + perp * 0.62; m2 = mid - perp * 0.62
    tip = V(bx, by, h * 0.97) + d * lean
    mb.quad(mat, b1, b2, m2, m1, (0, 0), (1, 0.5)); mb.tri(mat, m1, m2, tip, (0, 0.5), (1, 0.5), (0.5, 1))
    mb.quad(mat, b2, b1, m1, m2, (1, 0), (0, 0.5)); mb.tri(mat, m2, m1, tip, (1, 0.5), (0, 0.5), (0.5, 1))

def build_grass_tuft(name, n=22, seed=77, spread=0.55):
    """Dense curved-blade clump (real geometry: the engine's GLB path does not honour glTF alphaMode)."""
    mb = MB(name); rng = np.random.RandomState(seed)
    for _ in range(n):
        r = spread * math.sqrt(rng.rand()); a0 = rng.uniform(0, 6.283)
        bx, by = r * math.cos(a0), r * math.sin(a0)
        _blade(mb, "blade", bx, by, rng.uniform(0.6, 1.5) * (1.15 - 0.4 * r / spread), rng.uniform(0.07, 0.14), a0 + rng.uniform(-0.8, 0.8), rng.uniform(0.15, 0.6))
    return mb

def build_fern(name, seed=41):
    mb = MB(name); rng = np.random.RandomState(seed); nf = 11
    for f in range(nf):
        ang = 2 * math.pi * f / nf + rng.uniform(-0.25, 0.25); L = rng.uniform(1.2, 2.0); d = V(math.cos(ang), math.sin(ang), 0); pr = V(-math.sin(ang), math.cos(ang), 0)
        up = rng.uniform(0.8, 1.2); K = 5
        pts = [V(0, 0, 0.05) + d * (L * (k / K)) + V(0, 0, 1) * (up * (1.2 * (k / K) - 0.95 * (k / K) ** 2) + 0.15) for k in range(K + 1)]
        for k in range(1, K):
            t = k / K; wl = 0.42 * L * (1 - 0.75 * t) * 1.05
            for sg in (-1, 1):
                tipp = pts[k] + pr * (sg * wl) + d * 0.18 + V(0, 0, -0.1 - 0.12 * t)
                for flip in (0, 1):
                    a, b, c = pts[k], pts[k + 1], tipp
                    if (sg > 0) ^ flip: a, b = b, a
                    mb.tri("fern", a, b, c, (0.5, t), (0.5, min(1, t + 1.0 / K)), (1.0 if sg > 0 else 0.0, t + 0.6 / K))
    return mb

def build_standing_stone(name, seed=5):
    mb = MB(name); rng = np.random.RandomState(seed)
    frustum_ring(mb, "stone", (0, 0), -0.4, 4.2, 0.95, 0.55, 5, jit=0.12, rng=rng, bottom_cap=False, vrep=2)
    frustum_ring(mb, "cap", (0, 0), 4.2, 4.7, 0.55, 0.0, 5)
    return mb

def build_lantern_post(name):
    mb = MB(name)
    tube(mb, "iron", V(0, 0, -0.2), V(0, 0, 3.6), 0.11, 0.08, 4)
    box(mb, "iron", V(0, 0, 3.7), (0.7, 0.7, 0.12))
    box(mb, "lamp", V(0, 0, 4.1), (0.45, 0.45, 0.7))
    pyramid(mb, "iron", V(0, 0, 4.45), 0.4, 0.4)
    return mb

def build_fallen_log(name):
    mb = MB(name)
    tube(mb, "bark", V(-2.5, 0, 0.42), V(2.5, 0.2, 0.38), 0.5, 0.38, 6, cap0=True, vrep=2)
    tube(mb, "bark", V(0.4, 0.1, 0.6), V(1.2, 1.4, 1.2), 0.14, 0.07, 4)
    return mb

def build_scroll_fence(name, length=4.0):
    mb = MB(name); n = 5; step = length / n
    for sgn in (-1, 1):
        px = sgn * length / 2
        box(mb, "wrought", V(px, 0, 1.6), (0.18, 0.18, 3.2)); rock(mb, "wrought", V(px, 0, 3.35), 0.2, 1.0, 5, 0, False); pyramid(mb, "wrought", V(px, 0, 3.5), 0.09, 0.55)
    xs = [-length / 2 + i * step for i in range(n + 1)]
    for x in xs[1:-1]:
        box(mb, "wrought", V(x, 0, 1.45), (0.07, 0.07, 2.9)); pyramid(mb, "wrought", V(x, 0, 2.9), 0.06, 0.4)
    for z in (0.35, 1.0, 2.05):
        box(mb, "wrought", V(0, 0, z), (length, 0.07, 0.07))
    for i in range(n):                                              # ring + spiral scroll between each pair of bars
        xc = (xs[i] + xs[i + 1]) / 2; zc = 1.52; rr = 0.42
        prev = None
        for k in range(13):
            a = 2 * math.pi * k / 12; p = V(xc + math.cos(a) * rr, 0, zc + math.sin(a) * rr)
            if prev is not None: tube(mb, "wrought", prev, p, 0.03, 0.03, 4, cap1=False)
            prev = p
        prev = None
        for k in range(15):
            t_ = k / 14; a = t_ * 2 * math.pi * 1.5; r_ = rr * 0.92 * (1 - 0.8 * t_)
            p = V(xc + math.cos(a) * r_, 0, zc + math.sin(a) * r_)
            if prev is not None: tube(mb, "wrought", prev, p, 0.025, 0.025, 4, cap1=False)
            prev = p
    return mb

def build_scroll_post(name):
    mb = MB(name)
    box(mb, "wrought", V(0, 0, 2.0), (0.3, 0.3, 4.0)); rock(mb, "wrought", V(0, 0, 4.2), 0.3, 1.0, 6, 0, False); pyramid(mb, "wrought", V(0, 0, 4.45), 0.12, 0.8)
    return mb

def build_house_roof(name):
    """Gabled slate roof + chimney + gable infill. Local origin = ridge centre at wall-top height; ridge runs along x."""
    mb = MB(name); L = 15.6; W = 6.4; Hr = 4.2; T = 0.35
    for sgn in (-1, 1):
        e0 = V(-L / 2, sgn * W, 0.0); e1 = V(L / 2, sgn * W, 0.0); r1 = V(L / 2, 0, Hr); r0 = V(-L / 2, 0, Hr)
        d = V(0, 0, -T)
        if sgn < 0:
            mb.quad("slate", e0, e1, r1, r0, (0, 0), (L / 4, 1.8)); mb.quad("slate", r0 + d, r1 + d, e1 + d, e0 + d, (0, 0), (L / 4, 1.8))
            mb.quad("slate", e0 + d, e1 + d, e1, e0, (0, 0), (L / 4, 0.1))
        else:
            mb.quad("slate", r0, r1, e1, e0, (0, 0), (L / 4, 1.8)); mb.quad("slate", e0 + d, e1 + d, r1 + d, r0 + d, (0, 0), (L / 4, 1.8))
            mb.quad("slate", e1 + d, e0 + d, e0, e1, (0, 0), (L / 4, 0.1))
        for xs_, nx in ((-L / 2, -1), (L / 2, 1)):                    # slab ends
            a = V(xs_, sgn * W, 0); b = V(xs_, 0, Hr); c = V(xs_, 0, Hr - T); dd = V(xs_, sgn * W, -T)
            if (nx * sgn) > 0: mb.quad("slate", a, b, c, dd, (0, 0), (2, 0.2))
            else: mb.quad("slate", dd, c, b, a, (0, 0), (2, 0.2))
    box(mb, "hstone", V(0, 0, Hr + 0.1), (L + 0.1, 0.5, 0.35))        # ridge cap
    xg = 6.98; y0 = 5.2; zb = 0.44 - 0.45
    for sx in (-1, 1):                                                  # gable infill, facing outwards
        a = V(sx * xg, -y0, zb); b = V(sx * xg, y0, zb); c = V(sx * xg, 0, Hr - T)
        if sx > 0: mb.tri("hstone", a, b, c, (0, 0), (3, 0), (1.5, 2))
        else: mb.tri("hstone", b, a, c, (3, 0), (0, 0), (1.5, 2))
    box(mb, "hstone", V(3.4, 1.9, 4.0), (1.7, 1.7, 5.6), uvs=(1, 2))   # chimney
    box(mb, "hstone", V(3.4, 1.9, 6.95), (2.1, 2.1, 0.35)); box(mb, "iron", V(3.4, 1.9, 7.25), (1.4, 1.4, 0.15))
    return mb

def build_ivy_patch(name, w=3.4, h=5.0, seed=8):
    """Climbing ivy hugging a wall (local +y = away from the wall is -y: the patch sits on a south-facing face).
    Thin vines with many small kite-shaped leaves, denser near the ground."""
    mb = MB(name); rng = np.random.RandomState(seed); layer = 0
    def leaf(cx, cz, size, rot, y):
        ca, sa = math.cos(rot), math.sin(rot)
        def P(u, v, yy): return V(cx + u * ca - v * sa, y + yy, cz + u * sa + v * ca)
        tipp = P(0, size * 0.62, -0.05); lt = P(-size * 0.5, size * 0.1, 0); rt = P(size * 0.5, size * 0.1, 0); stem = P(0, -size * 0.45, 0); ctr = P(0, 0, -0.045)
        for a_, b_, c_, ua, ub, uc in ((ctr, rt, tipp, (0.5, 0.5), (1, 0.7), (0.5, 1)), (ctr, tipp, lt, (0.5, 0.5), (0.5, 1), (0, 0.7)),
                                       (ctr, lt, stem, (0.5, 0.5), (0, 0.7), (0.5, 0)), (ctr, stem, rt, (0.5, 0.5), (0.5, 0), (1, 0.7))):
            mb.tri("ivy", a_, b_, c_, ua, ub, uc); mb.tri("ivy", a_, c_, b_, ua, uc, ub)
    nv = int(w * 3.2)
    for k in range(nv):
        x = -w / 2 + (k + rng.uniform(0.1, 0.9)) * w / nv; z = 0.0; ang = math.pi / 2 + rng.uniform(-0.3, 0.3)
        top = h * rng.uniform(0.45, 1.0); prev = V(x, -0.025, z)
        while z < top:
            step = rng.uniform(0.25, 0.4); ang += rng.uniform(-0.45, 0.45); ang = 0.5 * ang + 0.5 * math.pi / 2
            x += math.cos(ang) * step; z += math.sin(ang) * step; x = max(-w / 2, min(w / 2, x))
            cur = V(x, -0.025, z); tube(mb, "ivy", prev, cur, 0.022, 0.018, 3, cap1=False); prev = cur
            dens = 3 if z < h * 0.5 else 2
            for _ in range(dens):
                layer += 1
                leaf(x + rng.uniform(-0.28, 0.28), z + rng.uniform(-0.2, 0.2), rng.uniform(0.2, 0.36), rng.uniform(0, 6.283), -0.03 - 0.0009 * (layer % 20))
    return mb

def _ds_cone(mb, mat, z0, z1, r0, r1, sides, rot, ur=1.5, vr=1.0):
    """Frustum / cone emitted with BOTH windings (genuinely two-sided, independent of the loader's cull / doubleSided handling)."""
    A0 = [V(r0 * math.cos(math.radians(rot) + 2 * math.pi * k / sides), r0 * math.sin(math.radians(rot) + 2 * math.pi * k / sides), z0) for k in range(sides)]
    A1 = [V(r1 * math.cos(math.radians(rot) + 2 * math.pi * k / sides), r1 * math.sin(math.radians(rot) + 2 * math.pi * k / sides), z1) for k in range(sides)]
    for k in range(sides):
        j = (k + 1) % sides
        if r1 < 1e-6:
            apex = V(0, 0, z1)
            mb.tri(mat, A0[k], A0[j], apex, (0, 0), (ur, 0), (ur / 2, vr)); mb.tri(mat, A0[j], A0[k], apex, (ur, 0), (0, 0), (ur / 2, vr))
        else:
            mb.quad(mat, A0[k], A0[j], A1[j], A1[k], (0, 0), (ur, vr)); mb.quad(mat, A0[j], A0[k], A1[k], A1[j], (ur, 0), (0, vr))

def _ds_disc(mb, mat, z, r, sides, rot):
    P = [V(r * math.cos(math.radians(rot) + 2 * math.pi * k / sides), r * math.sin(math.radians(rot) + 2 * math.pi * k / sides), z) for k in range(sides)]
    c = V(0, 0, z)
    for k in range(sides):
        j = (k + 1) % sides
        mb.tri(mat, c, P[k], P[j], (0.5, 0.5), (1, 0), (0, 0)); mb.tri(mat, c, P[j], P[k], (0.5, 0.5), (0, 0), (1, 0))

def build_windmill(name):
    """Octagonal brick tower mill: door + steps, lit windows with shutters, stone bands, two-sided shingled cap (with underside),
    wind-shaft with nose cone, hub, four latticed sails with canvas bays, tail pole."""
    mb = MB(name); rng = np.random.RandomState(21); ROT = 22.5; N = 8
    r_at = lambda z: 2.7 - 1.0 * z / 9.5
    ap = lambda z: r_at(z) * math.cos(math.radians(22.5))
    rad = lambda phi, d: V(math.cos(math.radians(phi)) * d, math.sin(math.radians(phi)) * d, 0)
    # --- tower: continuous brick faces (one texture repeat per face) ---------------------------------------
    rings = [(0.0, r_at(0.0)), (9.5, r_at(9.5))]
    A0 = [V(rings[0][1] * math.cos(math.radians(ROT) + 2 * math.pi * k / N), rings[0][1] * math.sin(math.radians(ROT) + 2 * math.pi * k / N), 0.0) for k in range(N)]
    A1 = [V(rings[1][1] * math.cos(math.radians(ROT) + 2 * math.pi * k / N), rings[1][1] * math.sin(math.radians(ROT) + 2 * math.pi * k / N), 9.5) for k in range(N)]
    for k in range(N):
        j = (k + 1) % N; mb.quad("wallstone", A0[k], A0[j], A1[j], A1[k], (0, 0), (1.0, 9.5 / 1.8))
    frustum_ring(mb, "stone", (0, 0), -0.5, 0.9, 3.05, 2.82, N, rot=ROT, vrep=1.0)                 # skirt
    frustum_ring(mb, "cap", (0, 0), 0.9, 1.0, 2.82, 2.82, N, rot=ROT)                              # skirt top
    for zb in (3.9, 6.9):                                                                           # stone bands
        frustum_ring(mb, "stone", (0, 0), zb, zb + 0.3, r_at(zb) + 0.14, r_at(zb + 0.3) + 0.14, N, rot=ROT)
        frustum_ring(mb, "cap", (0, 0), zb + 0.3, zb + 0.36, r_at(zb + 0.3) + 0.14, r_at(zb + 0.3), N, rot=ROT)
    frustum_ring(mb, "stone", (0, 0), 9.05, 9.5, r_at(9.05) + 0.05, 2.25, N, rot=ROT)              # corbel under the cap
    # --- door (face at 90 deg) --------------------------------------------------------------------------------
    phi = 90.0; a0 = ap(1.3)
    box(mb, "wood", V(0, 0, 1.3) + rad(phi, a0 + 0.02), (0.18, 1.5, 2.5), yaw=phi)
    for sg in (-1, 1):
        box(mb, "stone", V(0, 0, 1.45) + rad(phi, a0 + 0.1) + rad(phi + 90, sg * 0.98), (0.4, 0.38, 2.9), yaw=phi)
    box(mb, "stone", V(0, 0, 2.95) + rad(phi, a0 + 0.1), (0.4, 2.3, 0.4), yaw=phi)
    for zz in (0.55, 2.0):
        box(mb, "iron", V(0, 0, zz) + rad(phi, a0 + 0.13), (0.06, 1.4, 0.12), yaw=phi)
    box(mb, "stone", V(0, 0, 0.1) + rad(phi, a0 + 0.55), (1.0, 2.1, 0.3), yaw=phi)                   # step
    box(mb, "iron", V(0, 0, 1.2) + rad(phi, a0 + 0.14) + rad(phi + 90, 0.5), (0.1, 0.12, 0.2), yaw=phi)    # handle
    # --- windows -----------------------------------------------------------------------------------------------
    for phi, zc in ((45, 6.0), (135, 6.0), (225, 6.0), (315, 6.0), (270, 3.1), (0, 8.0), (180, 8.0)):
        a1 = ap(zc)
        box(mb, "winlit", V(0, 0, zc) + rad(phi, a1 + 0.02), (0.1, 0.7, 1.0), yaw=phi)
        box(mb, "wood", V(0, 0, zc) + rad(phi, a1 + 0.05), (0.08, 0.7, 0.07), yaw=phi); box(mb, "wood", V(0, 0, zc) + rad(phi, a1 + 0.05), (0.08, 0.07, 1.0), yaw=phi)
        box(mb, "stone", V(0, 0, zc - 0.58) + rad(phi, a1 + 0.12), (0.34, 1.0, 0.14), yaw=phi)
        box(mb, "stone", V(0, 0, zc + 0.58) + rad(phi, a1 + 0.1), (0.28, 0.95, 0.13), yaw=phi)
        for sg in (-1, 1):
            box(mb, "wood", V(0, 0, zc) + rad(phi, a1 + 0.09) + rad(phi + 90, sg * 0.55), (0.08, 0.34, 1.0), yaw=phi)
    # --- cap: two-sided shingled roof, underside, finial ---------------------------------------------------------
    _ds_disc(mb, "wood", 9.52, 2.5, N, ROT)                                                         # underside (visible from below)
    _ds_cone(mb, "windroof", 9.52, 10.15, 2.5, 2.2, N, ROT, 1.6, 0.5)
    _ds_cone(mb, "windroof", 10.15, 11.5, 2.2, 1.35, N, ROT, 1.6, 1.0)
    _ds_cone(mb, "windroof", 11.5, 12.6, 1.35, 0.0, N, ROT, 1.6, 1.0)
    tube(mb, "iron", V(0, 0, 12.5), V(0, 0, 13.4), 0.07, 0.04, 4); rock(mb, "iron", V(0, 0, 13.5), 0.14, 1.0, 3, 0, False)
    # --- wind-shaft, hub, sails ------------------------------------------------------------------------------------
    HZ = 10.2; hub = V(-3.1, 0, HZ)
    tube(mb, "wood", V(-1.4, 0, HZ), hub + V(-0.15, 0, 0), 0.24, 0.2, 6)
    tube(mb, "iron", hub + V(-0.1, 0, 0), hub + V(-0.75, 0, 0), 0.2, 0.0, 6)                       # nose cone
    box(mb, "wood", hub + V(0.1, 0, 0), (0.45, 0.8, 0.8))
    for k in range(4):
        ang = math.radians(k * 90 + 20); d = V(0, math.cos(ang), math.sin(ang)); n = V(0, -math.sin(ang), math.cos(ang)); fwd = V(-1, 0, 0)
        def Pt(t, w): return hub + d * t + n * w + fwd * (w * (0.38 - 0.04 * t))
        tube(mb, "wood", hub + d * 0.3, Pt(7.2, 0.0), 0.14, 0.09, 4)                                # stock
        ts = [1.3 + 0.55 * i for i in range(11)]                                                    # bar stations 1.3 .. 6.8
        for wv in (0.18, 1.55):
            for a_, b_ in zip(ts[:-1], ts[1:]): tube(mb, "wood", Pt(a_, wv), Pt(b_, wv), 0.05, 0.05, 4, cap1=True)
        for t_ in ts: tube(mb, "wood", Pt(t_, 0.18), Pt(t_, 1.55), 0.04, 0.04, 4)
        for bi in range(len(ts) - 1):                                                               # canvas on 2 of every 3 bays, open lattice on the rest
            if bi % 3 == 2:
                tube(mb, "wood", Pt((ts[bi] + ts[bi + 1]) / 2, 0.18), Pt((ts[bi] + ts[bi + 1]) / 2, 1.55), 0.03, 0.03, 4)
                continue
            a_, b_ = ts[bi], ts[bi + 1]; q = (Pt(a_, 0.25), Pt(b_, 0.25), Pt(b_, 1.5), Pt(a_, 1.5))
            mb.quad("cloth", q[0], q[1], q[2], q[3], (0, 0), (1, 1)); mb.quad("cloth", q[1], q[0], q[3], q[2], (1, 0), (0, 1))
    tube(mb, "wood", V(2.0, 0, 10.3), V(6.4, 0, 0.3), 0.11, 0.09, 4)                                # tail pole
    tube(mb, "wood", V(5.0, 0, 3.3), V(4.4, -0.0, 3.3) + V(0, 0.9, 0), 0.05, 0.05, 4)
    return mb

def build_gravestone(name, kind):
    mb = MB(name); rng = np.random.RandomState(60 + kind)
    box(mb, "stone", V(0, 0, 0.09), (1.3, 0.65, 0.18), jit=0.02, rng=rng)
    if kind == 0:                                                   # arched slab
        box(mb, "wallstone", V(0, 0, 0.95), (0.95, 0.26, 1.55), jit=0.015, rng=rng, uvs=(1, 1.4))
        frustum_ring(mb, "wallstone", (0, 0), 1.7, 1.95, 0.42, 0.0, 6)
    elif kind == 1:                                                 # cross
        box(mb, "wallstone", V(0, 0, 1.1), (0.32, 0.3, 2.0), jit=0.015, rng=rng, uvs=(0.4, 1.6))
        box(mb, "wallstone", V(0, 0, 1.55), (1.1, 0.3, 0.32), jit=0.015, rng=rng, uvs=(1, 0.4))
    else:                                                           # broken slab + fallen chunk
        box(mb, "wallstone", V(0, 0, 0.6), (0.9, 0.25, 0.95), jit=0.05, rng=rng)
        pyramid(mb, "wallstone", V(0, 0, 1.07), 0.42, 0.25)
        box(mb, "wallstone", V(0.6, -0.5, 0.15), (0.45, 0.3, 0.25), yaw=35, jit=0.03, rng=rng)
    return mb

def build_well(name):
    mb = MB(name); N = 8
    frustum_ring(mb, "wallstone", (0, 0), 0.0, 1.1, 1.2, 1.1, N, rot=22.5, vrep=1.2)
    for k in range(N):
        a0 = math.radians(22.5 + 45 * k); a1 = math.radians(22.5 + 45 * (k + 1))
        mb.quad("cap", V(1.2 * math.cos(a0), 1.2 * math.sin(a0), 1.1), V(1.2 * math.cos(a1), 1.2 * math.sin(a1), 1.1),
                V(0.85 * math.cos(a1), 0.85 * math.sin(a1), 1.1), V(0.85 * math.cos(a0), 0.85 * math.sin(a0), 1.1), (0, 0), (1, 0.4))
    _ds_cone(mb, "iron", 0.2, 1.1, 0.85, 0.85, N, 22.5, 2.0, 1.0); _ds_disc(mb, "iron", 0.2, 0.85, N, 22.5)
    for sg in (-1, 1): box(mb, "wood", V(sg * 1.0, 0, 1.6), (0.2, 0.2, 3.2))
    tube(mb, "wood", V(-1.1, 0, 2.7), V(1.1, 0, 2.7), 0.08, 0.08, 5)
    tube(mb, "wood", V(0.2, 0, 2.7), V(0.2, 0, 1.3), 0.02, 0.02, 3)
    frustum_ring(mb, "wood", (0.2, 0), 0.95, 1.3, 0.2, 0.22, 6)
    for sg in (-1, 1):
        a = V(-1.35, sg * 1.0, 3.0); b = V(1.35, sg * 1.0, 3.0); c = V(1.35, 0, 3.9); d = V(-1.35, 0, 3.9)
        pts = (V(-1.35, sg * 1.05, 2.95), V(1.35, sg * 1.05, 2.95), V(1.35, 0, 3.8), V(-1.35, 0, 3.8))
        mb.quad("windroof", *pts, (0, 0), (2, 1)); mb.quad("windroof", pts[1], pts[0], pts[3], pts[2], (2, 0), (0, 1))
    return mb

def build_hay_bale(name):
    mb = MB(name)
    tube(mb, "hay", V(-0.6, 0, 0.55), V(0.6, 0, 0.55), 0.56, 0.56, 8, cap0=True, cap1=True)
    tube(mb, "hay", V(-0.55, 0.05, 1.55), V(0.55, 0.05, 1.55), 0.01, 0.01, 3)       # tiny: keeps bounds sane
    for xx in (-0.3, 0.3): tube(mb, "iron", V(xx, 0, 0.55), V(xx + 0.04, 0, 0.55), 0.575, 0.575, 8)
    return mb

def build_barrel(name):
    mb = MB(name)
    frustum_ring(mb, "wood", (0, 0), 0.0, 0.5, 0.36, 0.46, 8); frustum_ring(mb, "wood", (0, 0), 0.5, 1.0, 0.46, 0.36, 8)
    for z0 in (0.12, 0.5, 0.88): frustum_ring(mb, "iron", (0, 0), z0 - 0.03, z0 + 0.03, 0.47 if z0 == 0.5 else 0.41, 0.47 if z0 == 0.5 else 0.41, 8)
    _ds_disc(mb, "wood", 1.0, 0.36, 8, 0)
    return mb

def build_crate(name):
    mb = MB(name)
    box(mb, "wood", V(0, 0, 0.45), (0.9, 0.9, 0.9))
    for sx_ in (-1, 1):
        for sy_ in (-1, 1): box(mb, "iron", V(sx_ * 0.43, sy_ * 0.43, 0.45), (0.07, 0.07, 0.94))
    box(mb, "wood", V(0.55, 0.9, 0.3), (0.6, 0.6, 0.6), yaw=20)
    return mb

def build_signpost(name):
    mb = MB(name)
    box(mb, "wood", V(0, 0, 1.6), (0.2, 0.2, 3.2)); pyramid(mb, "wood", V(0, 0, 3.2), 0.12, 0.2)
    for z_, yw, ln in ((2.7, 20, 1.5), (2.1, -35, 1.3)):
        box(mb, "wood", V(0.0, 0.0, z_) + rotz(V(ln / 2 - 0.1, 0.13, 0), yw), (ln, 0.07, 0.36), yaw=yw)
        pyramid(mb, "wood", V(0.0, 0.0, z_) + rotz(V(ln - 0.1, 0.13, 0), yw), 0.17, 0.2, yaw=yw + 45)
        box(mb, "iron", V(0, 0, z_) + rotz(V(0, 0.13, 0), yw), (0.1, 0.1, 0.4))
    return mb

def build_bench(name):
    mb = MB(name)
    box(mb, "wood", V(0, 0, 0.55), (1.8, 0.5, 0.1)); box(mb, "wood", V(0, -0.22, 1.0), (1.8, 0.08, 0.45))
    for sx_ in (-0.75, 0.75):
        box(mb, "iron", V(sx_, 0, 0.27), (0.1, 0.45, 0.54)); box(mb, "iron", V(sx_, -0.22, 0.8), (0.08, 0.08, 0.7))
    return mb

def build_bush(name, seed=5):
    mb = MB(name); rng = np.random.RandomState(seed)
    for k in range(6):
        a = rng.uniform(0, 6.283); r = rng.uniform(0.0, 0.6)
        rock(mb, "hedge", V(math.cos(a) * r, math.sin(a) * r, rng.uniform(0.35, 0.8)), rng.uniform(0.5, 0.85), 0.8, seed + k, 1, False)
    return mb

def build_mushrooms(name, seed=7):
    mb = MB(name); rng = np.random.RandomState(seed)
    for k in range(7):
        a = rng.uniform(0, 6.283); r = rng.uniform(0.05, 0.55); x, y = math.cos(a) * r, math.sin(a) * r; h = rng.uniform(0.18, 0.42); cr = rng.uniform(0.12, 0.26)
        tube(mb, "bark", V(x, y, 0), V(x, y, h), cr * 0.28, cr * 0.22, 5)
        frustum_ring(mb, "mush", (x, y), h - 0.02, h + cr * 0.3, cr * 0.9, cr, 6, bottom_cap=True); frustum_ring(mb, "mush", (x, y), h + cr * 0.3, h + cr * 0.65, cr, 0.0, 6)
    return mb

def build_flowers(name, seed=9):
    mb = MB(name); rng = np.random.RandomState(seed)
    for k in range(18):
        a = rng.uniform(0, 6.283); r = 0.75 * math.sqrt(rng.rand()); x, y = math.cos(a) * r, math.sin(a) * r; h = rng.uniform(0.45, 0.95)
        tube(mb, "blade", V(x, y, 0), V(x + rng.uniform(-0.05, 0.05), y, h), 0.018, 0.012, 3)
        pyramid(mb, "bloom", V(x, y, h), 0.09, 0.16, yaw=rng.uniform(0, 90)); frustum_ring(mb, "bloom", (x, y), h - 0.05, h, 0.0, 0.1, 4)
    return mb

def build_crow(name):
    mb = MB(name)
    rock(mb, "iron", V(0, 0, 0.18), 0.17, 0.7, 3, 0, False); rock(mb, "iron", V(0.17, 0, 0.3), 0.09, 1.0, 4, 0, False)
    pyramid(mb, "iron", V(0.24, 0, 0.3), 0.03, 0.1, yaw=0)
    box(mb, "iron", V(-0.26, 0, 0.2), (0.3, 0.12, 0.04), yaw=0)
    return mb

def build_leaf_litter(name, seed=12):
    mb = MB(name); rng = np.random.RandomState(seed)
    for k in range(40):
        a = rng.uniform(0, 6.283); r = 1.7 * math.sqrt(rng.rand()); cx, cy = math.cos(a) * r, math.sin(a) * r; sz = rng.uniform(0.14, 0.26); rot = rng.uniform(0, 6.283); z = 0.025 + 0.0006 * k
        ca, sa = math.cos(rot), math.sin(rot)
        P = lambda u, v: V(cx + u * ca - v * sa, cy + u * sa + v * ca, z)
        for a_, b_, c_ in ((P(0, sz), P(-sz * 0.5, 0), P(sz * 0.5, 0)), (P(0, -sz * 0.6), P(sz * 0.5, 0), P(-sz * 0.5, 0))):
            mb.tri("litter", a_, b_, c_, (0.5, 1), (0, 0.5), (1, 0.5)); mb.tri("litter", a_, c_, b_, (0.5, 1), (1, 0.5), (0, 0.5))
    return mb

def build_mausoleum(name):
    mb = MB(name); rng = np.random.RandomState(70)
    W, D, H = 5.6, 4.4, 3.6
    box(mb, "stone", V(0, 0, 0.2), (W + 0.8, D + 0.8, 0.4))
    box(mb, "hstone", V(0, D / 2 - 0.1, H / 2 + 0.4), (W, 0.4, H), uvs=(2, 1.4)); box(mb, "hstone", V(-W / 2 + 0.2, 0, H / 2 + 0.4), (0.4, D, H), uvs=(2, 1.4))
    box(mb, "hstone", V(W / 2 - 0.2, 0, H / 2 + 0.4), (0.4, D, H), uvs=(2, 1.4))
    for sx_ in (-1, 1): box(mb, "hstone", V(sx_ * 1.85, -D / 2 + 0.1, H / 2 + 0.4), (1.9, 0.4, H), uvs=(1, 1.4))     # facade either side of the door
    box(mb, "hstone", V(0, -D / 2 + 0.1, H - 0.3 + 0.4), (1.8, 0.4, 0.6)); box(mb, "iron", V(0, -D / 2 + 0.28, 1.45), (1.5, 0.12, 2.1))    # lintel + iron door
    for sx_ in (-0.8, 0.8): box(mb, "stone", V(sx_, -D / 2 - 0.15, 1.45), (0.3, 0.3, 2.3))
    box(mb, "stone", V(0, -D / 2 - 0.7, 0.55), (2.6, 1.0, 0.3))
    ridge = H + 0.4 + 1.9
    for sg in (-1, 1):
        q = (V(-W / 2 - 0.4, sg * (D / 2 + 0.4), H + 0.4), V(W / 2 + 0.4, sg * (D / 2 + 0.4), H + 0.4), V(W / 2 + 0.4, 0, ridge), V(-W / 2 - 0.4, 0, ridge))
        mb.quad("windroof", *q, (0, 0), (3, 1)); mb.quad("windroof", q[1], q[0], q[3], q[2], (3, 0), (0, 1))
    for sx_ in (-1, 1):
        a = V(sx_ * (W / 2 + 0.0), -D / 2 - 0.0, H + 0.4); b = V(sx_ * (W / 2 + 0.0), D / 2, H + 0.4); c = V(sx_ * (W / 2 + 0.0), 0, ridge - 0.1)
        if sx_ > 0: mb.tri("hstone", a, b, c, (0, 0), (2, 0), (1, 1.2)); mb.tri("hstone", b, a, c, (2, 0), (0, 0), (1, 1.2))
        else: mb.tri("hstone", b, a, c, (2, 0), (0, 0), (1, 1.2)); mb.tri("hstone", a, b, c, (0, 0), (2, 0), (1, 1.2))
    tube(mb, "iron", V(0, 0, ridge), V(0, 0, ridge + 1.0), 0.05, 0.04, 4); box(mb, "iron", V(0, 0, ridge + 0.75), (0.5, 0.06, 0.07))
    return mb

def build_door_lantern(name):
    mb = MB(name)
    tube(mb, "iron", V(0, 0, 0), V(0, -0.6, 0.0), 0.04, 0.04, 4); tube(mb, "iron", V(0, 0, 0.0), V(0, 0, -0.5), 0.03, 0.03, 4)
    box(mb, "lamp", V(0, -0.6, -0.3), (0.28, 0.28, 0.42)); pyramid(mb, "iron", V(0, -0.6, -0.08), 0.22, 0.2)
    return mb

def build_rock_outcrop(name, seed):
    mb = MB(name); rng = np.random.RandomState(seed)
    rock(mb, "stone", V(0, 0, 0.5), 2.3, 0.75, seed, 1)
    rock(mb, "stone", V(1.9, 0.6, 0.2), 1.4, 0.8, seed + 1, 1)
    rock(mb, "stone", V(-1.3, -1.1, 0.0), 1.1, 0.9, seed + 2, 1)
    rock(mb, "cap", V(0.1, 0.1, 1.55), 1.2, 0.3, seed + 3, 1, flat_bottom=False)   # mossy top
    return mb

def build_cliff_face(name, width=8.0, height=6.0, seed=9):
    """Rock face slab with a grassy lip; hides terrain seams on steep drops."""
    rng = np.random.RandomState(seed); mb = MB(name)
    nx, nz = 8, 6
    pts = np.zeros((nx + 1, nz + 1, 3))
    for i in range(nx + 1):
        for k in range(nz + 1):
            x = -width / 2 + width * i / nx; z = height * k / nz
            y = -0.5 - rng.uniform(0, 0.55) * (0.4 + 0.6 * math.sin(math.pi * k / nz + 0.2))
            if i in (0, nx): y = -0.5
            pts[i, k] = (x + rng.uniform(-0.08, 0.08), y, z)
    for i in range(nx):
        for k in range(nz):
            mb.quad("stone", pts[i, k], pts[i + 1, k], pts[i + 1, k + 1], pts[i, k + 1], (i / 2, k / 2), ((i + 1) / 2, (k + 1) / 2))
    for i in range(nx):                                                       # grass lip on top
        a = pts[i, nz]; b = pts[i + 1, nz]
        mb.quad("grass", a, b, b + V(0, 1.6, 0.0), a + V(0, 1.6, 0.0), (i / 2, 0), ((i + 1) / 2, 1))
    return mb

def build_mound(name, radius=6.0, h=1.5, seed=3):
    mb = MB(name); rng = np.random.RandomState(seed)
    rings = 4; seg = 12
    pts = []
    for r in range(rings + 1):
        rr = radius * (1 - r / (rings + 1) * 0) * (1 - r / rings) if r == rings else radius * (1 - r / rings)
        rad = radius * (1 - r / rings); z = h * (1 - (1 - r / rings) ** 2) if False else h * math.sin(math.pi / 2 * r / rings)
        row = []
        for s in range(seg):
            a = 2 * math.pi * s / seg
            j = 1 + (rng.rand() - 0.5) * 0.12 if 0 < r < rings else 1
            zz = z * (1 + (rng.rand() - 0.5) * 0.2) if r < rings else h
            row.append(V(math.cos(a) * rad * j, math.sin(a) * rad * j, zz - 0.15 if r == 0 else zz))
        pts.append(row)
    for r in range(rings):
        for s in range(seg):
            s2 = (s + 1) % seg
            a, b, c, d = pts[r][s], pts[r][s2], pts[r + 1][s2], pts[r + 1][s]
            if r == rings - 1:
                mb.tri("grass", a, b, c if False else pts[rings][0], (s / 4, r / 2), ((s + 1) / 4, r / 2), (s / 4, (r + 1) / 2)) if False else mb.quad("grass", a, b, c, d, (s / 3, r / 2), ((s + 1) / 3, (r + 1) / 2))
            else:
                mb.quad("grass", a, b, c, d, (s / 3, r / 2), ((s + 1) / 3, (r + 1) / 2))
    return mb

def build_path_straight(name, length=4.0, width=3.2, seed=11):
    mb = MB(name); rng = np.random.RandomState(seed)
    segs = 4
    for i in range(segs):
        x0 = -length / 2 + length * i / segs; x1 = x0 + length / segs
        w0 = width / 2 * (1 + (rng.rand() - 0.5) * 0.12); w1 = width / 2 * (1 + (rng.rand() - 0.5) * 0.12)
        z = 0.06
        mb.quad("path", V(x0, -w0, z), V(x1, -w1, z), V(x1, w1, z), V(x0, w0, z), (0, 0), (1, 1))
        # raised kerb / lip so it sits on the grass
        mb.quad("path", V(x0, -w0 - 0.2, 0.0), V(x1, -w1 - 0.2, 0.0), V(x1, -w1, z), V(x0, -w0, z), (0, 0), (1, 0.2))
        mb.quad("path", V(x0, w0, z), V(x1, w1, z), V(x1, w1 + 0.2, 0.0), V(x0, w0 + 0.2, 0.0), (0, 0), (1, 0.2))
    return mb

def build_mound(name, radius=6.0, h=1.5, seed=3):          # clean replacement of the draft above
    mb = MB(name); rng = np.random.RandomState(seed); rings = 4; seg = 12; rows = []
    for r in range(rings + 1):
        f = r / rings; rad = radius * (1 - f); z = h * math.sin(math.pi / 2 * f) - (0.2 if r == 0 else 0.0)
        row = []
        for s in range(seg):
            a = 2 * math.pi * s / seg
            j = 1 + (rng.rand() - 0.5) * 0.12 if 0 < r < rings else 1.0
            zz = z * (1 + (rng.rand() - 0.5) * 0.2) if 0 < r < rings else z
            row.append(V(math.cos(a) * rad * j, math.sin(a) * rad * j, zz))
        rows.append(row)
    for r in range(rings):
        for s in range(seg):
            s2 = (s + 1) % seg
            mb.quad("grass", rows[r][s], rows[r][s2], rows[r + 1][s2], rows[r + 1][s], (s / 3, r / 2), ((s + 1) / 3, (r + 1) / 2))
    return mb

# ----------------------------------------------------------------------------
# TERRAIN (heightmap) - the same function places every prop on the ground
# ----------------------------------------------------------------------------
HM_N = 193; SIZE = 400.0; SIZEY = 24.0; CELL = SIZE / (HM_N - 1)
HC = (46.0, -16.0); PLATEAU = 12.6; SKIRT = 5.6
START = (-12.0, 18.0)
MAZE = (-20.0, 64.0); HOUSE = (22.0, 64.0); GY = (40.0, 92.0)
HILL_B = (-62.0, -8.0); HILL_C = (72.0, 58.0); GROVE = (-30.0, -52.0)
A0 = math.radians(105.0); U0 = (math.cos(A0), math.sin(A0))        # ramp leaves the hill towards the player start

def base_h(x, y):
    und = 0.55 * np.sin(x * 0.045 + 1.3) * np.cos(y * 0.05) + 0.35 * np.sin(x * 0.11 + y * 0.07 + 0.5)
    ridge_n = 7.0 * smoothstep(28, 88, -y) * (0.85 + 0.15 * np.sin(x * 0.09)) * (1 - 0.7 * smoothstep(95, 150, -y))
    ridge_w = 5.0 * smoothstep(-40, -100, x) * (1 - 0.7 * smoothstep(-105, -150, x))
    rim = 11.0 * smoothstep(172, 198, np.maximum(np.abs(x), np.abs(y)))
    def bump(cx, cy, h, r): return h * np.exp(-(np.hypot(x - cx, y - cy) / r) ** 2)
    b = (1.4 + und + ridge_n + ridge_w + rim + bump(HILL_B[0], HILL_B[1], 7.0, 17.0)
         + bump(HILL_C[0], HILL_C[1], 9.0, 19.0) - bump(GROVE[0], GROVE[1], 1.0, 11.0) + EXT.relief(x, y))
    w = np.maximum(1 - smoothstep(24, 38, np.hypot(x - MAZE[0], y - MAZE[1])), 1 - smoothstep(14, 26, np.hypot(x - HOUSE[0], y - HOUSE[1])))
    w = np.maximum(w, 1 - smoothstep(15, 25, np.hypot(x - GY[0], y - GY[1])))
    return b * (1 - w) + 1.6 * w                                       # level site for the manor and labyrinth

def _height_raw(x, y):
    x = np.asarray(x, float); y = np.asarray(y, float)
    base = base_h(x, y)
    dx = x - HC[0]; dy = y - HC[1]; d = np.hypot(dx, dy)
    plateau = PLATEAU + 0.5 * (1 - np.clip(d / 16, 0, 1)) + 0.12 * np.sin(x * 0.7) * np.sin(y * 0.6)
    skirt = base + (SKIRT - base) * (1 - smoothstep(18.6, 48, d)) ** 1.6
    t = smoothstep(16.2, 18.6, d)
    h = plateau * (1 - t) + skirt * t
    along = dx * U0[0] + dy * U0[1]; lat = np.abs(-dx * U0[1] + dy * U0[0])
    s = smoothstep(16, 50, along)
    zp = PLATEAU * (1 - s) + base * s
    w = (1 - smoothstep(2.4, 5.2, lat)) * smoothstep(12, 16.5, along) * (1 - smoothstep(50, 58, along))
    h = h * (1 - w) + zp * w
    return np.clip(h, 0.0, SIZEY - 0.05)

def height(x, y):
    return np.clip(EXT.flatten(_height_raw(x, y), x, y, lambda a, b: float(_height_raw(a, b)), smoothstep), 0.0, SIZEY - 0.05)

HQ = None
def make_heightmap():
    global HQ
    xs = -SIZE / 2 + np.arange(HM_N) * CELL
    X, Y = np.meshgrid(xs, xs)                                       # rows -> OZONE y, cols -> OZONE x
    img = np.round(height(X, Y) / SIZEY * 255).astype(np.uint8)
    save_png(os.path.join(HMDIR, "hill_hm.png"), img, "L")
    HQ = img.astype(float) / 255.0 * SIZEY

def ground(x, y):
    fx = (x + SIZE / 2) / CELL; fy = (y + SIZE / 2) / CELL
    fx = min(max(fx, 0), HM_N - 1.001); fy = min(max(fy, 0), HM_N - 1.001)
    i, j = int(fx), int(fy); u, v = fx - i, fy - j
    return float(lerp(lerp(HQ[j, i], HQ[j, i + 1], u), lerp(HQ[j + 1, i], HQ[j + 1, i + 1], u), v))

def build_hill_path_ramp(name):
    """World-space strip draped over the ramp (mesh origin = world origin, place at 0 0 0)."""
    mb = MB(name); rng = np.random.RandomState(40)
    n = (U0[1] * -1.0, U0[0])      # lateral
    pts = []
    s = 10.0
    while s <= 58.0:
        c = (HC[0] + U0[0] * s, HC[1] + U0[1] * s)
        wd = 2.3 + 0.25 * math.sin(s * 0.7) + rng.uniform(-0.1, 0.1)
        a = (c[0] - n[0] * wd, c[1] - n[1] * wd); b = (c[0] + n[0] * wd, c[1] + n[1] * wd)
        pts.append((V(a[0], a[1], ground(*a) + 0.16), V(b[0], b[1], ground(*b) + 0.16)))
        s += 1.5
    for i in range(len(pts) - 1):
        a0, b0 = pts[i]; a1, b1 = pts[i + 1]
        mb.quad("path", a0, a1, b1, b0, (0, i * 0.5), (1, (i + 1) * 0.5))
    # ground has to be on the outside of our winding: path runs towards -U0 as s grows, so flip if needed
    return mb

def smooth_poly(pts, step=1.5):
    P = [np.array(p, float) for p in pts]
    P = [2 * P[0] - P[1]] + P + [2 * P[-1] - P[-2]]
    out = []
    for i in range(1, len(P) - 2):
        p0, p1, p2, p3 = P[i - 1], P[i], P[i + 1], P[i + 2]
        n = max(2, int(np.linalg.norm(p2 - p1) / step))
        for k in range(n):
            t = k / n
            out.append(0.5 * ((2 * p1) + (-p0 + p2) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t * t + (-p0 + 3 * p1 - 3 * p2 + p3) * t ** 3))
    out.append(P[-2])
    return np.array(out)

def build_path_strip(name, pts, width=1.6, seed=0):
    """World-space path draped on the terrain (mesh origin = world origin, place at 0 0 0)."""
    mb = MB(name); rng = np.random.RandomState(seed); sp = smooth_poly(pts)
    rows = []
    for i, c in enumerate(sp):
        a = sp[min(i + 1, len(sp) - 1)] - sp[max(i - 1, 0)]; a = a / (np.linalg.norm(a) + 1e-9)
        nrm = np.array([-a[1], a[0]]); wd = width + 0.25 * math.sin(i * 0.9) + rng.uniform(-0.08, 0.08)
        l = c - nrm * wd; r = c + nrm * wd
        rows.append((V(l[0], l[1], ground(*l) + 0.14), V(r[0], r[1], ground(*r) + 0.14)))
    for i in range(len(rows) - 1):
        (l0, r0), (l1, r1) = rows[i], rows[i + 1]
        mb.quad("path", l0, l1, r1, r0, (0, i * 0.5), (1, (i + 1) * 0.5))
    return mb, sp

# ----------------------------------------------------------------------------
# WORLD ASSEMBLY
# ----------------------------------------------------------------------------
MESHES = {}
INST = []          # (mesh, x, y, z, yaw, scale)
WORLD_LINES = {"brush": [], "entity": [], "mesh": [], "env": []}

def reg(name, mb):
    MESHES[name] = mb
    return write_glb(name, mb)

def mpath(name): return "%s/Models/%s.glb" % (WREL, name)

def place(mesh, x, y, yaw=0.0, scale=1.0, dz=0.0, wind=False, z=None):
    zz = (ground(x, y) if z is None else z) + dz
    INST.append((mesh, x, y, zz, yaw, scale))
    WORLD_LINES["mesh"].append("Mesh.Static %s %.2f %.2f %.2f %.1f scale=%.2f%s" %
                               (mpath(mesh), x, y, zz, yaw, scale, " wind=1" if wind else ""))

def angdiff(a, b):
    return abs((a - b + 180) % 360 - 180)

TREES = []; SPLINES = []; CLEAR = []

def tree_ok(x, y, gap=3.4):
    if not TREES: return True
    a = np.array(TREES)
    return float(np.min(np.hypot(a[:, 0] - x, a[:, 1] - y))) > gap

def near_path(x, y, m):
    if not SPLINES: return False
    a = np.concatenate(SPLINES)
    return float(np.min(np.hypot(a[:, 0] - x, a[:, 1] - y))) < m

def in_clear(x, y, extra=0.0):
    return EXT.in_site(x, y, extra + 6.0) or any(math.hypot(x - cx, y - cy) < r + extra for cx, cy, r in CLEAR)

def put_tree(kind, x, y, sc=None, gap=3.4):
    if not tree_ok(x, y, gap): return False
    TREES.append((x, y))
    place(kind, x, y, yaw=float(np.random.uniform(0, 360)), scale=sc if sc else float(np.random.uniform(0.85, 1.4)), wind=True, dz=-0.2)
    return True

def bbox(cx, cy, cz, sx, sy, sz, tex=None, flags=0, tile=4.0):
    """One `add box` brush line; texScale compensates the engine's 16x baked UV tiling so a texture repeats every `tile` units."""
    line = "add box %.2f %.2f %.2f %.2f %.2f %.2f 0" % (cx, cy, cz, sx, sz, sy)   # engine order: w(x), h(vertical), d(y)
    if tex:
        su = max(sx, sy) / tile / 16.0; sv = sz / tile / 16.0
        line += " texPath=%s/oztex/%s texScaleU=%.4f texScaleV=%.4f" % (WREL, tex, su, sv)
    if flags: line += " flags=%d" % flags
    WORLD_LINES["brush"].append(line)

def make_maze(n, seed):
    rng = np.random.RandomState(seed)
    vwall = np.ones((n + 1, n), bool); hwall = np.ones((n, n + 1), bool)     # vwall[i][j]: wall on x-line i of row j
    seen = np.zeros((n, n), bool); stack = [(n - 1, n // 2)]; seen[n - 1, n // 2] = True
    while stack:
        i, j = stack[-1]; nb = []
        for di, dj in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            a, b = i + di, j + dj
            if 0 <= a < n and 0 <= b < n and not seen[a, b]: nb.append((a, b, di, dj))
        if not nb: stack.pop(); continue
        a, b, di, dj = nb[rng.randint(len(nb))]
        if di == 1: vwall[i + 1, j] = False
        if di == -1: vwall[i, j] = False
        if dj == 1: hwall[i, j + 1] = False
        if dj == -1: hwall[i, j] = False
        seen[a, b] = True; stack.append((a, b))
    for _ in range(7):                                                       # braid a few loops so it is not a pure tree
        i = rng.randint(1, n - 1); j = rng.randint(1, n - 1)
        if rng.rand() < 0.5: vwall[i, j] = False
        else: hwall[i, j] = False
    vwall[n, n // 2] = False                                                 # entrance on the east side (towards the house)
    return vwall, hwall

def build_manor(rng):
    hx, hy = HOUSE; zf = ground(hx, hy); FL = zf + 0.7; WH = 8.5
    TXT = "house_stone_128.png"
    # --- house shell (brushes collide; roof/ivy are cosmetic meshes) ---------------------------------
    bbox(hx, hy, zf + 0.15, 14.8, 10.8, 1.1, TXT)                               # plinth, top = FL
    WT = WH - 0.5                                                               # wall height; the ceiling slab caps them (no coplanar tops)
    bbox(hx, hy + 4.6, FL + WT / 2, 14.0, 0.8, WT, TXT)                         # north (full width)
    bbox(hx - 6.6, hy, FL + WT / 2, 0.8, 8.4, WT, TXT)                          # west  (between the north and south walls)
    bbox(hx + 6.6, hy, FL + WT / 2, 0.8, 8.4, WT, TXT)                          # east
    bbox(hx - 4.25, hy - 4.6, FL + WT / 2, 5.5, 0.8, WT, TXT)                   # south, left of the door
    bbox(hx + 4.25, hy - 4.6, FL + WT / 2, 5.5, 0.8, WT, TXT)                   # south, right of the door
    bbox(hx, hy - 4.6, FL + 5.5 + (WT - 5.5) / 2, 3.0, 0.8, WT - 5.5, TXT)      # lintel: opening is 3 wide x 5.5 tall
    bbox(hx, hy, FL + WT + 0.25, 14.0, 10.0, 0.5, TXT)                          # ceiling slab on top of the walls
    bbox(hx, hy - 6.2, zf + 0.2, 4.0, 2.4, 0.9, TXT)                            # door step
    for sx_ in (-1.9, 1.9):                                                     # door posts (wood)
        bbox(hx + sx_, hy - 5.1, FL + 2.75, 0.3, 0.3, 5.5, "wood_weathered.png", tile=2.0)
    # lit windows on the front (glowing quads) with shutters
    for wx, wy, face in ((hx - 4.25, hy - 5.05, "s"), (hx + 4.25, hy - 5.05, "s"), (hx + 7.05, hy, "e")):
        sxw, syw = (2.2, 0.12) if face == "s" else (0.12, 2.2)
        bbox(wx, wy, FL + 4.2, sxw, syw, 2.6, "window_lit_32.png", flags=2048, tile=2.6)
        for k in (-1, 1):
            if face == "s": bbox(wx + k * 1.55, wy - 0.12, FL + 4.2, 0.9, 0.14, 2.6, "wood_weathered.png", tile=2.0)
            else: bbox(wx + 0.12, wy + k * 1.55, FL + 4.2, 0.14, 0.9, 2.6, "wood_weathered.png", tile=2.0)
    place("house_roof", hx, hy, yaw=0.0, z=FL + WH - 0.44)
    for sx_ in (-1, 1):                                                          # south face: corner strips only (door, windows and shutters stay clear)
        place("ivy_patch", hx + sx_ * 6.42, hy - 5.03, yaw=0.0, z=FL + 0.05, scale=0.33)
    place("ivy_patch", hx + 7.03, hy + 3.9, yaw=-90.0, z=FL + 0.05, scale=0.55)    # east face, beside the window
    place("ivy_patch", hx - 7.03, hy - 1.5, yaw=90.0, z=FL + 0.05)                 # west face (no window)
    place("ivy_patch", hx - 2.2, hy + 5.03, yaw=180.0, z=FL + 0.05)                # north face
    place("ivy_patch", hx + 2.4, hy + 5.03, yaw=180.0, z=FL + 0.05, scale=0.8)
    L = WORLD_LINES["env"]
    L.append("light point %.1f %.1f %.2f 255 200 120 0.85 16 effect=2" % (hx, hy, FL + 4.0))
    L.append("light point %.1f %.1f %.2f 255 205 130 0.6 12 effect=4" % (hx - 4.25, hy - 8.0, FL + 4.0))
    # --- ornate fence: front line with a gate gap at the path, plus returns ---------------------------------------
    for k in range(-5, 6):
        cx = hx + k * 4.0
        if abs(cx - hx) < 2.5: continue
        place("iron_scroll_fence_4m", cx, hy - 11.0, yaw=0.0, dz=-0.2)
    for sgn in (-1, 1):
        place("iron_scroll_post", hx + sgn * 2.2, hy - 11.0, dz=-0.2)
        for k in range(1, 4): place("iron_scroll_fence_4m", hx + sgn * 22.0, hy - 11.0 + k * 4.0, yaw=-90.0, dz=-0.2)
    # --- hedge labyrinth ------------------------------------------------------------------------------------------
    n = 9; c = 4.5; t = 1.4; H = 4.4; mx, my = MAZE; x0 = mx - n * c / 2; y0 = my - n * c / 2
    vwall, hwall = make_maze(n, 7)
    zg = ground(mx, my) - 0.2
    count = 0
    for j in range(n + 1):                                                       # horizontal runs (along x)
        i = 0
        while i < n:
            if not hwall[i, j]: i += 1; continue
            e = i
            while e < n and hwall[e, j]: e += 1
            xa = x0 + i * c - t / 2; xb = x0 + e * c + t / 2
            bbox((xa + xb) / 2, y0 + j * c, zg + H / 2, xb - xa, t, H, "hedge_leaf_128.png"); count += 1; i = e
    for i in range(n + 1):                                                       # vertical runs (along y)
        j = 0
        while j < n:
            if not vwall[i, j]: j += 1; continue
            e = j
            while e < n and vwall[i, e]: e += 1
            ya = y0 + j * c - t / 2; yb = y0 + e * c + t / 2
            bbox(x0 + i * c, (ya + yb) / 2, zg + (H - 0.06) / 2, t, yb - ya, H - 0.06, "hedge_leaf_128.png"); count += 1; j = e
    print("maze hedge brushes:", count)
    bbox(mx, my, zg + 0.5, 2.6, 2.6, 1.0, "house_stone_128.png")                  # goal plinth at the centre
    L.append("light point %.1f %.1f %.2f 150 200 255 0.55 14 effect=4" % (mx, my, zg + 5.0))
    for sgn in (-1, 1): place("iron_scroll_post", x0 + n * c + 0.5, my + sgn * 3.0, dz=-0.2)     # gate posts at the entrance
    for (dx_, dy_) in ((-27, 8), (-24, -12), (25, -14)):
        place("dead_tree_big", hx + dx_ if dx_ > 0 else mx + dx_ + 4, hy + dy_ - 6, yaw=rng.uniform(0, 360), scale=rng.uniform(0.8, 1.05), dz=-0.2)
    for k in range(3): place("dead_tree_big", hx + 9 + k * 5.5, hy - 14 - k, yaw=rng.uniform(0, 360), scale=0.9, dz=-0.2)

def assemble_world():
    rng = np.random.RandomState(2026); np.random.seed(2026)
    hx, hy = HC
    zhc = ground(hx, hy)
    A0d = math.degrees(A0)
    nlat = (-U0[1], U0[0])
    foot = (hx + U0[0] * 50.0, hy + U0[1] * 50.0)
    # --- sky / moon -----------------------------------------------------------
    moon_flags = 2048 | 1024 | 256 | (1 << 26) | (1 << 28)         # UNLIT|TWO_SIDED|ALPHABLEND|NO_FOG|NO_BSP_CUTS
    for (px, size, tex) in ((236, 80, "moon_glow.png"), (234, 42, "moon_disc.png")):
        WORLD_LINES["brush"].append(
            "add box %d -41 47 0.02 %d %d 0 texPath=%s/oztex/%s texScaleU=0.0625 texScaleV=0.0625 flags=%d" %
            (px, size, size, WREL, tex, moon_flags))
    WORLD_LINES["brush"].append("add box %.1f %.1f %.2f 3.2 0.9 3.2 0 texSlot=2 uvScaleU=0.3 uvScaleV=0.3" % (hx, hy, zhc + 0.1))
    WORLD_LINES["brush"].append("add box %.1f %.1f %.2f 1.6 0.5 1.6 0 texSlot=3 uvScaleU=0.2 uvScaleV=0.2" % (hx, hy, zhc + 0.8))
    WORLD_LINES["brush"].append("heightmap oztex/heightmaps/hill_hm.png oztex/tileset/01_grass_night_64.png 0 0 0 1 %d %d %d" % (SIZE, SIZEY, SIZE))

    # --- path network: smoothed polylines draped on the terrain ----------------------------
    PATHDEF = [
        ("path_main",  [START, (6, 24), (20, 28), (foot[0], foot[1])]),
        ("path_west",  [START, (-28, 8), (-44, -2), (-54, -6), (HILL_B[0] + 3, HILL_B[1])]),
        ("path_grove", [(-28, 8), (-26, -14), (-30, -32), (-31, -46), GROVE]),
        ("path_loop",  [GROVE, (-8, -48), (8, -30), (4, -8), (-6, 10), START]),
        ("path_east",  [(foot[0], foot[1]), (48, 42), (60, 52), (HILL_C[0] - 2, HILL_C[1] - 1)]),
        ("path_grave", [(48, 42), (52, 55), (50, 68), (45, 77), (40.0, 79.0)]),
        ("path_manor", [(20, 28), (23, 41), (20, 51), (HOUSE[0], HOUSE[1] - 7.0)]),
        ("path_garden", [(HOUSE[0], HOUSE[1] - 7.0), (12, 58), (5, 62), (MAZE[0] + 21.5, MAZE[1])]),
    ] + list(EXT.PATHS)
    paths = {}
    for k, (nm, pts) in enumerate(PATHDEF):
        mbp, sp = build_path_strip(nm, pts, 1.6, seed=40 + k)
        reg(nm, mbp); paths[nm] = sp; SPLINES.append(sp)
        WORLD_LINES["mesh"].append("Mesh.Static %s 0 0 0 0 scale=1" % mpath(nm)); INST.append((nm, 0, 0, 0, 0, 1.0))
    WORLD_LINES["mesh"].append("Mesh.Static %s 0 0 0 0 scale=1" % mpath("hill_path_ramp")); INST.append(("hill_path_ramp", 0, 0, 0, 0, 1.0))
    ramp = np.array([(hx + U0[0] * s_, hy + U0[1] * s_) for s_ in np.arange(14, 58, 1.5)]); SPLINES.append(ramp)
    central_pads = ((20.0, 0.0, 60), (6.0, 64.0, 270), (33.0, 62.0, 260), (40.0, 77.0, 180))
    CLEAR.extend(EXT.CLEAR)
    CLEAR.extend([(GY[0], GY[1], 20.0), (MAZE[0], MAZE[1], 29.0), (HOUSE[0], HOUSE[1] - 4, 19.0), (START[0], START[1], 7.0), (GROVE[0], GROVE[1], 12.0), (HILL_B[0], HILL_B[1], 10.0), (HILL_C[0], HILL_C[1], 11.0)])
    CLEAR.extend([(px, py, 5.0) for (px, py, _yw) in central_pads])

    # --- retaining wall ring around the main hill -----------------------------------------------
    for i in range(60):
        phi = 3.0 + 6.0 * i
        if angdiff(phi, A0d) <= 10.0: continue
        place("stone_wall_arc_6deg", hx, hy, yaw=-phi, z=0.0)

    # --- main hill plateau: scarecrow near the rim so it silhouettes against the moon -----------
    sa = math.radians(165.0)
    sc_x, sc_y = hx + 8.5 * math.cos(sa), hy + 8.5 * math.sin(sa)
    place("scarecrow", sc_x, sc_y, yaw=30.0, dz=-0.1)
    place("dead_tree_big", hx + 3.5, hy + 5.0, yaw=35.0, dz=-0.2, scale=1.15)
    place("terrain_rock_outcrop_a", hx + 9.5, hy + 6.0, yaw=20.0, dz=-0.3, scale=0.9)
    for k in range(16):
        a = rng.uniform(0, 2 * math.pi); r = rng.uniform(3.0, 13.5)
        place("grass_tuft", hx + math.cos(a) * r, hy + math.sin(a) * r, yaw=rng.uniform(0, 180), scale=rng.uniform(0.9, 1.5), wind=True, dz=-0.05)

    # --- Hill B: standing-stone circle ----------------------------------------------------------
    bx, by = HILL_B
    for k in range(7):
        a = math.radians(k * 360 / 7 + 10)
        place("standing_stone", bx + math.cos(a) * 6.5, by + math.sin(a) * 6.5, yaw=rng.uniform(0, 360), scale=rng.uniform(0.9, 1.25), dz=-0.15)
    place("terrain_rock_outcrop_b", bx, by, yaw=40, scale=0.55, dz=-0.2)
    for k in range(10):
        a = rng.uniform(0, 2 * math.pi); r = rng.uniform(8, 15)
        place("grass_tuft", bx + math.cos(a) * r, by + math.sin(a) * r, yaw=rng.uniform(0, 180), scale=rng.uniform(0.9, 1.5), wind=True, dz=-0.05)
    # --- Hill C: windmill on the summit, ruined wall at its foot ----------------------------------
    cx_, cy_ = HILL_C
    place("windmill_far", cx_, cy_, yaw=200.0, dz=-0.4, scale=1.3)
    place("stone_wall_corner", cx_ - 17, cy_ - 15, yaw=-35, dz=-0.2)
    place("stone_wall_straight_4m", cx_ - 22, cy_ - 10, yaw=-115, dz=-0.2)
    place("stone_wall_straight_4m", cx_ - 11, cy_ - 20, yaw=-35 + 90, dz=-0.2)
    place("terrain_cliff_face_8m", cx_ + 16, cy_ + 12, yaw=-45, dz=-1.2, scale=1.3)
    build_manor(rng)
    EXT.build(_ME, rng, paths)                                  # temple areas (flattened sites, structures, statues, beams, lights)

    # --- grove clearing: dead tree, logs, rocks -----------------------------------------------------
    gx, gy = GROVE
    place("dead_tree_big", gx + 2.5, gy + 1.5, yaw=80, dz=-0.2, scale=0.95)
    place("fallen_log", gx - 4.5, gy + 3.0, yaw=25, dz=-0.1)
    place("fallen_log", gx + 4.0, gy - 4.5, yaw=-70, dz=-0.1, scale=0.9)
    place("terrain_rock_outcrop_b", gx - 5.5, gy - 3.0, yaw=130, scale=0.7, dz=-0.3)
    for k in range(10):
        a = rng.uniform(0, 2 * math.pi); r = rng.uniform(3, 10)
        place("grass_tuft", gx + math.cos(a) * r, gy + math.sin(a) * r, yaw=rng.uniform(0, 180), scale=rng.uniform(0.9, 1.5), wind=True, dz=-0.05)

    # --- fences: iron run down the spawn view's left, low wood by the ramp ----------------------------
    yaw_sp0 = math.atan2(HC[0] - START[0], -(HC[1] - START[1]))
    fwd = (math.sin(yaw_sp0), -math.cos(yaw_sp0)); lcam = (-math.cos(yaw_sp0), -math.sin(yaw_sp0))
    fyaw = -math.degrees(math.atan2(fwd[1], fwd[0]))
    for k in range(6):
        t = 8.0 + 4.0 * k
        place("iron_fence_4m", START[0] + fwd[0] * t + lcam[0] * 5.5, START[1] + fwd[1] * t + lcam[1] * 5.5, yaw=fyaw, dz=-0.25)
    for t in (6.0, 30.0):
        place("iron_fence_post", START[0] + fwd[0] * t + lcam[0] * 5.5, START[1] + fwd[1] * t + lcam[1] * 5.5, yaw=fyaw, dz=-0.1)
    for k in range(5):
        s_ = 44.0 - 4.0 * k
        place("wood_fence_4m", hx + U0[0] * s_ - nlat[0] * 8.5, hy + U0[1] * s_ - nlat[1] * 8.5, yaw=-A0d + rng.uniform(-6, 6))

    # --- lanterns along the paths (a light each: keep the count low) ---------------------------------------
    L = WORLD_LINES["env"]
    for (nm, frac) in (("path_main", 0.3), ("path_main", 0.75), ("path_grove", 0.7), ("path_west", 0.55)):
        sp = paths[nm]; i = int(len(sp) * frac); a = sp[min(i + 1, len(sp) - 1)] - sp[i]; a = a / np.linalg.norm(a)
        px, py = sp[i][0] - a[1] * 2.7, sp[i][1] + a[0] * 2.7
        place("lantern_post", px, py, yaw=rng.uniform(0, 360), dz=0.0)
        L.append("light point %.1f %.1f %.2f 255 190 110 0.7 13 effect=2" % (px, py, ground(px, py) + 4.2))

    # --- tree constellations -------------------------------------------------------------------------------
    # 1) sentinels either side of every path junction / ramp foot
    for (x, y) in ((-28, 8), (foot[0], foot[1]), (-31, -46), (START[0] + 14, START[1] + 8)):
        for sgn in (-1, 1):
            put_tree("fir_tall", x + sgn * 5.0 + 0.5, y + sgn * 1.5, sc=1.25, gap=2.0)
    # 2) avenue of alternating firs down the main path
    sp = paths["path_main"]
    for i in range(6, len(sp) - 4, 6):
        a = sp[i + 1] - sp[i - 1]; a = a / np.linalg.norm(a)
        for sgn in (-1, 1):
            put_tree("fir_tall" if (i // 6) % 2 else "fir_mid", sp[i][0] - a[1] * 6.3 * sgn, sp[i][1] + a[0] * 6.3 * sgn, gap=2.5)
    # 3) dense ring grove around the clearing (entrances open where the paths pass)
    tries = 0; n = 0
    while n < 70 and tries < 4000:
        tries += 1
        a = rng.uniform(0, 2 * math.pi); r = rng.uniform(12.5, 24)
        x, y = gx + math.cos(a) * r, gy + math.sin(a) * r
        if near_path(x, y, 4.0): continue
        if put_tree(rng.choice(["fir_tall", "fir_mid", "fir_small"], p=[0.45, 0.4, 0.15]), x, y, gap=2.6): n += 1
    # 4) crescent of tall firs on the far side of hill C, windbreak line south of the main hill
    for k in range(16):
        a = math.radians(-70 + k * 11); r = 26 + 3 * math.sin(k)
        x, y = cx_ + math.cos(a) * r, cy_ + math.sin(a) * r
        if not near_path(x, y, 4.0): put_tree("fir_tall", x, y, gap=2.5)
    for k in range(10):
        x, y = 12 + k * 5.4, -47 + 2.0 * math.sin(k * 0.9)
        if not near_path(x, y, 4.0): put_tree("fir_mid", x, y, gap=2.5)
    # 5) small copses on the meadow
    for (ccx, ccy, cn) in ((10, -4, 7), (-46, 30, 9), (88, 4, 9), (24, 60, 8), (-70, -40, 10), (60, -64, 9)):
        t_ = 0
        for _ in range(cn * 6):
            x = ccx + rng.randn() * 6.0; y = ccy + rng.randn() * 6.0
            if near_path(x, y, 4.0) or in_clear(x, y) or math.hypot(x - hx, y - hy) < 27: continue
            if put_tree(rng.choice(["fir_tall", "fir_mid", "fir_small"]), x, y, gap=2.6): t_ += 1
            if t_ >= cn: break
    # 6) the wide forest: dense on the south ridge and west, sparse elsewhere
    count = 0; tries = 0
    while count < 560 and tries < 90000:
        tries += 1
        x = rng.uniform(-185, 185); y = rng.uniform(-185, 185)
        if math.hypot(x - hx, y - hy) < 27: continue
        if near_path(x, y, 5.0) or in_clear(x, y, 2.0): continue
        if math.hypot(x - START[0], y - START[1]) < 14: continue
        dens = 0.08 + 0.85 * float(smoothstep(24, 62, -y)) + 0.55 * float(smoothstep(-30, -85, x)) + 0.25 * float(smoothstep(80, 105, abs(y))) + 0.2 * float(smoothstep(60, 100, x)) + 0.35 * float(smoothstep(100, 170, max(abs(x), abs(y))))
        if rng.rand() > min(dens, 1.0): continue
        if put_tree(rng.choice(["fir_tall", "fir_mid", "fir_small"], p=[0.38, 0.42, 0.20]), x, y, gap=3.0): count += 1

    # --- meadow dressing --------------------------------------------------------------------------------------
    for k in range(900):
        x = rng.uniform(-170, 170); y = rng.uniform(-170, 170)
        if EXT.in_site(x, y, 2.0): continue
        d = math.hypot(x - hx, y - hy)
        if d < 16.5 or 17.5 < d < 21 or near_path(x, y, 2.0): continue
        r_ = rng.rand()
        place("fern" if r_ < 0.14 else ("grass_clump" if r_ < 0.45 else "grass_tuft"), x, y, yaw=rng.uniform(0, 360), scale=rng.uniform(0.8, 1.4), wind=True, dz=-0.05)
        for _ in range(rng.randint(1, 3)):                                    # satellite tufts -> thick patches
            a_ = rng.uniform(0, 6.283); d_ = rng.uniform(0.6, 2.2)
            place("grass_tuft", x + math.cos(a_) * d_, y + math.sin(a_) * d_, yaw=rng.uniform(0, 360), scale=rng.uniform(0.7, 1.3), wind=True, dz=-0.05)
    for nm_, sp in paths.items():                                              # verges: fern + grass fringe along every path
        for i in range(4, len(sp) - 4, 3):
            a = sp[i + 1] - sp[i - 1]; a = a / np.linalg.norm(a); sg = 1 if rng.rand() < 0.5 else -1; off = rng.uniform(2.1, 3.6)
            x, y = sp[i][0] - a[1] * off * sg, sp[i][1] + a[0] * off * sg
            if in_clear(x, y, 0.0): continue
            place("fern" if rng.rand() < 0.3 else "grass_clump", x, y, yaw=rng.uniform(0, 360), scale=rng.uniform(0.8, 1.3), wind=True, dz=-0.05)
    for k in range(160):                                                       # fern beds in the forest zones (south / west)
        x = rng.uniform(-170, 120); y = rng.uniform(-170, -10)
        if near_path(x, y, 2.0) or in_clear(x, y, 1.0): continue
        place("fern", x, y, yaw=rng.uniform(0, 360), scale=rng.uniform(0.8, 1.5), wind=True, dz=-0.05)
        place("grass_tuft", x + 1.1, y - 0.6, yaw=rng.uniform(0, 360), scale=rng.uniform(0.8, 1.3), wind=True, dz=-0.05)
    for k, (ang, dist, nm, sc) in enumerate(((-20, 31, "terrain_rock_outcrop_a", 1.0), (-95, 33, "terrain_rock_outcrop_b", 1.1),
                                             (-150, 29, "terrain_rock_outcrop_b", 0.9), (-265, 34, "terrain_rock_outcrop_a", 1.2),
                                             (-320, 30, "terrain_rock_outcrop_b", 1.0))):
        place(nm, hx + math.cos(math.radians(ang)) * dist, hy + math.sin(math.radians(ang)) * dist, yaw=ang * 3.1, scale=sc, dz=-0.35)
    for nm_, sp in paths.items():                                      # boulders hugging the paths
        for i in range(8, len(sp) - 8, 17):
            a = sp[i + 1] - sp[i - 1]; a = a / np.linalg.norm(a); sg = 1 if (i // 17) % 2 else -1
            place("terrain_rock_outcrop_a" if i % 2 else "terrain_rock_outcrop_b", sp[i][0] - a[1] * 4.6 * sg, sp[i][1] + a[0] * 4.6 * sg,
                  yaw=rng.uniform(0, 360), scale=rng.uniform(0.45, 0.8), dz=-0.3)
    for (x, y) in ((-30, -10), (20, 40), (-55, 35), (0, -75), (95, -20)):
        place("terrain_mound_6m", x, y, yaw=x * 7.0, scale=1.0, dz=-0.25)

    # --- entities --------------------------------------------------------------------------------------------------
    E = WORLD_LINES["entity"]
    yaw_sp = math.degrees(math.atan2(hx - START[0], -(hy - START[1])))
    sz = ground(*START)
    E.append("playerstart %.1f %.1f %.2f %.0f" % (START[0], START[1], sz + 0.6, yaw_sp))
    for (x, y, yw) in ((hx - 9, hy + 4, 300), (bx + 3.5, by + 2, 90), (gx - 6, gy + 5, 180), (cx_ - 6, cy_ - 4, 270), (hx + 28, hy + 30, 200)):
        E.append("playerstart %.1f %.1f %.2f %d" % (x, y, ground(x, y) + 0.6, yw))
    for nm_, x, y, dz_ in (("HealthVial", hx, hy, 0.5 + 0.9 + 0.8), ("ManaVial", sc_x + 2.0, sc_y - 2.5, 1.0), ("HealthVial", bx, by, 1.6),
                           ("Ammo", gx, gy, 1.0), ("Medkit", cx_ - 5, cy_ + 4, 1.0), ("ManaVial", gx - 5, gy + 6, 1.0),
                           ("Ammo", hx + 14, hy + 18, 1.0), ("Medkit", -20, 14, 1.0), ("Ammo", paths["path_loop"][len(paths["path_loop"]) // 2][0], paths["path_loop"][len(paths["path_loop"]) // 2][1], 1.0)):
        E.append("pickup %s %.1f %.1f %.2f 30" % (nm_, x, y, ground(x, y) + dz_))
    mxy = MAZE; hxy = HOUSE
    E.append("playerstart %.1f %.1f %.2f 180" % (hxy[0], hxy[1] - 14, ground(hxy[0], hxy[1] - 14) + 0.6))
    for (px, py, yw) in central_pads:                                  # DM rebalance: extra contested-space pads
        E.append("playerstart %.1f %.1f %.2f %d" % (px, py, ground(px, py) + 0.6, yw))
    E.append("pickup HealthVial %.1f %.1f %.2f 30" % (mxy[0], mxy[1], ground(*mxy) + 2.3))
    E.append("pickup Ammo %.1f %.1f %.2f 30" % (mxy[0] - 0.8, mxy[1], ground(*mxy) + 1.0))
    E.append("pickup Medkit %.1f %.1f %.2f 30" % (hxy[0] - 2.0, hxy[1] + 1.0, ground(*hxy) + 0.7 + 1.0))
    E.append("pickup ManaVial %.1f %.1f %.2f 30" % (hxy[0] + 3.0, hxy[1] + 2.0, ground(*hxy) + 0.7 + 1.0))
    L.append("light directional 150 -24 70 118 146 236 0.42")
    L.append("light directional -80 60 60 84 70 150 0.11")
    L.append("light point %.1f %.1f %.2f 150 160 255 0.45 22 effect=4" % (hx, hy, zhc + 6.0))
    L.append("light point %.1f %.1f %.2f 120 90 200 0.35 18 effect=4" % (hx + 3.5, hy + 5.0, zhc + 5.0))
    L.append("light point %.1f %.1f %.2f 130 150 255 0.4 18 effect=4" % (bx, by, ground(bx, by) + 5.0))
    L.append("WindZone -205 -205 -5 205 205 50 0.5 0.2 0 0.35 0.12")
    L.append("zone sky -210 -210 -10 210 210 90 1 name=moonlit_hill_sky gravity=18 jump=9 terminal=60 water_gravity=8 water_drag=0.95 swim_up=5 ladder_speed=6 fly_mult=1.5")
    L.extend(ambience_zone_lines())
    L.append("levelinfo 7 12 3 1 10 30 0 %s/oztex/sky_moonlit_clouds.png %s/oztex/sky_moonlit_clouds.png gametype=deathmatch" % (WREL, WREL))
    build_detail(rng, paths)
    cleanup_instances()

AMB = "GameData/Audio/Ambience/Music_Atmo_%d.wav"

def ambience_zone_lines():
    """Per-area ambience: `zone sound` volumes layered under the world track (Music/Main.mp3). The smallest sound zone
    the player stands in wins (SoundManager), so the map-wide outdoor bed is overridden inside the graveyard, the manor,
    the labyrinth and the five temples. The Atmo loops are quiet (~-38 dBFS), hence volume > 1."""
    out = []
    def z(name, x0, y0, z0, x1, y1, z1, n, vol):
        out.append("zone sound %.1f %.1f %.1f %.1f %.1f %.1f 1 name=%s ambience=%s volume=%.2f"
                   % (x0, y0, z0, x1, y1, z1, name, AMB % n, vol))
    z("moonlit_amb_outdoor", -205, -205, -10, 205, 205, 90, 1, 1.6)
    gx, gy = GY; z("moonlit_amb_graveyard", gx - 16, gy - 16, -10, gx + 16, gy + 16, 40, 2, 1.8)
    mx, my = MAZE; h = 9 * 4.5 / 2 + 1.0; z("moonlit_amb_labyrinth", mx - h, my - h, -10, mx + h, my + h, 30, 3, 1.4)
    ox, oy = HOUSE; z("moonlit_amb_manor", ox - 6.6, oy - 4.6, -2, ox + 6.6, oy + 4.6, 10.5, 3, 1.0)
    for site, n, vol in (("pool", 3, 1.5), ("dawn", 2, 1.7), ("obs", 3, 1.5), ("cloister", 2, 1.7), ("wings", 3, 1.5)):
        cx, cy, k, hx, ylo, yhi, blend = EXT.SITES[site]
        r = max(hx, -ylo, yhi) + 2.0      # rotation-safe square round the oriented site
        z("moonlit_amb_" + site, cx - r, cy - r, -10, cx + r, cy + r, 60, n, vol)
    return out

def build_detail(rng, paths):
    """Graveyard + crypt, well, benches, signposts, farm props, crows, bushes, flower beds, glow-mushrooms, leaf litter,
    ambience (fireflies, ground mist, chimney smoke, flickering lamps)."""
    E = WORLD_LINES["env"]; hx, hy = HC; gx0, gy0 = GY; ox, oy = HOUSE
    # --- graveyard: iron-fenced plot with a crypt, reached by path_grave ---------------------------------------------
    for k in range(7):
        cx = 28.0 + 4 * k
        if k != 3: place("iron_fence_4m", cx, 80.0, yaw=0.0, dz=-0.1)
        place("iron_fence_4m", cx, 104.0, yaw=0.0, dz=-0.1)
    for k in range(5):
        cy = 84.0 + 4 * k
        place("iron_fence_4m", 26.0, cy, yaw=90.0, dz=-0.1); place("iron_fence_4m", 54.0, cy, yaw=90.0, dz=-0.1)
    for (px, py) in ((26, 80), (54, 80), (26, 104), (54, 104), (38, 80), (42, 80)): place("iron_fence_post", px, py, dz=-0.1)
    place("mausoleum", gx0, 100.6, yaw=0.0, dz=-0.2)
    gstones = []
    for row, yy in enumerate((84.5, 88.5, 92.5, 96.5)):
        for xx in (29.5, 33.5, 46.5, 50.5, 36.0, 44.0):
            if abs(xx - 40) < 2.2 or (row < 1 and abs(xx - 40) < 6): continue
            x = xx + rng.uniform(-0.7, 0.7); y = yy + rng.uniform(-0.6, 0.6)
            if min([math.hypot(x - a, y - b) for a, b in gstones] + [9]) < 2.4: continue
            gstones.append((x, y)); place("gravestone_" + "abc"[rng.randint(3)], x, y, yaw=rng.uniform(-14, 14) + 180, dz=-0.1, scale=rng.uniform(0.9, 1.15))
    for (x, y) in ((30.0, 101.0), (51.0, 90.5), (29.5, 91.0)): place("dead_tree_big", x, y, yaw=rng.uniform(0, 360), scale=0.8, dz=-0.2)
    for (a, b) in gstones[1:9:3]:
        place("crow", a, b, yaw=rng.uniform(0, 360), z=ground(a, b) + 1.95, scale=1.2)
    for (a, b) in ((gx0 - 2.0, 80.0), (gx0 + 2.0, 80.0)): place("crow", a, b, yaw=rng.uniform(0, 360), z=ground(a, b) + 3.6)
    place("crow", gx0, 100.6, yaw=90.0, z=ground(gx0, 100.6) + 6.2, scale=1.4)
    # --- well, benches, signposts along the paths -------------------------------------------------------------------
    place("well", 29.0, 46.0, yaw=30.0, dz=-0.15)
    def beside(nm, frac, off, yaw_extra=0.0):
        sp = paths[nm]; i = int(len(sp) * frac); a = sp[min(i + 1, len(sp) - 1)] - sp[i]; a = a / np.linalg.norm(a)
        return sp[i][0] - a[1] * off, sp[i][1] + a[0] * off, math.degrees(math.atan2(a[1], a[0])) + yaw_extra
    for (nm, fr, off) in (("path_manor", 0.35, 2.6), ("path_garden", 0.6, -2.6), ("path_loop", 0.5, 2.6), ("path_west", 0.8, -2.5)):
        x, y, yw = beside(nm, fr, off); place("bench", x, y, yaw=-yw + 180.0 * (1 if off > 0 else 0), dz=-0.05)
    for (nm, fr, off) in (("path_main", 0.78, 2.6), ("path_east", 0.12, -2.6), ("path_grave", 0.05, 2.4), ("path_main", 0.15, -2.4), ("path_garden", 0.05, 2.4)):
        x, y, yw = beside(nm, fr, off); place("signpost", x, y, yaw=rng.uniform(0, 360), dz=-0.1)
    # --- farm props: windmill + manor yard, scarecrow field ---------------------------------------------------------
    cx_, cy_ = HILL_C; wa = math.radians(90 - 200)
    for k, (da, dd) in enumerate(((-18, 5.6), (14, 5.8), (-2, 7.0))):
        a = wa + math.radians(da); place(["barrel", "crate", "barrel"][k], cx_ + math.cos(a) * dd, cy_ + math.sin(a) * dd, yaw=rng.uniform(0, 360), dz=-0.1)
    for (dx, dy, yw) in ((9, -6, 20), (11.5, -4.3, 75), (10.2, -7.8, 300)): place("hay_bale", cx_ + dx, cy_ + dy, yaw=yw, dz=-0.05)
    for (dx, dy) in ((8.5, -3.0), (9.5, -4.6)): place("barrel", ox + dx, oy + dy - 0.4, yaw=rng.uniform(0, 360), dz=-0.1)
    place("crate", ox + 7.6, oy - 6.4, yaw=12, dz=-0.1)
    place("hay_bale", START[0] + 6.5, START[1] + 3.5, yaw=40, dz=-0.05)
    place("door_lantern", ox + 2.15, oy - 5.15, yaw=0.0, z=ground(ox, oy) + 0.7 + 5.3)
    for sg in (-1, 1): place("crow", ox + sg * 2.2, oy - 11.0, yaw=rng.uniform(0, 360), z=ground(ox, oy) - 0.2 + 4.45)
    # --- soft undergrowth: bushes, flower beds, glow-mushrooms, leaf litter ---------------------------------------------
    for k in range(44):
        cand_ = [k_ for k_ in paths if len(paths[k_]) > 14]; nm = cand_[rng.randint(len(cand_))]; sp = paths[nm]; i = rng.randint(6, len(sp) - 6)
        a = sp[i + 1] - sp[i - 1]; a = a / np.linalg.norm(a); off = rng.choice([-1, 1]) * rng.uniform(3.6, 6.5)
        x, y = sp[i][0] - a[1] * off, sp[i][1] + a[0] * off
        if not in_clear(x, y, 0.0) and tree_ok(x, y, 1.6): place("bush", x, y, yaw=rng.uniform(0, 360), scale=rng.uniform(0.8, 1.4), dz=-0.15)
    for (bx_, by_, n_) in ((GROVE[0], GROVE[1], 10), (ox - 9, oy - 14, 6), (ox + 12, oy - 14, 5), (START[0] - 6, START[1] + 6, 4), (gx0 - 14, gy0 - 6, 4)):
        for k in range(n_):
            a = rng.uniform(0, 6.283); d = rng.uniform(3.0, 9.0); place("flowers", bx_ + math.cos(a) * d, by_ + math.sin(a) * d, yaw=rng.uniform(0, 360), scale=rng.uniform(0.9, 1.4), wind=True, dz=-0.05)
    T = np.array(TREES) if TREES else np.zeros((0, 2))
    for k in range(70):
        if not len(T): break
        t = T[rng.randint(len(T))]; a = rng.uniform(0, 6.283); d = rng.uniform(1.7, 3.6); x, y = t[0] + math.cos(a) * d, t[1] + math.sin(a) * d
        if abs(x) > 112 or abs(y) > 112: continue
        place("leaf_litter", x, y, yaw=rng.uniform(0, 360), dz=0.0)
        if k % 3 == 0: place("mushrooms", x + 0.9, y - 0.5, yaw=rng.uniform(0, 360), dz=-0.04)
    for k in range(30):
        x = rng.uniform(-100, 100); y = rng.uniform(-100, 100)
        if not near_path(x, y, 2.5): place("leaf_litter", x, y, yaw=rng.uniform(0, 360), dz=0.0)
    # --- ambience: fireflies, ground mist, smoke, flickering lamps -------------------------------------------------------
    def fly(x, y, z, r_=7, cols=(220, 255, 110, 130, 210, 60), rate=5):
        E.append("ParticleEmitter fly %.1f %.1f %.2f %d 6 0.35 60 0.13 0.05 %d %d %d %d %d %d 0.0 %d 0 0 1 0" % ((x, y, z, rate) + cols + (r_,)))
    def mist(x, y, z, r_=9, rate=9, cols=(110, 112, 170, 80, 84, 140)):
        E.append("ParticleEmitter mist %.1f %.1f %.2f %d 6 0.35 90 0.8 3.4 %d %d %d %d %d %d -0.02 %d 0 0 1 0" % ((x, y, z, rate) + cols + (r_,)))
    for (x, y) in ((GROVE[0], GROVE[1]), (MAZE[0], MAZE[1]), (ox - 4, oy - 13), (hx - 10, hy + 22), (HILL_B[0] + 4, HILL_B[1] + 2), (hx + 20, hy + 40), (START[0] + 12, START[1] + 18)):
        fly(x, y, ground(x, y) + 2.2, 8)
    for (x, y) in ((gx0, gy0 - 2), (gx0 - 6, gy0 + 4), (gx0 + 6, gy0 + 3)): fly(x, y, ground(x, y) + 1.6, 6, (170, 225, 255, 110, 160, 230), 4)
    for (x, y, r_) in ((gx0, gy0, 12), (gx0 + 3, gy0 - 5, 9), (GROVE[0], GROVE[1], 10), (MAZE[0] + 4, MAZE[1] - 8, 10), (HILL_B[0] - 12, HILL_B[1] + 10, 10),
                       (hx + 24, hy - 12, 10), (START[0] - 16, START[1] - 14, 11), (cx_ - 14, cy_ - 12, 9), (hx - 30, hy + 44, 11), (ox - 2, oy - 18, 10)):
        mist(x, y, ground(x, y) + 0.4, r_)
    zc = ground(ox, oy) + 0.7 + 8.06 + 7.4
    E.append("ParticleEmitter smoke %.1f %.1f %.2f 9 4 0.9 14 0.25 1.4 150 150 175 90 90 120 -0.3 0.4 0 0 1 0" % (ox + 3.4, oy + 1.9, zc))
    E.append("light point %.1f %.1f %.2f 255 190 110 0.6 11 effect=2" % (ox + 2.15, oy - 5.85, ground(ox, oy) + 0.7 + 5.0))
    E.append("light point %.1f %.1f %.2f 150 255 160 0.35 9 effect=4" % (GROVE[0], GROVE[1], ground(*GROVE) + 1.2))
    E.append("light point %.1f %.1f %.2f 150 190 255 0.4 12 effect=4" % (gx0, gy0, ground(gx0, gy0) + 3.0))
    E.append("light point %.1f %.1f %.2f 255 190 110 0.55 12 effect=2" % (cx_ - 1.5, cy_ + 5.8, ground(cx_, cy_) + 1.6))
    E.append("light point %.1f %.1f %.2f 120 255 200 0.3 7 effect=4" % (HILL_B[0], HILL_B[1] + 7.0, ground(*HILL_B) + 1.4))

HARD_R = {"bush": 0.9, "fir_tall": 1.3, "fir_mid": 1.1, "fir_small": 0.8, "dead_tree_big": 0.8, "terrain_rock_outcrop_a": 2.0, "terrain_rock_outcrop_b": 2.0,
          "terrain_mound_6m": 3.0, "standing_stone": 0.9, "fallen_log": 1.6}
DECOR_R = {"flowers": 0.8, "mushrooms": 0.6, "leaf_litter": 0.9, "grass_tuft": 0.35, "grass_clump": 0.8, "fern": 0.9}
STRUCT_R = {"well": 1.3, "bench": 1.0, "signpost": 0.6, "barrel": 0.55, "crate": 0.8, "hay_bale": 1.0, "gravestone_a": 0.8, "gravestone_b": 0.8, "gravestone_c": 0.8, "mausoleum": 3.6, "iron_fence_4m": 2.1, "iron_scroll_fence_4m": 2.1, "wood_fence_4m": 2.1, "iron_scroll_post": 0.5, "iron_fence_post": 0.5,
            "stone_wall_straight_4m": 2.3, "stone_wall_corner": 2.3, "windmill_far": 5.0, "scarecrow": 0.8, "lantern_post": 0.5}

def cleanup_instances():
    """Remove props that overlap other props, structures, the manor footprint, the labyrinth or the paths."""
    sp = np.concatenate(SPLINES) if SPLINES else np.zeros((0, 2))
    hx_, hy_ = HC; mx, my = MAZE; ox, oy = HOUSE
    n = len(INST); keep = [True] * n
    def near_p(x, y, m): return len(sp) and float(np.min(np.hypot(sp[:, 0] - x, sp[:, 1] - y))) < m
    structs = [(i[1], i[2], STRUCT_R[i[0]] * i[5]) for i in INST if i[0] in STRUCT_R]
    S = np.array(structs) if structs else np.zeros((0, 3))
    stats_ = {"footprint": 0, "path": 0, "struct": 0, "ring": 0, "overlap": 0}
    hard = []
    for k, (nm, x, y, z, yaw, sc) in enumerate(INST):
        if nm in HARD_R: r = HARD_R[nm] * sc
        elif nm in DECOR_R: r = DECOR_R[nm] * sc
        else: continue
        why = None
        if abs(x - ox) < 8.8 and abs(y - oy) < 7.2: why = "footprint"
        elif abs(x - mx) < 21.6 and abs(y - my) < 21.6: why = "footprint"
        elif nm in DECOR_R and near_p(x, y, 1.35): why = "path"
        elif nm in HARD_R and nm != "fallen_log" and near_p(x, y, 1.0 + r * 0.5): why = "path"
        elif 15.6 < math.hypot(x - hx_, y - hy_) < 19.6 and not near_p(x, y, 0.1): why = "ring"
        elif len(S) and bool(np.any(np.hypot(S[:, 0] - x, S[:, 1] - y) < S[:, 2] * 0.8 + r)): why = "struct"
        if why: keep[k] = False; stats_[why] += 1; continue
        (hard if nm in HARD_R else []).append((k, x, y, r)) if nm in HARD_R else None
    H = np.array([(x, y, r) for (_, x, y, r) in hard]); ids = [k for (k, _, _, _) in hard]
    for a in range(len(ids)):                                              # prop vs prop: keep the earlier-placed one
        if not keep[ids[a]]: continue
        d = np.hypot(H[:a, 0] - H[a, 0], H[:a, 1] - H[a, 1]); lim = 0.85 * (H[:a, 2] + H[a, 2])
        ok = np.array([keep[ids[b]] for b in range(a)], bool) if a else np.zeros(0, bool)
        if a and bool(np.any((d < lim) & ok)): keep[ids[a]] = False; stats_["overlap"] += 1
    kept_h = np.array([(x, y, r) for (k, x, y, r) in hard if keep[k]])
    cells = {}                                                              # decor: vs props and vs other decor
    for k, (nm, x, y, z, yaw, sc) in enumerate(INST):
        if nm not in DECOR_R or not keep[k]: continue
        r = DECOR_R[nm] * sc
        if len(kept_h) and bool(np.any(np.hypot(kept_h[:, 0] - x, kept_h[:, 1] - y) < kept_h[:, 2] * 0.8 + r * 0.6)):
            keep[k] = False; stats_["overlap"] += 1; continue
        key = (int(x // 1.0), int(y // 1.0)); clash = False
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                for (qx, qy, qr) in cells.get((key[0] + dx, key[1] + dy), ()):
                    if math.hypot(qx - x, qy - y) < 0.5 * (qr + r): clash = True
        if clash: keep[k] = False; stats_["overlap"] += 1; continue
        cells.setdefault(key, []).append((x, y, r))
    new_i = [INST[k] for k in range(n) if keep[k]]; new_l = [WORLD_LINES["mesh"][k] for k in range(n) if keep[k]]
    INST[:] = new_i; WORLD_LINES["mesh"][:] = new_l
    print("cleanup: removed %d of %d instances %s" % (n - len(new_i), n, stats_))

def write_world():
    W = WORLD_LINES
    out = ["# OZONE world: Moonlit_Hill (showcase)",
           "# Format: ozone v1.0.  Generated by tools/gen_moonlit_hill.py - re-run it instead of hand editing.",
           "#",
           "# Rebuild of the night-time stone-ringed hill reference shot: a swirling violet cloud sky, a pale",
           "# full moon sitting behind a hill with a battered dry-stone retaining wall, a dead tree and a",
           "# scarecrow on the plateau, a pine ridge to the north, and a wrought-iron fence on the approach.",
           "#",
           "# Z-up.  Heightmap is 129x129 over 240x240 units, 24 units of relief, centred on the origin.",
           "# Plateau top is about z=13; the player start is on the meadow south-west of the hill and",
           "# looks at it with the moon behind it.  The sky zone, fog and ambient are mirrored in",
           "# skyzone_moonlit_hill.ozls - keep the two in step.",
           "#",
           "# Extension (tools/moonlit_extension.py): five ethereal temple areas joined by new paths - Moon Pool Shrine (NW),",
           "# Temple of Dawn (SW), Celestial Observatory (S), Weeping Cloister (SE), Sanctum of Wings (E) - with marble angel",
           "# statues, halo rings, light beams, floating crystals, mist and motes.",
           "",
           "# --- brushes: moon billboards, shrine plinth, terrain --------------------------------"] + W["brush"] + \
          ["", "# --- entities --------------------------------------------------------------------"] + W["entity"] + EXT.ENT + \
          ["", "# --- lights, wind, zone, level rules ----------------------------------------------"] + W["env"] + \
          ["", "# --- static meshes: wall ring, props, forest -------------------------------------"] + W["mesh"] + [""]
    with open(os.path.join(WDIR, "World.ozone"), "w", newline="\n") as f:
        f.write("\n".join(out))
    sky = WREL + "/oztex/sky_moonlit_clouds.png"
    ozls = '''// Moonlit_Hill - world sky zone (name=moonlit_hill_sky in World.ozone).
// The entity name must match the OZONE zone's name= exactly: the registry scopes world defs by
// name and zone.enter is dispatched on that key.
//
// NIGHT, violet. Mirrored in World.ozone: the moon directional (0.42, cool blue), the cold
// fill (0.11) and the sky texture in `levelinfo`. Fog is a deep indigo haze at 0.0038 (about 17%%
// at 50 units, 32%% at 100) so the pine ridge dissolves into the cloud bank; ambient is a dim
// blue-violet so the grass reads as moonlit rather than lit. Keep ambient below ~0.15: higher and the
// meadow washes out into a pale dusk.
entity "moonlit_hill_sky" : skyzone {
    fog_color = (0.055, 0.055, 0.15)
    fog_density = 0.0038
    ambient_light = (0.095, 0.105, 0.23)
    skybox = "%s"
    actions {
        on_enter {
            set_fog 0.055 0.055 0.15 0.0038
            set_ambient 0.095 0.105 0.23
            set_skybox "%s"
            say "Moonlit Hill - something stands watch on the summit"
        }
        on_exit {
            restore_fog
            restore_skybox
            say "You leave the hill behind"
        }
    }
}
''' % (sky, sky)
    with open(os.path.join(WDIR, "skyzone_moonlit_hill.ozls"), "w", newline="\n") as f:
        f.write(ozls.replace("%%", "%"))

def build_all_meshes():
    stats = {}
    stats["fir_small"] = reg("fir_small", build_fir("fir_small", 5.5, 2.0, 4, 1))
    stats["fir_mid"] = reg("fir_mid", build_fir("fir_mid", 9.0, 3.0, 5, 2))
    stats["fir_tall"] = reg("fir_tall", build_fir("fir_tall", 14.0, 4.2, 6, 3))
    stats["dead_tree_big"] = reg("dead_tree_big", build_dead_tree("dead_tree_big", 4))
    stats["scarecrow"] = reg("scarecrow", build_scarecrow("scarecrow"))
    stats["stone_wall_straight_4m"] = reg("stone_wall_straight_4m", build_stone_wall_straight("stone_wall_straight_4m"))
    stats["stone_wall_arc_6deg"] = reg("stone_wall_arc_6deg", build_stone_wall_arc("stone_wall_arc_6deg", span=6.0))
    stats["stone_wall_corner"] = reg("stone_wall_corner", build_stone_wall_corner("stone_wall_corner"))
    stats["iron_fence_4m"] = reg("iron_fence_4m", build_iron_fence("iron_fence_4m"))
    stats["iron_fence_post"] = reg("iron_fence_post", build_iron_post("iron_fence_post"))
    stats["wood_fence_4m"] = reg("wood_fence_4m", build_wood_fence("wood_fence_4m"))
    stats["grass_tuft"] = reg("grass_tuft", build_grass_tuft("grass_tuft", n=13))
    stats["grass_clump"] = reg("grass_clump", build_grass_tuft("grass_clump", n=25, seed=91, spread=1.05))
    stats["fern"] = reg("fern", build_fern("fern"))
    stats["windmill_far"] = reg("windmill_far", build_windmill("windmill_far"))
    stats["iron_scroll_fence_4m"] = reg("iron_scroll_fence_4m", build_scroll_fence("iron_scroll_fence_4m"))
    stats["iron_scroll_post"] = reg("iron_scroll_post", build_scroll_post("iron_scroll_post"))
    stats["house_roof"] = reg("house_roof", build_house_roof("house_roof"))
    stats["ivy_patch"] = reg("ivy_patch", build_ivy_patch("ivy_patch"))
    for k_ in range(3): stats["gravestone_%d" % "abc".index("abc"[k_])] = reg("gravestone_%s" % "abc"[k_], build_gravestone("gravestone_%s" % "abc"[k_], k_))
    stats["well"] = reg("well", build_well("well")); stats["hay_bale"] = reg("hay_bale", build_hay_bale("hay_bale"))
    stats["barrel"] = reg("barrel", build_barrel("barrel")); stats["crate"] = reg("crate", build_crate("crate"))
    stats["signpost"] = reg("signpost", build_signpost("signpost")); stats["bench"] = reg("bench", build_bench("bench"))
    stats["bush"] = reg("bush", build_bush("bush")); stats["mushrooms"] = reg("mushrooms", build_mushrooms("mushrooms"))
    stats["flowers"] = reg("flowers", build_flowers("flowers")); stats["crow"] = reg("crow", build_crow("crow"))
    stats["leaf_litter"] = reg("leaf_litter", build_leaf_litter("leaf_litter")); stats["mausoleum"] = reg("mausoleum", build_mausoleum("mausoleum"))
    stats["door_lantern"] = reg("door_lantern", build_door_lantern("door_lantern"))
    stats["standing_stone"] = reg("standing_stone", build_standing_stone("standing_stone"))
    stats["lantern_post"] = reg("lantern_post", build_lantern_post("lantern_post"))
    stats["fallen_log"] = reg("fallen_log", build_fallen_log("fallen_log"))
    stats["terrain_rock_outcrop_a"] = reg("terrain_rock_outcrop_a", build_rock_outcrop("terrain_rock_outcrop_a", 11))
    stats["terrain_rock_outcrop_b"] = reg("terrain_rock_outcrop_b", build_rock_outcrop("terrain_rock_outcrop_b", 23))
    stats["terrain_cliff_face_8m"] = reg("terrain_cliff_face_8m", build_cliff_face("terrain_cliff_face_8m"))
    stats["terrain_mound_6m"] = reg("terrain_mound_6m", build_mound("terrain_mound_6m"))
    stats["terrain_path_straight_4m"] = reg("terrain_path_straight_4m", build_path_straight("terrain_path_straight_4m"))
    stats["hill_path_ramp"] = reg("hill_path_ramp", build_hill_path_ramp("hill_path_ramp"))
    stats.update(EXT.register_meshes(_ME))
    return stats

# ----------------------------------------------------------------------------
# PERFORMANCE PASS - the engine draws every Mesh.Static on its own (one draw call per material, plus a wind upload),
# so thousands of small plants cost far more CPU than their triangles.  Neighbouring plants are merged into one GLB per
# grid cell.  Merged plants do not sway: the wind shader weighs height from the mesh bounds, which is wrong for a cell
# that spans a slope.  `maxdist=` (engine) stops drawing small-plant cells that are far away; older builds ignore it.
# ----------------------------------------------------------------------------
BATCH = (  # prefix, meshes merged, cell size, max draw distance (0 = no limit)
    ("batch_grass", ("grass_tuft", "grass_clump", "fern"), 96.0, 85.0),
    ("batch_fir", ("fir_small", "fir_mid", "fir_tall"), 160.0, 0.0),
    ("batch_stone", ("avenue_pillar", "stone_wall_arc_6deg", "stone_wall_straight_4m", "stone_wall_corner",
                     "column_broken", "column_fallen", "arch_ruin", "standing_stone",
                     "terrain_rock_outcrop_a", "terrain_rock_outcrop_b",
                     "angel_statue_seraph", "angel_statue_dissociate", "angel_statue_sentinel"), 256.0, 0.0),
    ("batch_clutter", ("iron_fence_4m", "iron_fence_post", "iron_scroll_fence_4m", "iron_scroll_post",
                       "wood_fence_4m", "leaf_litter", "bush", "flowers", "mushrooms",
                       "gravestone_a", "gravestone_b", "gravestone_c", "bench", "signpost",
                       "barrel", "crate", "hay_bale", "lantern_post", "door_lantern", "crow",
                       "ivy_patch", "fallen_log"), 144.0, 0.0),
    ("batch_decor", ("crystal_cluster", "crystal_float", "brazier_ethereal", "halo_ring_h",
                     "halo_ring_v", "armillary", "terrain_mound_6m"), 160.0, 0.0),
)
MAX_BATCH_VERTS = 60000          # raylib meshes index with 16 bits

# Distance LOD for merged cells (optional; empty = off, every other world is unchanged).
#   LOD_MESHES[name] = MB of the low-detail stand-in for prop `name`
#   LOD_DROP         = props simply left out of the LOD cell (small detail)
#   LOD_DIST[prefix] = switch distance from the cell's near edge (engine `loddist=`)
LOD_MESHES = {}
LOD_DROP = set()
LOD_DIST = {}

def batch_plants():
    import glob
    for old in glob.glob(os.path.join(MODELDIR, "batch_*.glb")): os.remove(old)
    lines = list(WORLD_LINES["mesh"]); keep = []; cells = {}
    for ln in lines:
        t = ln.split(); name = os.path.splitext(os.path.basename(t[1]))[0]
        rule = next((r for r in BATCH if name in r[1]), None)
        if rule is None: keep.append(ln); continue
        x, y, z, yaw = map(float, t[2:6]); scale = float(t[6].split("=")[1])
        cells.setdefault((rule, int(math.floor(x / rule[2])), int(math.floor(y / rule[2]))), []).append((name, x, y, z, yaw, scale))
    for (rule, i, j), items in sorted(cells.items()):
        prefix, _names, size, maxd = rule
        # Origin = mean of the cell's items, not the geometric cell centre:
        # larger cells centred on a multiple of the size can land outside the
        # sky-zone bounds and trip worldcheck's placement check even though the
        # props themselves are inside. The mean is guaranteed within the items.
        origin = np.array([float(np.mean([it[1] for it in items])),
                           float(np.mean([it[2] for it in items])),
                           float(np.mean([it[3] for it in items]))])
        lod_on = LOD_DIST.get(prefix, 0.0) > 0.0
        parts = []; lods = []; mb = MB(""); lb = MB(""); verts = 0
        for name, x, y, z, yaw, scale in items:
            src = MESHES[name]; n = sum(len(s[0]) for s in src.sub.values())
            if verts + n > MAX_BATCH_VERTS: parts.append(mb); lods.append(lb); mb = MB(""); lb = MB(""); verts = 0
            # the engine turns a prop about +Y after the Y/Z swap, which is a negative turn in authoring space
            mb.merge(src, offset=np.array([x, y, z]) - origin, yaw=-yaw, scale=scale); verts += n
            if lod_on and name not in LOD_DROP:
                lb.merge(LOD_MESHES.get(name, src), offset=np.array([x, y, z]) - origin, yaw=-yaw, scale=scale)
        parts.append(mb); lods.append(lb)
        for k, part in enumerate(parts):
            nm = "%s_%d_%d_%d" % (prefix, i, j, k)
            write_glb(nm, part, weld=True)
            lod = ""
            if lod_on and lods[k].sub:
                write_glb(nm + "_lod", lods[k], weld=True)
                lod = " lod=%s loddist=%d" % (mpath(nm + "_lod"), LOD_DIST[prefix])
            keep.append("Mesh.Static %s %.2f %.2f %.2f 0.0 scale=1.00%s%s" %
                        (mpath(nm), origin[0], origin[1], origin[2], " maxdist=%d" % maxd if maxd else "", lod))
    WORLD_LINES["mesh"][:] = keep
    env = WORLD_LINES["env"]                                  # ground mist is big overlapping quads: half as many
    for k, ln in enumerate(env):
        t = ln.split()
        if t[:2] == ["ParticleEmitter", "mist"]: t[8] = str(max(1, int(t[8]) // 2)); env[k] = " ".join(t)
    print("batched: %d prop lines -> %d" % (len(lines), len(keep)))

COLLIDER_CYL = {  # mesh: (base radius, height) in model units, scaled per instance
    "dead_tree_big": (0.80, 4.0),
    "standing_stone": (0.80, 4.3),
    "scarecrow": (0.35, 6.2),
    "windmill_far": (2.70, 10.0),
    "well": (1.25, 3.9),
    "barrel": (0.46, 1.0),
    "avenue_pillar": (0.50, 4.3),
    "column_broken": (0.65, 3.2),
    "terrain_rock_outcrop_a": (1.70, 1.5),
    "terrain_rock_outcrop_b": (1.70, 1.5),
}
COLLIDER_BOX = {  # mesh: (x size, y size, height) in model units; yaw -> conservative AABB
    "mausoleum": (6.4, 5.2, 5.6),
    "crate": (1.0, 1.0, 0.95),
    "hay_bale": (2.2, 1.12, 1.12),
    "fallen_log": (4.6, 1.0, 1.0),
    "gravestone_a": (1.1, 0.45, 1.9),
    "gravestone_b": (1.1, 0.45, 2.0),
    "gravestone_c": (1.2, 0.6, 1.2),
}

def add_prop_colliders():
    """Give the major cover props real collision without drawing anything:
    `flags=16` (SURF_COLLISION_PROXY) is skipped by both the world pass and the
    worldcheck perf estimate, while still feeding CSG collision. A placed
    Mesh.Static has no collision of its own, so trees, rocks, monuments,
    pillars, statues and supplies used to be see-through cover."""
    n = 0
    for mesh, x, y, z, yaw, scale in INST:
        if mesh in COLLIDER_CYL:
            r, h = COLLIDER_CYL[mesh]
            r *= scale; h *= scale
            WORLD_LINES["brush"].append(
                "add cyl %.2f %.2f %.2f %.2f %.2f %.2f 8 0 flags=16" %
                (x, y, z + h, r, r, h))
            n += 1
        elif mesh in COLLIDER_BOX:
            sx, sy, h = COLLIDER_BOX[mesh]
            sx *= scale; sy *= scale; h *= scale
            a = math.radians(yaw)
            ca, sa = abs(math.cos(a)), abs(math.sin(a))
            ex = sx * ca + sy * sa
            ey = sx * sa + sy * ca
            WORLD_LINES["brush"].append(
                "add box %.2f %.2f %.2f %.2f %.2f %.2f 0 flags=16" %
                (x, y, z + h / 2.0, ex, h, ey))
            n += 1
    print("colliders: %d collision-only prop brushes" % n)

if __name__ == "__main__":
    make_textures()
    make_heightmap()
    st = build_all_meshes()
    assemble_world()
    add_prop_colliders()
    batch_plants()
    write_world()
    print("textures: %d   meshes: %d   mesh instances: %d" % (len(TEX_BYTES), len(MESHES), len(INST)))
    for k, v in st.items(): print("  %-28s %6d tris" % (k, v))
