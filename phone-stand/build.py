"""Builds the two-part sliding phone stand and exports print-ready STLs.

Axes: X = slide direction (slider pulls out toward -X), Y = width, Z = up.
All units mm. Edit the parameters below and re-run: python3 build.py
"""
import math
import numpy as np
import manifold3d as m3d
import trimesh

IN = 25.4
# ---- Base box (from sketch) ----
BOX_L = 3.5 * IN        # 88.9
BOX_W = 2.5 * IN        # 63.5
BOX_H = 0.75 * IN       # 19.05
LIP_T = 5.0             # front lip thickness
LIP_H = 22.0            # lip height above box top
LEAN = 12.0             # lean of both uprights, degrees (tilts toward slider side)
# ---- Slider ----
TONGUE_W = 50.0
TONGUE_T = 6.0
TONGUE_L = 75.0
PLATE_L = 8.0           # outside plate under the backrest
BACK_T = 5.0            # backrest thickness
BACK_TOP = 50.0         # backrest top height from ground
HOLE_D = 6.0            # two holes in backrest (from "Back" sketch)
# ---- Fit ----
CLR = 0.3               # sliding clearance per side
END_WALL = 8.0          # solid wall at far end of the channel
# ---- Detent ----
ARM_T = 2.0             # spring arm thickness
SLOT_W = 1.2
ARM_X0, ARM_X1 = 18.0, 48.0   # arm root .. free end (slider coords)
BUMP_R = 1.0
BUMP_OUT = 0.6          # how far bump sticks past tongue side
GROOVE_R = 0.9
GROOVE_PITCH = 4.0

CH_W = TONGUE_W + 2 * CLR
CH_H = TONGUE_T + CLR
CH_L = BOX_L - END_WALL
CS = m3d.CrossSection
M = m3d.Manifold


def poly(pts):
    """CrossSection from a polygon, forced counter-clockwise."""
    a = sum(x0 * y1 - x1 * y0 for (x0, y0), (x1, y1) in zip(pts, pts[1:] + pts[:1]))
    return CS([pts if a > 0 else pts[::-1]])


def box(x0, x1, y0, y1, z0, z1):
    return M.cube([x1 - x0, y1 - y0, z1 - z0]).translate([x0, y0, z0])


def xz_prism(pts, y0, y1):
    """Extrude a polygon given in (x, z) along Y from y0 to y1."""
    cs = poly(pts)  # rotate [90,0,0] maps (x, y, h) -> (x, -h, y)
    return cs.extrude(y1 - y0).rotate([90, 0, 0]).translate([0, y1, 0])


def leaning_wall(x_base_in, z0, z1, t, y0, y1):
    """Wall whose inner face starts at x_base_in, leaning toward -X with height."""
    dx = (z1 - z0) * math.tan(math.radians(LEAN))
    pts = [(x_base_in - t, z0), (x_base_in, z0), (x_base_in - dx, z1), (x_base_in - t - dx, z1)]
    return xz_prism(pts, y0, y1)


def cyl_y(r, x, z, y0, y1, n=48):
    return M.cylinder(y1 - y0, r, r, n).rotate([-90, 0, 0]).translate([x, y0, z])


def cyl_z(r, x, y, z0, z1, n=32):
    return M.cylinder(z1 - z0, r, r, n).translate([x, y, z0])


def make_box():
    yc = BOX_W / 2
    body = box(0, BOX_L, 0, BOX_W, 0, BOX_H)
    # front lip sits on top at the slot end; its back face is flush-ish with x=0+LIP_T
    lip = leaning_wall(LIP_T, BOX_H - 0.01, BOX_H + LIP_H, LIP_T, 0, BOX_W)
    part = body + lip
    # open-bottom channel (U shape seen from below, as in the "Bottom" sketch)
    ch = box(-1, CH_L, yc - CH_W / 2, yc + CH_W / 2, -1, CH_H)
    # entrance chamfers (45 deg on the two vertical edges of the opening)
    for ys, sd in ((yc - CH_W / 2, -1), (yc + CH_W / 2, 1)):
        tri = poly([(-1, ys - sd * 0.01), (-1, ys + sd * 2.5), (1.5, ys - sd * 0.01)])
        ch += tri.extrude(CH_H + 1).translate([0, 0, -1])
    part -= ch
    # detent grooves in both channel side walls (vertical, print-friendly)
    x = 6.0
    while x < CH_L - 3:
        for ys in (yc - CH_W / 2, yc + CH_W / 2):
            part -= cyl_z(GROOVE_R, x, ys, -1, CH_H + 0.2)
        x += GROOVE_PITCH
    return part


def make_slider():
    yc = BOX_W / 2
    y0, y1 = yc - TONGUE_W / 2, yc + TONGUE_W / 2
    # tongue with chamfered tip (top view polygon, extruded in Z)
    c = 1.5
    tongue = poly([(0, y0), (TONGUE_L - c, y0), (TONGUE_L, y0 + c),
                  (TONGUE_L, y1 - c), (TONGUE_L - c, y1), (0, y1)]).extrude(TONGUE_T)
    plate = box(-PLATE_L, 0.01, 0, BOX_W, 0, TONGUE_T)
    back = leaning_wall(-PLATE_L + BACK_T, TONGUE_T - 0.01, BACK_TOP, BACK_T, 0, BOX_W)
    part = tongue + plate + back
    # spring arms: slot parallel to each side, open at the free end
    for side in (-1, 1):
        edge = y0 if side < 0 else y1
        inner = edge - side * ARM_T            # inner face of arm
        sy0, sy1 = sorted((inner, inner - side * SLOT_W))
        part -= box(ARM_X0, ARM_X1 + SLOT_W, sy0, sy1, -1, TONGUE_T + 1)
        ey0, ey1 = sorted((edge + side * 1, inner))
        part -= box(ARM_X1, ARM_X1 + SLOT_W, ey0, ey1, -1, TONGUE_T + 1)
        # bump on the arm's outer face near the free end
        part += cyl_z(BUMP_R, ARM_X1 - 2.5, edge + side * (BUMP_OUT - BUMP_R), 0, TONGUE_T)
    # two holes through the backrest (perpendicular to its face)
    zc = 32.0
    dx = (zc - TONGUE_T) * math.tan(math.radians(LEAN))
    xc = -PLATE_L + BACK_T / 2 - dx
    for yo in (-14, 14):
        h = M.cylinder(BACK_T * 4, HOLE_D / 2, HOLE_D / 2, 48, True) \
            .rotate([0, 90 - LEAN, 0]).translate([xc, yc + yo, zc])
        part -= h
    return part


def to_trimesh(man):
    mesh = man.to_mesh()
    return trimesh.Trimesh(np.asarray(mesh.vert_properties)[:, :3], np.asarray(mesh.tri_verts))


if __name__ == "__main__":
    import os, json
    out = os.path.dirname(os.path.abspath(__file__))
    b, s = make_box(), make_slider()
    tb, ts = to_trimesh(b), to_trimesh(s)
    tb.export(os.path.join(out, "part1_base_box.stl"))
    ts.export(os.path.join(out, "part2_slider.stl"))
    asm = trimesh.util.concatenate([tb, ts.copy().apply_translation([-20, 0, 0])])
    asm.export(os.path.join(out, "assembly_preview.stl"))
    for n, t in (("box", tb), ("slider", ts)):
        print(n, "watertight", t.is_watertight, "bounds", np.round(t.bounds, 2).tolist(),
              "vol cm3", round(t.volume / 1000, 1))
