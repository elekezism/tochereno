import numpy as np, matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from mpl_toolkits.mplot3d.art3d import Poly3DCollection
import build, trimesh

def tm(m): return build.to_trimesh(m)
box, sl = tm(build.make_box()), tm(build.make_slider())
light = np.array([0.4, -0.6, 0.8]); light /= np.linalg.norm(light)

def draw(ax, mesh, color, off=(0,0,0)):
    v = mesh.vertices + off
    sh = 0.35 + 0.65 * np.clip(mesh.face_normals @ light, 0, 1)
    c = np.array(matplotlib.colors.to_rgb(color))
    pc = Poly3DCollection(v[mesh.faces], facecolors=np.clip(c[None]*sh[:,None],0,1), edgecolor="none")
    ax.add_collection3d(pc)

def setup(ax, title, elev, azim):
    ax.set_xlim(-45, 90); ax.set_ylim(-35, 100); ax.set_zlim(-10, 125)
    ax.set_box_aspect((1,1,1)); ax.view_init(elev, azim); ax.set_axis_off(); ax.set_title(title)

fig = plt.figure(figsize=(14, 10))
phone = trimesh.creation.box([9, 60, 120])
phone.apply_transform(trimesh.transformations.rotation_matrix(np.radians(-12), [0,1,0]))
phone.apply_translation([-9 - 13, 31.75, 6 + 60])
d = -15
ax = fig.add_subplot(221, projection="3d"); draw(ax, box, "#4a90d9"); draw(ax, sl, "#f5a623", (d,0,0)); draw(ax, phone, "#555555")
setup(ax, "Assembled with phone (gap set by sliding)", 20, -60)
ax = fig.add_subplot(222, projection="3d"); draw(ax, box, "#4a90d9"); draw(ax, sl, "#f5a623", (-60,0,0))
setup(ax, "Exploded", 25, -50); ax.set_xlim(-80, 90)
ax = fig.add_subplot(223, projection="3d"); draw(ax, box, "#4a90d9"); draw(ax, sl, "#f5a623", (d,0,0))
setup(ax, "Side", 0, -90)
ax = fig.add_subplot(224, projection="3d"); draw(ax, box, "#4a90d9"); draw(ax, sl, "#f5a623", (-60,0,0))
setup(ax, "Underside: open channel + spring-detent arms", -60, -50); ax.set_xlim(-80, 90)
plt.tight_layout(); plt.savefig("preview.png", dpi=110)
