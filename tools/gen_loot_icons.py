#!/usr/bin/env python3
"""Painted 128x128 icons for the NPC loot and quest items (dark PS1 look).
Usage: python3 tools/gen_loot_icons.py"""
import math, os, random
import cairocffi as cairo
import numpy as np
from PIL import Image, ImageFilter

S = 512  # painted large, reduced once
ROOT = os.path.join(os.path.dirname(__file__), "..", "GameData", "Global", "Items")

def canvas():
    surf = cairo.ImageSurface(cairo.FORMAT_ARGB32, S, S)
    return surf, cairo.Context(surf)

def blob(c, pts):
    """Closed smooth outline through pts."""
    n = len(pts)
    mid = lambda a, b: ((a[0] + b[0]) / 2, (a[1] + b[1]) / 2)
    c.move_to(*mid(pts[-1], pts[0]))
    for i in range(n):
        p, q = pts[i], mid(pts[i], pts[(i + 1) % n])
        x0, y0 = c.get_current_point()
        c.curve_to(x0 + (p[0] - x0) * 2 / 3, y0 + (p[1] - y0) * 2 / 3,
                   q[0] + (p[0] - q[0]) * 2 / 3, q[1] + (p[1] - q[1]) * 2 / 3, *q)
    c.close_path()

def paint(c, pts, light, dark, rim=(0.04, 0.02, 0.03), seed=1, dabs=380):
    """Fill a shape with a lit gradient, brush dabs and a dark outline."""
    rnd = random.Random(seed)
    xs, ys = [p[0] for p in pts], [p[1] for p in pts]
    c.save()
    blob(c, pts)
    c.clip()
    g = cairo.RadialGradient(min(xs) * .65 + max(xs) * .35, min(ys) * .7 + max(ys) * .3, 10,
                             sum(xs) / len(xs), sum(ys) / len(ys), max(max(xs) - min(xs), max(ys) - min(ys)) * .7)
    g.add_color_stop_rgb(0, *light)
    g.add_color_stop_rgb(1, *dark)
    c.set_source(g)
    c.paint()
    for _ in range(dabs):
        x, y = rnd.uniform(min(xs), max(xs)), rnd.uniform(min(ys), max(ys))
        k = rnd.uniform(0, 1)
        col = [a * k + b * (1 - k) for a, b in zip(light, dark)]
        c.set_source_rgba(*col, rnd.uniform(.15, .45))
        c.save(); c.translate(x, y); c.rotate(rnd.uniform(-.9, .9)); c.scale(rnd.uniform(9, 26), rnd.uniform(3, 8))
        c.arc(0, 0, 1, 0, 2 * math.pi); c.restore(); c.fill()
    c.restore()
    blob(c, pts)
    c.set_source_rgb(*rim); c.set_line_width(12); c.stroke()

def stroke(c, pts, col, w, a=1.0):
    c.set_source_rgba(*col, a); c.set_line_width(w); c.set_line_cap(cairo.LINE_CAP_ROUND)
    c.move_to(*pts[0])
    if len(pts) == 4: c.curve_to(*pts[1], *pts[2], *pts[3])
    else:
        for p in pts[1:]: c.line_to(*p)
    c.stroke()

def disc(c, x, y, r, col, a=1.0):
    c.set_source_rgba(*col, a); c.arc(x, y, r, 0, 2 * math.pi); c.fill()

def boar(c):
    stroke(c, [(330, 190), (400, 120)], (.75, .68, .52), 62)
    disc(c, 412, 92, 38, (.82, .76, .6)); disc(c, 444, 128, 34, (.72, .66, .5))
    paint(c, [(80, 300), (120, 190), (240, 150), (360, 200), (390, 290), (310, 400), (180, 430), (90, 390)],
          (.66, .24, .18), (.22, .05, .05), seed=2)
    stroke(c, [(120, 310), (170, 220), (280, 200), (350, 260)], (.86, .68, .56), 20, .85)
    stroke(c, [(160, 370), (220, 320), (280, 340), (330, 300)], (.8, .56, .46), 11, .7)

def hide(c):
    paint(c, [(100, 80), (190, 130), (260, 90), (330, 130), (420, 70), (390, 190), (450, 250), (380, 300),
              (430, 440), (320, 390), (290, 460), (230, 380), (90, 440), (140, 300), (60, 240), (140, 200)],
          (.55, .39, .21), (.17, .1, .06), seed=3, dabs=700)
    for x0, y0 in ((180, 200), (300, 270), (220, 320)):
        stroke(c, [(x0, y0), (x0 + 22, y0 + 40), (x0 + 6, y0 + 64)], (.05, .03, .02), 12)
    stroke(c, [(150, 150), (250, 170), (300, 140), (380, 130)], (.75, .58, .34), 8, .6)

def vial(c, liquid, dim):
    paint(c, [(205, 120), (307, 120), (300, 190), (390, 300), (370, 420), (256, 455), (142, 420), (122, 300), (212, 190)],
          (.36, .44, .46), (.07, .09, .11), seed=4, dabs=120)
    paint(c, [(150, 290), (256, 265), (362, 290), (350, 400), (256, 432), (162, 400)], liquid, dim, seed=5)
    paint(c, [(196, 62), (316, 62), (308, 130), (204, 130)], (.55, .4, .22), (.2, .13, .07), seed=6, dabs=60)
    stroke(c, [(170, 300), (165, 350), (180, 385), (205, 405)], (.95, 1, .95), 16, .5)

def venom(c):
    vial(c, (.6, .9, .2), (.1, .28, .04))
    for x, y, r in ((230, 330, 15), (290, 370, 10), (260, 300, 7)):
        disc(c, x, y, r, (.86, 1, .55), .8)

def gland(c):
    for pts in ([(250, 250), (170, 130), (110, 120), (60, 170)], [(260, 250), (340, 140), (420, 120), (460, 80)],
                [(250, 280), (170, 380), (120, 430), (60, 420)], [(270, 280), (370, 360), (390, 440), (450, 460)]):
        stroke(c, pts, (.78, .84, .95), 7, .75)
    paint(c, [(256, 130), (350, 190), (370, 300), (310, 400), (210, 405), (145, 320), (160, 210)],
          (.72, .66, .93), (.17, .12, .33), seed=7, dabs=260)
    for pts in ([(190, 200), (240, 260), (230, 320), (270, 380)], [(310, 190), (290, 250), (340, 290), (330, 350)]):
        stroke(c, pts, (.93, .9, 1), 9, .65)
    disc(c, 215, 205, 26, (1, 1, 1), .35)

def letter(c):
    paint(c, [(60, 140), (130, 125), (260, 135), (440, 120), (455, 200), (450, 380), (380, 395), (250, 385), (70, 400), (62, 270)],
          (.82, .72, .5), (.38, .29, .16), seed=8, dabs=300)
    stroke(c, [(78, 145), (256, 290), (438, 132)], (.28, .2, .1), 11)
    stroke(c, [(82, 385), (205, 255)], (.28, .2, .1), 8, .8)
    stroke(c, [(432, 378), (308, 255)], (.28, .2, .1), 8, .8)
    paint(c, [(256, 245), (305, 268), (308, 318), (262, 345), (214, 325), (210, 272)], (.75, .1, .08), (.26, .02, .03), seed=9, dabs=50)
    disc(c, 259, 294, 16, (.95, .55, .35), .7)

def finish(surf, path):
    a = np.frombuffer(surf.get_data(), np.uint8).reshape(S, S, 4).astype(np.float32)
    alpha = a[..., 3:4]
    rgb = np.where(alpha > 0, a[..., 2::-1] * 255.0 / np.maximum(alpha, 1), 0)   # BGRA premultiplied
    rgb = np.clip(rgb + np.random.RandomState(11).normal(0, 9, (S, S, 1)), 0, 255)
    im = Image.fromarray(np.dstack([rgb, alpha]).astype(np.uint8), "RGBA").resize((128, 128), Image.LANCZOS)
    a_ = im.getchannel("A")
    im = im.filter(ImageFilter.UnsharpMask(1.2, 80, 2))
    im.putalpha(a_)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    im.save(path)

for name, fn in (("Junk/BoarMeat", boar), ("Junk/TatteredHide", hide), ("Junk/SpiderVenom", venom),
                 ("Quest/ShadowsilkGland", gland), ("Quest/SealedLetter", letter)):
    surf, ctx = canvas()
    fn(ctx)
    surf.flush()
    finish(surf, os.path.join(ROOT, name + ".png"))
    print("wrote", name)
