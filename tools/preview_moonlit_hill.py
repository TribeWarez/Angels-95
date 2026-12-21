#!/usr/bin/env python3
"""Software preview of GameData/Worlds/Moonlit_Hill (no engine needed).

Reads the files the generator wrote (World.ozone, GLBs, PNGs), so it doubles as a
read-back check of the GLB writer.  Back-face culling is ON for meshes, so a winding
bug shows up as missing faces.  Writes to .docs/Moonlit_Hill_preview/.
    python3 tools/preview_moonlit_hill.py [repo_root]
"""
import base64, io, json, math, os, struct, sys
import numpy as np
from PIL import Image, ImageDraw

ROOT = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
W = os.path.join(ROOT, "GameData", "Worlds", "Moonlit_Hill")
OUT = os.path.join(ROOT, ".docs", "Moonlit_Hill_preview"); os.makedirs(OUT, exist_ok=True)

def load_glb(path):
    d = open(path, "rb").read()
    magic, ver, total = struct.unpack("<III", d[:12]); assert magic == 0x46546C67 and ver == 2 and total == len(d), path
    jl, jt = struct.unpack("<II", d[12:20]); js = json.loads(d[20:20 + jl]); off = 20 + jl
    bl, bt = struct.unpack("<II", d[off:off + 8]); blob = d[off + 8:off + 8 + bl]
    tris = []   # (pos Nx3x3 raylib space, matIdx)
    for prim in js["meshes"][0]["primitives"]:
        def acc(i):
            a = js["accessors"][i]; v = js["bufferViews"][a["bufferView"]]
            comp = {5126: np.float32, 5123: np.uint16, 5125: np.uint32}[a["componentType"]]
            n = {"SCALAR": 1, "VEC2": 2, "VEC3": 3}[a["type"]]
            return np.frombuffer(blob, comp, a["count"] * n, v["byteOffset"]).reshape(-1, n) if n > 1 else \
                   np.frombuffer(blob, comp, a["count"], v["byteOffset"])
        pos = acc(prim["attributes"]["POSITION"]); idx = acc(prim["indices"]).astype(int)
        m = js["materials"][prim["material"]]
        img = js["images"][m["pbrMetallicRoughness"]["baseColorTexture"]["index"]]
        png = Image.open(io.BytesIO(base64.b64decode(img["uri"].split(",", 1)[1]))).convert("RGBA")
        arr = np.array(png).reshape(-1, 4); arr = arr[arr[:, 3] > 128] if (arr[:, 3] > 128).any() else arr; col = arr[:, :3].mean(0) / 255.0
        tris.append((pos[idx].reshape(-1, 3, 3).astype(float), col, m.get("doubleSided", False)))
    return tris

def main():
    lines = open(os.path.join(W, "World.ozone")).read().splitlines()
    meshes = {}; inst = []
    for ln in lines:
        t = ln.split()
        if not t or t[0] != "Mesh.Static": continue
        name = os.path.basename(t[1])
        if name not in meshes: meshes[name] = load_glb(os.path.join(W, "Models", name))
        x, y, z, yaw = map(float, t[2:6]); sc = 1.0
        for k in t[6:]:
            if k.startswith("scale="): sc = float(k[6:])
        inst.append((name, x, y, z, yaw, sc))
    hm = np.array(Image.open(os.path.join(W, "oztex", "heightmaps", "hill_hm.png")), float) / 255.0 * 24.0
    N = hm.shape[0]; cell = 240.0 / (N - 1)
    sky = np.array(Image.open(os.path.join(W, "oztex", "sky_moonlit_clouds.png")).convert("RGB"), float) / 255.0
    moon = np.array(Image.open(os.path.join(W, "oztex", "moon_disc.png")), float) / 255.0
    glow = np.array(Image.open(os.path.join(W, "oztex", "moon_glow.png")), float) / 255.0
    grass = np.array(Image.open(os.path.join(W, "oztex", "tileset", "01_grass_night_64.png")).convert("RGB"), float).reshape(-1, 3).mean(0) / 255.0

    # ---- triangle soup in raylib space -------------------------------------------------
    T = []; C = []; D = []
    cols, rows = np.meshgrid(np.arange(N - 1), np.arange(N - 1))
    for c, r in zip(cols.ravel(), rows.ravel()):
        def P(cc, rr): return [cc * cell - 120.0, hm[rr, cc], rr * cell - 120.0]
        T.append([P(c, r), P(c + 1, r), P(c, r + 1)]); T.append([P(c + 1, r), P(c + 1, r + 1), P(c, r + 1)])
        C += [grass, grass]; D += [True, True]
    for name, x, y, z, yaw, sc in inst:
        th = math.radians(yaw); cs, sn = math.cos(th), math.sin(th)
        for pos, col, dbl in meshes[name]:
            p = pos * sc
            q = np.stack([p[..., 0] * cs + p[..., 2] * sn, p[..., 1], -p[..., 0] * sn + p[..., 2] * cs], -1) + np.array([x, z, y])
            for tri in q: T.append(tri.tolist()); C.append(col); D.append(dbl)
    BCOL = {"hedge": (0.2, 0.5, 0.2), "house_stone": (0.4, 0.4, 0.36), "window": (1.0, 0.8, 0.4), "wood": (0.28, 0.2, 0.14)}
    for ln in lines:
        tk = ln.split()
        if len(tk) < 8 or tk[0] != "add" or tk[1] != "box": continue
        cx, cy, cz, sx_, sz_, sy_ = map(float, tk[2:8]); col = (0.4, 0.4, 0.45)
        for kk, vv in BCOL.items():
            if kk in ln: col = vv
        if "moon" in ln or sx_ > 60: continue
        hx_, hy_, hz_ = sx_ / 2, sz_ / 2, sy_ / 2                        # raylib axes: x, z-up->y, y->z
        c8 = [[cx + a * hx_, cz + b * hy_, cy + c * hz_] for a in (-1, 1) for b in (-1, 1) for c in (-1, 1)]
        for f in ((0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)):
            T.append([c8[f[0]], c8[f[1]], c8[f[2]]]); T.append([c8[f[0]], c8[f[2]], c8[f[3]]]); C += [col, col]; D += [True, True]
    T = np.array(T); C = np.array(C); D = np.array(D)

    # ---- camera ---------------------------------------------------------------------------
    ps = [l.split() for l in lines if l.startswith("playerstart")][0]
    sx, sy, sz, yaw = float(ps[1]), float(ps[2]), float(ps[3]), float(ps[4])
    eye = np.array([sx, sz + 2.0, sy])
    yw = math.radians(yaw); pitch = math.radians(4.0)
    if os.environ.get('MOONLIT_CAM'):                                  # x,y,z(up),yaw,pitch override, e.g. close-ups
        ex, ey, ez, yd, pd = map(float, os.environ['MOONLIT_CAM'].split(','))
        eye = np.array([ex, ez, ey]); yw = math.radians(yd); pitch = math.radians(pd)
    f = np.array([math.sin(yw) * math.cos(pitch), math.sin(pitch), -math.cos(yw) * math.cos(pitch)])
    r = np.cross(f, [0, 1, 0]); r /= np.linalg.norm(r); u = np.cross(r, f)
    Wp, Hp = 960, 540
    foc = (Hp / 2) / math.tan(math.radians(30.0))
    V = T - eye
    cx_ = V @ r; cy_ = V @ u; cz_ = V @ f
    # lighting
    Ld = np.array([150.0, 70.0, 24.0]); Ld /= np.linalg.norm(Ld)
    n = np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]); nl = np.linalg.norm(n, axis=1, keepdims=True); n = n / np.maximum(nl, 1e-9)
    n = np.where((D & (n[:, 1] < 0))[:, None], -n, n)
    lam = np.clip(n @ Ld, 0, 1)
    fogc = np.array([0.10, 0.09, 0.20]); amb = np.array([0.17, 0.16, 0.30]); moonc = np.array([0.59, 0.63, 0.91]) * 0.55
    lit = C * (amb * 2.2 + moonc * 2.0 * lam[:, None])
    dist = np.linalg.norm(T.mean(1) - eye, axis=1)
    fog = 1 - np.exp(-(dist * 0.0045) ** 1.0 * 1.6)
    colr = lit * (1 - fog[:, None]) + fogc * fog[:, None]

    # ---- sky layer --------------------------------------------------------------------------
    img = np.zeros((Hp, Wp, 3)); zb = np.full((Hp, Wp), 1e9)
    px, py = np.meshgrid(np.arange(Wp), np.arange(Hp))
    dirv = (r[None, None] * ((px - Wp / 2 + 0.5) / foc)[..., None] + u[None, None] * (-(py - Hp / 2 + 0.5) / foc)[..., None] + f[None, None])
    dirv /= np.linalg.norm(dirv, axis=-1, keepdims=True)
    az = (np.arctan2(dirv[..., 2], dirv[..., 0]) / (2 * math.pi)) % 1.0
    el = np.arcsin(np.clip(dirv[..., 1], -1, 1))
    sv = np.clip((0.5 - el / math.pi) * sky.shape[0], 0, sky.shape[0] - 1).astype(int)
    su = np.clip(az * sky.shape[1], 0, sky.shape[1] - 1).astype(int)
    img[:] = sky[sv, su] * 1.25
    with np.errstate(divide="ignore", invalid="ignore"):
        tpl = (170.0 - eye[0]) / dirv[..., 0]
    hy_ = eye[2] + dirv[..., 2] * tpl; hz_ = eye[1] + dirv[..., 1] * tpl
    for half, tex in ((29.0, glow), (15.0, moon)):
        a = (hy_ + 30.0) / (2 * half) + 0.5; b = 0.5 - (hz_ - 34.0) / (2 * half)
        ok = (tpl > 0) & (a >= 0) & (a < 1) & (b >= 0) & (b < 1)
        ti = np.clip((b * tex.shape[0]).astype(int), 0, tex.shape[0] - 1); tj = np.clip((a * tex.shape[1]).astype(int), 0, tex.shape[1] - 1)
        s = tex[ti, tj]; al = (s[..., 3] * ok)[..., None]
        img = img * (1 - al) + s[..., :3] * al

    # ---- raster -------------------------------------------------------------------------------
    sxp = Wp / 2 + cx_ / np.maximum(cz_, 1e-6) * foc; syp = Hp / 2 - cy_ / np.maximum(cz_, 1e-6) * foc
    order = np.argsort(-dist)            # far to near is irrelevant with z-buffer; kept for stable output
    for i in order:
        if (cz_[i] < 0.3).any() or dist[i] > 330: continue
        xs = sxp[i]; ys = syp[i]
        x0 = int(max(0, math.floor(xs.min()))); x1 = int(min(Wp - 1, math.ceil(xs.max())))
        y0 = int(max(0, math.floor(ys.min()))); y1 = int(min(Hp - 1, math.ceil(ys.max())))
        if x0 > x1 or y0 > y1: continue
        area = (xs[1] - xs[0]) * (ys[2] - ys[0]) - (xs[2] - xs[0]) * (ys[1] - ys[0])    # screen space (y down)
        if abs(area) < 1e-9: continue
        if not D[i] and area < 0: continue                  # back-face cull: CCW (y up) = negative area with y down
        gx, gy = np.meshgrid(np.arange(x0, x1 + 1) + 0.5, np.arange(y0, y1 + 1) + 0.5)
        w0 = ((xs[1] - gx) * (ys[2] - gy) - (xs[2] - gx) * (ys[1] - gy)) / area
        w1 = ((xs[2] - gx) * (ys[0] - gy) - (xs[0] - gx) * (ys[2] - gy)) / area
        w2 = 1 - w0 - w1
        m = (w0 >= 0) & (w1 >= 0) & (w2 >= 0)
        if not m.any(): continue
        z = w0 * cz_[i, 0] + w1 * cz_[i, 1] + w2 * cz_[i, 2]
        sub = zb[y0:y1 + 1, x0:x1 + 1]; upd = m & (z < sub)
        sub[upd] = z[upd]; img[y0:y1 + 1, x0:x1 + 1][upd] = colr[i]
    out = (np.clip(img, 0, 1) * 255).astype(np.uint8)
    Image.fromarray(out).save(os.path.join(OUT, "view_from_spawn.png"))

    # ---- top-down map -------------------------------------------------------------------------
    M = 720; sc = M / 240.0
    gy_, gx_ = np.gradient(hm)
    shade = np.clip(0.6 + (-gx_ * 0.8 - gy_ * 0.6) * 0.5, 0.2, 1.2)
    col = np.stack([hm / 24.0 * 0.5 + 0.1, hm / 24.0 * 0.6 + 0.2, hm / 24.0 * 0.4 + 0.2], -1) * shade[..., None]
    top = Image.fromarray((np.clip(col, 0, 1) * 255).astype(np.uint8)).resize((M, M), Image.BICUBIC)
    dr = ImageDraw.Draw(top)
    for name, x, y, z, yaw, s_ in inst:
        px_ = (x + 120) * sc; py_ = (y + 120) * sc
        colr_ = {"fir": (20, 70, 30), "stone_wall_arc": (200, 200, 210), "iron": (255, 255, 255), "grass_tuft": (90, 160, 80)}
        c2 = next((v for k, v in colr_.items() if name.startswith(k)), (230, 190, 90))
        if name.startswith("fir"): dr.ellipse([px_ - 3, py_ - 3, px_ + 3, py_ + 3], fill=c2)
        elif name != "hill_path_ramp": dr.point((px_, py_), fill=c2)
    for nm_, tl in meshes.items():
        if nm_.startswith("path_") or nm_.startswith("hill_path"):
            for pos, _c, _d in tl:
                for tri in pos:
                    cxy = tri.mean(0); dr.ellipse([(cxy[0] + 120) * sc - 2, (cxy[2] + 120) * sc - 2, (cxy[0] + 120) * sc + 2, (cxy[2] + 120) * sc + 2], fill=(240, 200, 110))
    px_, py_ = (sx + 120) * sc, (sy + 120) * sc
    dr.ellipse([px_ - 5, py_ - 5, px_ + 5, py_ + 5], outline=(255, 60, 60), width=2)
    top.transpose(Image.FLIP_TOP_BOTTOM).save(os.path.join(OUT, "topdown_map.png"))   # +Y up like the editor

    # ---- texture contact sheet ------------------------------------------------------------------
    tex = []
    for d_ in (os.path.join(W, "oztex", "tileset"), os.path.join(W, "oztex")):
        for fn in sorted(os.listdir(d_)):
            if fn.endswith(".png") and not fn.startswith("sky"): tex.append(os.path.join(d_, fn))
    cell_ = 160; cols_ = 5; rows_ = (len(tex) + cols_ - 1) // cols_
    sheet = Image.new("RGB", (cols_ * cell_, rows_ * (cell_ + 18)), (24, 22, 30)); d2 = ImageDraw.Draw(sheet)
    for k, p in enumerate(tex):
        im = Image.open(p).convert("RGBA"); sc_ = min(cell_ / im.width, cell_ / im.height)
        im2 = im.resize((max(1, int(im.width * sc_)), max(1, int(im.height * sc_))), Image.NEAREST)
        bg = Image.new("RGBA", im2.size, (60, 56, 70, 255)); bg.alpha_composite(im2)
        x0 = (k % cols_) * cell_; y0 = (k // cols_) * (cell_ + 18)
        sheet.paste(bg.convert("RGB"), (x0, y0)); d2.text((x0 + 2, y0 + cell_ + 3), os.path.basename(p)[:24], fill=(220, 220, 230))
    sheet.save(os.path.join(OUT, "texture_sheet.png"))
    skyim = Image.open(os.path.join(W, "oztex", "sky_moonlit_clouds.png")).convert("RGB"); skyim.save(os.path.join(OUT, "sky_panorama.png"))
    print("wrote", OUT, "| triangles rendered:", len(T))

main()
