#!/usr/bin/env python3
"""Silent Pines zone model kit - landmark and terrain-dressing MODELS (GLB) with their own materials.

Imported by tools/gen_silentpines_zone.py (call init(M, SP) first: M is the Moonlit generator library, SP the gorge
generator).  Brushes are kept for collision only (`flags=16` proxies); everything the player looks at here is a model:

    cliff walls (layered strata, mossy lip)   snow-capped rocks / summit caps   timber watchtower
    arched stone bridge                       rocky cave-mouth arch             broken ruin columns and plinths

Conventions (same as the Moonlit kit): OZONE Z-up, origin on the ground, units = world units.  A cliff wall faces +x;
`face_yaw(phi)` gives the Mesh.Static yaw that turns that face towards direction phi (radians from +x).
"""
import math, os
import numpy as np

M = SP = None

def init(m, sp):
    global M, SP
    M, SP = m, sp
    M.MATS.update({
        "zcliff": ("spz_cliff_128.png", (1, 1, 1, 1), "OPAQUE", True),
        "zsnow": ("spz_snow_64.png", (1, 1, 1, 1), "OPAQUE", False),
        "zmoss": ("spz_moss_64.png", (1, 1, 1, 1), "OPAQUE", False),
        "zbridge": ("spz_bridgestone_64.png", (1, 1, 1, 1), "OPAQUE", False),
        "zruin": ("spz_ruin_64.png", (1, 1, 1, 1), "OPAQUE", False),
        "ztimber": ("spz_timber_64.png", (1, 1, 1, 1), "OPAQUE", False),
    })

# ---- textures ----------------------------------------------------------------------------------------------------
def tex_cliff(n=128, seed=301):
    """Horizontal strata in grey-brown, cracks, a little moss."""
    X, Y = M.grid(n, n)
    band = 0.5 + 0.5 * np.sin(Y * 2 * math.pi * 7 + 1.6 * M.fbm_at(X, Y, 3, 2, 2, seed))
    t = 0.45 * band + 0.55 * M.fbm_at(X, Y, 10, 6, 3, seed + 1)
    rgb = M.colorize(t, [(0, (70, 66, 62)), (0.35, (104, 98, 88)), (0.7, (140, 132, 116)), (1, (172, 164, 146))])
    crack = (M.fbm_at(X, Y, 18, 4, 2, seed + 2) > 0.74)[..., None]
    rgb = np.where(crack, rgb * 0.55, rgb)
    moss = M.smoothstep(0.6, 0.85, M.fbm_at(X, Y, 5, 5, 3, seed + 3))[..., None]
    rgb = rgb * (1 - 0.45 * moss) + np.array([66, 98, 44]) / 255.0 * 0.45 * moss
    return M.ps1(rgb)

def tex_snow(n=64, seed=302):
    t = M.fbm(n, n, 6, 6, 3, seed)
    return M.ps1(M.colorize(t, [(0, (196, 206, 222)), (0.6, (232, 238, 246)), (1, (252, 253, 255))]))

def tex_moss(n=64, seed=303):
    return SP.tex_leafy(n, seed, ((44, 78, 32), (72, 116, 46), (112, 150, 66)))

def tex_bridgestone(n=64, seed=304):
    """Dressed blocks: a brick pattern with weathering."""
    return M.tex_bricks(n, 4, [(132, 124, 110), (118, 112, 100), (146, 138, 122)], seed, (58, 56, 52), 0.35)

def tex_ruin(n=64, seed=305):
    X, Y = M.grid(n, n)
    t = 0.6 * M.fbm_at(X, Y, 4, 4, 3, seed) + 0.4 * M.fbm_at(X, Y, 14, 14, 2, seed + 1)
    rgb = M.colorize(t, [(0, (120, 124, 128)), (0.6, (164, 168, 170)), (1, (200, 204, 204))])
    groove = (np.abs(((X * 6) % 1.0) - 0.5) < 0.04)[..., None]            # fluting
    return M.ps1(np.where(groove, rgb * 0.7, rgb))

def tex_timber(n=64, seed=306):
    X, Y = M.grid(n, n)
    t = 0.7 * M.fbm_at(X, Y, 2, 14, 3, seed) + 0.3 * M.fbm_at(X, Y, 4, 28, 2, seed + 1)
    return M.ps1(M.colorize(t, [(0, (58, 38, 24)), (0.5, (96, 66, 40)), (0.85, (130, 94, 60)), (1, (156, 120, 82))]))

TEXTURES = {"spz_cliff_128.png": tex_cliff, "spz_snow_64.png": tex_snow, "spz_moss_64.png": tex_moss,
            "spz_bridgestone_64.png": tex_bridgestone, "spz_ruin_64.png": tex_ruin, "spz_timber_64.png": tex_timber}

def make_textures():
    for fn, f in TEXTURES.items():
        M.save_png(os.path.join(SP.TEXDIR, fn), f())

# ---- helpers -------------------------------------------------------------------------------------------------------
V = lambda x, y, z: np.array([x, y, z], dtype=float)

def face_yaw(phi):
    """Mesh.Static yaw (degrees) that turns a model's +x face towards direction phi (radians from +x).
    The engine (and the batcher) turn a prop by -yaw in OZONE x/y."""
    return -math.degrees(phi)

def box(mb, mat, x0, y0, z0, x1, y1, z1, uvs=1.0):
    """Axis-aligned box from six quads (outward, CCW seen from outside)."""
    p = [V(x0, y0, z0), V(x1, y0, z0), V(x1, y1, z0), V(x0, y1, z0), V(x0, y0, z1), V(x1, y0, z1), V(x1, y1, z1), V(x0, y1, z1)]
    du, dv, dw = (x1 - x0) / uvs, (y1 - y0) / uvs, (z1 - z0) / uvs
    mb.quad(mat, p[4], p[5], p[6], p[7], (0, 0), (du, dv))      # top
    mb.quad(mat, p[3], p[2], p[1], p[0], (0, 0), (du, dv))      # bottom
    mb.quad(mat, p[0], p[1], p[5], p[4], (0, 0), (du, dw))      # -y
    mb.quad(mat, p[2], p[3], p[7], p[6], (0, 0), (du, dw))      # +y
    mb.quad(mat, p[1], p[2], p[6], p[5], (0, 0), (dv, dw))      # +x
    mb.quad(mat, p[3], p[0], p[4], p[7], (0, 0), (dv, dw))      # -x

def rock_split(mb, c, r, squash, seed, top_mat, side_mat, thresh=0.55, flat_bottom=True, sub=1):
    """Displaced rock whose up-facing triangles take `top_mat` (snow, moss) and the rest `side_mat`."""
    tmp = M.MB("tmp"); M.rock(tmp, "x", c, r, squash, seed, sub, flat_bottom)
    P, N, U = tmp.sub["x"]
    for k in range(0, len(P), 3):
        mat = top_mat if N[k][2] > thresh else side_mat
        P2, N2, U2 = mb._s(mat)
        for j in range(3):
            P2.append(P[k + j]); N2.append(N[k + j]); U2.append(tuple(np.array(U[k + j], float) * max(1.0, r / 3.0)))

# ---- models --------------------------------------------------------------------------------------------------------
def build_cliff_wall(name, seed, w=22.0, h=13.0, d=5.0, nx=12, nz=8, boulders=True):
    """Cliff face: a ledged strata sheet facing +x with a ragged, tapering top, a backward lean, a mossy lip and closed
    sides/back.  Origin at the foot of the face; sink it 2-3 u so the foot is buried."""
    rng = np.random.RandomState(seed); mb = M.MB(name)
    ys = np.linspace(-w / 2, w / 2, nx)
    tops = np.array([h * (0.72 + 0.28 * rng.rand()) * (0.5 + 0.5 * math.sin(math.pi * i / (nx - 1))) for i in range(nx)])
    tops = np.convolve(np.pad(tops, 1, mode="edge"), [0.25, 0.5, 0.25], "valid")          # soften the skyline
    crack = rng.rand(nx) < 0.22
    ledge = rng.uniform(-0.9, 0.9, nz)
    G = np.zeros((nz, nx, 3))
    for i, y in enumerate(ys):
        for j in range(nz):
            t = j / (nz - 1); z = -2.5 + (tops[i] + 2.5) * t
            x = d * 0.45 * math.sin(math.pi * i / (nx - 1)) + ledge[j] * (0.5 + 0.5 * t) - 0.22 * z
            x += rng.uniform(-0.55, 0.55) - (0.9 if crack[i] and 0 < j < nz - 1 else 0.0)
            G[j, i] = (x, y + (rng.uniform(-0.35, 0.35) if 0 < i < nx - 1 else 0), z)
    for j in range(nz - 1):
        for i in range(nx - 1):
            a, b, c, e = G[j, i], G[j, i + 1], G[j + 1, i + 1], G[j + 1, i]
            mb.quad("zcliff", a, b, c, e, (a[1] / 7.0, a[2] / 5.0), (b[1] / 7.0, c[2] / 5.0))
    back = -d * 0.7
    for i in range(nx - 1):                                                   # mossy lip over the top, back face
        a, b = G[-1, i], G[-1, i + 1]
        a2 = V(back, a[1], a[2] + rng.uniform(0.0, 0.6)); b2 = V(back, b[1], b[2] + rng.uniform(0.0, 0.6))
        mb.quad("zmoss", b, a, a2, b2, (0, 0), (1, 1))
        mb.quad("zcliff", V(back, b[1], -2.5), V(back, a[1], -2.5), a2, b2, (b[1] / 7.0, 0), (a[1] / 7.0, a2[2] / 5.0))
    for i, sgn in ((0, -1), (nx - 1, 1)):                                    # end caps
        for j in range(nz - 1):
            a, e = G[j, i], G[j + 1, i]
            ab, eb = V(back, a[1], a[2]), V(back, e[1], e[2])
            if sgn < 0: mb.quad("zcliff", a, e, eb, ab, (0, 0), (1, 1))
            else: mb.quad("zcliff", ab, eb, e, a, (0, 0), (1, 1))
    for k in range(rng.randint(2, 5) if boulders else 0):                    # boulders on the lip and at the foot
        i = rng.randint(1, nx - 1)
        rock_split(mb, V(G[-1, i][0] - 1.2, G[-1, i][1], G[-1, i][2] - 0.4), rng.uniform(0.9, 1.8), 0.7, seed * 10 + k, "zmoss", "zcliff", 0.6)
        rock_split(mb, V(d * 0.6 + rng.uniform(0.5, 2.0), rng.uniform(-w / 2.5, w / 2.5), -0.4), rng.uniform(1.0, 2.2), 0.7, seed * 20 + k, "zmoss", "zcliff", 0.7)
    return mb

def build_snowcap(name, seed, r=20.0):
    """Summit: a cluster of rocks whose up-facing sides are snow."""
    rng = np.random.RandomState(seed); mb = M.MB(name)
    rock_split(mb, V(0, 0, 0), r, 0.55, seed, "zsnow", "zcliff", 0.45, flat_bottom=True, sub=2)
    for k in range(6):
        a = rng.uniform(0, 2 * math.pi); d = rng.uniform(0.45, 0.85) * r
        rock_split(mb, V(math.cos(a) * d, math.sin(a) * d, rng.uniform(-0.2, 0.15) * r), r * rng.uniform(0.3, 0.5), 0.8,
                   seed * 10 + k, "zsnow", "zcliff", 0.5)
    return mb

def build_rock_cluster(name, seed, r=12.0, top="zmoss"):
    """Low pile of big rocks: dresses the cave blocks' flat tops and the bluff rims."""
    rng = np.random.RandomState(seed); mb = M.MB(name)
    rock_split(mb, V(0, 0, 0), r, 0.42, seed, top, "zcliff", 0.6, sub=2)
    for k in range(5):
        a = rng.uniform(0, 2 * math.pi); d = rng.uniform(0.5, 0.95) * r
        rock_split(mb, V(math.cos(a) * d, math.sin(a) * d, 0.0), r * rng.uniform(0.25, 0.45), 0.7, seed * 10 + k, top, "zcliff", 0.6)
    return mb

def build_watchtower(name):
    """Far West Watch: stone footing, four timber legs with cross braces, plank platform with rail, hip roof, ladder on
    the -y side.  Footing top at z 1.2, platform top at z 16.2, roof eaves at 21.8 (5.6 headroom)."""
    mb = M.MB(name)
    box(mb, "zbridge", -4.5, -4.5, -2.0, 4.5, 4.5, 1.2, 2.0)
    legs = [(-3.0, -3.0), (3.0, -3.0), (3.0, 3.0), (-3.0, 3.0)]
    for x, y in legs:
        M.tube(mb, "ztimber", V(x * 1.08, y * 1.08, 1.2), V(x, y, 16.0), 0.42, 0.36, sides=6)
    for z0, z1 in ((2.0, 8.5), (8.5, 15.0)):                                 # X braces on each side
        for (x0, y0), (x1, y1) in zip(legs, legs[1:] + legs[:1]):
            M.tube(mb, "ztimber", V(x0, y0, z0), V(x1, y1, z1), 0.14, 0.14, sides=4)
            M.tube(mb, "ztimber", V(x1, y1, z0), V(x0, y0, z1), 0.14, 0.14, sides=4)
    box(mb, "planks", -4.0, -4.0, 15.6, 4.0, 4.0, 16.2, 2.0)
    for x, y in legs:
        M.tube(mb, "ztimber", V(x * 1.3, y * 1.3, 16.2), V(x * 1.3, y * 1.3, 21.8), 0.22, 0.22, sides=5)
    for (x0, y0), (x1, y1) in zip(legs, legs[1:] + legs[:1]):                # rail, open over the ladder (-y side)
        if y0 == -3.0 and y1 == -3.0: continue
        M.tube(mb, "ztimber", V(x0 * 1.3, y0 * 1.3, 17.3), V(x1 * 1.3, y1 * 1.3, 17.3), 0.12, 0.12, sides=4)
    apex = V(0, 0, 25.0); eave = [V(x * 1.55, y * 1.55, 21.8) for x, y in legs]
    for a, b in zip(eave, eave[1:] + eave[:1]):                             # one sided pair: no coplanar twins
        mb.tri("shingle", a, b, apex)
        mb.tri("ztimber", b + V(0, 0, -0.08), a + V(0, 0, -0.08), apex + V(0, 0, -0.3))
    for xr in (-0.9, 0.9):                                                    # ladder
        M.tube(mb, "ztimber", V(xr, -4.25, 1.2), V(xr, -4.25, 16.6), 0.09, 0.09, sides=4)
    for z in np.arange(1.8, 16.2, 0.55):
        M.tube(mb, "ztimber", V(-0.9, -4.25, z), V(0.9, -4.25, z), 0.05, 0.05, sides=4)
    return mb

def build_bridge(name, length=30.0, width=6.0, deck=0.9, rise=2.6):
    """Single-arch stone bridge on the x axis: deck top at `deck`, parapets, arch soffit, abutments.
    The arch is drawn below the deck; the deck itself is what the collision proxy covers."""
    mb = M.MB(name); hl, hw = length / 2, width / 2
    n = 12
    xs = np.linspace(-hl, hl, n + 1)
    def top(x): return deck                                                # flat: the collision proxy is a flat deck
    for i in range(n):
        a, b = xs[i], xs[i + 1]
        mb.quad("zbridge", V(a, -hw, top(a)), V(b, -hw, top(b)), V(b, hw, top(b)), V(a, hw, top(a)), (a / 3, 0), (b / 3, width / 3))
        for sgn in (-1, 1):                                                  # parapets
            y0, y1 = sgn * hw, sgn * (hw - 0.6)
            lo, hi = min(y0, y1), max(y0, y1)
            box(mb, "zbridge", a, lo, top(a), b, hi, top(a) + 1.1, 1.5)
    arch_lo = deck - 0.8                                                     # arch faces and soffit
    xa = np.linspace(-hl * 0.62, hl * 0.62, 13)
    for i in range(len(xa) - 1):
        a, b = xa[i], xa[i + 1]
        ka = 1 - (a / (hl * 0.62)) ** 2; kb = 1 - (b / (hl * 0.62)) ** 2
        sa = arch_lo - 3.2 + 3.2 * ka ** 0.5; sb = arch_lo - 3.2 + 3.2 * kb ** 0.5
        mb.quad("zbridge", V(b, -hw, sb), V(a, -hw, sa), V(a, hw, sa), V(b, hw, sb), (a / 3, 0), (b / 3, width / 3))
        for sgn in (-1, 1):
            y = sgn * hw
            pa, pb = V(a, y, sa), V(b, y, sb); qa, qb = V(a, y, top(a)), V(b, y, top(b))
            if sgn < 0: mb.quad("zbridge", pa, pb, qb, qa, (a / 3, sa / 3), (b / 3, top(b) / 3))
            else: mb.quad("zbridge", pb, pa, qa, qb, (b / 3, sb / 3), (a / 3, top(a) / 3))
    for sgn in (-1, 1):                                                      # abutments under both ends
        x0, x1 = (hl * 0.62, hl) if sgn > 0 else (-hl, -hl * 0.62)
        box(mb, "zbridge", x0, -hw, arch_lo - 3.4, x1, hw, deck - 0.05, 1.5)
    return mb

def build_cave_arch(name, seed, span=12.0, h=10.0):
    """Rough rock arch to frame a cave mouth (opening along the x axis, centred on y=0)."""
    rng = np.random.RandomState(seed); mb = M.MB(name)
    for k in range(9):
        t = k / 8.0; a = math.pi * t
        y = -math.cos(a) * span * 0.62; z = math.sin(a) * h * 0.92
        rock_split(mb, V(rng.uniform(-0.6, 0.6), y, z), rng.uniform(2.4, 3.4), 0.85, seed * 10 + k, "zmoss", "zcliff", 0.7, flat_bottom=False)
    for sgn in (-1, 1):
        rock_split(mb, V(0, sgn * span * 0.7, 0.5), 3.6, 1.2, seed + 50 + sgn, "zmoss", "zcliff", 0.7)
    return mb

def build_ruin_column(name, seed, h=7.0, broken=True):
    rng = np.random.RandomState(seed); mb = M.MB(name)
    box(mb, "zruin", -1.3, -1.3, -0.5, 1.3, 1.3, 0.6, 1.0)                  # plinth
    hh = h * (rng.uniform(0.45, 0.8) if broken else 1.0)
    M.tube(mb, "zruin", V(0, 0, 0.6), V(0, 0, hh), 0.85, 0.78, sides=10)
    if broken:
        rock_split(mb, V(0, 0, hh), 0.8, 0.6, seed, "zruin", "zruin", 0.5, flat_bottom=False)
    else:
        box(mb, "zruin", -1.15, -1.15, hh, 1.15, 1.15, hh + 0.6, 1.0)
    return mb

def build_ruin_block(name, seed):
    """Fallen column drum and a toppled block, half sunk."""
    rng = np.random.RandomState(seed); mb = M.MB(name)
    M.tube(mb, "zruin", V(-2.0, 0, 0.6), V(1.8, 0.4, 0.75), 0.8, 0.8, sides=10, cap0=True)
    box(mb, "zruin", 1.5, -2.6, -0.4, 3.7, -0.6, 1.2, 1.0)
    return mb
