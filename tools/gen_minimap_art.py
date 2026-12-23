#!/usr/bin/env python3
"""The minimap dial: the navy radar with a silver-blue bezel from the UI layout.
Usage: python3 tools/gen_minimap_art.py"""
import math, os
import cairocffi as cairo

S = 384
OUT = os.path.join(os.path.dirname(__file__), "..", "GameData", "Tex", "Engine", "UI", "ui_minimap.png")

def rgb(r, g, b, a=1.0):
    return r / 255, g / 255, b / 255, a

surf = cairo.ImageSurface(cairo.FORMAT_ARGB32, S, S)
c = cairo.Context(surf)
m = S / 2

def circle(r):
    c.new_path(); c.arc(m, m, r, 0, 2 * math.pi)

# dark rim, bevelled silver band, inner lip
circle(m - 2); c.set_source_rgba(*rgb(8, 13, 24, .95)); c.fill()
band = cairo.LinearGradient(0, 0, S, S)
for at, col in ((0, (188, 208, 236)), (.35, (104, 128, 164)), (.65, (62, 78, 108)), (1, (140, 164, 200))):
    band.add_color_stop_rgba(at, *rgb(*col))
circle(m - 6); c.set_source(band); c.fill()
circle(m - 18); c.set_source_rgba(*rgb(14, 22, 40)); c.fill()
face = cairo.RadialGradient(m, m * .8, 10, m, m, m - 22)
face.add_color_stop_rgba(0, *rgb(34, 46, 66, .93))
face.add_color_stop_rgba(1, *rgb(14, 22, 38, .93))
circle(m - 24); c.set_source(face); c.fill()
circle(m - 24); c.set_source_rgba(*rgb(170, 196, 232, .55)); c.set_line_width(3); c.stroke()

# range rings and cross hairs
c.set_line_width(2.5); c.set_source_rgba(*rgb(78, 116, 160, .65))
for k in (.33, .66):
    circle((m - 24) * k); c.stroke()
for x0, y0, x1, y1 in ((24, m, S - 24, m), (m, 24, m, S - 24)):
    c.move_to(x0, y0); c.line_to(x1, y1); c.stroke()

# studs and ticks on the bezel, like the corner notches of the other frames
for i in range(24):
    a = i * math.pi / 12
    big = i % 6 == 0
    r0, r1 = m - (17 if big else 15), m - (5 if big else 9)
    c.set_source_rgba(*(rgb(20, 30, 52) if big else rgb(40, 54, 82, .8)))
    c.set_line_width(9 if big else 3)
    c.move_to(m + math.cos(a) * r0, m + math.sin(a) * r0)
    c.line_to(m + math.cos(a) * r1, m + math.sin(a) * r1)
    c.stroke()
    if big:
        c.new_path()
        c.arc(m + math.cos(a) * (m - 11), m + math.sin(a) * (m - 11), 4, 0, 2 * math.pi)
        c.set_source_rgba(*rgb(200, 224, 255)); c.fill()

surf.write_to_png(OUT)
print("wrote", OUT)
