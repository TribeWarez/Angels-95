#!/usr/bin/env python3
"""NPC models from the concept paintings in gfx/npc.

Each figure is cut out of its painting and "inflated": a low-poly front and back
shell whose depth follows the distance to the silhouette, textured with the
painting itself (the back is a darkened, softened copy). The alpha-masked,
double-sided material keeps the painted outline crisp.

    python3 tools/gen_npc_models.py <concept dir>      # writes GameData/Global/Models/Npc/*.glb
"""
import json, os, struct, sys
import cv2
import numpy as np

SRC = sys.argv[1] if len(sys.argv) > 1 else "../gfx/npc"
OUT = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "GameData/Global/Models/Npc")
QG = "questgivers_oakhaven scout captain and shadowfen herbalist sage.jpeg"

# name: (painting, crop as fractions x0 y0 x1 y1, height in game units)
FIGURES = {
    "scout_captain": (QG, (0.14, 0.135, 0.46, 0.928), 3.1),
    "herbalist_sage": (QG, (0.55, 0.155, 0.87, 0.928), 3.0),
    "merchant": ("merchant.jpeg", (0.19, 0.05, 0.81, 0.92), 3.0),
    "blacksmith": ("blacksmit.jpeg", (0.12, 0.06, 0.82, 0.93), 3.05),
}
COLS, TEX_H, GAMMA = 46, 640, 1.5      # GAMMA pre-compensates the lit shader's lift


def cut_out(img):
    """Mask of the figure against the cream paper."""
    h, w = img.shape[:2]
    lab = cv2.cvtColor(img, cv2.COLOR_BGR2LAB).astype(np.float32)
    border = np.concatenate([lab[:, :6].reshape(-1, 3), lab[:, -6:].reshape(-1, 3), lab[:6].reshape(-1, 3)])
    dist = np.linalg.norm(lab - np.median(border, axis=0), axis=2)
    gm = np.full((h, w), cv2.GC_PR_BGD, np.uint8)
    gm[dist > 14] = cv2.GC_PR_FGD
    gm[dist > 45] = cv2.GC_FGD
    gm[:4] = gm[:, :4] = gm[:, -4:] = cv2.GC_BGD
    bg, fg = np.zeros((1, 65)), np.zeros((1, 65))
    cv2.grabCut(img, gm, None, bg, fg, 4, cv2.GC_INIT_WITH_MASK)
    m = np.isin(gm, (cv2.GC_FGD, cv2.GC_PR_FGD)).astype(np.uint8)
    # The soft ground shadow is pale and grey: not part of the figure.
    low = np.zeros_like(m)
    low[int(h * 0.90):] = 1
    hsv = cv2.cvtColor(img, cv2.COLOR_BGR2HSV)
    pale = (hsv[:, :, 2] > 120) & (hsv[:, :, 1] < 110)
    m[(low == 1) & ((dist < 40) | pale)] = 0
    m = cv2.morphologyEx(m, cv2.MORPH_OPEN, np.ones((3, 3), np.uint8))
    n, lbl, stats, _ = cv2.connectedComponentsWithStats(m)
    keep = 1 + int(np.argmax(stats[1:, cv2.CC_STAT_AREA]))
    return (lbl == keep).astype(np.uint8)


def build(name, painting, crop, height):
    img = cv2.imread(os.path.join(SRC, painting))
    H, W = img.shape[:2]
    x0, y0, x1, y1 = crop
    img = img[int(H * y0):int(H * y1), int(W * x0):int(W * x1)]
    img = cv2.resize(img, (int(img.shape[1] * TEX_H / img.shape[0]), TEX_H), interpolation=cv2.INTER_AREA)
    mask = cut_out(img)
    ys, xs = np.nonzero(mask)
    img = img[ys.min():ys.max() + 1, xs.min():xs.max() + 1]
    mask = mask[ys.min():ys.max() + 1, xs.min():xs.max() + 1]
    img = cv2.copyMakeBorder(img, 4, 4, 4, 4, cv2.BORDER_REPLICATE)
    mask = cv2.copyMakeBorder(mask, 4, 4, 4, 4, cv2.BORDER_CONSTANT)
    h, w = mask.shape

    # Bleed the figure's colours outward so mip-mapping never pulls in paper.
    bled = cv2.inpaint(img, ((1 - mask) * 255).astype(np.uint8), 3, cv2.INPAINT_NS)
    alpha = cv2.GaussianBlur((mask * 255).astype(np.uint8), (3, 3), 0)
    lut = (np.linspace(0, 1, 256) ** GAMMA * 255).astype(np.uint8)
    front = cv2.LUT(bled, lut)
    back = cv2.LUT(cv2.GaussianBlur(bled, (0, 0), 3.0), (lut * 0.62).astype(np.uint8))
    atlas = np.concatenate([np.dstack([front, alpha]), np.dstack([back, alpha])], axis=1)

    px = (h - 8) / height                       # pixels per game unit
    dist = cv2.distanceTransform(mask, cv2.DIST_L2, 5)
    depth = np.minimum(np.sqrt(np.maximum(dist, 0) / px) * 0.42, 0.34)
    depth = cv2.GaussianBlur(depth.astype(np.float32), (0, 0), px * 0.05) * (dist > 0)
    rows = int(round(COLS * h / w))
    gx = np.linspace(0, w - 1, COLS + 1)
    gy = np.linspace(0, h - 1, rows + 1)
    at = lambda a, x, y: a[int(round(y)), int(round(x))]
    # A cell is kept when any pixel of it belongs to the figure; alpha trims it.
    keep = [[mask[int(gy[j]):int(gy[j + 1]) + 1, int(gx[i]):int(gx[i + 1]) + 1].any()
             for i in range(COLS)] for j in range(rows)]

    pos, nrm, uv, idx = [], [], [], []
    for side in (1, -1):
        ids = {}

        def vert(i, j):
            if (i, j) not in ids:
                x, y = gx[i], gy[j]
                ids[(i, j)] = len(pos)
                z = side * float(at(depth, x, y))
                pos.append(((x - w / 2) / px, (h - 4 - y) / px, z))
                e = 6
                dzdx = (depth[int(y), min(w - 1, int(x) + e)] - depth[int(y), max(0, int(x) - e)]) / (2 * e / px)
                dzdy = (depth[min(h - 1, int(y) + e), int(x)] - depth[max(0, int(y) - e), int(x)]) / (2 * e / px)
                n = np.array((-dzdx, dzdy, 1.0))
                n /= np.linalg.norm(n)
                nrm.append((float(n[0]), float(n[1]), float(n[2]) * side))
                uv.append(((x / w) * 0.5 + (0.0 if side > 0 else 0.5), y / h))
            return ids[(i, j)]

        for j in range(rows):
            for i in range(COLS):
                if not keep[j][i]:
                    continue
                a, b, c, d = vert(i, j), vert(i + 1, j), vert(i + 1, j + 1), vert(i, j + 1)
                idx += [a, d, c, a, c, b] if side > 0 else [a, c, d, a, b, c]

    ok, png = cv2.imencode(".png", atlas)
    write_glb(os.path.join(OUT, name + ".glb"), np.array(pos, np.float32), np.array(nrm, np.float32),
              np.array(uv, np.float32), np.array(idx, np.uint16), png.tobytes())
    print(f"{name}: {len(idx) // 3} triangles, {w}x{h} px")


def write_glb(path, pos, nrm, uv, idx, png):
    chunks, views = [], []
    offset = 0
    for data, target in ((pos.tobytes(), 34962), (nrm.tobytes(), 34962), (uv.tobytes(), 34962),
                         (idx.tobytes(), 34963), (png, None)):
        v = {"buffer": 0, "byteOffset": offset, "byteLength": len(data)}
        if target:
            v["target"] = target
        views.append(v)
        data += b"\0" * (-len(data) % 4)
        chunks.append(data)
        offset += len(data)
    doc = {
        "asset": {"version": "2.0", "generator": "gen_npc_models.py"},
        "extras": {"oz_filter": "trilinear"},
        "scene": 0, "scenes": [{"nodes": [0]}], "nodes": [{"mesh": 0}],
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2},
                                    "indices": 3, "material": 0}]}],
        "materials": [{"alphaMode": "MASK", "alphaCutoff": 0.5, "doubleSided": True,
                       "pbrMetallicRoughness": {"baseColorTexture": {"index": 0},
                                                "metallicFactor": 0.0, "roughnessFactor": 1.0}}],
        "textures": [{"source": 0}], "images": [{"bufferView": 4, "mimeType": "image/png"}],
        "buffers": [{"byteLength": offset}], "bufferViews": views,
        "accessors": [
            {"bufferView": 0, "componentType": 5126, "count": len(pos), "type": "VEC3",
             "min": pos.min(axis=0).tolist(), "max": pos.max(axis=0).tolist()},
            {"bufferView": 1, "componentType": 5126, "count": len(nrm), "type": "VEC3"},
            {"bufferView": 2, "componentType": 5126, "count": len(uv), "type": "VEC2"},
            {"bufferView": 3, "componentType": 5123, "count": len(idx), "type": "SCALAR"},
        ],
    }
    js = json.dumps(doc, separators=(",", ":")).encode()
    js += b" " * (-len(js) % 4)
    body = b"".join(chunks)
    with open(path, "wb") as f:
        f.write(struct.pack("<III", 0x46546C67, 2, 12 + 8 + len(js) + 8 + len(body)))
        f.write(struct.pack("<II", len(js), 0x4E4F534A) + js)
        f.write(struct.pack("<II", len(body), 0x004E4942) + body)


if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    for name, spec in FIGURES.items():
        build(name, *spec)
