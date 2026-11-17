#!/usr/bin/env python3
"""
"Welcome to My Oasis" wooden sign - 300 x 250 mm, landscape, 5 mm basswood/birch.

Output (mm, 1:1):
  welcome-to-my-oasis.svg  - ENGRAVE (black fill) + CUT (red hairline outline)
  welcome-to-my-oasis.dxf  - same layers as closed polylines

Usage: python3 generate.py <dancing-script-700.woff>
Re-uses the drawing helpers from ../my-oasis-stake/generate.py.
"""
import importlib.util
import math
import os
import sys

import ezdxf
from shapely import affinity
from shapely.geometry import LineString, MultiPolygon, Point, Polygon, box
from shapely.ops import unary_union

here = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("stake", os.path.join(here, "..", "my-oasis-stake", "generate.py"))
st = importlib.util.module_from_spec(spec)
spec.loader.exec_module(st)
bez, tapered, Painter, leaf, heart, place_text = st.bez, st.tapered, st.Painter, st.leaf, st.heart, st.place_text

W, H = 300.0, 250.0
CX = W / 2
LW = 0.9            # main line weight of the line art
FW = 1.1            # frame line weight
INSET, NOTCH = 10.0, 9.0


def mirror(g):
    return affinity.scale(g, -1, 1, origin=(CX, 0))


def both(g):
    return unary_union([g, mirror(g)])


def dot(x, y, r=0.75):
    return Point(x, y).buffer(r, quad_segs=12)


def spiral(cx, cy, r0, turns, start_deg, cw=True, n=60):
    pts = []
    for i in range(n + 1):
        t = i / n
        a = math.radians(start_deg) + (1 if cw else -1) * 2 * math.pi * turns * t
        r = r0 * (1 - 0.75 * t)
        pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts


# ------------------------------------------------------------------ pieces
def frame():
    inner = box(INSET, INSET, W - INSET, H - INSET)
    for x in (INSET, W - INSET):
        for y in (INSET, H - INSET):
            inner = inner.difference(Point(x, y).buffer(NOTCH, quad_segs=24))
    return inner, inner.exterior.buffer(FW / 2, quad_segs=8)


def lotus(cx, base_y, s=1.0, w=LW):
    """Side view lotus, back petals first."""
    p = Painter()
    petals = [(-84, 13, 6.5, 0), (84, 13, 6.5, 0),
              (-58, 16, 9.5, 0), (58, 16, 9.5, 0),
              (-29, 18, 11, 0), (29, 18, 11, 0),
              (0, 19, 12.5, 0)]
    for a, L, Wd, b in petals:
        g = st.place(leaf(L * s, Wd * s, 0.8, b), a, cx, base_y)
        p.shape(g, w)
        if abs(a) < 60:
            r = math.radians(a - 90)
            p.line([(cx + math.cos(r) * L * s * 0.3, base_y + math.sin(r) * L * s * 0.3),
                    (cx + math.cos(r) * L * s * 0.7, base_y + math.sin(r) * L * s * 0.7)], w * 0.6)
    # base cup
    p.line(bez((cx - 9 * s, base_y + 0.5 * s), (cx - 5 * s, base_y + 3.5 * s),
               (cx + 5 * s, base_y + 3.5 * s), (cx + 9 * s, base_y + 0.5 * s), 30), w)
    return p.ink


def flourish_top():
    """Left half of the top scroll (mirrored later)."""
    parts = []
    main = bez((126, 34), (105, 40), (80, 22), (52, 30), 60)
    curl = spiral(48.0, 34.5, 4.6, 1.15, -80, cw=False)
    parts.append(tapered(main, 1.5, 0.5, 0.9))
    parts.append(tapered([main[-1]] + curl, 1.0, 0.9, 0.3))
    parts += [dot(110, 29), dot(114.5, 30.3), dot(119, 31.2)]
    parts.append(heart(26, 27, 8.5))
    parts.append(heart(116, 21.5, 5.5))
    parts += [dot(100, 26.5, 0.6), dot(96, 26, 0.6)]
    return unary_union(parts)


def flourish_bottom():
    parts = []
    main = bez((127, 222), (108, 214), (95, 228), (78, 220), 60)
    curl = spiral(77.0, 215.0, 4.0, 1.1, 90, cw=True)
    parts.append(tapered(main, 1.5, 0.5, 0.9))
    parts.append(tapered([main[-1]] + curl, 1.0, 0.9, 0.3))
    parts += [dot(109, 218), dot(113.5, 219), dot(118, 219.6)]
    parts += [dot(99, 224.5, 0.6), dot(103, 225.3, 0.6)]
    parts.append(heart(94, 203, 6))
    return unary_union(parts)


def vine_left():
    p = Painter()
    path = bez((23, 46), (14, 80), (31, 110), (21, 160), 120)
    p.line(path, 0.8)
    # leaves along the vine, alternating sides
    for i, (k, side) in enumerate([(14, 1), (30, -1), (48, 1), (66, -1), (84, 1), (102, -1)]):
        x0, y0 = path[k]
        x1, y1 = path[k + 2]
        ang = math.degrees(math.atan2(y1 - y0, x1 - x0)) + 90  # leaf axis along tangent
        g = st.place(leaf(7.5, 3.6, 0.8, 0), ang + 180 + side * 45, x0, y0)
        p.shape(g, 0.7)
        r = math.radians(ang + 180 + side * 45 - 90)
        p.line([(x0 + math.cos(r) * 1.5, y0 + math.sin(r) * 1.5), (x0 + math.cos(r) * 5, y0 + math.sin(r) * 5)], 0.4)
    parts = [p.ink, heart(30, 74, 5.5), heart(13.5, 138, 5),
             dot(28, 55, 0.7), dot(28.5, 59, 0.7), dot(15, 112, 0.7), dot(15.5, 116, 0.7)]
    return unary_union(parts)


def cactus_corner():
    """Saguaro + succulent + ground mound, bottom-left corner."""
    p = Painter()
    tx, top, bot, tw = 33.0, 162.0, 236.0, 11.0
    trunk = LineString([(tx, top + tw / 2), (tx, bot)]).buffer(tw / 2, quad_segs=16)
    larm = LineString([(tx - 3, 205), (tx - 10, 204), (tx - 11.5, 200), (tx - 11.5, 186)]).buffer(3.4, quad_segs=16)
    rarm = LineString([(tx + 3, 196), (tx + 10, 195), (tx + 11.5, 191), (tx + 11.5, 180)]).buffer(3.4, quad_segs=16)
    for g in (larm, rarm):
        p.shape(g, LW)
    p.shape(trunk, LW)
    for dx in (-2.6, 2.6):
        p.line(bez((tx + dx * 0.7, top + 3), (tx + dx, top + 10), (tx + dx, 210), (tx + dx, bot), 40), 0.55,
               clip=trunk.buffer(-1.0))
    p.line([(tx - 11.5, 186), (tx - 11.5, 203)], 0.55, clip=larm.buffer(-1.0))
    p.line([(tx + 11.5, 180), (tx + 11.5, 194)], 0.55, clip=rarm.buffer(-1.0))
    for (x, y, a) in [(tx - 5.5, 175, 200), (tx + 5.5, 183, -20), (tx - 5.5, 192, 200), (tx + 5.5, 212, -20),
                      (tx - 2.5, top + 0.6, 240), (tx + 2.5, top + 0.6, -60), (tx - 14.9, 190, 200),
                      (tx + 14.9, 184, -20), (tx - 5.5, 220, 200)]:
        r = math.radians(a)
        p.line([(x, y), (x + 2 * math.cos(r), y + 2 * math.sin(r))], 0.45)
    # succulent in front, at the foot of the cactus
    succ = lotus(58, 233, 0.62, 0.8)
    p.ink = p.ink.difference(unary_union([st.place(leaf(L * 0.62, Wd * 0.62, 0.8, 0), a, 58, 233)
                                          for a, L, Wd in [(-84, 13, 6.5), (84, 13, 6.5), (-58, 16, 9.5), (58, 16, 9.5),
                                                           (-29, 18, 11), (29, 18, 11), (0, 19, 12.5)]]).buffer(0.2))
    p.ink = unary_union([p.ink, succ])
    # ground mounds
    for c in (bez((8, 239), (22, 231.5), (44, 231.5), (54, 237.5), 40),
              bez((62, 238), (74, 232), (88, 234), (98, 241), 40)):
        p.ink = p.ink.difference(Polygon(c + [(c[-1][0], 250), (c[0][0], 250)]).buffer(0))
        p.line(c, LW)
    return p.ink


# ------------------------------------------------------------------ build
def build(script_font):
    inner, frame_line = frame()
    ink = [frame_line]

    ink.append(lotus(CX, 43, 1.05))
    ink.append(lotus(CX, 236, 1.0))
    ink.append(both(flourish_top()))
    ink.append(both(flourish_bottom()))
    ink.append(both(vine_left()))
    ink.append(both(cactus_corner()))

    def line_of_text(txt, width, baseline, kern=None):
        g, _ = place_text(script_font, txt, 40, 0, 0, kern=kern, ref="M")
        x0, _, x1, _ = g.bounds
        k = width / (x1 - x0)
        g = affinity.scale(g, k, k, origin=(0, 0))
        x0, _, x1, _ = g.bounds
        return affinity.translate(g, CX - (x0 + x1) / 2, baseline)

    ink.append(line_of_text("Welcome to", 196, 108))
    ink.append(line_of_text("My Oasis", 178, 176, kern={1: -40, 2: -95}))
    swash = bez((150, 188), (190, 191), (230, 188), (248, 172), 60)
    ink.append(tapered(swash, 2.0, 0.4, 0.3))

    art = unary_union(ink)
    clip = inner.buffer(FW / 2 + 0.01)
    art = art.intersection(clip).simplify(0.02)
    polys = list(art.geoms) if isinstance(art, MultiPolygon) else [art]
    return [q for q in polys if q.area > 0.05]


def ring_d(coords):
    c = list(coords)
    return "M " + " L ".join(f"{x:.3f},{y:.3f}" for x, y in c[:-1]) + " Z"


def write_svg(polys, path, margin=2.0):
    d = " ".join(ring_d(q.exterior.coords) + " " + " ".join(ring_d(i.coords) for i in q.interiors) for q in polys)
    Wd, Hd = W + 2 * margin, H + 2 * margin
    open(path, "w").write(f'''<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" xmlns:inkscape="http://www.inkscape.org/namespaces/inkscape"
     width="{Wd:.1f}mm" height="{Hd:.1f}mm" viewBox="{-margin} {-margin} {Wd:.1f} {Hd:.1f}">
  <title>Welcome to My Oasis sign - 300 x 250 mm - laser file</title>
  <desc>Units mm, 1:1. Black = ENGRAVE (fill). Red = CUT (outline, run last; disable if using a pre-cut blank). Material 5 mm basswood/birch.</desc>
  <g id="ENGRAVE" inkscape:groupmode="layer" inkscape:label="ENGRAVE">
    <path fill="#000000" fill-rule="evenodd" stroke="none" d="{d}"/>
  </g>
  <g id="CUT" inkscape:groupmode="layer" inkscape:label="CUT">
    <rect x="0" y="0" width="{W}" height="{H}" fill="none" stroke="#FF0000" stroke-width="0.1"/>
  </g>
</svg>
''')


def write_dxf(polys, path):
    doc = ezdxf.new("R2010", setup=True)
    doc.units = ezdxf.units.MM
    doc.layers.add("CUT", color=1)
    doc.layers.add("ENGRAVE", color=7)
    msp = doc.modelspace()
    flip = lambda pts: [(x, H - y) for x, y in pts]
    msp.add_lwpolyline([(0, 0), (W, 0), (W, H), (0, H)], close=True, dxfattribs={"layer": "CUT"})
    for q in polys:
        for ring in [q.exterior, *q.interiors]:
            msp.add_lwpolyline(flip(list(ring.coords)[:-1]), close=True, dxfattribs={"layer": "ENGRAVE"})
    doc.saveas(path)


if __name__ == "__main__":
    polys = build(sys.argv[1])
    write_svg(polys, "welcome-to-my-oasis.svg")
    write_dxf(polys, "welcome-to-my-oasis.dxf")
    print(f"{len(polys)} engrave regions written")
