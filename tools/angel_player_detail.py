"""Higher-detail geometry for the four PLAYER angels (tools/gen_angel_players.py).

The statues keep using angel_models.build_angel unchanged.  Same conventions as angel_models: Z-up, +y is the front,
feet at z=0, materials `<variant>_<kind>` registered by angel_models.register_materials.

Texture V: the GLB samples v=0 at the TOP image row, so cloth wants v=1 at the hem (where the trim band is painted)
and feathers want v=1 at the root, v=0 at the tip.
"""
import math
import numpy as np

PI = math.pi
Q = 1.0                                   # tessellation level: 1 = player model, ~0.45 = world statue
def S(n, lo=3): return max(lo, int(round(n * Q)))
def V(*a): return np.array(a, float)
def _n(a): return a / (np.linalg.norm(a) + 1e-12)

def _tri(mb, mat, a, b, c, ua, ub, uc, two=False):
    mb.tri(mat, a, b, c, ua, ub, uc)
    if two: mb.tri(mat, a, c, b, ua, uc, ub)

def skin_rings(mb, mat, rings, uvs, closed=True, two=False):
    """Stitches successive rings (each CCW seen from above / along the path). uvs[i][j] matches rings[i][j]."""
    for i in range(len(rings) - 1):
        n = len(rings[i])
        for j in range(n if closed else n - 1):
            k = (j + 1) % n
            a, b, c, d = rings[i][j], rings[i][k], rings[i + 1][k], rings[i + 1][j]
            u0, u1 = j / n, (j + 1) / n
            _tri(mb, mat, a, b, c, (u0, uvs[i]), (u1, uvs[i]), (u1, uvs[i + 1]), two)
            _tri(mb, mat, a, c, d, (u0, uvs[i]), (u1, uvs[i + 1]), (u0, uvs[i + 1]), two)

def ring(z, rx, ry, seg, y=0.0, x=0.0, a0=0.0, a1=2 * PI, mod=None):
    if mod is None: seg = S(seg, 6)
    closed = a0 == 0.0 and a1 == 2 * PI              # explicit arcs keep both end points
    out = []
    for j in range(seg if closed else seg + 1):
        a = a0 + (a1 - a0) * j / seg
        k = mod(j, a) if mod else 1.0
        out.append(V(x + math.cos(a) * rx * k, y + math.sin(a) * ry * k, z))
    return out

def loft(mb, mat, rows, seg, v0=0.1, v1=0.7, cap_top=False, cap_bottom=False):
    """rows: (z, rx, ry[, y]) bottom to top."""
    rings = [ring(r[0], r[1], r[2], seg, y=r[3] if len(r) > 3 else 0.0) for r in rows]
    n = len(rows) - 1
    skin_rings(mb, mat, rings, [v1 + (v0 - v1) * i / n for i in range(n + 1)])
    for on, rg, flip in ((cap_top, rings[-1], False), (cap_bottom, rings[0], True)):
        if not on: continue
        c = sum(rg) / len(rg)
        for j in range(len(rg)):
            a, b = rg[j], rg[(j + 1) % len(rg)]
            if flip: a, b = b, a
            mb.tri(mat, c, a, b, (0.5, v0), (0, v0), (1, v0))

def sweep(mb, mat, pts, radii, sides=8, v0=0.1, v1=0.6, caps=(False, True), flat=1.0, two=False):
    """A continuous tube along a poly-line: one shared ring per point, so elbows and locks have no seams."""
    pts = [np.array(p, float) for p in pts]; radii = list(radii); sides = S(sides, 3)
    if Q < 0.7 and len(pts) > 8: pts, radii = pts[::2] + ([pts[-1]] if len(pts) % 2 == 0 else []), radii[::2] + ([radii[-1]] if len(radii) % 2 == 0 else [])
    u = None; rings = []
    for i, p in enumerate(pts):
        t = _n(pts[min(i + 1, len(pts) - 1)] - pts[max(i - 1, 0)])
        if u is None: u = _n(np.cross(t, V(0, 1, 0) if abs(t[1]) < 0.9 else V(1, 0, 0)))
        u = _n(u - t * np.dot(u, t)); w = np.cross(t, u)
        rings.append([p + (u * math.cos(2 * PI * j / sides) + w * math.sin(2 * PI * j / sides) * flat) * radii[i] for j in range(sides)])
    n = len(pts) - 1
    skin_rings(mb, mat, rings, [v0 + (v1 - v0) * i / n for i in range(n + 1)], two=two)
    for on, rg, c, flip in ((caps[0], rings[0], pts[0], True), (caps[1], rings[-1], pts[-1], False)):
        if not on: continue
        for j in range(sides):
            a, b = rg[j], rg[(j + 1) % sides]
            if flip: a, b = b, a
            mb.tri(mat, c, a, b, (0.5, v0), (0, v0), (1, v0))

def plate(mb, mat, pts, two=True):
    """Fan-filled convex polygon."""
    for i in range(1, len(pts) - 1):
        _tri(mb, mat, pts[0], pts[i], pts[i + 1], (0.5, 0.5), (0.2, 0.8), (0.8, 0.8), two)

def gem(mb, mat, c, rx, rz, depth):
    c = np.array(c, float); tip = c + V(0, depth, 0)
    p = [c + V(rx, 0, 0), c + V(0, 0, rz), c + V(-rx, 0, 0), c + V(0, 0, -rz)]
    for i in range(4):
        _tri(mb, mat, tip, p[(i + 1) % 4], p[i], (0.5, 0.5), (1, 0), (0, 0), True)

# ------------------------------------------------------------------------------------------------ poses
# arms: side -> (elbow, wrist, hand direction); flow: (sideways, backwards, lift) applied to hems, tails and hair;
# wings: side -> (raise in degrees, extra sweep back); lean: (x, y) shift of everything above the waist; turn: head yaw.
POSES = {
    "seraph": dict(flow=(-0.10, 0.17, 0.11), lean=(0.035, 0.035), turn=-14, wings={1: (13, 0.05), -1: (-15, -0.28)},
                   arms={1: ((0.40, 0.09, 1.28), (0.50, 0.30, 1.45), (0.25, 0.55, 0.80)), -1: ((-0.37, -0.05, 1.15), (-0.54, -0.10, 0.99), (-0.75, -0.10, -0.65))}),
    "dissociate": dict(flow=(0.15, 0.13, 0.09), lean=(-0.055, 0.02), turn=20, wings={1: (-28, -0.20), -1: (12, 0.10)},
                   arms={1: ((0.33, 0.17, 1.19), (0.11, 0.27, 1.30), (-0.85, 0.15, 0.50)), -1: ((-0.45, 0.07, 1.30), (-0.68, 0.19, 1.30), (-0.80, 0.45, 0.15))}),
    "reincarnate": dict(flow=(0.07, 0.20, 0.08), lean=(0.0, 0.085), turn=10, wings={1: (8, -0.05), -1: (9, -0.12)},
                   arms={1: ((0.40, -0.04, 1.16), (0.53, -0.04, 0.96), (0.55, 0.05, -0.80)), -1: ((-0.33, 0.13, 1.13), (-0.36, 0.38, 1.16), (0.0, 0.95, 0.30))}),
    "sentinel": dict(flow=(-0.08, 0.13, 0.06), lean=(0.0, 0.05), turn=-9, wings={1: (10, -0.10), -1: (10, -0.10)}, step=True,
                   arms={1: ((0.42, 0.07, 1.15), (0.46, 0.27, 1.14), (0.0, 1.0, 0.05)), -1: ((-0.40, -0.02, 1.17), (-0.55, 0.11, 1.02), (-0.50, 0.45, -0.70))}),
}
P = POSES["seraph"]                            # the pose being built

def arm_points(s):
    el, wr, d = (V(*a) for a in P["arms"][s])
    sh = V(s * 0.185, 0, 1.40)
    return sh, (sh + el) / 2 + V(s * 0.028, 0, 0.022), el, (el + wr) / 2, wr, _n(d)

def blown(p, top, k=1.0):
    """Drags a point sideways and back the further it hangs below `top`."""
    p = np.array(p, float); f = max(0.0, top - p[2]) * k
    return p + V(P["flow"][0] * f * 1.6, -P["flow"][1] * f * 1.1, 0)

def moved(mb, build, fn):
    """Runs build() and applies fn to the vertices it added, then refreshes their normals."""
    before = {m: len(s[0]) for m, s in mb.sub.items()}
    build()
    for m, (pos, nrm, _) in mb.sub.items():
        for i in range(before.get(m, 0), len(pos), 3):
            a, b, c = (fn(np.array(q, float)) for q in pos[i:i + 3])
            n = np.cross(b - a, c - a); n = n / (np.linalg.norm(n) + 1e-12)
            pos[i:i + 3] = [a, b, c]; nrm[i:i + 3] = [n, n, n]

def spear(mb, v):
    trim, glow, hair = "%s_trim" % v, "%s_glow" % v, "%s_hair" % v
    foot, top = V(0.56, 0.36, 0.02), V(0.44, 0.31, 2.18)
    _, _, _, _, wr, d = arm_points(1)
    hold = wr + d * 0.07
    pts = [foot, hold - V(0, 0, 0.02), top]
    sweep(mb, hair, pts, [0.019, 0.019, 0.017], 7, caps=(True, True))
    ax = _n(top - pts[1]); side = _n(np.cross(ax, V(0, 1, 0)))
    tip = top + ax * 0.34
    for a, b in ((side, V(0, 1, 0)), (V(0, 1, 0), -side), (-side, V(0, -1, 0)), (V(0, -1, 0), side)):
        ra = top + ax * 0.09 + a * (0.085 if abs(a[0]) > 0.5 else 0.022); rb = top + ax * 0.09 + b * (0.085 if abs(b[0]) > 0.5 else 0.022)
        _tri(mb, glow, ra, rb, tip, (0, 0), (1, 0), (0.5, 1), True); _tri(mb, trim, rb, ra, top - ax * 0.03, (0, 0), (1, 0), (0.5, 1), True)
    for s in (-1, 1): sweep(mb, trim, [top - ax * 0.02, top + side * s * 0.09, top + side * s * 0.12 + ax * 0.10], [0.016, 0.013, 0.003], 5)

# ------------------------------------------------------------------------------------------------ head
def head(mb, v, o):
    skin, glow, hair = "%s_skin" % v, "%s_glow" % v, "%s_hair" % v
    sweep(mb, skin, [(0, 0, 1.43), (0, 0.004, 1.50), (0, 0.008, 1.56)], [0.047, 0.040, 0.043], 10, caps=(False, False))
    loft(mb, "%s_face" % v, [(1.522, 0.022, 0.026, 0.050), (1.542, 0.050, 0.056, 0.036), (1.575, 0.078, 0.084, 0.018),
                    (1.615, 0.091, 0.098, 0.006), (1.660, 0.096, 0.104, 0.002), (1.705, 0.098, 0.106, 0.0),
                    (1.745, 0.088, 0.096, -0.004), (1.772, 0.060, 0.068, -0.006), (1.786, 0.022, 0.026, -0.006)], 16, cap_top=True, cap_bottom=True)
    # nose wedge
    top, tip, l, r, base = V(0, 0.103, 1.662), V(0, 0.130, 1.618), V(0.017, 0.101, 1.614), V(-0.017, 0.101, 1.614), V(0, 0.104, 1.606)
    for a, b, c in ((top, l, tip), (top, tip, r), (tip, l, base), (tip, base, r)): plate(mb, skin, [a, b, c])
    for s in (-1, 1):
        # brow ridge, eye, lid
        sweep(mb, hair, [(s * 0.014, 0.106, 1.672), (s * 0.040, 0.109, 1.680), (s * 0.068, 0.094, 1.673)], [0.0045, 0.006, 0.0035], 5, caps=(True, True))
        plate(mb, glow, [V(s * 0.020, 0.108, 1.652), V(s * 0.040, 0.111, 1.661), V(s * 0.062, 0.100, 1.655), V(s * 0.042, 0.108, 1.645)])
        sweep(mb, skin, [(s * 0.017, 0.107, 1.656), (s * 0.040, 0.111, 1.665), (s * 0.066, 0.097, 1.657)], [0.003, 0.0045, 0.003], 5, caps=(True, True))
    sweep(mb, "%s_trim" % v if o.get("lips_trim") else hair, [(-0.026, 0.097, 1.578), (0, 0.105, 1.580), (0.026, 0.097, 1.578)], [0.0022, 0.004, 0.0022], 5, caps=(True, True))

def hair(mb, v, rng):
    mat = "%s_hair" % v
    # skull cap: rows sweep the back and sides, leaving the face open
    rows = [(1.60, 0.108, 0.116, 0.62), (1.68, 0.114, 0.124, 0.70), (1.74, 0.108, 0.117, 0.80), (1.785, 0.078, 0.088, 1.0), (1.805, 0.030, 0.036, 1.0)]
    rings = []
    for z, rx, ry, open_ in rows:
        half = PI * open_
        rings.append(ring(z, rx, ry, 18, y=-0.012, a0=1.5 * PI - half, a1=1.5 * PI + half))
    skin_rings(mb, mat, rings, [0.9, 0.7, 0.5, 0.3, 0.1], closed=False, two=True)
    # fringe: two swept locks from the parting
    for s in (-1, 1):
        sweep(mb, mat, [blown(q, 1.66) for q in ((s * 0.004, 0.080, 1.795), (s * 0.050, 0.108, 1.750), (s * 0.095, 0.075, 1.695), (s * 0.112, 0.040, 1.60), (s * 0.135, 0.085, 1.47), (s * 0.120, 0.145, 1.33))],
              [0.016, 0.030, 0.027, 0.024, 0.020, 0.004], 7, flat=0.55)
    # long locks down the back
    for k in range(9) if Q > 0.7 else (0, 2, 4, 6, 8):
        t = k / 8.0 - 0.5; j = rng.uniform(-0.012, 0.012); ln = 1.24 + 0.10 * abs(t) + rng.uniform(-0.04, 0.04)
        sweep(mb, mat, [blown(q, 1.70, 1.5) for q in ((t * 0.15, -0.085, 1.745), (t * 0.23 + j, -0.135, 1.64), (t * 0.25, -0.150, 1.50), (t * 0.29 + j, -0.170, 1.37), (t * 0.30, -0.160, ln))],
              [0.028, 0.038, 0.033, 0.026, 0.003], 6, flat=0.6)

def hood(mb, v):
    cloth, trim = "%s_cloth" % v, "%s_trim" % v
    rows = [(1.50, 0.150, 0.130, 0.64), (1.58, 0.135, 0.138, 0.66), (1.68, 0.150, 0.152, 0.68), (1.76, 0.138, 0.148, 0.73),
            (1.825, 0.095, 0.115, 0.86), (1.87, 0.030, 0.050, 1.0)]
    rings = []
    for i, (z, rx, ry, open_) in enumerate(rows):
        half = PI * open_
        rg = ring(z, rx, ry, 18, y=-0.02, a0=1.5 * PI - half, a1=1.5 * PI + half)
        if i >= 4:
            for p in rg: p[1] -= 0.03 * (i - 3) * max(0.0, -math.sin(math.atan2(p[1] + 0.02, p[0])))     # peak falls back
        rings.append(rg)
    skin_rings(mb, cloth, rings, [0.7, 0.58, 0.46, 0.34, 0.22, 0.1], closed=False, two=True)
    for end in (0, -1):                                                                                    # trim round the face opening
        sweep(mb, trim, [r[end] for r in rings], [0.010] * len(rings), 5, caps=(True, True))
    # shoulder mantle with a scalloped edge
    point = lambda j, a: 1.0 + (0.10 if j % 2 == 0 else -0.02)
    m = [ring(1.33, 0.30, 0.215, 28, mod=point), ring(1.43, 0.255, 0.165, 28, mod=lambda j, a: 1.0), ring(1.49, 0.135, 0.120, 28, mod=lambda j, a: 1.0), ring(1.52, 0.085, 0.085, 28, mod=lambda j, a: 1.0)]
    for p in m[0]: p[2] -= 0.13 * max(0.0, p[1] / 0.215) ** 3                                          # dips to a point in front
    for p in m[1]: p[2] -= 0.03 * max(0.0, p[1] / 0.165) ** 3; p[1] *= 1.06 if p[1] > 0 else 1.0
    skin_rings(mb, cloth, m, [0.78, 0.5, 0.25, 0.1], two=True)
    sweep(mb, trim, m[0] + [m[0][0]], [0.007] * 29, 4, caps=(False, False))

# ------------------------------------------------------------------------------------------------ torso, skirt, arms
def torso(mb, v, o):
    cloth, trim, glow = "%s_cloth" % v, "%s_trim" % v, "%s_glow" % v
    loft(mb, cloth, [(1.00, 0.170, 0.135), (1.08, 0.160, 0.125), (1.17, 0.180, 0.140), (1.27, 0.212, 0.158),
                     (1.35, 0.232, 0.145), (1.41, 0.235, 0.122), (1.45, 0.170, 0.100), (1.47, 0.085, 0.078)], 22, cap_top=True)
    if not o.get("armor"):
        for s in (-1, 1):                                                                              # crossed lapels
            sweep(mb, trim, [(s * 0.085, 0.083, 1.46), (s * 0.060, 0.140, 1.37), (s * 0.015, 0.162, 1.27), (-s * 0.045, 0.150, 1.17), (-s * 0.085, 0.124, 1.08)],
                  [0.011, 0.014, 0.014, 0.012, 0.010], 5, caps=(True, True), flat=0.6)
        gem(mb, trim, (0, 0.165, 1.33), 0.055, 0.070, 0.018); gem(mb, glow, (0, 0.180, 1.33), 0.028, 0.044, 0.018)
    loft(mb, trim, [(1.455, 0.090, 0.086), (1.485, 0.066, 0.064)], 18, 0.3, 0.7)                        # collar band
    # belt, buckle, knot and hanging tails
    loft(mb, trim, [(0.985, 0.190, 0.152), (1.005, 0.200, 0.162), (1.055, 0.188, 0.150), (1.075, 0.172, 0.136)], 22, 0.3, 0.7)
    gem(mb, trim, (0, 0.166, 1.03), 0.052, 0.052, 0.022); gem(mb, glow, (0, 0.186, 1.03), 0.022, 0.022, 0.016)
    if not o.get("armor"):
        for s, ln in ((-1, 0.50), (1, 0.62)):
            pts = [V(s * 0.030, 0.168, 1.00), V(s * 0.052, 0.200, 0.86), V(s * 0.070, 0.245, 0.72), V(s * 0.085, 0.290, ln)]
            pts = [q + V(P["flow"][0] * (1.0 - q[2]) ** 1.3 * (1.7 + 0.5 * s), 0, 0) for q in pts]
            for i in range(3):
                a, b = pts[i], pts[i + 1]; w = V(0.026 + 0.005 * i, 0, 0); w2 = V(0.031 + 0.005 * i, 0, 0)
                _tri(mb, trim, a - w, b - w2, b + w2, (0, i / 3), (0, (i + 1) / 3), (1, (i + 1) / 3), True)
                _tri(mb, trim, a - w, b + w2, a + w, (0, i / 3), (1, (i + 1) / 3), (1, i / 3), True)
            gem(mb, trim, pts[-1] + V(0, 0.005, -0.03), 0.024, 0.04, 0.008)

def skirt(mb, v, o, rng, hem, jag):
    cloth, trim = "%s_robe" % v, "%s_trim" % v                                                          # own material: can be hidden under leg armour
    SEG = 48 if Q > 0.7 else 24; NZ = 9 if Q > 0.7 else 5
    opening = 0.75 if o.get("armor") else 0.0                                                            # sentinel: split front
    a0, a1 = (PI / 2 + opening, PI / 2 - opening + 2 * PI)
    ragged = [rng.uniform(0, 1) for _ in range(SEG + 1)]
    if not opening: ragged[SEG] = ragged[0]
    rings = []
    for i in range(NZ):
        f = i / (NZ - 1.0)                                                                                # 0 hem .. 1 waist
        flare = (1 - f) ** 1.25
        rx = 0.172 + (hem - 0.172) * flare; ry = 0.138 + (hem * 0.92 - 0.138) * flare
        pleat = 0.085 * (1 - f) ** 0.8
        rg = ring(0.02 + f * 1.0, rx, ry, SEG, a0=a0, a1=a1, mod=lambda j, a: 1.0 + pleat * math.cos(j * 2 * PI / 4.0))
        if i == 0:
            for j, p in enumerate(rg):
                p[2] += 0.018 * (j % 4 == 0) + jag * 0.55 * ragged[j] * (j % 2) + jag * 0.15 * ragged[(j * 7) % SEG]
        fx, fy, lift = P["flow"]; g = (1 - f) ** 2
        for j, p in enumerate(rg):
            back = max(0.0, -(p[1]) / (ry + 1e-9))
            p[0] += fx * g; p[1] -= fy * g * (0.45 + 0.8 * back); p[2] += lift * g * back + 0.022 * g * math.sin(j * 2 * PI / 12.0)
        rings.append(rg)
    for i in range(NZ - 1):
        for j in range(SEG):
            a, b, c, d = rings[i][j], rings[i][j + 1], rings[i + 1][j + 1], rings[i + 1][j]
            u0, u1 = j / SEG * 2, (j + 1) / SEG * 2
            v0, v1 = 1 - i / (NZ - 1.0), 1 - (i + 1) / (NZ - 1.0)
            _tri(mb, cloth, a, b, c, (u0, v0), (u1, v0), (u1, v1), True)
            _tri(mb, cloth, a, c, d, (u0, v0), (u1, v1), (u0, v1), True)
    if jag < 0.2:                                                                                         # raised hem cord
        sweep(mb, trim, rings[0], [0.011] * len(rings[0]), 4, caps=(bool(opening), bool(opening)))
    if opening:
        for end in (0, -1): sweep(mb, trim, [r[end] for r in rings], [0.012] * NZ, 5, caps=(True, True))

def hand(mb, mat, wrist, d, s):
    d = _n(d); across = _n(np.cross(d, V(s, 0, 0))); thick = np.cross(across, d)                         # palm faces the thigh
    palm = wrist + d * 0.055
    sweep(mb, mat, [wrist - d * 0.02, wrist + d * 0.02, palm, wrist + d * 0.078], [0.026, 0.032, 0.040, 0.034], 8, caps=(False, True), flat=0.48)
    if Q < 0.7:
        sweep(mb, mat, [wrist + d * 0.070, wrist + d * 0.115, wrist + d * 0.150], [0.032, 0.024, 0.008], 6, flat=0.5); return
    for k in range(4):
        off = across * (-0.028 + 0.0188 * k); ln = (0.068, 0.080, 0.076, 0.058)[k]
        base = wrist + d * 0.074 + off
        mid = base + d * ln * 0.55 + off * 0.12 - V(s * 0.006, 0, 0)
        tip = mid + d * ln * 0.45 - V(s * 0.016, 0, 0)
        sweep(mb, mat, [base, mid, tip], [0.0100, 0.0088, 0.0050], 5)
    tb = wrist + d * 0.030 + across * 0.030 * (1 if across[1] > 0 else -1)
    fwd = across * (1 if across[1] > 0 else -1)
    sweep(mb, mat, [tb, tb + d * 0.030 + fwd * 0.024, tb + d * 0.064 + fwd * 0.026], [0.016, 0.011, 0.006], 5)

def arms(mb, v, o):
    cloth, skin, trim = "%s_cloth" % v, "%s_skin" % v, "%s_trim" % v
    flare = o.get("flare", True)
    for s in (-1, 1):
        sh, m1, el, m2, wr, hd = arm_points(s)
        if flare:
            sweep(mb, cloth, [sh, m1, el, m2, wr], [0.070, 0.075, 0.056, 0.064, 0.094], 14, 0.1, 0.75, caps=(True, False), two=True)
            d = _n(wr - m2); u = _n(np.cross(d, V(0, 1, 0))); w = np.cross(d, u)
            rim = [wr + (u * math.cos(a) + w * math.sin(a)) * 0.095 for a in np.linspace(0, 2 * PI, 17)]
            sweep(mb, trim, rim, [0.007] * 17, 4, caps=(False, False))
            sweep(mb, skin, [el, m2, wr, wr + d * 0.02], [0.034, 0.030, 0.026, 0.026], 8, caps=(False, False))
        else:
            sweep(mb, cloth, [sh, m1, el, m2, wr], [0.068, 0.066, 0.052, 0.046, 0.036], 12, 0.1, 0.75, caps=(True, False))
        hand(mb, skin, wr, hd, s)

def armor(mb, v, o):
    trim, glow, cloth = "%s_trim" % v, "%s_glow" % v, "%s_cloth" % v
    loft(mb, trim, [(1.07, 0.178, 0.142), (1.15, 0.190, 0.158), (1.26, 0.232, 0.184), (1.34, 0.248, 0.172), (1.41, 0.240, 0.138), (1.45, 0.150, 0.112)], 20, 0.2, 0.8)
    sweep(mb, trim, [(0, 0.150, 1.09), (0, 0.172, 1.16), (0, 0.194, 1.26), (0, 0.180, 1.34), (0, 0.142, 1.42)], [0.006, 0.010, 0.012, 0.010, 0.006], 5, caps=(True, True))
    gem(mb, glow, (0, 0.196, 1.29), 0.034, 0.052, 0.016)
    loft(mb, trim, [(1.43, 0.125, 0.115), (1.49, 0.082, 0.080)], 16, 0.2, 0.8)                           # gorget
    for k in range(3):                                                                                   # layered faulds
        z = 0.98 - 0.065 * k
        loft(mb, trim, [(z - 0.075, 0.215 + 0.022 * k, 0.178 + 0.022 * k), (z, 0.190 + 0.020 * k, 0.154 + 0.020 * k)], 20, 0.2, 0.8)
    for s in (-1, 1):
        for k, (dx, dz, r) in enumerate(((0.0, 0.0, 0.118), (0.035, -0.045, 0.100), (0.062, -0.090, 0.084))):
            c = V(s * (0.268 + dx), 0, 1.415 + dz)
            loft_rows = [(c[2] - 0.035, r, r * 0.95), (c[2] + 0.02, r * 0.86, r * 0.82), (c[2] + 0.055, r * 0.45, r * 0.43)]
            rings = [ring(z, rx, ry, 12, x=c[0]) for z, rx, ry in loft_rows]
            skin_rings(mb, trim, rings, [0.8, 0.5, 0.2], two=True)
            if k == 0: plate(mb, trim, rings[-1], two=False)
        _, _, el, _, wr, _ = arm_points(s)
        sweep(mb, trim, [el, el + (wr - el) * 0.15, el + (wr - el) * 0.8, el + (wr - el) * 0.95], [0.062, 0.058, 0.046, 0.052], 10, caps=(True, False))
        # legs, knee cop and boots, seen through the split skirt
        st = s if P.get("step") else 0
        hip, knee, ankle = V(s * 0.085, 0.01, 0.92), V(s * 0.105, 0.045 + 0.075 * st, 0.50), V(s * 0.118 + s * 0.02 * abs(st), 0.035 + 0.10 * st, 0.09)
        sweep(mb, cloth, [hip, (hip + knee) / 2, knee], [0.078, 0.066, 0.052], 10, caps=(False, False))
        sweep(mb, trim, [knee, knee + (ankle - knee) * 0.3, ankle], [0.060, 0.064, 0.044], 10, caps=(True, False))
        gem(mb, trim, knee + V(0, 0.055, 0), 0.045, 0.065, 0.035)
        sweep(mb, trim, [ankle + V(0, -0.065, -0.035), ankle + V(0, 0.025, -0.030), ankle + V(0, 0.115, -0.050), ankle + V(0, 0.175, -0.068)], [0.052, 0.062, 0.042, 0.014], 8, caps=(True, True), flat=0.85)
        sweep(mb, trim, [ankle + V(0, 0, 0.05), ankle - V(0, 0, 0.06)], [0.050, 0.056], 10, caps=(False, False))

LEG = dict(hip=0.90, knee=0.50, ankle=0.10, x=(0.088, 0.098, 0.104), y=(0.0, 0.035, 0.0))   # bare legs (robe hidden)

def bare_legs(mb, v):
    """Legs + boots for the robe-less variant (worn leg armour hides the robe). Feet sit under the hips."""
    cloth, trim = "%s_cloth" % v, "%s_trim" % v
    loft(mb, cloth, [(0.80, 0.150, 0.118), (0.86, 0.168, 0.128), (0.94, 0.176, 0.136), (1.02, 0.172, 0.137)], 20, cap_bottom=True)
    for s in (-1, 1):
        hip = V(s * LEG["x"][0], LEG["y"][0], LEG["hip"]); knee = V(s * LEG["x"][1], LEG["y"][1], LEG["knee"]); ankle = V(s * LEG["x"][2], LEG["y"][2], LEG["ankle"])
        sweep(mb, cloth, [hip + V(0, 0, 0.05), hip, (hip + knee) / 2, knee, (knee + ankle) / 2, ankle + V(0, 0, 0.04)],
              [0.084, 0.084, 0.072, 0.056, 0.050, 0.044], 10, caps=(False, False))
        sweep(mb, trim, [ankle + V(0, 0, 0.09), ankle + V(0, 0, -0.02)], [0.050, 0.054], 10, caps=(True, False))          # boot shaft
        sweep(mb, trim, [ankle + V(0, -0.065, -0.055), ankle + V(0, 0.025, -0.060), ankle + V(0, 0.115, -0.075), ankle + V(0, 0.170, -0.085)],
              [0.048, 0.058, 0.040, 0.012], 8, caps=(True, True), flat=0.8)

def shoes(mb, v, hem):
    y = hem * 0.92                                                                                       # hem depth: only the toes peek out
    for s in (-1, 1):
        sweep(mb, "%s_trim" % v, [(s * 0.075, y - 0.16, 0.035), (s * 0.085, y - 0.05, 0.032), (s * 0.090, y + 0.015, 0.020), (s * 0.091, y + 0.045, 0.011)],
              [0.032, 0.038, 0.024, 0.005], 8, caps=(True, True), flat=0.65)

def helm(mb, v):
    trim, feat, glow = "%s_trim" % v, "%s_feather" % v, "%s_glow" % v
    loft(mb, trim, [(1.655, 0.118, 0.128), (1.70, 0.124, 0.134), (1.755, 0.114, 0.124), (1.80, 0.080, 0.090), (1.825, 0.028, 0.032)], 18, 0.2, 0.8, cap_top=True)
    for s in (-1, 1):                                                                                    # cheek guards
        plate(mb, trim, [V(s * 0.114, 0.035, 1.66), V(s * 0.086, 0.100, 1.645), V(s * 0.050, 0.108, 1.545), V(s * 0.085, 0.045, 1.53), V(s * 0.112, -0.02, 1.58)])
    sweep(mb, trim, [(0, 0.138, 1.615), (0, 0.140, 1.70), (0, 0.120, 1.775), (0, 0.055, 1.830), (0, -0.04, 1.840), (0, -0.115, 1.795), (0, -0.14, 1.70)],
          [0.008, 0.016, 0.020, 0.024, 0.024, 0.018, 0.006], 6, caps=(True, True), flat=0.45)
    for s in (-1, 1):
        for k in range(4):
            feather(mb, feat, V(s * 0.115, -0.01 - 0.008 * k, 1.705 - 0.012 * k), V(s * 0.55, -0.45, 0.75 - 0.2 * k), 0.27 - 0.035 * k, 0.034)
        gem(mb, glow, (s * 0.096, 0.090, 1.705), 0.014, 0.018, 0.012)

# ------------------------------------------------------------------------------------------------ wings and halos
def feather(mb, mat, base, d, length, width, normal=(0, 1, 0), curl=0.0):
    """Feather lying in the plane facing `normal`, with a raised shaft so it shades as a solid, not a card."""
    d = _n(np.array(d, float)); nrm = np.array(normal, float); nrm = _n(nrm - d * np.dot(nrm, d))
    side = np.cross(nrm, d); base = np.array(base, float)
    st = ((0.0, 0.18, 0.0), (0.12, 0.66, 0.09), (0.38, 0.96, 0.11), (0.66, 1.0, 0.09), (0.86, 0.72, 0.06), (1.0, 0.0, 0.0))
    L, C, R = [], [], []
    for t, w, ridge in st:
        c = base + d * length * t - nrm * curl * length * t * t
        C.append(c + nrm * ridge * width); L.append(c + side * width * w * 0.9); R.append(c - side * width * w * 1.1)
    if Q < 0.7: L, C, R, st = [[a[i] for i in (0, 2, 5)] for a in (L, C, R, st)]
    for i in range(len(st) - 1):
        v0, v1 = 1 - st[i][0], 1 - st[i + 1][0]
        for e, ue in ((L, 0.0), (R, 1.0)):
            _tri(mb, mat, C[i], e[i], e[i + 1], (0.5, v0), (ue, v0), (ue, v1), True)
            _tri(mb, mat, C[i], e[i + 1], C[i + 1], (0.5, v0), (ue, v1), (0.5, v1), True)

def wing(mb, v, side, root, rng, pair=0, scale=1.0, torn=0.0, skeletal=False):
    lift_w, sweep_w = P["wings"][side]
    if pair == 1: lift_w *= -0.6
    feat, trim, glow = "%s_feather" % v, "%s_trim" % v, "%s_glow" % v
    root = np.array(root, float)
    phi_hi, phi_lo = {0: (66, -6), 1: (2, -66), 2: (44, 6)}[pair]
    phi_hi += lift_w; phi_lo += lift_w
    reach = {0: 1.0, 1: 0.82, 2: 0.55}[pair] * scale
    back = {0: -0.30, 1: -0.42, 2: -0.05}[pair] + sweep_w
    lmax = {0: 0.72, 1: 0.60, 2: 0.40}[pair] * scale
    def D(phi, y=back):
        p = math.radians(phi); return _n(V(side * math.cos(p), y * max(0.3, math.cos(p)), math.sin(p)))
    j1 = root + D(phi_hi - 8) * reach * 0.34; j2 = j1 + D(phi_hi - 34) * reach * 0.34
    bez = lambda t: root * (1 - t) ** 2 + j1 * 2 * t * (1 - t) + j2 * t * t                               # leading edge
    if skeletal:
        sweep(mb, trim, [root, (root + j1) / 2, j1, (j1 + j2) / 2, j2], [0.036, 0.022, 0.030, 0.018, 0.024], 8, caps=(False, True))
        for p in (j1, j2): gem(mb, trim, p + V(0, 0.02, 0), 0.040, 0.040, 0.030); gem(mb, glow, p + V(0, 0.045, 0), 0.012, 0.012, 0.010)
        for k, phi in enumerate((phi_hi - 2, phi_hi - 26, phi_hi - 52, phi_hi - 80)):                      # finger bones
            ln = lmax * (0.92 - 0.07 * k)
            m = j2 + D(phi) * ln * 0.45; t = m + D(phi - 16) * ln * 0.5
            sweep(mb, trim, [j2, (j2 + m) / 2, m, (m + t) / 2, t], [0.020, 0.011, 0.016, 0.008, 0.003], 6)
        for k in range(8):                                                                                  # a few feathers still clinging
            a = bez(0.1 + 0.11 * k)
            if rng.rand() < 0.35: continue
            feather(mb, feat, a, D(phi_lo - 8 + rng.uniform(-10, 14)), lmax * rng.uniform(0.45, 0.70), 0.030 * scale, curl=0.08)
        return
    sweep(mb, trim, [bez(t) for t in np.linspace(0, 1, 7)], np.linspace(0.028, 0.012, 7) * max(scale, 0.8), 7, caps=(False, True))
    # flight feathers, then two rows of coverts laid over both faces
    for layer, (count, lf, wf, lift) in enumerate(((S(15, 6) if Q > 0.7 else 8, 1.0, 1.0 / max(Q, 0.6), 0.0), (S(14, 5) if Q > 0.7 else 6, 0.56, 1.05 / max(Q, 0.6), 0.022), (S(13, 0), 0.30, 1.0 / max(Q, 0.6), 0.040))):
        if Q < 0.7 and layer == 2: continue
        faces = (0,) if layer == 0 or Q < 0.7 else (1, -1)
        for face in faces:
            for k in range(count):
                t = k / (count - 1.0)                                                                       # 0 wing tip .. 1 shoulder
                gone = rng.rand() < torn * (1.1 if layer == 0 else 0.55)
                if gone: continue
                base = bez(1 - 0.96 * t) + V(0, face * lift + 0.0035 * k * (layer == 0), -0.006 * layer)
                phi = phi_hi + (phi_lo - phi_hi) * t ** 0.85 + rng.uniform(-2, 2)
                ln = lmax * lf * (1.0 - 0.42 * t + 0.08 * math.sin(PI * t)) * (1 - torn * rng.rand() * (1.3 if layer == 0 else 0.6))
                feather(mb, feat, base, D(phi, back * (1 - 0.3 * layer)), ln, (0.050 - 0.006 * layer) * wf * max(scale, 0.8),
                        normal=(0, -1 if face < 0 else 1, 0), curl=0.05 if layer == 0 else 0.02)

def torus(mb, mat, c, r, thick, seg=40, arc=360.0, start=0.0, tilt=(0, 0), sides=6, beads=0):
    c = V(*c)
    def P(a, k=1.0):
        x, y = r * k * math.cos(a), r * k * math.sin(a)
        return c + V(x, y, x * math.sin(math.radians(tilt[0])) + y * math.sin(math.radians(tilt[1])))
    n = max(3, int(S(seg, 10) * arc / 360.0))
    pts = [P(math.radians(start + arc * i / n)) for i in range(n + 1)]
    closed = arc >= 360.0
    sweep(mb, mat, pts, [thick] * len(pts), sides, caps=(not closed, not closed))
    for i in range(beads if Q > 0.7 else 0):
        a = math.radians(start + arc * (i + 0.5) / beads)
        big = 1.0 if i % 2 == 0 else 0.6
        base = P(a, 1.0); tip = P(a, 1.0 + 0.30 * big); l = P(a - 0.05); rr = P(a + 0.05)
        up = V(0, 0, thick * 0.9)
        for q in ((l + up, tip, rr + up), (rr - up, tip, l - up), (l - up, tip, l + up), (rr + up, tip, rr - up)): plate(mb, mat, list(q))

def build_angel(M, name, variant, cfg, seed=5, statue=False, tex=None, legs=False):
    """legs=True: the variant drawn while leg armour is worn - no robe, modelled legs (same rng stream, same pose)."""
    global P, Q
    P = POSES[variant]; Q = 0.3 if statue else 0.8
    v = tex or variant; o = cfg["opts"]; rng = np.random.RandomState(seed); mb = M.MB(name)
    if legs:
        skirt(M.MB("_discard"), v, o, rng, cfg["hem"], cfg["jag"])      # keeps the rng stream identical to the robed model
    else:
        skirt(mb, v, o, rng, cfg["hem"], cfg["jag"])
    torso(mb, v, o); arms(mb, v, o)
    if o.get("armor"): armor(mb, v, o)
    elif legs: bare_legs(mb, v)
    else: shoes(mb, v, cfg["hem"])
    a = math.radians(P["turn"]); ca, sa = math.cos(a), math.sin(a)
    def turn(p):                                                  # head yaw, fading out down the neck / hair
        w = min(1.0, max(0.0, (p[2] - 1.42) / 0.16))
        c, s = math.cos(a * w), math.sin(a * w)
        return V(p[0] * c - p[1] * s, p[0] * s + p[1] * c, p[2])
    def headgear():
        head(mb, v, o)
        if o.get("hood"): hood(mb, v)
        elif o.get("helm"): helm(mb, v)
        else: hair(mb, v, rng)
    moved(mb, headgear, turn)
    for pair in cfg["pairs"]:
        for side in (-1, 1):
            sk = (variant == "reincarnate" and side == 1)
            root = (side * 0.08, -0.16, {0: 1.36, 1: 1.20, 2: 1.34}[pair])
            if pair == 2: root = (side * 0.08, -0.12, 1.34)
            wing(mb, v, side, root, rng, pair=pair, scale=cfg.get("scale", 1.0),
                 torn=cfg["torn"] * (1.0 if side == 1 else 0.6), skeletal=sk)
    glow = "%s_glow" % v; h = cfg["halo"]
    if h == "double":
        torus(mb, glow, (0, -0.03, 2.00), 0.27, 0.022, beads=16); torus(mb, glow, (0, -0.03, 2.00), 0.19, 0.013)
        torus(mb, glow, (0, -0.03, 2.00), 0.36, 0.010, seg=48, tilt=(12, 4))
    elif h == "broken":
        torus(mb, glow, (0, -0.03, 1.98), 0.26, 0.024, arc=235, start=40, beads=7)
        torus(mb, glow, (0.06, -0.03, 1.93), 0.26, 0.016, arc=70, start=290, tilt=(10, 0))
        for k in range(5):                                                                                 # shards drifting out of the gap
            a = math.radians(285 + 14 * k)
            gem(mb, glow, (0.29 * math.cos(a), -0.03 + 0.29 * math.sin(a), 1.99 + 0.035 * math.sin(k * 2.1)), 0.018, 0.028, 0.012)
    elif h == "ember":
        torus(mb, glow, (0, -0.17, 1.80), 0.30, 0.022, tilt=(0, 70), beads=14); torus(mb, glow, (0, -0.17, 1.80), 0.235, 0.009, tilt=(0, 70))
    else:
        torus(mb, glow, (0, -0.03, 1.98), 0.20, 0.018); torus(mb, glow, (0, -0.03, 1.98), 0.245, 0.007)
    def lean(p):                                                  # feet stay planted, the upper body leans
        w = min(1.0, max(0.0, (p[2] - 0.55) / 0.85)) ** 2
        return V(p[0] + P["lean"][0] * w, p[1] + P["lean"][1] * w, p[2])
    for m, (pos, nrm, _) in mb.sub.items():
        for i in range(0, len(pos), 3):
            a3, b3, c3 = (lean(np.array(q, float)) for q in pos[i:i + 3])
            n = np.cross(b3 - a3, c3 - a3); n = n / (np.linalg.norm(n) + 1e-12)
            pos[i:i + 3] = [a3, b3, c3]; nrm[i:i + 3] = [n, n, n]
    if variant == "sentinel": spear(mb, v)                        # planted on the ground: not leaned
    return mb
