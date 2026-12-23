"""Hand-tuned, higher resolution textures for the four PLAYER angels (seraph, dissociate, reincarnate, sentinel).

Follows gfx/angelic-entities/Detail Tex.jpeg ("Character texture atlas & material sheet"):
  seraph       Head 02 golden seraph   / Fabric 02 sacred purple brocade + gold fringe   / Wing 01 seraph (violet)
  dissociate   Head 03 frost ethereal  / Fabric 03 frosted cyan silk, frost-crusted hem / Wing 02 frost
  reincarnate  Head 04 ember seraph    / Fabric 04 charred charcoal + ember embroidery  / Wing 03 ember
  sentinel     Head 05 armored sentinel/ Fabric 05 war-worn blue wool + quilted gambeson/ Wing 04 sentinel, etched bronze
The statues ('marble') keep the original textures in angel_models.make_texture.

Image coordinates used below: x = column / N (= glTF u), y = row / N (= glTF v; row 0 is the TOP of the image).
  cloth / robe  y -> 1 is the hem (the skirt maps v=1 at the hem, v=0 at the waist; u runs 0..2 around, so x must tile)
  feather       y = 1 at the root, y = 0 at the tip; x = 0.5 is the shaft
  face          the head loft: x = 0.25 is the front of the face, eyes at y ~0.41, mouth ~0.545, chin ~0.62
Everything ends in a 6-bit ordered dither so it still reads as PS1 next to the rest of the game.
"""
import math
import numpy as np

PI = math.pi

# ------------------------------------------------------------------------------------------------ helpers
def vnoise(n, g, seed):
    """Tileable value noise, n x n, g lattice cells per side. Returns [row, col] in 0..1."""
    r = np.random.RandomState(seed); lat = r.rand(g + 1, g + 1); lat[g, :] = lat[0, :]; lat[:, g] = lat[:, 0]
    xs = np.linspace(0, g, n, endpoint=False); xi = xs.astype(int); f = xs - xi; f = f * f * (3 - 2 * f)
    a = lat[np.ix_(xi, xi)]; b = lat[np.ix_(xi, xi + 1)]; c = lat[np.ix_(xi + 1, xi)]; d = lat[np.ix_(xi + 1, xi + 1)]
    fy = f[:, None]; fx = f[None, :]
    return (a * (1 - fy) + c * fy) * (1 - fx) + (b * (1 - fy) + d * fy) * fx

def fbm(n, seed, octaves=(4, 8, 16, 32), gain=0.55):
    out = np.zeros((n, n)); amp = 1.0; tot = 0.0
    for k, g in enumerate(octaves):
        if g > n: break
        out += vnoise(n, g, seed + k * 101) * amp; tot += amp; amp *= gain
    return out / tot

def grid(n):
    y, x = np.mgrid[0:n, 0:n] / float(n)
    return x, y

def C(t): return np.array(t, float) / 255.0

def lerp(a, b, t):
    t = np.asarray(t, float)
    return a * (1 - t[..., None]) + b * t[..., None]

def ramp(t, stops):
    """stops: [(pos, (r,g,b)), ...] sorted by pos."""
    t = np.clip(np.asarray(t, float), 0, 1); out = np.zeros(t.shape + (3,))
    for (p0, c0), (p1, c1) in zip(stops[:-1], stops[1:]):
        m = (t >= p0) & (t <= p1)
        k = ((t - p0) / max(p1 - p0, 1e-6))[m]
        out[m] = C(c0) * (1 - k[:, None]) + C(c1) * k[:, None]
    return out

def gauss(x, y, cx, cy, sx, sy):
    return np.exp(-(((x - cx) / sx) ** 2 + ((y - cy) / sy) ** 2))

def wrapd(a): return (a + 0.5) % 1.0 - 0.5

_BAY = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]) / 16.0 - 0.5

def finish(rgb, bits=6):
    n = rgb.shape[0]; lv = (1 << bits) - 1
    d = np.tile(_BAY, (n // 4 + 1, n // 4 + 1))[:n, :n, None] / lv
    return (np.clip(np.round(np.clip(rgb + d * 0.9, 0, 1) * lv) / lv, 0, 1) * 255).astype(np.uint8)

def twill(n, period=4):
    iy, ix = np.mgrid[0:n, 0:n]
    return (((ix + iy) // max(1, period // 2)) % 2).astype(float)

def lines_mask(d, width):
    """1 where |d| < width, soft-edged."""
    return np.clip(1.0 - np.abs(d) / width, 0, 1)

# ------------------------------------------------------------------------------------------------ palettes
SPEC = {
    "seraph": dict(
        cloth=[(0, (24, 12, 46)), (0.45, (66, 34, 112)), (0.8, (112, 70, 170)), (1, (150, 112, 206))],
        gold=[(0, (70, 44, 14)), (0.5, (168, 120, 46)), (0.85, (226, 182, 92)), (1, (255, 230, 150))],
        skin=(214, 172, 150), skin_shadow=(150, 104, 96), lip=(170, 98, 96), cheek=(222, 150, 136),
        hair=[(0, (88, 58, 24)), (0.5, (176, 128, 56)), (0.85, (226, 184, 104)), (1, (250, 222, 150))],
        feather=[(0, (40, 22, 72)), (0.45, (92, 60, 150)), (0.8, (150, 120, 204)), (1, (206, 188, 236))],
        mark=(238, 196, 96)),
    "dissociate": dict(
        cloth=[(0, (14, 18, 52)), (0.35, (38, 52, 118)), (0.7, (62, 128, 176)), (1, (148, 214, 232))],
        gold=[(0, (40, 58, 78)), (0.5, (120, 156, 180)), (0.85, (190, 222, 236)), (1, (240, 252, 255))],
        skin=(186, 196, 222), skin_shadow=(112, 120, 164), lip=(128, 120, 170), cheek=(170, 196, 230),
        hair=[(0, (64, 84, 132)), (0.45, (150, 176, 220)), (0.8, (206, 222, 246)), (1, (246, 250, 255))],
        feather=[(0, (70, 104, 168)), (0.45, (130, 170, 222)), (0.8, (196, 220, 246)), (1, (240, 248, 255))],
        mark=(150, 236, 255)),
    "reincarnate": dict(
        cloth=[(0, (8, 8, 10)), (0.4, (28, 26, 30)), (0.8, (58, 54, 58)), (1, (90, 84, 86))],
        gold=[(0, (18, 14, 12)), (0.5, (66, 48, 34)), (0.85, (120, 86, 54)), (1, (176, 124, 72))],
        skin=(150, 132, 128), skin_shadow=(84, 70, 72), lip=(96, 70, 72), cheek=(120, 104, 102),
        hair=[(0, (10, 9, 12)), (0.5, (36, 32, 36)), (0.85, (64, 58, 60)), (1, (96, 88, 88))],
        feather=[(0, (10, 8, 10)), (0.5, (34, 30, 34)), (0.8, (62, 54, 56)), (1, (96, 86, 86))],
        mark=(255, 128, 36)),
    "sentinel": dict(
        cloth=[(0, (10, 14, 34)), (0.4, (30, 40, 78)), (0.8, (58, 72, 120)), (1, (96, 112, 156))],
        gold=[(0, (52, 34, 16)), (0.5, (138, 98, 50)), (0.85, (196, 154, 86)), (1, (238, 206, 140))],
        skin=(196, 150, 128), skin_shadow=(124, 86, 74), lip=(150, 96, 88), cheek=(200, 136, 118),
        hair=[(0, (36, 22, 12)), (0.5, (86, 58, 34)), (0.85, (128, 92, 56)), (1, (170, 128, 84))],
        feather=[(0, (22, 28, 48)), (0.45, (58, 72, 108)), (0.8, (104, 122, 162)), (1, (156, 172, 204))],
        mark=(220, 170, 160)),
}

# ------------------------------------------------------------------------------------------------ cloth / robe
def _damask(x, y, cells_x, cells_y):
    """Brocade motif: diamond lattice, a quatrefoil in each cell, small studs on the lattice crossings."""
    cx = (x * cells_x) % 1.0 - 0.5; cy = (y * cells_y) % 1.0 - 0.5
    dia = np.abs(cx) + np.abs(cy)
    lattice = lines_mask(dia - 0.48, 0.035) + lines_mask(dia - 0.40, 0.02) * 0.6
    r = np.hypot(cx, cy); ang = np.arctan2(cy, cx)
    petals = r - (0.16 + 0.07 * np.cos(4 * ang))
    flower = lines_mask(petals, 0.03) + (r < 0.045) * 1.0
    cross = lines_mask(np.minimum(np.abs(cx), np.abs(cy)), 0.012) * (r < 0.30) * (r > 0.20)
    return np.clip(lattice + flower + cross * 0.7, 0, 1)

def cloth(variant, n=256, hem=False, seed=1):
    s = SPEC[variant]; x, y = grid(n)
    f = fbm(n, seed); f2 = fbm(n, seed + 7, (8, 16, 32, 64))
    folds = 0.5 + 0.5 * np.sin(2 * PI * (6 * x + 0.35 * (f - 0.5)))           # integer frequency: tiles in u
    folds2 = 0.5 + 0.5 * np.sin(2 * PI * (13 * x + 0.8 * (f2 - 0.5)))
    shade = 0.30 + 0.42 * folds + 0.12 * folds2 + 0.22 * (f - 0.5)
    tw = twill(n, 4) - 0.5
    if variant == "seraph":                                                    # sacred purple brocade
        shade = shade + 0.04 * tw
        rgb = ramp(shade * (0.9 + 0.15 * y), s["cloth"])
        motif = _damask(x, y, 6, 6)
        gold = ramp(0.55 + 0.4 * folds + 0.15 * (f2 - 0.5), s["gold"])
        rgb = lerp(rgb, gold * (0.55 + 0.45 * folds[..., None]), motif * 0.62)
        # embroidered orphrey stripe down the front and back (u = 0.25, 0.75)
        band = lines_mask(wrapd(x * 2 - 0.5), 0.09)
        stripe_m = _damask(x * 2, y, 2, 10) * (band > 0)
        rgb = lerp(rgb, ramp(0.25 + 0.2 * folds, s["cloth"]), (band > 0) * 0.5)
        rgb = lerp(rgb, gold, np.clip(stripe_m + lines_mask(np.abs(wrapd(x * 2 - 0.5)) - 0.085, 0.012), 0, 1))
    elif variant == "dissociate":                                              # frosted cyan silk
        sheen = 0.5 + 0.5 * np.sin(2 * PI * (4 * x + 0.6 * f + 1.5 * y))
        shade = 0.18 + 0.30 * folds + 0.10 * folds2 + 0.45 * y + 0.18 * sheen * folds
        rgb = ramp(shade, s["cloth"])
        cx = (x * 64) % 1.0 - 0.5; cy = (y * 64) % 1.0 - 0.5                    # micro diamond weave
        rgb *= (0.94 + 0.08 * (np.abs(cx) + np.abs(cy) < 0.3))[..., None]
        for k, (yy, amp) in enumerate(((0.22, 0.012), (0.48, 0.016))):          # silver thread wave embroidery
            w = yy + amp * np.sin(2 * PI * 12 * x) + 0.006 * np.sin(2 * PI * 36 * x)
            m = lines_mask(y - w, 0.006) + lines_mask(y - (w + 0.022), 0.004)
            rgb = lerp(rgb, C((214, 232, 246)), np.clip(m, 0, 1) * 0.8)
    elif variant == "reincarnate":                                             # charred charcoal linen
        iy, ix = np.mgrid[0:n, 0:n]
        weave = ((ix % 3 == 0) * 0.5 + (iy % 3 == 0) * 0.5) - 0.3
        soot = fbm(n, seed + 31, (4, 8, 16))
        shade = 0.22 + 0.38 * folds + 0.10 * folds2 + 0.10 * weave - 0.35 * np.clip(soot - 0.55, 0, 1) * 2
        rgb = ramp(shade, s["cloth"])
        burn = np.clip((f2 - 0.72) * 6, 0, 1)                                   # scorch marks with an ember rim
        rgb = lerp(rgb, C((6, 5, 6)), burn)
        rim = lines_mask(f2 - 0.72, 0.012)
        rgb = lerp(rgb, C((200, 86, 28)), rim * 0.55)
        # ember embroidery: zig-zag runes on a band across the chest / sleeves
        for yy in (0.58,):
            zz = yy + 0.022 * (2 * np.abs(((x * 24) % 1.0) - 0.5) - 0.5)
            m = lines_mask(y - zz, 0.006) + lines_mask(y - zz - 0.032, 0.006) * (((x * 24) % 1.0) < 0.5)
            rgb = lerp(rgb, ramp(0.6 + 0.4 * f, [(0, (120, 34, 10)), (1, (255, 150, 54))]), np.clip(m, 0, 1))
    else:                                                                      # sentinel: war-worn blue wool + quilting
        iy, ix = np.mgrid[0:n, 0:n]
        wool = fbm(n, seed + 13, (32, 64, 128)) - 0.5
        q = 12                                                                  # quilted gambeson diamonds
        qa = ((x + y) * q) % 1.0; qb = ((x - y) * q) % 1.0
        seam = np.minimum(lines_mask(qa - 0.0, 0.06) + lines_mask(qa - 1.0, 0.06), 1) + np.minimum(lines_mask(qb, 0.06) + lines_mask(qb - 1.0, 0.06), 1)
        puff = np.sin(PI * qa) * np.sin(PI * qb)
        shade = 0.25 + 0.30 * folds + 0.12 * wool + 0.18 * puff - 0.22 * np.clip(seam, 0, 1)
        rgb = ramp(shade, s["cloth"])
        stain = np.clip((fbm(n, seed + 41, (4, 8, 16)) - 0.62) * 4, 0, 1)
        rgb = lerp(rgb, rgb * C((150, 110, 80)) * 1.2, stain * 0.7)
        stitch = (np.clip(seam, 0, 1) > 0.5) & (((ix + iy) % 4) == 0)
        rgb[stitch] = rgb[stitch] * 0.6 + C((150, 140, 120)) * 0.4
    if hem:
        rgb = _hem(variant, rgb, x, y, f, f2, seed)
    return finish(rgb)

def _hem(variant, rgb, x, y, f, f2, seed):
    s = SPEC[variant]
    if variant == "seraph":                                                    # gold filigree band + fringe
        top, bot = 0.80, 0.93
        band = (y > top) & (y < bot)
        g = ramp(0.45 + 0.35 * np.sin(2 * PI * 24 * x) * 0.3 + 0.3 * (f - 0.5) + 0.3, s["gold"])
        fil = _damask(x, (y - top) / (bot - top) * 0.25, 16, 4)
        g = g * (0.72 + 0.4 * fil[..., None])
        rgb = np.where(band[..., None], g, rgb)
        for yy in (top, top + 0.012, bot - 0.012):
            rgb = lerp(rgb, C((255, 232, 160)), lines_mask(y - yy, 0.004))
        fr = y >= bot                                                          # fringe: hanging gold threads
        th = ((x * 128) % 1.0)
        cut = bot + 0.07 * vnoise(rgb.shape[0], 64, seed + 5)
        thread = (th < 0.6) & (y < cut + 0.02)
        rgb = np.where((fr & thread)[..., None], ramp(0.35 + 0.6 * (1 - th) - 0.4 * (y - bot) / 0.07, s["gold"]), rgb)
        rgb = np.where((fr & ~thread)[..., None], rgb * 0.35, rgb)
    elif variant == "dissociate":                                              # frost-crusted hem
        edge = 0.80 + 0.07 * vnoise(rgb.shape[0], 16, seed + 9) + 0.035 * np.abs(np.sin(2 * PI * 20 * x))
        crust = y > edge
        ice = ramp(0.55 + 0.45 * fbm(rgb.shape[0], seed + 17, (16, 32, 64)), [(0, (90, 170, 210)), (0.6, (180, 236, 252)), (1, (248, 255, 255))])
        spikes = lines_mask(wrapd(x * 40 + 0.15 * (y - 0.8) * 40) * 0.2, 0.02) * (y > edge - 0.05)
        rgb = np.where(crust[..., None], ice, rgb)
        rgb = lerp(rgb, C((230, 250, 255)), np.clip(spikes, 0, 1) * 0.7 + lines_mask(y - edge, 0.006) * 0.8)
    elif variant == "reincarnate":                                             # burnt, frayed hem with an ember edge
        edge = 0.86 + 0.08 * vnoise(rgb.shape[0], 24, seed + 11) - 0.04 * (((x * 32) % 1.0) < 0.3)
        gone = y > edge
        rgb = np.where(gone[..., None], C((4, 3, 4)), rgb)
        glow = lines_mask(y - edge, 0.02)
        rgb = lerp(rgb, ramp(glow, [(0, (100, 30, 8)), (1, (255, 140, 40))]), glow * 0.9)
        zz = 0.80 + 0.02 * (2 * np.abs(((x * 16) % 1.0) - 0.5) - 0.5)        # ember embroidery band above the hem
        m = np.clip(lines_mask(y - zz, 0.007) + lines_mask(y - zz - 0.03, 0.005), 0, 1)
        rgb = lerp(rgb, C((240, 120, 36)), m * (~gone))
    else:                                                                      # sentinel: frayed wool hem, mud
        edge = 0.90 + 0.05 * vnoise(rgb.shape[0], 32, seed + 3) + 0.03 * (((x * 64) % 1.0) < 0.5)
        rgb = lerp(rgb, rgb * C((120, 96, 70)) * 1.3, np.clip((y - 0.72) / 0.2, 0, 1) * 0.8)
        rgb = lerp(rgb, ramp(0.5 + 0.3 * f, s["gold"]) * 0.8, ((y > 0.82) & (y < 0.845)) * 1.0)
        rgb = np.where((y > edge)[..., None], rgb * 0.3, rgb)
    return rgb

# ------------------------------------------------------------------------------------------------ face / skin / hair
def face(variant, n=128, seed=1):
    s = SPEC[variant]; x, y = grid(n)
    du = wrapd(x - 0.25); adu = np.abs(du)
    f = fbm(n, seed, (8, 16, 32, 64))
    base = C(s["skin"]); sh = C(s["skin_shadow"])
    side = np.clip((adu - 0.10) / 0.22, 0, 1)                                   # turns away from the light at the sides
    t = np.clip(0.15 + 0.6 * side + 0.25 * np.clip((y - 0.58) / 0.12, 0, 1) * (adu < 0.2) + 0.12 * (f - 0.5), 0, 1)
    rgb = lerp(np.broadcast_to(base, (n, n, 3)), np.broadcast_to(sh, (n, n, 3)), t)
    for sx in (-1, 1):
        eye = gauss(du, y, sx * 0.066, 0.41, 0.045, 0.03)
        rgb = lerp(rgb, sh * 0.8, eye * 0.55)                                   # eye sockets
        ch = gauss(du, y, sx * 0.075, 0.49, 0.05, 0.035)
        rgb = lerp(rgb, C(s["cheek"]), ch * 0.35)
    brow = gauss(du, y, 0, 0.375, 0.13, 0.012); rgb = lerp(rgb, sh, brow * 0.3)
    nose = gauss(du, y, 0, 0.46, 0.012, 0.05); rgb = lerp(rgb, np.minimum(base * 1.12, 1), nose * 0.5)
    forehead = gauss(du, y, 0, 0.30, 0.08, 0.05); rgb = lerp(rgb, np.minimum(base * 1.1, 1), forehead * 0.4)
    lips = gauss(du, y, 0, 0.545, 0.032, 0.009); rgb = lerp(rgb, C(s["lip"]), lips * 0.75)
    chin = gauss(du, y, 0, 0.60, 0.05, 0.02); rgb = lerp(rgb, sh, chin * 0.25)
    mk = C(s["mark"])
    if variant == "seraph":                                                     # gold markings: brow chevron + cheek lines
        chev = lines_mask(y - (0.335 + 1.2 * adu), 0.006) * (adu < 0.035)
        dot = gauss(du, y, 0, 0.305, 0.008, 0.008) > 0.5
        rgb = lerp(rgb, mk, np.clip(chev + dot, 0, 1) * 0.9)
        for sx in (-1, 1):
            tear = lines_mask(du - sx * (0.07 + 0.25 * (y - 0.44)), 0.005) * (y > 0.44) * (y < 0.52)
            rgb = lerp(rgb, mk, tear * 0.85)
        rgb *= (0.97 + 0.06 * fbm(n, seed + 3, (32, 64)))[..., None]           # dirt-speckled
    elif variant == "dissociate":                                               # frost veins across temples and cheeks
        vein = fbm(n, seed + 21, (8, 16, 32))
        m = lines_mask(vein - 0.5, 0.012) * np.clip(1 - gauss(du, y, 0, 0.47, 0.05, 0.09) * 1.5, 0, 1) * (y > 0.22) * (y < 0.62)
        rgb = lerp(rgb, mk, m * 0.7)
        rgb = lerp(rgb, C((230, 242, 255)), gauss(du, y, 0, 0.36, 0.1, 0.025) * 0.35)   # frosted brow
    elif variant == "reincarnate":                                              # ash skin, soot, smouldering runes
        soot = np.clip((fbm(n, seed + 5, (8, 16, 32)) - 0.45) * 2, 0, 1)
        rgb = lerp(rgb, C((40, 34, 36)), soot * 0.45)
        for sx in (-1, 1):
            rgb = lerp(rgb, C((26, 20, 22)), gauss(du, y, sx * 0.066, 0.43, 0.04, 0.04) * 0.6)
            crack = lines_mask(du - sx * (0.085 + 0.05 * np.sin((y - 0.45) * 40)), 0.004) * (y > 0.45) * (y < 0.58)
            rgb = lerp(rgb, mk, crack)
        rune = (lines_mask(y - 0.30, 0.004) * (adu < 0.025) + lines_mask(du, 0.004) * (y > 0.27) * (y < 0.345)
                + lines_mask(y - (0.27 + 1.5 * adu), 0.004) * (adu < 0.03))
        rgb = lerp(rgb, mk, np.clip(rune, 0, 1))
    else:                                                                       # sentinel: scar + stubble, weathered
        scar = lines_mask(du - (-0.10 + 0.55 * (y - 0.33)), 0.006) * (y > 0.33) * (y < 0.52)
        rgb = lerp(rgb, C(s["mark"]), scar * 0.8)
        iy, ix = np.mgrid[0:n, 0:n]
        stub = (np.random.RandomState(seed + 9).rand(n, n) > 0.6) * (y > 0.555) * (y < 0.635) * (adu < 0.11) * (lips < 0.3)
        rgb = lerp(rgb, sh * 0.7, stub * 0.35 + gauss(du, y, 0, 0.6, 0.09, 0.035) * 0.15)
        rgb *= (0.95 + 0.1 * fbm(n, seed + 3, (32, 64)))[..., None]
    back = np.clip((adu - 0.28) / 0.08, 0, 1)                                    # back of the head is under hair / hood
    rgb = lerp(rgb, ramp(0.3 + 0.3 * f, s["hair"]), back * 0.8)
    return finish(rgb)

def skin(variant, n=64, seed=1):
    s = SPEC[variant]; x, y = grid(n); f = fbm(n, seed, (4, 8, 16, 32))
    rgb = lerp(np.broadcast_to(C(s["skin"]), (n, n, 3)), np.broadcast_to(C(s["skin_shadow"]), (n, n, 3)), 0.15 + 0.35 * f)
    knuck = 0.5 + 0.5 * np.sin(2 * PI * 4 * x)                                  # faint creases on fingers / wrists
    rgb *= (0.96 + 0.06 * knuck)[..., None]
    if variant == "reincarnate":
        rgb = lerp(rgb, C((34, 28, 30)), np.clip((fbm(n, seed + 4, (8, 16)) - 0.5) * 2, 0, 1) * 0.5)
    return finish(rgb)

def hair(variant, n=128, seed=1):
    s = SPEC[variant]; x, y = grid(n)
    st = fbm(n, seed + 7, (16, 32, 64))
    strands = 0.5 + 0.5 * np.sin(2 * PI * (16 * x + 0.35 * st)) * (0.6 + 0.4 * np.sin(2 * PI * (37 * x + 0.5 * st)))
    strands = strands * (0.85 + 0.15 * vnoise(n, 64, seed + 2))
    t = 0.18 + 0.62 * strands + 0.2 * (st - 0.5)
    if variant == "seraph":                                                     # braided: chevrons running down the lock
        br = np.abs(((y * 14 + np.abs(((x * 4) % 1.0) - 0.5) * 2.2) % 1.0) - 0.5) * 2
        t = t * 0.55 + 0.45 * br
    if variant == "sentinel":                                                   # also the spear shaft: wood grain
        t = 0.35 + 0.35 * (0.5 + 0.5 * np.sin(2 * PI * (9 * x + 0.3 * st))) + 0.2 * (0.5 + 0.5 * np.sin(2 * PI * (23 * x + 0.2 * st))) - 0.1
    rgb = ramp(t, s["hair"])
    if variant == "dissociate":
        rgb = lerp(rgb, C((150, 236, 255)), np.clip((strands - 0.85) * 5, 0, 1) * 0.5)
    return finish(rgb)

# ------------------------------------------------------------------------------------------------ feathers
def feather(variant, n=128, seed=1):
    s = SPEC[variant]; x, y = grid(n)
    dx = x - 0.5; adx = np.abs(dx)
    f = fbm(n, seed, (4, 8, 16, 32))
    barb = (y * 22 + adx * 16 + 0.6 * f) % 1.0                                  # barbs angle out and toward the tip
    barb_l = 0.55 + 0.45 * np.cos(2 * PI * barb)
    bi = np.floor(y * 22 + adx * 16 + 0.6 * f).astype(int)                     # barb index
    rs = np.random.RandomState(seed + 3).rand(64)
    split = (rs[bi % 64] > 0.86) & (adx > 0.06) & (np.sign(dx) == np.where(rs[(bi * 7) % 64] > 0.5, 1, -1))
    t = np.clip(0.18 + 0.62 * y + 0.18 * barb_l - 0.25 * adx ** 2 + 0.1 * (f - 0.5), 0, 1)
    rgb = ramp(t, s["feather"])
    rgb *= np.where(split, 0.7, 1.0)[..., None]
    shaft = lines_mask(dx, 0.022)
    rgb = lerp(rgb, ramp(np.clip(t + 0.35, 0, 1), s["feather"]), shaft * 0.9)
    edge = np.clip((adx - 0.40) / 0.1, 0, 1)
    tip = np.clip((0.22 - y) / 0.22, 0, 1)
    if variant == "seraph":
        rgb = lerp(rgb, C((226, 214, 248)), edge * 0.35)
        rgb = lerp(rgb, C(s["gold"][2][1]), shaft * (y > 0.6) * 0.4)
    elif variant == "dissociate":                                               # frost-rimmed edges and tips
        rgb = lerp(rgb, C((246, 252, 255)), np.clip(edge + tip, 0, 1) * 0.6)
        rgb = lerp(rgb, C((150, 236, 255)), lines_mask(adx - 0.43, 0.02) * 0.4)
    elif variant == "reincarnate":                                              # ash-dusted tips glowing like coals
        rgb = lerp(rgb, ramp(f, [(0, (150, 50, 14)), (1, (255, 150, 50))]), np.clip(tip * 1.3 + edge * 0.6 * tip, 0, 1) * 0.85)
        ash = (vnoise(n, 64, seed + 9) > 0.8) * (y < 0.5)
        rgb = lerp(rgb, C((120, 112, 108)), ash * 0.25)
    else:                                                                       # sentinel: battle-worn, gilt leading edge
        rgb = lerp(rgb, C(s["gold"][2][1]), lines_mask(dx + 0.45, 0.04) * 0.5)
        nick = (rs[(bi * 3) % 64] > 0.8) & (adx > 0.32)
        rgb = np.where(nick[..., None], rgb * 0.45, rgb)
    return finish(rgb)

# ------------------------------------------------------------------------------------------------ metal trim
def trim(variant, n=128, seed=1):
    s = SPEC[variant]; x, y = grid(n)
    f = fbm(n, seed, (4, 8, 16, 32))
    dents = vnoise(n, 32, seed + 5) - 0.5                                        # hammered
    t = 0.45 + 0.25 * (f - 0.5) * 2 + 0.25 * dents + 0.12 * np.sin(2 * PI * 2 * y)
    rgb = ramp(t, s["gold"])
    # plate seams every quarter: dark groove with a lit bevel below, rivets along it
    py = (y * 4) % 1.0
    groove = lines_mask(py - 0.02, 0.02); bevel = lines_mask(py - 0.06, 0.02)
    rgb = lerp(rgb, ramp(np.full_like(t, 0.05), s["gold"]), groove * 0.9)
    rgb = lerp(rgb, ramp(np.full_like(t, 0.97), s["gold"]), bevel * 0.6)
    rx = (x * 8) % 1.0 - 0.5; ry = py - 0.16
    rr = np.hypot(rx, ry * 2.0); rivet = rr < 0.11
    rgb = np.where(rivet[..., None], ramp(0.95 - 3.0 * (rx + ry * 2) * (rr < 0.11), s["gold"]), rgb)
    # etched runes/filigree in the middle of each plate
    cx = (x * 8) % 1.0 - 0.5; cy = py - 0.58
    etch = lines_mask(np.abs(cx) + np.abs(cy) * 1.4 - 0.26, 0.025) + lines_mask(np.abs(cx) + np.abs(cy) * 1.4 - 0.12, 0.02)
    rgb = lerp(rgb, rgb * 0.55, np.clip(etch, 0, 1) * 0.8)
    scratch = lines_mask(((x * 3 + y * 7 + 0.3 * f) * 9) % 1.0 - 0.5, 0.01) * (vnoise(n, 8, seed + 13) > 0.6)
    rgb = lerp(rgb, np.minimum(rgb * 1.35, 1), scratch * 0.6)
    if variant == "reincarnate":                                                # blackened bronze, ember in the cracks
        rgb = lerp(rgb, C((255, 120, 36)), (groove > 0.6) * (vnoise(n, 16, seed + 3) > 0.55) * 0.8)
    if variant == "dissociate":
        rgb = lerp(rgb, C((150, 236, 255)), np.clip(etch, 0, 1) * 0.35)
    return finish(rgb)

def glow(variant, n=32, seed=1):
    g = C(SPEC[variant]["mark"] if variant != "sentinel" else (110, 196, 255)); x, y = grid(n)
    if variant == "seraph": g = C((255, 214, 120))
    d = np.hypot(x - 0.5, y - 0.5) * 2; k = np.clip(1.0 - d, 0, 1) ** 0.6
    rgb = g[None, None, :] * (0.7 + 0.3 * k[..., None]) + (1 - g[None, None, :]) * 0.55 * (k[..., None] ** 2)
    return finish(rgb)

PAINTERS = {"cloth": lambda v, s: cloth(v, 256, False, s), "robe": lambda v, s: cloth(v, 256, True, s),
            "face": lambda v, s: face(v, 128, s), "skin": lambda v, s: skin(v, 64, s), "hair": lambda v, s: hair(v, 128, s),
            "feather": lambda v, s: feather(v, 128, s), "trim": lambda v, s: trim(v, 128, s), "glow": lambda v, s: glow(v, 32, s)}

def make(kind, variant, seed=1):
    return PAINTERS[kind](variant, seed)

if __name__ == "__main__":                                                      # contact sheet for a quick look
    import sys
    from PIL import Image
    kinds = ["robe", "cloth", "face", "feather", "trim", "hair", "skin", "glow"]
    sheet = Image.new("RGB", (len(kinds) * 260, 4 * 260), (40, 40, 48))
    for r, v in enumerate(SPEC):
        for c, k in enumerate(kinds):
            im = Image.fromarray(make(k, v, 10 + c * 11)).resize((256, 256), Image.NEAREST)
            sheet.paste(im, (c * 260, r * 260))
    sheet.save(sys.argv[1] if len(sys.argv) > 1 else "angel_textures_sheet.png")
