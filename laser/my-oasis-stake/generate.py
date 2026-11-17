#!/usr/bin/env python3
"""
Generate laser-ready vector files for the "My Oasis" wooden plant stake.

Output (all units in millimetres, 1:1 scale):
  my-oasis-stake.svg   - layers: CUT (red hairline) + ENGRAVE (black fill)
  my-oasis-stake.dxf   - layers: CUT + ENGRAVE (closed polylines)

Every engrave shape is merged into non-overlapping closed outlines, so
"fill" mode in LightBurn / xTool / RDWorks will not leave XOR holes.

Fonts (SIL Open Font License) come from the @fontsource npm packages:
  Dancing Script 700 (title), Roboto Condensed 600 (ruler labels).
Usage: python3 generate.py <dancing-script-700.woff> <roboto-condensed-600.woff>
"""
import math
import sys

import ezdxf
from fontTools.pens.basePen import BasePen
from fontTools.ttLib import TTFont
from shapely import affinity
from shapely.geometry import LinearRing, LineString, MultiPolygon, Point, Polygon
from shapely.ops import unary_union

IN = 25.4
HEAD_W, HEAD_H = 2 * IN, 1 * IN          # 50.8 x 25.4 head
STEM_W, STEM_L = 5.0, 2 * IN             # 5 mm wide, 50.8 mm long
TIP_L = 9.0                              # length of the pointed tip
HEAD_R, FILLET_R = 4.0, 2.5              # corner + head/stem fillet radii
LINE = 0.28                              # engrave line weight
CX = HEAD_W / 2
SX0, SX1 = CX - STEM_W / 2, CX + STEM_W / 2
TIP_Y = HEAD_H + STEM_L
HOLE = (6.4, 3.4, 0.75)                  # x, y, radius of the small hole


# ---------------------------------------------------------------- helpers
def bez(p0, p1, p2, p3, n=40):
    pts = []
    for i in range(n + 1):
        t = i / n
        a, b, c, d = (1 - t) ** 3, 3 * t * (1 - t) ** 2, 3 * t * t * (1 - t), t ** 3
        pts.append((a * p0[0] + b * p1[0] + c * p2[0] + d * p3[0],
                    a * p0[1] + b * p1[1] + c * p2[1] + d * p3[1]))
    return pts


def stroke(pts, w=LINE):
    return LineString(pts).buffer(w / 2, quad_segs=8)


def tapered(pts, wmax, w0=0.0, w1=0.0):
    """Calligraphic stroke: width rises from w0 to wmax and back to w1."""
    left, right = [], []
    n = len(pts)
    for i, (x, y) in enumerate(pts):
        t = i / (n - 1)
        j0, j1 = max(i - 1, 0), min(i + 1, n - 1)
        dx, dy = pts[j1][0] - pts[j0][0], pts[j1][1] - pts[j0][1]
        L = math.hypot(dx, dy) or 1
        nx, ny = -dy / L, dx / L
        base = w0 + (w1 - w0) * t
        w = base + (wmax - base) * math.sin(math.pi * t) ** 0.8
        left.append((x + nx * w / 2, y + ny * w / 2))
        right.append((x - nx * w / 2, y - ny * w / 2))
    return Polygon(left + right[::-1]).buffer(0)


class Painter:
    """Back-to-front line art: each new shape hides the lines behind it."""

    def __init__(self):
        self.ink = Polygon()

    def shape(self, poly, w=LINE, fill=False):
        poly = poly.buffer(0)
        self.ink = self.ink.difference(poly)
        self.ink = unary_union([self.ink, poly if fill else poly.exterior.buffer(w / 2, quad_segs=8)])

    def line(self, pts, w=LINE, clip=None):
        g = stroke(pts, w)
        if clip is not None:
            g = g.intersection(clip)
        self.ink = unary_union([self.ink, g])


def leaf(length, width, tip_sharp=1.0, bend=0.0, n=40):
    """Pointed leaf along +y (base at origin, tip at (0, -length))."""
    side_a, side_b = [], []
    for i in range(n + 1):
        t = i / n
        w = width / 2 * math.sin(math.pi * min(1, t ** 0.75)) ** tip_sharp * (1 - 0.15 * t)
        cx = bend * t * t
        side_a.append((cx + w, -length * t))
        side_b.append((cx - w, -length * t))
    return Polygon(side_a + side_b[::-1]).buffer(0)


def place(g, angle, x, y, sx=1.0, sy=1.0):
    g = affinity.rotate(g, angle, origin=(0, 0))
    g = affinity.scale(g, sx, sy, origin=(0, 0))
    return affinity.translate(g, x, y)


# ---------------------------------------------------------------- text
class FlatPen(BasePen):
    def __init__(self, glyphset):
        super().__init__(glyphset)
        self.contours, self.cur = [], []

    def _moveTo(self, p):
        self.cur = [p]

    def _lineTo(self, p):
        self.cur.append(p)

    def _curveToOne(self, p1, p2, p3):
        self.cur.extend(bez(self.cur[-1], p1, p2, p3, 16)[1:])

    def _qCurveToOne(self, p1, p2):
        p0 = self.cur[-1]
        for i in range(1, 13):
            t = i / 12
            self.cur.append(((1 - t) ** 2 * p0[0] + 2 * t * (1 - t) * p1[0] + t * t * p2[0],
                             (1 - t) ** 2 * p0[1] + 2 * t * (1 - t) * p1[1] + t * t * p2[1]))

    def _closePath(self):
        if len(self.cur) > 2:
            self.contours.append(self.cur)
        self.cur = []

    _endPath = _closePath


def text_shape(font_path, text, kern=None):
    """Returns (geometry in font units with y up, advance width, unitsPerEm)."""
    font = TTFont(font_path)
    gs, cmap = font.getGlyphSet(), font.getBestCmap()
    upm = font["head"].unitsPerEm
    parts, x = [], 0.0
    for i, ch in enumerate(text):
        gname = cmap[ord(ch)]
        pen = FlatPen(gs)
        gs[gname].draw(pen)
        polys = [Polygon(c).buffer(0) for c in pen.contours]
        signs = [LinearRing(c).is_ccw if len(c) > 2 else True for c in pen.contours]
        if polys:
            outer_sign = signs[max(range(len(polys)), key=lambda k: polys[k].area)]
            pos = unary_union([p for p, s in zip(polys, signs) if s == outer_sign])
            neg = unary_union([p for p, s in zip(polys, signs) if s != outer_sign])
            parts.append(affinity.translate(pos.difference(neg), x, 0))
        x += gs[gname].width + (kern or {}).get(i, 0)
    return unary_union(parts), x, upm


def place_text(font_path, text, height_mm, x, baseline, kern=None, ref="H"):
    """Scale so that the cap height of `ref` equals height_mm, place at baseline."""
    g, adv, upm = text_shape(font_path, text, kern)
    capg, _, _ = text_shape(font_path, ref)
    s = height_mm / capg.bounds[3]
    g = affinity.scale(g, s, -s, origin=(0, 0))
    return affinity.translate(g, x, baseline), adv * s


# ---------------------------------------------------------------- artwork
def heart(cx, cy, size):
    pts = []
    for i in range(120):
        t = 2 * math.pi * i / 120
        pts.append((16 * math.sin(t) ** 3,
                    -(13 * math.cos(t) - 5 * math.cos(2 * t) - 2 * math.cos(3 * t) - math.cos(4 * t))))
    g = Polygon(pts)
    s = size / 32
    return affinity.translate(affinity.scale(g, s, s, origin=(0, 0)), cx, cy)


def cactus_and_rosette(p):
    # ---- saguaro (drawn first, rosette covers its base)
    tx, top, bot, tw = 45.4, 4.4, 17.5, 3.0
    trunk = LineString([(tx, top + tw / 2), (tx, bot)]).buffer(tw / 2, quad_segs=12)
    larm = LineString([(tx - 1.0, 12.2), (tx - 2.6, 11.9), (tx - 2.8, 11.0), (tx - 2.8, 8.6)]).buffer(0.8, quad_segs=12)
    rarm = LineString([(tx + 1.0, 10.6), (tx + 2.6, 10.3), (tx + 2.8, 9.4), (tx + 2.8, 6.8)]).buffer(0.8, quad_segs=12)
    body = unary_union([trunk, larm, rarm]).simplify(0.01)
    p.shape(body)
    # ribs
    p.line([(tx, top + 0.9), (tx, bot)], 0.22)
    p.line(bez((tx - 0.75, top + 1.0), (tx - 0.95, top + 3), (tx - 0.95, 11), (tx - 0.9, bot), 30), 0.18, clip=trunk.buffer(-0.35))
    p.line(bez((tx + 0.75, top + 1.0), (tx + 0.95, top + 3), (tx + 0.95, 11), (tx + 0.9, bot), 30), 0.18, clip=trunk.buffer(-0.35))
    p.line([(tx - 2.8, 8.0), (tx - 2.8, 11.2)], 0.18, clip=larm.buffer(-0.3))
    p.line([(tx + 2.8, 6.2), (tx + 2.8, 9.6)], 0.18, clip=rarm.buffer(-0.3))
    # spines: little ticks outward from the outline
    for (x, y, a) in [(tx - 1.5, 7.2, 205), (tx + 1.5, 13.0, -25), (tx - 1.5, 14.6, 205), (tx + 1.5, 7.8, -25),
                      (tx - 0.9, top + 0.2, 235), (tx + 0.9, top + 0.2, -55), (tx, top - 0.1, 270),
                      (tx - 2.8, 7.75, 270), (tx + 2.8, 5.95, 270)]:
        r = math.radians(a)
        p.line([(x, y), (x + 0.55 * math.cos(r), y + 0.55 * math.sin(r))], 0.15)

    # ---- echeveria rosette, slight perspective (squashed vertically)
    rx, ry, squash = 44.3, 19.6, 0.62
    layers = [  # (count, length, width, angle offset)
        (8, 4.3, 2.6, 0),
        (5, 2.9, 2.1, 36),
        (3, 1.5, 1.4, 0),
    ]
    for li, (n, L, W, off) in enumerate(layers):
        # back petals (pointing up) first, front petals last
        angs = sorted([off + k * 360 / n for k in range(n)], key=lambda a: -math.cos(math.radians(a)))
        for a in angs:
            g = place(leaf(L, W, 0.9), a, 0, 0)
            g = affinity.scale(g, 1, squash, origin=(0, 0))
            g = affinity.translate(g, rx, ry - 0.25 * li)
            p.shape(g)
            if li < 2:  # mid-vein on the bigger petals
                r = math.radians(a - 90)
                vx, vy = math.cos(r), math.sin(r) * squash
                p.line([(rx + vx * L * 0.35, ry - 0.25 * li + vy * L * 0.35),
                        (rx + vx * L * 0.75, ry - 0.25 * li + vy * L * 0.75)], 0.16)
    # keep everything inside the head
    p.ink = p.ink.intersection(Polygon([(38.5, 2.5), (49.6, 2.5), (49.6, 23.6), (38.5, 23.6)]))


def agave(p, bx=7.6, by=21.4):
    # (angle from vertical, length, width, bend) back-to-front
    blades = [(-78, 4.2, 1.0, -0.6), (78, 4.0, 1.0, 0.6),
              (-58, 5.0, 1.2, -0.7), (58, 5.0, 1.2, 0.7),
              (-34, 5.6, 1.3, -0.5), (34, 5.4, 1.3, 0.5),
              (-14, 5.4, 1.3, -0.3), (12, 5.8, 1.3, 0.3), (0, 4.0, 1.2, 0.0)]
    for a, L, W, b in blades:
        g = leaf(L, W, 0.7, b)
        g = place(g, a, bx, by)
        p.shape(g)
        r = math.radians(a - 90)
        p.line([(bx + math.cos(r) * L * 0.2, by + math.sin(r) * L * 0.2),
                (bx + math.cos(r) * L * 0.62, by + math.sin(r) * L * 0.62)], 0.15)
    p.line(bez((bx - 4.2, by + 0.15), (bx - 2, by - 0.1), (bx + 2, by - 0.1), (bx + 4.2, by + 0.15), 20), 0.26)


# ---------------------------------------------------------------- cut path
def outline_svg_path():
    r, f = HEAD_R, FILLET_R
    return (f"M {r},0 H {HEAD_W - r} A {r} {r} 0 0 1 {HEAD_W},{r} "
            f"V {HEAD_H - r} A {r} {r} 0 0 1 {HEAD_W - r},{HEAD_H} "
            f"H {SX1 + f} A {f} {f} 0 0 0 {SX1},{HEAD_H + f} "
            f"V {TIP_Y - TIP_L} L {CX},{TIP_Y} L {SX0},{TIP_Y - TIP_L} "
            f"V {HEAD_H + f} A {f} {f} 0 0 0 {SX0 - f},{HEAD_H} "
            f"H {r} A {r} {r} 0 0 1 0,{HEAD_H - r} V {r} A {r} {r} 0 0 1 {r},0 Z")


def outline_polygon():
    head = Polygon([(0, 0), (HEAD_W, 0), (HEAD_W, HEAD_H), (0, HEAD_H)])
    head = head.buffer(-HEAD_R, join_style=1).buffer(HEAD_R, quad_segs=32)
    stem = Polygon([(SX0, HEAD_H - 1), (SX1, HEAD_H - 1), (SX1, TIP_Y - TIP_L), (CX, TIP_Y), (SX0, TIP_Y - TIP_L)])
    u = unary_union([head, stem])
    return u.buffer(FILLET_R, quad_segs=32, join_style=2, mitre_limit=10).buffer(-FILLET_R, quad_segs=32, join_style=2, mitre_limit=10)


# ---------------------------------------------------------------- build
def build(script_font, label_font):
    ink = []

    # title "My Oasis"
    title, w = place_text(script_font, "My Oasis", 10, 0, 0, kern={1: -40, 2: -95}, ref="M")
    minx, miny, maxx, maxy = title.bounds
    k = 31.5 / (maxx - minx)                              # fit 31.5 mm wide
    title = affinity.scale(title, k, k, origin=(0, 0))
    minx, miny, maxx, maxy = title.bounds
    title = affinity.translate(title, 6.6 - minx, 14.6)   # baseline at y=14.6
    ink.append(title)
    # swash under the text, from under the "y" to the right
    sw = bez((16.0, 17.6), (22, 16.0), (30, 15.9), (38.6, 15.2), 60)
    ink.append(tapered(sw, 0.62, 0.12, 0.08))
    # lead-in curl on the left of the M
    
    # hearts
    ink.append(heart(4.9, 7.1, 2.4))
    ink.append(heart(37.6, 3.9, 2.4))

    # illustrations
    p = Painter()
    cactus_and_rosette(p)
    agave(p)
    ink.append(p.ink)

    # ruler on the stem: 1/4" ticks, labelled at 1, 1.5 and 2 in
    y0, step = HEAD_H + 10.0, IN / 4
    for k in range(5):
        y = y0 + k * step
        major = k % 2 == 0
        L = 1.6 if major else 1.0
        ink.append(Polygon([(SX0 + 0.35, y - 0.14), (SX0 + 0.35 + L, y - 0.14), (SX0 + 0.35 + L, y + 0.14), (SX0 + 0.35, y + 0.14)]))
        if major:
            lab = ["1 in", "1.5 in", "2 in"][k // 2]
            g, _ = place_text(label_font, lab, 1.05, 0, 0)
            bx0, by0, bx1, by1 = g.bounds
            maxw = SX1 - 0.4 - (SX0 + 2.2)
            if bx1 - bx0 > maxw:
                g = affinity.scale(g, maxw / (bx1 - bx0), 1, origin=(0, 0))
                bx0, by0, bx1, by1 = g.bounds
            ink.append(affinity.translate(g, SX0 + 2.2 - bx0, y + 0.52))

    engrave = unary_union(ink)
    # never engrave outside a 0.6 mm safety margin, or over the hole
    safe = outline_polygon().buffer(-0.3).difference(Point(HOLE[0], HOLE[1]).buffer(HOLE[2] + 0.5))
    engrave = engrave.intersection(safe).simplify(0.008)
    polys = list(engrave.geoms) if isinstance(engrave, MultiPolygon) else [engrave]
    return [q for q in polys if q.area > 0.002]


def ring_d(coords):
    c = list(coords)
    return "M " + " L ".join(f"{x:.3f},{y:.3f}" for x, y in c[:-1]) + " Z"


def write_svg(polys, path, margin=2.0):
    W, H = HEAD_W + 2 * margin, TIP_Y + 2 * margin
    d = " ".join(ring_d(q.exterior.coords) + " " + " ".join(ring_d(i.coords) for i in q.interiors) for q in polys)
    hx, hy, hr = HOLE
    svg = f'''<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" xmlns:inkscape="http://www.inkscape.org/namespaces/inkscape"
     width="{W:.2f}mm" height="{H:.2f}mm" viewBox="{-margin} {-margin} {W:.2f} {H:.2f}">
  <title>My Oasis plant stake - 2 x 3 in - laser file</title>
  <desc>Units mm, 1:1. Red = CUT (vector cut, run last). Black = ENGRAVE (fill). Material 2 mm plywood/basswood.</desc>
  <g id="ENGRAVE" inkscape:groupmode="layer" inkscape:label="ENGRAVE">
    <path fill="#000000" fill-rule="evenodd" stroke="none" d="{d}"/>
  </g>
  <g id="CUT" inkscape:groupmode="layer" inkscape:label="CUT" fill="none" stroke="#FF0000" stroke-width="0.1">
    <circle cx="{hx}" cy="{hy}" r="{hr}"/>
    <path d="{outline_svg_path()}"/>
  </g>
</svg>
'''
    open(path, "w").write(svg)


def write_dxf(polys, path):
    doc = ezdxf.new("R2010", setup=True)
    doc.units = ezdxf.units.MM
    doc.layers.add("CUT", color=1)
    doc.layers.add("ENGRAVE", color=7)
    msp = doc.modelspace()
    flip = lambda pts: [(x, TIP_Y - y) for x, y in pts]   # DXF is y-up
    msp.add_lwpolyline(flip(list(outline_polygon().exterior.coords)[:-1]), close=True, dxfattribs={"layer": "CUT"})
    msp.add_circle((HOLE[0], TIP_Y - HOLE[1]), HOLE[2], dxfattribs={"layer": "CUT"})
    for q in polys:
        for ring in [q.exterior, *q.interiors]:
            msp.add_lwpolyline(flip(list(ring.coords)[:-1]), close=True, dxfattribs={"layer": "ENGRAVE"})
    doc.saveas(path)


if __name__ == "__main__":
    polys = build(sys.argv[1], sys.argv[2])
    write_svg(polys, "my-oasis-stake.svg")
    write_dxf(polys, "my-oasis-stake.dxf")
    print(f"{len(polys)} engrave regions written")
