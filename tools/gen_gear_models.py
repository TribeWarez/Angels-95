# Generates every gear mesh and tier atlas:  python tools/gen_gear_models.py [out_dir]  (needs numpy, Pillow)
#
# Look per tier follows gfx/Equipment/UV Maps.jpeg and worn_lvl4_concept.jpeg:
#   tier 1  leather and dull bronze (starter kit)
#   tier 2  "Ironbound"  forged iron & bronze slab: hammered iron, bronze bands and rivets, brown leather, teal gems
#   tier 3  "Enforcer"   tactical olive composite: matte olive plates with chipped edges, webbing, cyan visor / goggles
#   tier 4  "Sovereign"  celestial blue-steel & gold: blue steel panels with cyan inlays, gold trim, cyan crystals
# Each atlas is 1024x512: 8 x 4 cells of 128 px, every cell painted as a self-contained panel (bevelled rim, rivets,
# wear). Worn armour is built from lofted, overlapping plates (M.loft / M.dome / M.blade) whose panels each map onto a
# whole cell, so rims and rivets fall on plate edges; normals are smoothed below 50 degrees, edges stay crisp.
# Worn parts ("<name>_worn.obj") are authored in a unit box (about [-.5,.5]), +Z front; Source/Renderer/GearRender.hpp
# places that box on each roster character.
import numpy as np, math, os, random, sys
from PIL import Image

OUT = sys.argv[1] if len(sys.argv) > 1 else 'GameData/Global/Gear'
os.makedirs(OUT, exist_ok=True)

# ------------------------------------------------------------------------------------------------ atlas
ATW, ATH, CELL, PAD = 1024, 512, 128, 3
CELLS = ['metal', 'dark', 'trim', 'leather', 'glow', 'mail', 'glass', 'liquid',
         'cork', 'leafa', 'leafb', 'leafc', 'leafd', 'stem', 'crystal', 'ruby',
         'strap', 'accent', 'emblem', 'visor', 'stripe', 'plate']
C = {n: i for i, n in enumerate(CELLS)}
COMMON = {'glass': (120, 165, 170), 'liquid': (40, 120, 100), 'cork': (130, 96, 58), 'leafa': (170, 70, 150), 'leafb': (70, 190, 170),
          'leafc': (200, 170, 70), 'leafd': (90, 110, 200), 'stem': (70, 90, 60), 'ruby': (150, 28, 44)}
TIER = {
    1: dict(metal=(112, 96, 80), dark=(62, 52, 46), trim=(150, 106, 60), leather=(98, 66, 40), glow=(214, 168, 90), mail=(84, 78, 72),
            crystal=(160, 156, 140), strap=(84, 58, 36), accent=(150, 106, 60), inlay=(214, 168, 90)),
    2: dict(metal=(128, 131, 138), dark=(66, 68, 76), trim=(166, 118, 60), leather=(104, 68, 40), glow=(80, 224, 200), mail=(96, 100, 108),
            crystal=(80, 214, 196), strap=(96, 62, 36), accent=(166, 118, 60), inlay=(80, 224, 200)),
    3: dict(metal=(96, 108, 72), dark=(52, 60, 44), trim=(150, 146, 116), leather=(98, 86, 58), glow=(90, 232, 214), mail=(84, 96, 64),
            crystal=(90, 228, 210), strap=(82, 90, 60), accent=(118, 124, 104), inlay=(90, 232, 214)),
    4: dict(metal=(72, 102, 124), dark=(30, 42, 62), trim=(214, 172, 84), leather=(40, 42, 62), glow=(120, 236, 255), mail=(60, 86, 110),
            crystal=(170, 226, 245), strap=(38, 40, 60), accent=(214, 172, 84), inlay=(110, 230, 255)),
}

def vnoise(rng, n, g):
    return np.array(Image.fromarray((rng.random((g, g)) * 255).astype(np.uint8)).resize((n, n), Image.BICUBIC), float) / 255 - 0.5

def disk(xx, yy, x, y, r): return np.hypot(xx - x, yy - y) < r

def paint_cell(name, t, rng):
    """Returns an RGB float image (0..255) for one 128 px cell."""
    n = CELL; P = {**COMMON, **TIER[t]}
    yy, xx = np.mgrid[0:n, 0:n].astype(float)
    edge = np.minimum(np.minimum(xx, n - 1 - xx), np.minimum(yy, n - 1 - yy))
    low = vnoise(rng, n, 6); mid = vnoise(rng, n, 16); hi = vnoise(rng, n, 48)
    grain = rng.random((n, n)) - 0.5
    col = lambda k: np.array(P[k], float)
    def shade_of(base, s): return base[None, None, :] * s[..., None]

    def panel(base_key, rim=True, rivets=True, wear=1.0):
        base = col(base_key)
        s = 1.12 - 0.30 * (yy / n) + low * 0.30 + mid * 0.16 + grain * 0.06
        if t == 2:                                                   # hammered: dents
            for _ in range(40):
                x, y, r = rng.integers(6, n - 6), rng.integers(6, n - 6), rng.integers(3, 8)
                d = np.hypot(xx - x, yy - y) / r; m = d < 1
                s[m] *= 0.92 + 0.16 * (xx[m] - x + yy[m] - y < 0)
        if t == 3:                                                   # matte composite: flatter, panel line
            s = 1.0 - 0.15 * (yy / n) + low * 0.18 + hi * 0.10
            s[np.abs(yy - n * 0.62) < 1] *= 0.7
        if t == 4:                                                   # brushed blue steel
            s = 1.12 - 0.32 * (yy / n) + low * 0.22 + vnoise(rng, n, 64)[:, :1].repeat(n, 1) * 0.0 + (np.sin(yy * 0.9) * 0.02) + grain * 0.04
        img = shade_of(base, s)
        if rim:
            img[edge <= 4] *= 0.62                                   # bevel: dark rim, lit inner line
            img[(edge > 4) & (edge <= 6)] *= 1.28
            if t == 4:                                               # gold edging
                gm = (edge > 1) & (edge <= 4)
                img[gm] = col('trim')[None, :] * (1.0 + 0.25 * (yy[gm] < n / 2))[:, None]
            if t == 2 and base_key != 'trim':                        # bronze band on the top edge
                bm = (yy > 6) & (yy < 16) & (edge > 4)
                img[bm] = col('trim') * (1.05 + mid[bm] * 0.4)[:, None]
        if rivets:
            rc = col('trim') if t in (2, 4) else col(base_key) * 1.25
            step = 32 if t != 3 else 64
            pts = [(x, 10) for x in range(10, n, step)] + [(x, n - 11) for x in range(10, n, step)]
            if t == 3: pts = [(12, 12), (n - 13, 12), (12, n - 13), (n - 13, n - 13)]
            for x, y in pts:
                m = disk(xx, yy, x, y, 3.2 if t != 3 else 3.6)
                img[m] = rc * 1.15; img[disk(xx, yy, x - 1, y - 1, 1.3)] = np.minimum(rc * 1.7, 255)
                img[disk(xx, yy, x + 1.5, y + 2.5, 2.2) & ~m] *= 0.6
        # wear: scratches (t2/t4) or paint chips (t3)
        if t == 3:
            chips = (np.abs(hi) > 0.36) & (edge < 18)
            img[chips] = col('trim') * 0.95
        else:
            for _ in range(int(10 * wear)):
                x, y = rng.integers(8, n - 30), rng.integers(8, n - 8); L = rng.integers(6, 22); k = rng.uniform(-0.5, 0.5)
                for i in range(L):
                    py = int(y + i * k)
                    if 0 <= py < n: img[py, x + i] = np.minimum(img[py, x + i] * 1.35, 255)
        return img

    if name in ('metal', 'dark', 'accent', 'plate'):
        img = panel(name if name != 'plate' else 'metal', rim=True, rivets=(name != 'plate'))
        if name == 'plate' and t == 4:                               # large panel: faint inner cyan line
            m = (np.abs(edge - 14) < 1.0); img[m] = img[m] * 0.5 + col('inlay') * 0.5
        if name == 'plate' and t == 2:
            for y in (40, 88): img[np.abs(yy - y) < 1.5] *= 0.75
        return img
    if name == 'stripe':                                             # plate with a vertical inlay (worn concept: cyan lines)
        img = panel('metal', rim=True, rivets=False)
        w = 5 if t >= 3 else 7
        m = np.abs(xx - n / 2) < w
        if t == 2: img[m] = col('trim') * (1.05 + mid[m] * 0.3)[:, None]
        elif t == 1: img[m] = col('leather')
        else:
            g = col('inlay'); img[m] = g * (0.85 + 0.3 * (np.abs(xx[m] - n / 2) < w * 0.45))[:, None]
            img[(np.abs(xx - n / 2) >= w) & (np.abs(xx - n / 2) < w + 2) & (edge > 4)] *= 0.55
        return img
    if name == 'trim':
        base = col('trim')
        s = 1.1 - 0.3 * (yy / n) + low * 0.25 + mid * 0.2 + grain * 0.06
        img = shade_of(base, s)
        img[edge <= 3] *= 0.6
        if t in (2, 4):                                              # engraved grooves + rivets
            for y in (n * 0.3, n * 0.7): img[np.abs(yy - y) < 1.2] *= 0.6
            for x in range(16, n, 32):
                img[disk(xx, yy, x, n / 2, 4)] = np.minimum(base * 1.4, 255)
            if t == 4:
                m = (np.abs(((xx + yy) % 24) - 12) < 1) & (np.abs(yy - n / 2) < n * 0.18); img[m] *= 0.7
        return img
    if name in ('leather', 'strap'):
        base = col('leather' if name == 'leather' else 'strap')
        s = 1.05 - 0.2 * (yy / n) + low * 0.3 + hi * 0.18 + grain * 0.12
        img = shade_of(base, s)
        img[edge <= 2] *= 0.6
        st = (np.abs(edge - 8) < 1.0) & (((xx + yy) // 4) % 2 == 0)
        img[st] = np.minimum(base * 1.7, 255)                         # stitching
        if name == 'strap' and t == 3:                               # MOLLE webbing: rows of slots
            for y in range(20, n - 10, 22):
                img[(np.abs(yy - y) < 3) & (edge > 10) & ((xx // 16) % 2 == 0)] *= 0.55
        if name == 'strap' and t == 4:
            for x in range(16, n, 32): img[disk(xx, yy, x, n / 2, 4.5)] = col('trim') * 1.1
        if name == 'strap' and t == 2:
            img[(np.abs(xx - n / 2) < 14) & (np.abs(yy - n / 2) < 18) & ~((np.abs(xx - n / 2) < 9) & (np.abs(yy - n / 2) < 13))] = col('trim') * 1.1
        return img
    if name == 'mail':
        base = col('mail')
        if t <= 2:                                                   # riveted rings
            cx = (xx % 8) - 4; cy = (yy % 6) - 3 + 0.0
            off = ((yy // 6) % 2) * 4; cx = ((xx + off) % 8) - 4
            ringm = np.abs(np.hypot(cx, cy * 1.3) - 2.6) < 1.1
            s = np.where(ringm, 1.25 + mid * 0.3, 0.45)
        elif t == 3:                                                 # composite slats
            s = 1.0 + 0.25 * np.cos((yy % 16) / 16 * 2 * math.pi) + low * 0.2; s[(yy % 16) < 2] *= 0.5
        else:                                                        # blue scale mail
            off = ((yy // 12) % 2) * 8; cx = ((xx + off) % 16) - 8; cy = (yy % 12)
            sc = np.hypot(cx, cy * 1.1) < 9
            s = np.where(sc, 1.25 - cy / 16, 0.5) + low * 0.2
        img = shade_of(base, s)
        if t == 4: img[(np.abs(np.hypot(((xx + ((yy // 12) % 2) * 8) % 16) - 8, (yy % 12) * 1.1) - 8.5) < 0.8)] = col('trim') * 0.8
        img[edge <= 2] *= 0.6
        return img
    if name == 'emblem':                                             # chest centrepiece
        img = panel('accent' if t != 3 else 'metal', rim=True, rivets=False)
        cx, cy = xx - n / 2, yy - n / 2
        dia = np.abs(cx) * 1.25 + np.abs(cy)
        if t == 1:
            img[np.hypot(cx, cy) < 30] = col('trim') * (1.2 - np.hypot(cx, cy)[np.hypot(cx, cy) < 30] / 60)[:, None]
        elif t == 2:
            m = (np.abs(cx) < 10) | (np.abs(cy) < 10); m &= (np.abs(cx) < 44) & (np.abs(cy) < 44)
            img[m] = col('trim') * (1.0 + mid[m] * 0.4)[:, None]
            img[dia < 14] = col('glow') * 1.0
        elif t == 3:                                                 # hex badge with a cyan core
            hexd = np.maximum(np.abs(cx) * 0.866 + np.abs(cy) * 0.5, np.abs(cy))
            img[(hexd < 40) & (hexd > 32)] = col('trim') * 0.9
            img[hexd < 22] = col('glow') * (1.25 - hexd[hexd < 22] / 40)[:, None]
            img[(np.abs(cx) < 2) & (hexd < 22)] *= 0.6
        else:                                                        # gold square with a cyan diamond
            img[(dia < 46) & (dia > 40)] = col('trim') * 1.2
            m = dia < 34
            img[m] = col('glow') * (1.35 - dia[m] / 50 + (cx[m] < 0) * 0.15)[:, None]
            img[(np.abs(cx) < 1.5) & m] = np.minimum(col('glow') * 1.6, 255)
        return np.clip(img, 0, 255)
    if name == 'visor':
        base = col('dark')
        if t == 1: return shade_of(base, 0.5 + low * 0.2)
        if t == 2:
            img = shade_of(base, 0.9 + low * 0.2); img[np.abs(yy - n / 2) < 10] *= 0.25; return img
        g = col('glow')
        s = 0.75 + 0.45 * (1 - np.abs(yy - n / 2) / (n / 2)) + low * 0.2
        img = shade_of(g, s)
        if t == 3: img[(xx + yy) % 32 < 3] = np.minimum(g * 1.6, 255)        # lens glint
        img[edge <= 3] = col('dark') * 0.6
        return img
    if name in ('glow', 'crystal', 'ruby', 'glass', 'liquid'):
        base = col(name)
        r = np.hypot(xx - 52, yy - 44) / 80
        s = 1.55 - r * 0.85 + low * 0.25
        if name in ('crystal', 'glow', 'ruby'):                       # facets
            s += 0.18 * (np.sign((xx - n / 2) * (yy - n / 2)))
        return shade_of(base, s)
    base = col(name)                                                 # cork, leaves, stem
    return shade_of(base, 1.15 - 0.4 * (yy / n) + low * 0.4 + grain * 0.15)

def atlas(t):
    rng = np.random.default_rng(10 + t)
    a = np.zeros((ATH, ATW, 4), np.uint8); a[..., 3] = 255
    for name, i in C.items():
        img = np.clip(paint_cell(name, t, rng), 0, 255)
        x0, y0 = (i % 8) * CELL, (i // 8) * CELL
        a[y0:y0 + CELL, x0:x0 + CELL, :3] = img.astype(np.uint8)
    Image.fromarray(a).save(f'{OUT}/gear_t{t}.png')

# ------------------------------------------------------------------------------------------------ geometry
class M:
    """Faces: (cell, [points], uv or None). uv = per-point (u, v) inside the cell, 0..1; None = planar projection."""
    def __init__(s): s.f = []
    def poly(s, cell, pts, uv=None): s.f.append((C[cell], [np.array(p, float) for p in pts], uv))
    # ---- legacy primitives (utility items, small parts) ----
    def hull(s, cell, top, bot, caps=True, inner=False, cells=None):
        n = len(top)
        for i in range(n):
            j = (i + 1) % n
            q = [bot[i], bot[j], top[j], top[i]]
            s.poly(cells(i) if cells else cell, q)
            if inner: s.poly('dark', q[::-1])
        if caps: s.poly(cell, list(top)); s.poly(cell, list(bot)[::-1])
    def tube(s, cell, y0, y1, r0, r1, n=8, c=(0, 0), c1=None, caps=False, inner=True, start=None, cells=None):
        c1 = c if c1 is None else c1
        st = math.pi / n if start is None else start
        def ring(y, r, cc): return [(cc[0] + r[0] * math.sin(st + 2 * math.pi * i / n), y, cc[1] + r[1] * math.cos(st + 2 * math.pi * i / n)) for i in range(n)]
        s.hull(cell, ring(y1, r1, c1), ring(y0, r0, c), caps, inner and not caps, cells)
    def box(s, cell, c, size, taper=1.0, front=None):
        x, y, z = c; w, h, d = [v / 2 for v in size]
        def r(yy, k): return [(x - w * k, yy, z + d * k), (x + w * k, yy, z + d * k), (x + w * k, yy, z - d * k), (x - w * k, yy, z - d * k)]
        s.hull(cell, r(y + h, taper), r(y - h, 1.0), cells=(lambda i: front if i == 0 else cell) if front else None)
    def gem(s, cell, c, size, sides=4):
        x, y, z = c; w, h, d = [v / 2 for v in size]
        e = [(x + w * math.sin(2 * math.pi * i / sides), y, z + d * math.cos(2 * math.pi * i / sides)) for i in range(sides)]
        for i in range(sides):
            j = (i + 1) % sides
            s.poly(cell, [e[i], e[j], (x, y + h, z)]); s.poly(cell, [e[j], e[i], (x, y - h, z)])
    # ---- sculpted primitives ----
    def loft(s, cell, rows, n=16, arc=None, cells=None, pu=4, pv=1, mod=None, caps=(False, False), thick=0.035, edge=None):
        """Surface through elliptic rings. rows: (y, rx, rz[, cx, cz]) bottom to top. Angle 0 = front (+Z), +90 = +X.
        arc=None: closed (panels centred on the front); arc=(deg0, deg1): an open shell with thickness `thick`.
        Each of the pu x pv panels maps onto the whole cell, so rims and rivets land on plate edges.
        mod(a, y, i) -> radial factor (ridges, bulges). cells(k): cell for panel k (0 = front)."""
        closed = arc is None
        a0, a1 = (-math.pi / pu, 2 * math.pi - math.pi / pu) if closed else (math.radians(arc[0]), math.radians(arc[1]))
        rows = [tuple(r) + (0.0, 0.0)[len(r) - 3:] if len(r) < 5 else tuple(r) for r in rows]
        def P(i, j, inset=0.0):
            y, rx, rz, cx, cz = rows[i]
            a = a0 + (a1 - a0) * j / n
            k = mod(a, y, i) if mod else 1.0
            return (cx + max(rx * k - inset, 0.0) * math.sin(a), y, cz + max(rz * k - inset, 0.0) * math.cos(a))
        nr = len(rows); per = n / pu
        ys = [r[0] for r in rows]
        groups = [min(pv - 1, int(pv * i / max(nr - 1, 1))) for i in range(nr)]
        def V(i, g):
            idx = [k for k in range(nr) if groups[k] == g or (k > 0 and groups[k - 1] == g and groups[k] != g)]
            lo, hi = ys[min(idx)], ys[max(idx)]
            return (ys[i] - lo) / max(hi - lo, 1e-9)
        for i in range(nr - 1):
            g = groups[i]
            for j in range(n):
                k = int(j // per); u0 = (j - k * per) / per; u1 = (j + 1 - k * per) / per
                c = cells(k) if cells else cell
                q = [P(i, j), P(i, j + 1), P(i + 1, j + 1), P(i + 1, j)]
                uv = [(u0, V(i, g)), (u1, V(i, g)), (u1, V(i + 1, g)), (u0, V(i + 1, g))]
                s.poly(c, q, uv)
                if not closed:
                    qi = [P(i, j, thick), P(i, j + 1, thick), P(i + 1, j + 1, thick), P(i + 1, j, thick)]
                    s.poly('dark', qi[::-1])
        if not closed:                                   # rims: top, bottom, both sides
            ec = edge or cell
            for i in (0, nr - 1):
                for j in range(n):
                    o0, o1, i0, i1 = P(i, j), P(i, j + 1), P(i, j, thick), P(i, j + 1, thick)
                    s.poly(ec, [o0, i0, i1, o1] if i == 0 else [o1, i1, i0, o0])
            for j in (0, n):
                for i in range(nr - 1):
                    o0, o1, i0, i1 = P(i, j), P(i + 1, j), P(i, j, thick), P(i + 1, j, thick)
                    s.poly(ec, [o0, o1, i1, i0] if j == 0 else [i0, i1, o1, o0])
        for on, i, flip in ((caps[0], 0, True), (caps[1], nr - 1, False)):
            if not on: continue
            ring = [P(i, j) for j in range(n if closed else n + 1)]
            ctr = np.mean(np.array(ring), 0)
            for j in range(len(ring) - (0 if closed else 1)):
                a, b = ring[j], ring[(j + 1) % len(ring)]
                s.poly(cell, [ctr, b, a] if flip else [ctr, a, b])
    def dome(s, cell, y0, ry, rx, rz, n=16, rows=5, c=(0, 0), mod=None, cells=None, pu=4):
        R = [(y0 + ry * math.sin(math.pi / 2 * k / rows), rx * max(math.cos(math.pi / 2 * k / rows), 0.02), rz * max(math.cos(math.pi / 2 * k / rows), 0.02), c[0], c[1]) for k in range(rows + 1)]
        s.loft(cell, R, n, mod=mod, cells=cells, pu=pu, caps=(False, True))
    def blade(s, cell, pts2d, depth, bevel=0.35):
        """A flat plate with chamfered edges, lying in the XY plane (front face +Z). pts2d: convex outline."""
        P2 = np.array(pts2d, float); c = P2.mean(0)
        inner = c + (P2 - c) * (1 - bevel * 0.25)
        f = [(x, y, depth / 2) for x, y in inner]; b = [(x, y, -depth / 2) for x, y in inner]
        o = [(x, y, 0.0) for x, y in P2]
        s.poly(cell, f); s.poly(cell, b[::-1])
        n = len(P2)
        for i in range(n):
            j = (i + 1) % n
            s.poly(cell, [o[i], o[j], f[j], f[i]]); s.poly(cell, [o[j], o[i], b[i], b[j]])
    def add(s, o, off=(0, 0, 0), scale=(1, 1, 1), rz=0.0, ry=0.0, rx=0.0):
        a, b, c = math.radians(rz), math.radians(ry), math.radians(rx)
        Rz = np.array([[math.cos(a), -math.sin(a), 0], [math.sin(a), math.cos(a), 0], [0, 0, 1]])
        Ry = np.array([[math.cos(b), 0, math.sin(b)], [0, 1, 0], [-math.sin(b), 0, math.cos(b)]])
        Rx = np.array([[1, 0, 0], [0, math.cos(c), -math.sin(c)], [0, math.sin(c), math.cos(c)]])
        R = Ry @ Rz @ Rx; sc = np.array(scale, float)
        flip = np.prod(np.sign(sc)) < 0                  # mirrored: keep faces pointing out
        for cell, p, uv in o.f:
            q = [R @ (v * sc) + off for v in p]
            if flip: q = q[::-1]; uv = uv[::-1] if uv else uv
            s.f.append((cell, q, uv))
        return s
    def fit(s, maxdim):
        P = np.vstack([p for _, pl, _ in s.f for p in pl]); mn, mx = P.min(0), P.max(0)
        k = maxdim / (mx - mn).max(); ctr = (mn + mx) / 2
        o = M(); o.f = [(c, [(q - ctr) * k for q in p], uv) for c, p, uv in s.f]; return o
    def write(s, path, smooth_deg=50.0):
        faces = []
        for cell, p, uv in s.f:
            nrm = np.zeros(3)
            for i in range(len(p)): nrm += np.cross(p[i], p[(i + 1) % len(p)])   # Newell
            L = np.linalg.norm(nrm)
            if L < 1e-12: continue
            faces.append((cell, p, uv, nrm / L))
        # smooth normals across faces that share a corner and meet at less than smooth_deg
        key = lambda q: (round(q[0], 4), round(q[1], 4), round(q[2], 4))
        at = {}
        for fi, (_, p, _, nrm) in enumerate(faces):
            for q in p: at.setdefault(key(q), []).append(nrm)
        cs = math.cos(math.radians(smooth_deg))
        V = []; T = []; N = []; F = []
        for cell, p, uv, nrm in faces:
            if uv is None:
                ax = int(np.argmax(abs(nrm))); u, v = [i for i in range(3) if i != ax]
                if ax == 0: u, v = 2, 1
                pr = np.array([[q[u], q[v]] for q in p]); mn = pr.min(0); ex = np.maximum(pr.max(0) - mn, 1e-9)
                uv = [tuple(t) for t in (pr - mn) / ex]
            cx, cy = cell % 8, cell // 8
            idx = []
            for q, t in zip(p, uv):
                acc = np.zeros(3)
                for m_ in at[key(q)]:
                    if np.dot(m_, nrm) > cs: acc += m_
                n_ = acc / (np.linalg.norm(acc) + 1e-12)
                tu, tv = min(max(t[0], 0.0), 1.0), min(max(t[1], 0.0), 1.0)
                px = cx * CELL + PAD + tu * (CELL - 2 * PAD); py = cy * CELL + PAD + (1 - tv) * (CELL - 2 * PAD)
                V.append(q); T.append((px / ATW, 1 - py / ATH)); N.append(n_); idx.append(len(V))
            for i in range(1, len(idx) - 1): F.append((idx[0], idx[i], idx[i + 1]))
        with open(path, 'w') as f:
            f.write('# Angels95 gear (tools/gen_gear_models.py)\n')
            for v in V: f.write('v %.4f %.4f %.4f\n' % tuple(v))
            for t in T: f.write('vt %.4f %.4f\n' % t)
            for n in N: f.write('vn %.3f %.3f %.3f\n' % tuple(n))
            for tri in F: f.write('f ' + ' '.join(f'{i}/{i}/{i}' for i in tri) + '\n')
        return len(F)

# ------------------------------------------------------------------------------------------------ shape helpers
def keel(amount=0.06, width=6, bulge=0.0, ylo=-9, yhi=9):
    """Radial modifier: a ridge down the front (amount, sharper with width) plus optional chest bulges either side."""
    def f(a, y, i):
        k = 1.0 + amount * max(0.0, math.cos(a)) ** width
        if bulge and ylo <= y <= yhi:
            k += bulge * math.exp(-((abs(math.sin(a)) - 0.5) / 0.28) ** 2) * max(0.0, math.cos(a))
        return k
    return f

def lame(m, cell, y, h, rx, rz, arc=(-120, 120), n=12, rim='trim', flare=0.03, pu=1):
    """One overlapping plate band: an open shell, slightly flared at the bottom, rimmed."""
    m.loft(cell, [(y - h / 2, rx + flare, rz + flare), (y + h / 2, rx, rz)], n, arc=arc, pu=pu, edge=rim, thick=0.03)

def body_cell(t): return 'leather' if t == 1 else 'metal'

# ------------------------------------------------------------------------------------------------ worn parts (unit box, +Z front)
def chest(t, heavy):
    m = M(); body = body_cell(t)
    front = {1: 'leather', 2: 'plate', 3: 'metal', 4: 'plate'}[t]
    cells = lambda k: front if k == 0 else body
    rows = [(-.50, .41, .40), (-.30, .43, .42), (-.06, .48, .47), (.14, .52, .52), (.30, .54, .52), (.40, .52, .46), (.48, .40, .34), (.55, .26, .24)]
    m.loft(body, rows, 24, cells=cells, mod=keel(.05, 8, .05 if t != 3 else 0.0, -.1, .4), pv=1)
    m.loft('trim', [(.53, .28, .26), (.60, .24, .22), (.64, .23, .21)], 16)               # collar
    m.loft('dark', [(.47, .41, .35), (.55, .27, .25)], 16)
    # abdomen: three overlapping faulds, each with a rim
    for k, y in enumerate((-.24, -.36, -.48)):
        lame(m, {1: 'leather', 2: 'metal', 3: 'mail', 4: 'metal'}[t], y, .14, .45 + .012 * k, .44 + .012 * k, arc=(-150, 150), n=16,
             rim='trim' if t in (2, 4) else 'dark', flare=.025)
    if t == 3:                                                                          # webbing, pouches, badge
        for sx in (-1, 1):
            m.loft('strap', [(-.05, .06, .03, sx * .2, .52), (.45, .06, .03, sx * .2, .52)], 6)
            p = M(); p.loft('strap', [(-.1, .11, .07), (.1, .11, .07), (.14, .09, .06)], 8, caps=(True, True)); p.loft('trim', [(.1, .115, .075), (.13, .115, .075)], 8)
            m.add(p, (sx * .2, -.2, .5))
        m.loft('emblem', [(.08, .15, .04, 0, .5), (.32, .15, .04, 0, .5)], 6, caps=(True, True), pu=1)
    elif t >= 2:
        m.loft('trim', [(.06, .2, .05, 0, .5), (.34, .2, .05, 0, .5)], 8, caps=(True, True))   # emblem frame
        m.loft('emblem', [(.08, .17, .05, 0, .52), (.32, .17, .05, 0, .52)], 8, caps=(False, True), pu=1)
    if t == 2:
        m.loft('trim', [(-.04, .49, .48), (.04, .49, .48)], 24)                         # bronze waist band
    if t >= 2: m.gem('glow', (0, .2, .6), (.16, .2, .1), 6)
    if t == 4:
        for sx in (-1, 1):
            m.loft('stripe', [(-.15, .05, .03, sx * .3, .45), (.25, .05, .03, sx * .3, .47)], 6, pu=1)
    big = 1.0 if heavy else .72
    for sx in (-1, 1):
        if t == 1 and not heavy: break
        p = M()
        p.dome(body, -.02, .19, .26, .3, 14, 4, cells=lambda k: body)                    # cap
        p.loft('trim', [(-.06, .27, .31), (-.02, .265, .305)], 14)
        lame(p, body, -.11, .1, .27, .3, arc=(-160, 160), n=14, rim='trim' if t != 3 else 'dark')
        lame(p, body, -.20, .1, .28, .31, arc=(-150, 150), n=14, rim='trim' if t != 3 else 'dark')
        if heavy and t >= 3: lame(p, 'trim', -.29, .08, .29, .32, arc=(-140, 140), n=14, rim='dark')
        m.add(p, (sx * (.56 + .05 * big), .40, 0), (big, big + .1, big), -sx * 18)
    if heavy:
        m.loft('dark', [(.5, .32, .31), (.62, .3, .29), (.74, .26, .25)], 16)            # gorget
        m.loft('trim', [(.72, .27, .26), (.76, .26, .25)], 16)
        cape = M(); cape.loft('leather', [(-.5, .5, .5), (.45, .44, .44)], 10, arc=(130, 230), pu=1)
        m.add(cape, (0, 0, 0))
    return m

def helm(t):
    m = M(); body = body_cell(t)
    if t == 1:                                                                         # padded leather cap, bronze band
        m.dome(body, .0, .5, .56, .6, 16, 5)
        m.loft(body, [(-.3, .55, .58), (.0, .56, .6)], 16, arc=(40, 320), pu=2)
        m.loft('trim', [(.06, .575, .615), (.14, .56, .6)], 16)
        return m
    if t == 2:                                                                         # spangenhelm with nasal and cheek plates
        ribs = lambda a, y, i: 1.0 + 0.035 * max(0.0, math.cos(2 * a)) ** 12
        m.dome(body, .05, .55, .57, .6, 16, 6, mod=ribs)
        for k in range(4):                                                             # bronze ribs
            p = M(); p.loft('trim', [(.05 + .53 * math.sin(math.pi / 2 * q / 6), .03, .03, 0, .6 * math.cos(math.pi / 2 * q / 6) + .01) for q in range(6)], 4)
            m.add(p, (0, 0, 0), ry=90 * k + 45)
        m.loft(body, [(-.32, .55, .58), (.05, .575, .605)], 16, arc=(45, 315), pu=2, edge='trim')   # open face
        m.loft('trim', [(.0, .6, .63), (.12, .59, .62)], 16)
        nasal = M(); nasal.blade('trim', [(-.05, .14), (.05, .14), (.06, -.2), (0, -.3), (-.06, -.2)], .05)
        m.add(nasal, (0, 0, .62))
        for sx in (-1, 1):
            ch = M(); ch.loft(body, [(-.36, .2, .2), (-.02, .22, .22)], 6, arc=(-35, 35), pu=1, edge='trim')
            m.add(ch, (sx * .37, 0, .3), ry=sx * 55)
        m.gem('glow', (0, .2, .63), (.12, .14, .08), 6)
        return m
    if t == 3:                                                                         # tactical helmet
        m.dome(body, .0, .58, .6, .64, 18, 6)
        m.loft(body, [(-.26, .58, .6), (.0, .6, .64)], 18, arc=(55, 305), pu=2, edge='dark')
        m.loft('dark', [(-.04, .615, .655), (.04, .615, .655)], 18, arc=(50, 310))
        m.loft('visor', [(-.24, .64, .66), (.05, .63, .66), (.12, .6, .64)], 12, arc=(-62, 62), pu=1, edge='dark', thick=.04)
        m.loft('trim', [(.12, .62, .655), (.17, .61, .65)], 12, arc=(-64, 64), edge='dark')
        for sx in (-1, 1):
            cup = M(); cup.loft('dark', [(-.16, .15, .15), (.0, .16, .16), (.08, .14, .14)], 12, caps=(True, True))
            m.add(cup, (sx * .62, -.08, -.02), rz=sx * 90)
            g = M(); g.loft('visor', [(-.06, .1, .1), (.06, .1, .1)], 10, caps=(False, True)); g.loft('dark', [(-.08, .12, .12), (-.06, .12, .12)], 10)
            m.add(g, (sx * .17, .3, .52), rx=80)
        m.loft('strap', [(.25, .6, .64), (.31, .6, .64)], 18, arc=(-70, 70))
        rail = M(); rail.blade('trim', [(-.08, -.2), (.08, -.2), (.06, .2), (-.06, .2)], .08)
        m.add(rail, (0, .6, .0), rx=-90)
        return m
    # t == 4: closed great helm, keeled face, cyan T-visor, gold wings
    m.dome(body, .08, .5, .56, .6, 18, 6, cells=lambda k: 'plate' if k == 0 else body)
    m.loft(body, [(-.46, .44, .5), (-.3, .52, .58), (-.1, .55, .61), (.08, .56, .6)], 18, mod=keel(.09, 10), cells=lambda k: 'plate' if k == 0 else body)
    m.loft('trim', [(.06, .575, .62), (.14, .57, .615)], 18)
    m.loft('trim', [(-.48, .45, .51), (-.42, .46, .52)], 18)
    m.loft('visor', [(-.02, .57, .63), (.06, .57, .63)], 10, arc=(-58, 58), pu=1, edge='trim', thick=.04)      # eye slit
    m.loft('visor', [(-.3, .56, .66), (-.02, .575, .67)], 2, arc=(-5, 5), pu=1, edge='trim', thick=.05)    # breath slit
    crest = M(); crest.blade('trim', [(-.04, -.5), (.04, -.5), (.05, .3), (0, .42), (-.05, .3)], .06)
    m.add(crest, (0, .42, -.05), rx=-90 + 18)
    for sx in (-1, 1):                                                                 # gold wings: three chamfered blades
        for k in range(3):
            L = .55 - .1 * k
            p = M(); p.blade('trim', [(-.05, 0), (.05, 0), (.07, L * .6), (0, L), (-.04, L * .7)], .05)
            m.add(p, (sx * .56, .12 - .07 * k, -.1 - .09 * k), rz=-sx * (14 + 17 * k), ry=sx * 80)
    m.gem('glow', (0, .3, .62), (.12, .16, .08), 6)
    return m

def boot(t):
    """Greave + sabaton. Unit box: sole at y -0.58, shaft to +0.53, toe toward +Z."""
    m = M(); body = body_cell(t)
    shaft_front = {1: 'leather', 2: 'metal', 3: 'metal', 4: 'stripe'}[t]
    m.loft(body, [(-.32, .36, .3, 0, -.06), (-.05, .38, .33, 0, -.08), (.25, .42, .36, 0, -.1), (.5, .46, .39, 0, -.1)], 16,
           mod=keel(.06 if t >= 2 else 0.0, 8), cells=lambda k: shaft_front if k == 0 else body)
    m.loft('trim', [(.46, .48, .41, 0, -.1), (.54, .47, .4, 0, -.1)], 16)
    # foot: lofted heel-to-toe (built along Y, turned to run along +Z)
    foot = [(-.42, .3, .22), (-.2, .38, .27), (.05, .4, .25), (.3, .36, .19), (.48, .26, .13), (.6, .1, .06)]
    f = M(); f.loft(body, foot, 14, caps=(True, True), pu=2, mod=lambda a, y, i: 1.0 - 0.3 * max(0.0, math.cos(a)))   # +Z here becomes the sole
    m.add(f, (0, -.42, .08), rx=90)
    for k, z in enumerate((.18, .32, .44)):                                            # sabaton lames over the toes
        p = M(); lame(p, 'trim' if t == 4 else body, 0, .1, .39 - .05 * k, .27 - .04 * k, arc=(100, 260), n=10, rim='trim' if t != 3 else 'dark')
        m.add(p, (0, -.38, .08 + z), rx=90)
    m.loft('dark', [(-.6, .36, .3, 0, .08), (-.54, .38, .32, 0, .08)], 14)              # sole rim
    if t >= 2:
        m.gem('glow' if t >= 3 else 'trim', (0, .3, .4), (.14, .16, .08), 6)
    if t == 2: m.loft('strap', [(.0, .395, .345, 0, -.08), (.1, .4, .35, 0, -.08)], 16)
    if t == 3:
        for y in (-.05, .2): m.loft('strap', [(y, .395, .345, 0, -.08), (y + .09, .405, .355, 0, -.08)], 16)
    return m

def leg(t):
    """Cuisse + poleyn: thigh at the top, knee cop at the bottom (unit y -0.46). +Z front."""
    m = M(); body = body_cell(t)
    if t == 1:
        m.loft(body, [(-.5, .36, .36), (.0, .4, .4), (.45, .43, .43)], 14, pu=2)
        for y in (.3, .0, -.3): lame(m, 'leather', y, .08, .41, .41, arc=(-140, 140), n=14, rim='dark')
        return m
    m.loft('mail' if t == 2 else 'dark', [(-.5, .34, .34), (.0, .39, .39), (.45, .42, .42)], 14, pu=2)    # under-layer
    plate = {2: 'metal', 3: 'metal', 4: 'stripe'}[t]
    for k, y in enumerate((.32, .1, -.12)):                                             # three cuisse lames, front + sides
        lame(m, plate if k == 1 else body, y, .25, .44 - .02 * k, .45 - .02 * k, arc=(-115, 115), n=14,
             rim='trim' if t != 3 else 'dark', flare=.03)
    back = M(); back.loft(body, [(-.3, .4, .4), (.42, .43, .43)], 10, arc=(140, 220), pu=1, edge='trim' if t != 3 else 'dark')
    m.add(back, (0, 0, 0))
    knee = M(); knee.dome(body, 0, .13, .24, .22, 12, 4, mod=keel(.12, 6)); m.add(knee, (0, -.46, .3), rx=90)
    for sx in (-1, 1):                                                                 # poleyn side wings
        w = M(); w.blade('trim' if t != 3 else body, [(0, -.14), (.18, -.08), (.2, .1), (0, .14)], .05)
        m.add(w, (sx * .2, -.46, .32), ry=sx * 55, scale=(sx, 1, 1))
    m.gem('glow' if t >= 3 else 'trim', (0, -.46, .44), (.12, .14, .08), 6)
    if t == 3: m.loft('strap', [(.18, .455, .465), (.26, .455, .465)], 14)
    return m

def gaunt(t):
    """Vambrace (cuff at +Y, toward the elbow) and armoured hand (fist toward -Y)."""
    m = M(); body = body_cell(t)
    front = 'stripe' if t == 4 else body
    m.loft(body, [(-.14, .3, .28), (.15, .35, .33), (.42, .42, .4), (.5, .45, .43)], 14, mod=keel(.07 if t >= 2 else 0, 8), cells=lambda k: front if k == 0 else body)
    m.loft('trim', [(.46, .47, .45), (.55, .46, .44)], 14)
    m.loft('dark', [(-.2, .32, .3), (-.12, .32, .3)], 14)
    hand = [(-.58, .2, .12), (-.48, .27, .17), (-.3, .29, .2), (-.16, .27, .2)]
    m.loft(body, hand, 12, caps=(True, False), pu=2)
    for k, y in enumerate((-.24, -.36)): lame(m, 'trim' if t != 3 else 'dark', y, .07, .3, .22, arc=(-100, 100), n=10, rim='dark', flare=.015)
    for i in range(4):                                                                 # finger plates
        p = M(); p.loft('dark', [(-.1, .045, .05), (.06, .05, .055)], 6, caps=(True, True))
        m.add(p, ((i - 1.5) * .12, -.62, .06), rx=-20)
    if t >= 2: m.gem('glow' if t >= 3 else 'trim', (0, .2, .44), (.16, .2, .1), 6)
    if t == 3:
        for y in (.05, .3): m.loft('strap', [(y, .42, .4), (y + .07, .44, .42)], 14)
    if t == 2:
        for y in (.0, .3): m.loft('trim', [(y, .42, .4), (y + .05, .44, .42)], 14)
    return m

def belt(t):
    m = M()
    m.loft('strap' if t != 1 else 'leather', [(-.4, .5, .5), (.4, .5, .5)], 20, pu=4)
    m.loft('trim' if t >= 2 else 'dark', [(.32, .52, .52), (.44, .52, .52)], 20)
    m.loft('trim' if t >= 2 else 'dark', [(-.44, .52, .52), (-.34, .52, .52)], 20)
    buckle = M(); buckle.blade('trim' if t != 2 else 'accent', [(-.12, -.45), (.12, -.45), (.16, -.2), (.16, .2), (.12, .45), (-.12, .45), (-.16, .2), (-.16, -.2)], .08)
    m.add(buckle, (0, 0, .53))
    if t >= 2: m.gem('glow', (0, 0, .6), (.12, .4, .08), 6)
    for a in {1: [55], 2: [50, -50], 3: [45, -45, 90, -90], 4: [35, -35, 75, -75, 140, -140]}[t]:
        if t == 3:                                                                      # pouches
            p = M(); p.loft('strap', [(-.35, .11, .09), (.25, .12, .1), (.32, .1, .08)], 8, caps=(True, True)); p.loft('trim', [(.2, .125, .105), (.26, .125, .105)], 8)
        elif t == 4:                                                                    # hanging tasset plates
            p = M(); p.loft('metal', [(-1.2, .2, .2), (-.1, .17, .17)], 6, arc=(-35, 35), pu=1, edge='trim')
            p.f = [(c, [q + np.array([0, 0, -.17]) for q in pts], uv) for c, pts, uv in p.f]
        else:
            p = M(); p.loft('leather', [(-.7, .09, .06), (.3, .08, .05)], 6, caps=(True, True))
        r = math.radians(a)
        m.add(p, (.52 * math.sin(r), -.1, .52 * math.cos(r)), ry=a)
    return m

def amulet(t):
    m = M()
    for sx in (-1, 1):
        for i in range(5):
            k = i / 4; m.gem('trim' if t != 1 else 'dark', (sx * (.42 - .36 * k), .48 - .66 * k, -.04 * (1 - k)), (.12, .16, .1), 6)
    m.loft('metal' if t >= 3 else 'trim', [(-.36, .1, .06), (-.2, .1, .06)], 8, caps=(True, True))
    frame = M(); frame.blade('trim', [(0, -.32), (.24, 0), (0, .3), (-.24, 0)], .12); m.add(frame, (0, -.3, .02))
    m.gem('glow', (0, -.3, .09), (.3, .34, .16), 6)
    return m

def ring(t):
    m = M()
    m.loft('trim' if t >= 2 else 'dark', [(-.13, .44, .44), (.13, .44, .44)], 16, pu=2)
    p = M(); p.loft('trim' if t >= 2 else 'dark', [(-.13, .4, .4), (.13, .4, .4)], 16, pu=2)
    m.f += [(c, pts[::-1], uv[::-1] if uv else uv) for c, pts, uv in p.f]                 # inner wall
    m.f = [(c, [np.array([q[0], q[2], q[1]]) for q in pts][::-1], uv[::-1] if uv else uv) for c, pts, uv in m.f]   # band stands in XY
    m.loft('metal', [(.4, .2, .16), (.52, .22, .18)], 8, caps=(False, True))
    m.gem('ruby', (0, .64, 0), (.36, .3, .36), 6)
    return m

# ------------------------------------------------------------------------------------------------ utility items
def vial(t):
    m = M()
    m.tube('liquid', -.36, .06 + .05 * t, (.17, .17), (.17, .17), 8, caps=True)
    m.tube('glass', .06 + .05 * t, .3, (.17, .17), (.17, .17), 8)
    m.tube('glass', -.46, -.36, (.1, .1), (.17, .17), 8, caps=True)
    m.tube('trim', .28, .34, (.19, .19), (.19, .19), 8)
    m.tube('cork', .33, .48, (.13, .13), (.15, .15), 8, caps=True)
    for i in range(t - 1): m.gem('glow', (0, -.2 + .16 * i, .18), (.1, .12, .06))
    return m
def flora(t):
    m = M(); rng = random.Random(t)
    if t < 4:
        m.box('metal', (0, -.34, 0), (.8, .24, .8), 1.1); m.box('dark', (0, -.2, 0), (.7, .06, .7))
        m.box('glow', (0, -.34, .43), (.2, .08, .02))
    for k in range(5 if t != 3 else 7):
        a = rng.uniform(-42, 42); L = rng.uniform(.34, .62)
        p = M(); p.box('stem', (0, L / 2, 0), (.05, L, .05), .6)
        p.gem(rng.choice(['leafa', 'leafb', 'leafc', 'leafd']), (0, L + .1, 0), (.17, .3, .1))
        p.gem(rng.choice(['leafa', 'leafb', 'leafd']), (.09, L * .7, 0), (.12, .2, .07))
        m.add(p, (rng.uniform(-.2, .2), -.22, rng.uniform(-.2, .2)), (1, 1, 1), a)
    return m
def core(t):
    m = M()
    m.tube('crystal', -.22, .2, (.2, .2), (.22, .22), 6, caps=True)
    m.tube('crystal', .2, .46, (.22, .22), (.02, .02), 6, caps=True)
    m.tube('crystal', -.42, -.22, (.03, .03), (.2, .2), 6, caps=True)
    m.gem('glow', (0, 0, .2), (.14, .2, .08))
    if t < 4:
        m.tube('metal', -.3, -.2, (.27, .27), (.27, .27), 6)
        for i in range(6):
            a = math.pi / 6 + math.pi / 3 * i; m.box('metal', (.25 * math.sin(a), -.1, .25 * math.cos(a)), (.05, .34, .05))
    else:
        for sx, h in ((-1, .3), (1, .22)):
            p = M(); p.tube('crystal', -.2, h, (.09, .09), (.1, .1), 5, caps=True); p.tube('crystal', h, h + .14, (.1, .1), (.01, .01), 5, caps=True)
            m.add(p, (sx * .24, -.14, 0), (1, 1, 1), -sx * 24)
    return m
def key():
    m = M()
    n = 8
    for i in range(n):
        a = 2 * math.pi * i / n; m.box('metal', (.18 * math.sin(a), .28 + .18 * math.cos(a), 0), (.13, .13, .1))
    m.gem('glow', (0, .28, 0), (.24, .24, .16))
    m.box('metal', (0, -.14, 0), (.09, .66, .08))
    for y, w in ((-.3, .16), (-.42, .24)): m.box('trim', (w / 2, y, 0), (w, .07, .06))
    return m

def pickup(slot, part):
    m = M()
    if slot == 'boots':
        for sx in (-1, 1): m.add(part, (sx * .5, 0, 0))
    elif slot == 'legs':
        for sx in (-1, 1): m.add(part, (sx * .5, 0, 0))
        m.box('strap', (0, .52, 0), (1.9, .16, .4))
    else: m.add(part)
    return m

L1 = {'Armory1': ('armor', True), 'Armory2': ('armor', False), 'Helmet': ('helmet', 0), 'Boots': ('boots', 0), 'Legs': ('legs', 0),
      'Jewelry1': ('amulet', 0), 'Jewelry2': ('ring', 0), 'Accessory1': ('belt', 0), 'Accessory2': ('gauntlet', 0)}
SLOTS = ['Cuirass', 'Helmet', 'Boots', 'Leggings', 'Amulet', 'Ruby_Ring', 'Belt', 'Gauntlets']
SK = ['armor', 'helmet', 'boots', 'legs', 'amulet', 'ring', 'belt', 'gauntlet']
def build(slot, t, heavy):
    return {'armor': lambda: chest(t, heavy), 'helmet': lambda: helm(t), 'boots': lambda: boot(t), 'legs': lambda: leg(t),
            'amulet': lambda: amulet(t), 'ring': lambda: ring(t), 'belt': lambda: belt(t), 'gauntlet': lambda: gaunt(t)}[slot]()
SIZE = {'armor': .55, 'helmet': .45, 'boots': .5, 'legs': .55, 'amulet': .4, 'ring': .28, 'belt': .5, 'gauntlet': .45}

if __name__ == '__main__':
    names = {}
    for t in (1, 2, 3, 4): atlas(t)
    for n, (s, h) in L1.items(): names[n] = (s, 1, h)
    for t, pre in ((2, 'Ironbound'), (3, 'Enforcer'), (4, 'Sovereign')):
        for sl, sk in zip(SLOTS, SK): names[f'{pre}_{sl}'] = (sk, t, False)
        if t > 2: names[f'{pre}_Heavy_Plate'] = ('armor', t, True)
    tris = {}
    for n, (s, t, h) in names.items():
        part = build(s, t, h)
        part.write(f'{OUT}/{n}_worn.obj')
        tris[n] = pickup(s, part).fit(SIZE[s]).write(f'{OUT}/{n}.obj')
    for t in (2, 3, 4):
        vial(t).fit(.4).write(f'{OUT}/BioVial_L{t}.obj'); flora(t).fit(.45).write(f'{OUT}/AetherFlora_L{t}.obj'); core(t).fit(.42).write(f'{OUT}/CrystalCore_L{t}.obj')
    key().fit(.45).write(f'{OUT}/VaultKey.obj')
    print(len(names), 'pieces; tris', min(tris.values()), '-', max(tris.values()))
