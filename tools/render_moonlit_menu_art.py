#!/usr/bin/env python3
"""Textured software render of Moonlit_Hill for menu / patcher artwork (no engine needed).
Reads World.ozone, the GLBs and PNGs written by gen_moonlit_hill.py, draws with perspective-correct nearest-neighbour textures,
exponential fog, moon + point-light lighting, additive fireflies, ground mist, bloom and a vignette.
    python3 tools/render_moonlit_menu_art.py [--cam x,y,z,yaw,pitch] [--size 1920x1080] [--out path.png] [--fov 62]
Camera: x,y = world (OZONE), z = absolute height, yaw 0 faces -y / 90 faces +x, pitch in degrees."""
import argparse, base64, io, json, math, os, struct, sys
import numpy as np
from PIL import Image, ImageFilter

ap = argparse.ArgumentParser()
ap.add_argument("--cam", default="-50,50,8.0,106,3"); ap.add_argument("--size", default="1920x1080"); ap.add_argument("--fov", type=float, default=62.0)
ap.add_argument("--exposure", type=float, default=1.0); ap.add_argument("--out", default=None); ap.add_argument("--root", default=os.path.abspath(os.path.join(os.path.dirname(__file__), "..")))
A = ap.parse_args(); ROOT = A.root
W = os.path.join(ROOT, "GameData", "Worlds", "Moonlit_Hill"); OZ = os.path.join(W, "oztex")
Wp, Hp = map(int, A.size.split("x")); OUT = A.out or os.path.join(ROOT, ".docs", "Moonlit_Hill_preview", "menu_art.png")

TEXS = []; TEXIDX = {}
def add_tex(key, img):
    if key in TEXIDX: return TEXIDX[key]
    TEXIDX[key] = len(TEXS); TEXS.append(np.array(img.convert("RGB"), np.uint8)); return TEXIDX[key]

def load_glb(path):
    d = open(path, "rb").read(); jl = struct.unpack("<I", d[12:16])[0]; js = json.loads(d[20:20 + jl]); off = 20 + jl
    bl = struct.unpack("<I", d[off:off + 4])[0]; blob = d[off + 8:off + 8 + bl]; out = []
    for prim in js["meshes"][0]["primitives"]:
        def acc(i):
            a = js["accessors"][i]; v = js["bufferViews"][a["bufferView"]]
            comp = {5126: np.float32, 5123: np.uint16, 5125: np.uint32}[a["componentType"]]; n = {"SCALAR": 1, "VEC2": 2, "VEC3": 3}[a["type"]]
            r = np.frombuffer(blob, comp, a["count"] * n, v["byteOffset"]); return r.reshape(-1, n) if n > 1 else r
        pos = acc(prim["attributes"]["POSITION"]); uv = acc(prim["attributes"]["TEXCOORD_0"]); idx = acc(prim["indices"]).astype(int)
        m = js["materials"][prim["material"]]; img = js["images"][m["pbrMetallicRoughness"]["baseColorTexture"]["index"]]
        ti = add_tex(img["name"], Image.open(io.BytesIO(base64.b64decode(img["uri"].split(",", 1)[1]))))
        out.append((pos[idx].reshape(-1, 3, 3).astype(float), uv[idx].reshape(-1, 3, 2).astype(float), ti, bool(m.get("doubleSided", False))))
    return out

lines = open(os.path.join(W, "World.ozone")).read().splitlines()
P_ = []; UV_ = []; TX_ = []; DB_ = []; UNLIT_ = []
def push(p, uv, ti, dbl=False, unlit=False):
    n = len(p); P_.append(p); UV_.append(uv); TX_.append(np.full(n, ti)); DB_.append(np.full(n, dbl)); UNLIT_.append(np.full(n, unlit))

hm = np.array(Image.open(os.path.join(OZ, "heightmaps", "hill_hm.png")), float) / 255.0 * 24.0; N = hm.shape[0]; cell = 240.0 / (N - 1)
gi = add_tex("grass", Image.open(os.path.join(OZ, "tileset", "01_grass_night_64.png")))
cc, rr = np.meshgrid(np.arange(N - 1), np.arange(N - 1)); cc = cc.ravel(); rr = rr.ravel()
def V3(c, r): return np.stack([c * cell - 120.0, hm[r, c], r * cell - 120.0], -1)
a, b, c_, d_ = V3(cc, rr), V3(cc + 1, rr), V3(cc, rr + 1), V3(cc + 1, rr + 1)
tp = np.concatenate([np.stack([a, b, c_], 1), np.stack([b, d_, c_], 1)])
push(tp, tp[..., [0, 2]] / 5.0, gi, True)

cache = {}; mcount = 0
for ln in lines:
    t = ln.split()
    if not t or t[0] != "Mesh.Static": continue
    nm = os.path.basename(t[1]); x, y, z, yaw = map(float, t[2:6]); sc = 1.0
    for k in t[6:]:
        if k.startswith("scale="): sc = float(k[6:])
    if nm not in cache: cache[nm] = load_glb(os.path.join(W, "Models", nm))
    th = math.radians(yaw); cs, sn = math.cos(th), math.sin(th)
    for pos, uv, ti, dbl in cache[nm]:
        p = pos * sc; q = np.stack([p[..., 0] * cs + p[..., 2] * sn, p[..., 1], -p[..., 0] * sn + p[..., 2] * cs], -1) + np.array([x, z, y])
        push(q, uv, ti, dbl); mcount += 1

tile_files = {1: "01_grass_night_64.png", 2: "02_stone_wall_64.png", 3: "03_stone_cap_64.png", 4: "04_dirt_path_64.png"}
for ln in lines:
    t = ln.split()
    if len(t) < 9 or t[0] != "add" or t[1] != "box" or "moon" in ln: continue
    cx, cy, cz, sx, sh, sy = map(float, t[2:8]); kw = {k.split("=")[0]: k.split("=")[1] for k in t[9:] if "=" in k}
    if "texPath" in kw:
        tp_ = os.path.join(ROOT, kw["texPath"]); ti = add_tex(tp_, Image.open(tp_)); su = float(kw.get("texScaleU", 0.0625)) * 16; tile = max(sx, sy) / su
    else:
        ti = add_tex("tile%s" % kw.get("texSlot", "2"), Image.open(os.path.join(OZ, "tileset", tile_files.get(int(kw.get("texSlot", 2)), tile_files[2])))); tile = 3.0
    unlit = bool(int(kw.get("flags", 0)) & 2048); c3 = np.array([cx, cz, cy]); h3 = np.array([sx, sh, sy]) / 2
    for ax in range(3):
        for sg in (-1, 1):
            u_ax, v_ax = [(1, 2), (0, 2), (0, 1)][ax]; cen_ = c3.copy(); cen_[ax] += sg * h3[ax]; corners = []
            for du, dv in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
                p = cen_.copy(); p[u_ax] += du * h3[u_ax]; p[v_ax] += dv * h3[v_ax]; corners.append(p)
            q = np.array(corners); uvq = np.stack([q[:, u_ax], q[:, v_ax]], 1) / tile
            for tri in ((0, 1, 2), (0, 2, 3)):
                pp = q[list(tri)]; nn = np.cross(pp[1] - pp[0], pp[2] - pp[0]); uu = uvq[list(tri)]
                if nn[ax] * sg < 0: pp = pp[::-1]; uu = uu[::-1]
                push(pp[None], uu[None], ti, False, unlit)
P = np.concatenate(P_); UV = np.concatenate(UV_); TX = np.concatenate(TX_); DB = np.concatenate(DB_); UNL = np.concatenate(UNLIT_)
print("triangles:", len(P), "meshes:", mcount, flush=True)

ex, ey, ez, yd, pd = map(float, A.cam.split(",")); eye = np.array([ex, ez, ey]); yw = math.radians(yd); pt = math.radians(pd)
f = np.array([math.sin(yw) * math.cos(pt), math.sin(pt), -math.cos(yw) * math.cos(pt)]); r = np.cross(f, [0, 1, 0]); r /= np.linalg.norm(r); u = np.cross(r, f)
foc = (Hp / 2) / math.tan(math.radians(A.fov / 2))
Vv = P - eye; cx_ = Vv @ r; cy_ = Vv @ u; cz_ = Vv @ f
nrm = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]); nrm /= np.maximum(np.linalg.norm(nrm, axis=1, keepdims=True), 1e-9)
to_cam = eye - P.mean(1); flip = DB & ((nrm * to_cam).sum(1) < 0); nrm[flip] *= -1

Ld = np.array([150.0, 70.0, -24.0]); Ld /= np.linalg.norm(Ld)          # raylib (x, up, z=-y?) direction to the moon: OZONE (150,-24,70) -> (x, z, y)
Ld = np.array([150.0, 70.0, -24.0]); Ld /= np.linalg.norm(Ld)
Ld2 = np.array([-80.0, 60.0, 60.0]); Ld2 /= np.linalg.norm(Ld2)
amb = np.array([0.095, 0.105, 0.23]); moonc = np.array([118, 146, 236]) / 255.0 * 0.42; fillc = np.array([84, 70, 150]) / 255.0 * 0.11
lam = np.clip(nrm @ Ld, 0, 1)[:, None]; lam2 = np.clip(nrm @ Ld2, 0, 1)[:, None]
light = amb * 1.9 + moonc * 1.55 * lam + fillc * 1.2 * lam2
cen = P.mean(1)
for ln in lines:
    t = ln.split()
    if len(t) >= 10 and t[0] == "light" and t[1] == "point":
        x, y, z = map(float, t[2:5]); col = np.array(list(map(float, t[5:8]))) / 255.0; inten, rad = float(t[8]), float(t[9])
        dpos = cen - np.array([x, z, y]); dist_ = np.linalg.norm(dpos, axis=1); falloff = np.clip(1 - dist_ / rad, 0, 1) ** 2
        ndl = np.clip((nrm * (-dpos / np.maximum(dist_[:, None], 1e-6))).sum(1), 0, 1) * 0.6 + 0.4
        light = light + (col * inten * 1.5)[None, :] * (falloff * ndl)[:, None]
light[UNL] = 1.4

sky = np.array(Image.open(os.path.join(OZ, "sky_moonlit_clouds.png")).convert("RGB"), float) / 255.0
moon = np.array(Image.open(os.path.join(OZ, "moon_disc.png")), float) / 255.0; glow = np.array(Image.open(os.path.join(OZ, "moon_glow.png")), float) / 255.0
img = np.zeros((Hp, Wp, 3)); zb = np.full((Hp, Wp), 1e9)
px, py = np.meshgrid(np.arange(Wp), np.arange(Hp))
dirv = r[None, None] * ((px - Wp / 2 + 0.5) / foc)[..., None] + u[None, None] * (-(py - Hp / 2 + 0.5) / foc)[..., None] + f[None, None]
dirv /= np.linalg.norm(dirv, axis=-1, keepdims=True)
az = (np.arctan2(dirv[..., 2], dirv[..., 0]) / (2 * math.pi)) % 1.0; el = np.arcsin(np.clip(dirv[..., 1], -1, 1))
sv = np.clip((0.5 - el / math.pi) * sky.shape[0], 0, sky.shape[0] - 1).astype(int); su = np.clip(az * sky.shape[1], 0, sky.shape[1] - 1).astype(int)
img[:] = sky[sv, su] * 1.15
with np.errstate(divide="ignore", invalid="ignore"): tpl = (170.0 - eye[0]) / dirv[..., 0]
hy_ = eye[2] + dirv[..., 2] * tpl; hz_ = eye[1] + dirv[..., 1] * tpl
for half, tex in ((29.0, glow), (15.0, moon)):
    a_ = (hy_ + 30.0) / (2 * half) + 0.5; b_ = 0.5 - (hz_ - 34.0) / (2 * half)
    ok = (tpl > 0) & (a_ >= 0) & (a_ < 1) & (b_ >= 0) & (b_ < 1)
    ti = np.clip((b_ * tex.shape[0]).astype(int), 0, tex.shape[0] - 1); tj = np.clip((a_ * tex.shape[1]).astype(int), 0, tex.shape[1] - 1)
    s_ = tex[ti, tj]; al = (s_[..., 3] * ok)[..., None]; img = img * (1 - al) + s_[..., :3] * al

fogc = np.array([0.055, 0.055, 0.15]) * 1.6; dens = 0.0038
dist = np.linalg.norm(cen - eye, axis=1)
with np.errstate(divide="ignore", invalid="ignore"):
    sxp = Wp / 2 + cx_ / cz_ * foc; syp = Hp / 2 - cy_ / cz_ * foc
vis = (cz_ > 0.3).all(1) & (dist < 330) & (np.nanmax(sxp, 1) >= 0) & (np.nanmin(sxp, 1) < Wp) & (np.nanmax(syp, 1) >= 0) & (np.nanmin(syp, 1) < Hp)
idxs = np.nonzero(vis)[0]; print("visible triangles:", len(idxs), flush=True)
for i in idxs:
    xs = sxp[i]; ys = syp[i]
    x0 = int(max(0, math.floor(xs.min()))); x1 = int(min(Wp - 1, math.ceil(xs.max()))); y0 = int(max(0, math.floor(ys.min()))); y1 = int(min(Hp - 1, math.ceil(ys.max())))
    if x0 > x1 or y0 > y1: continue
    area = (xs[1] - xs[0]) * (ys[2] - ys[0]) - (xs[2] - xs[0]) * (ys[1] - ys[0])
    if abs(area) < 1e-9 or (not DB[i] and area < 0): continue
    gx, gy = np.meshgrid(np.arange(x0, x1 + 1) + 0.5, np.arange(y0, y1 + 1) + 0.5)
    w0 = ((xs[1] - gx) * (ys[2] - gy) - (xs[2] - gx) * (ys[1] - gy)) / area; w1 = ((xs[2] - gx) * (ys[0] - gy) - (xs[0] - gx) * (ys[2] - gy)) / area; w2 = 1 - w0 - w1
    m = (w0 >= 0) & (w1 >= 0) & (w2 >= 0)
    if not m.any(): continue
    iz = w0 / cz_[i, 0] + w1 / cz_[i, 1] + w2 / cz_[i, 2]; z = 1.0 / iz
    sub = zb[y0:y1 + 1, x0:x1 + 1]; upd = m & (z < sub)
    if not upd.any(): continue
    pw0 = w0 / cz_[i, 0] * z; pw1 = w1 / cz_[i, 1] * z; pw2 = 1 - pw0 - pw1
    uu = pw0 * UV[i, 0, 0] + pw1 * UV[i, 1, 0] + pw2 * UV[i, 2, 0]; vv = pw0 * UV[i, 0, 1] + pw1 * UV[i, 1, 1] + pw2 * UV[i, 2, 1]
    tex = TEXS[TX[i]]; th_, tw_ = tex.shape[:2]
    col = tex[(vv * th_).astype(int) % th_, (uu * tw_).astype(int) % tw_] / 255.0
    fogk = (1 - np.exp(-np.clip(z, 0, 1e4) * dens))[..., None]
    shaded = col * light[i]; shaded = shaded * (1 - fogk) + fogc * fogk
    sub[upd] = z[upd]; img[y0:y1 + 1, x0:x1 + 1][upd] = shaded[upd]

rng = np.random.RandomState(5)
def splat(pos, radius_world, colr, alpha):
    v = np.array([pos[0], pos[2], pos[1]]) - eye; zc = v @ f
    if zc < (6.0 if radius_world < 1 else 0.5): return
    sx_ = Wp / 2 + (v @ r) / zc * foc; sy_ = Hp / 2 - (v @ u) / zc * foc; rad = max(1.0, radius_world / zc * foc)
    x0 = int(max(0, sx_ - rad * 2.2)); x1 = int(min(Wp - 1, sx_ + rad * 2.2)); y0 = int(max(0, sy_ - rad * 2.2)); y1 = int(min(Hp - 1, sy_ + rad * 2.2))
    if x0 >= x1 or y0 >= y1: return
    gx, gy = np.meshgrid(np.arange(x0, x1 + 1), np.arange(y0, y1 + 1)); g = np.exp(-(((gx - sx_) ** 2 + (gy - sy_) ** 2) / (rad ** 2)) * 1.6) * alpha
    g = g * (zb[y0:y1 + 1, x0:x1 + 1] > zc)
    img[y0:y1 + 1, x0:x1 + 1] += g[..., None] * np.array(colr)[None, None, :]
for ln in lines:
    t = ln.split()
    if len(t) < 22 or t[0] != "ParticleEmitter": continue
    x, y, z = map(float, t[2:5]); rad = float(t[17]); c0 = np.array(list(map(float, t[11:14]))) / 255.0
    if t[1] == "fly":
        for _ in range(26):
            a1 = rng.uniform(0, 6.283); d1 = rad * math.sqrt(rng.rand()); h1 = rng.uniform(-0.8, 2.2)
            splat((x + math.cos(a1) * d1, y + math.sin(a1) * d1, z + h1), 0.16, c0 * 1.4, 0.95)
            splat((x + math.cos(a1) * d1, y + math.sin(a1) * d1, z + h1), 0.5, c0, 0.18)
    elif t[1] == "mist":
        for _ in range(16):
            a1 = rng.uniform(0, 6.283); d1 = rad * math.sqrt(rng.rand()) * 1.3
            splat((x + math.cos(a1) * d1, y + math.sin(a1) * d1, z + rng.uniform(0.2, 1.4)), rng.uniform(2.4, 4.4), np.array([0.30, 0.30, 0.46]), 0.085)

img = np.clip(img * A.exposure, 0, 4)
bright = np.clip(img - 0.55, 0, None); bl = Image.fromarray((np.clip(bright / 2.0, 0, 1) * 255).astype(np.uint8))
bloom = np.array(bl.filter(ImageFilter.GaussianBlur(Wp / 90)), float) / 255.0 * 2.0 + np.array(bl.filter(ImageFilter.GaussianBlur(Wp / 28)), float) / 255.0 * 1.4
img = img + bloom * np.array([1.0, 0.95, 1.1])
img = 1 - np.exp(-img * 1.25)
img = np.clip((img - 0.5) * 1.12 + 0.5 - 0.02, 0, 1)
yy, xx = np.mgrid[0:Hp, 0:Wp]; vg = 1 - 0.55 * (((xx - Wp / 2) / (Wp / 2)) ** 2 * 0.8 + ((yy - Hp / 2) / (Hp / 2)) ** 2 * 1.0); img *= np.clip(vg, 0.3, 1)[..., None]
img += (rng.rand(Hp, Wp, 1) - 0.5) * 0.012
out = Image.fromarray((np.clip(img, 0, 1) * 255).astype(np.uint8)); os.makedirs(os.path.dirname(OUT), exist_ok=True); out.save(OUT); print("wrote", OUT, out.size, flush=True)
