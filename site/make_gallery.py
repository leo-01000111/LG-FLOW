"""Draws the pictures of the gallery and packs the cube, from results of lgflow.

Usage: python site/make_gallery.py <folder>
The folder holds result.vtk of these cases, all from cases/:
  cyl/     cylinder/case_re100.cfg
  block/   heated_block/case.cfg (with result_solid.vtk)
  cavity/  heated_cavity/case_ra1e5.cfg
  foil/    airfoil/case.cfg with shape.angle = -4 and solver.alpha_u = 0.5
  cube/    cube_cavity/case.cfg with 40 cells a side, solver.nu = 0.0025 and
           solver.convection_scheme = linear_upwind
Needs numpy, scipy, matplotlib and Pillow.
"""
import io
import sys
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
from matplotlib.colors import LinearSegmentedColormap
from matplotlib.tri import LinearTriInterpolator, Triangulation
from PIL import Image
from scipy.interpolate import CloughTocher2DInterpolator
from scipy.ndimage import gaussian_filter

RESULTS = Path(sys.argv[1])
ASSETS = Path(__file__).with_name("assets")
# The colours of the app, src/app/core/Palette.cpp.
MAP = {"cool": ["#0d1b3e", "#173f6b", "#1d6a86", "#3f9490", "#7fba95", "#c5dba2", "#fbf6cf"],
       "warm": ["#1b1112", "#4d1b20", "#8b2d22", "#bf5222", "#e18733", "#f3c066", "#fff3cf"]}
SIGNED = {"cool": ["#123a63", "#4b86a8", "#a9c6cf", "#eceee9", "#d9c08f", "#a97a2c", "#5e3c06"],
          "warm": ["#0f4f4a", "#4f9a90", "#aed3cb", "#f1f0ec", "#e3b995", "#b8683a", "#6b2c12"]}


def read(path):
    """Points, cells and cell values of a legacy ASCII .vtk file."""
    words = path.read_text().split()
    out, i, count = {}, 0, 0
    while i < len(words):
        w = words[i]
        if w == "POINTS":
            n = int(words[i + 1])
            out["points"] = np.array(words[i + 3:i + 3 + 3 * n], float).reshape(n, 3)
            i += 3 + 3 * n
        elif w == "CELLS":
            count, size = int(words[i + 1]), int(words[i + 2])
            flat = np.array(words[i + 3:i + 3 + size], int)
            cells, k = [], 0
            while k < size:
                cells.append(flat[k + 1:k + 1 + flat[k]])
                k += 1 + flat[k]
            out["cells"] = cells
            i += 3 + size
        elif w == "SCALARS":
            name = words[i + 1]
            i = words.index("LOOKUP_TABLE", i) + 2
            out[name] = np.array(words[i:i + count], float)
            i += count
        elif w == "VECTORS":
            out[words[i + 1]] = np.array(words[i + 3:i + 3 + 3 * count], float).reshape(count, 3)
            i += 3 + 3 * count
        else:
            i += 1
    return out


def at_points(data, values):
    """Mean of the cells around each point, weighted by one over the distance."""
    p = data["points"][:, :2]
    total, weight = np.zeros(len(p)), np.zeros(len(p))
    for cell, value in zip(data["cells"], values):
        w = 1 / (np.linalg.norm(p[cell] - p[cell].mean(axis=0), axis=1) + 1e-12)
        total[cell] += w * value
        weight[cell] += w
    return total / np.maximum(weight, 1e-30)


def triangles(data):
    t = []
    for c in data["cells"]:
        t += [(c[0], c[k], c[k + 1]) for k in range(1, len(c) - 1)]
    return Triangulation(data["points"][:, 0], data["points"][:, 1], t)


def spin(data, tri, box, pixels):
    """Vorticity on a grid of pixels. The velocity is smoothed over about one cell first, because
    differences between single cells of a triangle mesh are rough."""
    x0, x1, y0, y1 = box
    x, y = np.linspace(x0, x1, pixels), np.linspace(y0, y1, int(pixels * (y1 - y0) / (x1 - x0)))
    mx, my = np.meshgrid(x, y)
    blur = .008 / (x[1] - x[0])
    fluid = tri.get_trifinder()(mx, my) >= 0
    share = np.maximum(gaussian_filter(fluid.astype(float), blur), 1e-6)
    u, v = (gaussian_filter(np.where(fluid, np.nan_to_num(CloughTocher2DInterpolator(
        (tri.x, tri.y), at_points(data, data["velocity"][:, k]))(mx, my)), 0.0), blur) / share
        for k in (0, 1))
    return np.ma.masked_where(~fluid, np.gradient(v, x, axis=1) - np.gradient(u, y, axis=0))


def draw(name, box, field, low, high, colours, lines=None, width=1600):
    """box: x0, x1, y0, y1. lines: density of the streamlines, or None."""
    data = read(RESULTS / name / "result.vtk")
    tri = triangles(data)
    u, v = (at_points(data, data["velocity"][:, k]) for k in (0, 1))
    if field == "vorticity":
        values = np.zeros(len(tri.x))  # drawn by spin() below
    elif field == "speed":
        values = np.hypot(u, v)
    else:
        values = at_points(data, data[field])
    solid = RESULTS / name / "result_solid.vtk"
    x0, x1, y0, y1 = box
    for pal in ("cool", "warm"):
        cmap = LinearSegmentedColormap.from_list(pal, colours[pal])
        fig = plt.figure(figsize=(width / 100, width / 100 * (y1 - y0) / (x1 - x0)), dpi=100)
        ax = fig.add_axes([0, 0, 1, 1])
        ax.set_axis_off()
        fig.patch.set_facecolor("#8a9091")
        if field == "vorticity":
            ax.imshow(spin(data, tri, box, width), extent=box, origin="lower", cmap=cmap,
                      vmin=low, vmax=high, aspect="auto")
        else:
            ax.tripcolor(tri, values, cmap=cmap, vmin=low, vmax=high, shading="gouraud")
        if solid.exists():
            s = read(solid)
            ax.tripcolor(triangles(s), at_points(s, s[field]), cmap=cmap, vmin=low, vmax=high,
                         shading="gouraud")
        if lines:
            # Lines pile up at the rim of their grid, so for the aerofoil that lies out of view.
            rim = .2 if name == "foil" else 0
            gx = np.linspace(x0 - rim, x1 + rim, 400)
            gy = np.linspace(y0 - rim, y1 + rim, max(80, int(400 * (y1 - y0) / (x1 - x0))))
            mx, my = np.meshgrid(gx, gy)
            gu, gv = (LinearTriInterpolator(tri, a)(mx, my) for a in (u, v))
            ax.streamplot(gx, gy, gu, gv, color=(1, 1, 1, .55), linewidth=1.3, arrowsize=0,
                          density=lines, broken_streamlines=name != "foil")
        edge = .001 * (x1 - x0)  # leaves out the anti-aliased rim
        ax.set_xlim(x0 + edge, x1 - edge)
        ax.set_ylim(y0 + edge, y1 - edge)
        png = io.BytesIO()
        fig.savefig(png, dpi=100)
        plt.close(fig)
        image = Image.open(png).convert("RGB")
        image.save(ASSETS / f"case-{name}-{pal}.webp", quality=84, method=6)
        print(name, pal, image.size)


def pack_cube(n=40):
    """u, v and w at n³ points as 16-bit integers, x fastest, then y, then z."""
    data = read(RESULTS / "cube" / "result.vtk")
    centre = np.array([data["points"][c].mean(axis=0) for c in data["cells"]])
    i, j, k = np.floor(centre * n).astype(int).T
    grid = np.zeros((3, n, n, n))
    grid[:, k, j, i] = data["velocity"].T
    np.clip(np.round(grid * 30000), -32767, 32767).astype("<i2").tofile(ASSETS / "cube.bin")


draw("cyl", (0, 2.2, 0, .41), "vorticity", -30, 30, SIGNED, width=2200)
draw("block", (0, .12, 0, .03), "temperature", 293.15, 300.3, MAP, lines=(1.6, .8), width=2000)
draw("cavity", (0, .0459, 0, .0459), "temperature", 288.15, 298.15, MAP, lines=.9, width=1000)
draw("foil", (1.2, 3.2, 1.0, 2.0), "speed", 0, 1.4, MAP, lines=(1.2, .8), width=1600)
pack_cube()
