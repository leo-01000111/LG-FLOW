"""Draws the picture of the delta wing tutorial, from the result of cases/delta_wing.

Usage: python site/make_delta.py result.vtk
It shows the speed in a cut along the wind, just off the plane of symmetry.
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
from PIL import Image
from scipy.spatial import cKDTree

ASSETS = Path(__file__).with_name("assets")
# The colours of the app, src/app/core/Palette.cpp.
MAP = {"cool": ["#0d1b3e", "#173f6b", "#1d6a86", "#3f9490", "#7fba95", "#c5dba2", "#fbf6cf"],
       "warm": ["#1b1112", "#4d1b20", "#8b2d22", "#bf5222", "#e18733", "#f3c066", "#fff3cf"]}
CUT = 0.012  # Distance of the cut from the plane of symmetry [m].
BOX = (2.12, 2.92, 0.56, 0.96)


def read(path):
    words = Path(path).read_text().split()
    i = words.index("POINTS")
    n = int(words[i + 1])
    points = np.array(words[i + 3:i + 3 + 3 * n], float).reshape(n, 3)
    i = words.index("CELLS")
    count, size = int(words[i + 1]), int(words[i + 2])
    flat = np.array(words[i + 3:i + 3 + size], int)
    cells, k = [], 0
    while k < size:
        cells.append(flat[k + 1:k + 1 + flat[k]])
        k += 1 + flat[k]
    i = words.index("VECTORS")
    velocity = np.array(words[i + 3:i + 3 + 3 * count], float).reshape(count, 3)
    return points, cells, velocity


points, cells, velocity = read(sys.argv[1])
tets = np.array([c for c in cells if len(c) == 4])
speed = np.linalg.norm(velocity[[i for i, c in enumerate(cells) if len(c) == 4]], axis=1)
# The value in each pixel is that of the cell around it, so the jump at the surfaces stays sharp.
nx, ny = 1600, 800
x, y = np.meshgrid(np.linspace(BOX[0], BOX[1], nx), np.linspace(BOX[2], BOX[3], ny))
where = np.column_stack([x.ravel(), y.ravel(), np.full(x.size, CUT)])
a = points[tets]
inverse = np.linalg.inv(np.transpose(a[:, 1:] - a[:, :1], (0, 2, 1)))
_, near = cKDTree(a.mean(axis=1)).query(where, k=40)
found = np.full(len(where), -1)
for k in range(near.shape[1]):
    todo = np.flatnonzero(found < 0)
    t = near[todo, k]
    b = np.einsum("nij,nj->ni", inverse[t], where[todo] - a[t, 0])
    inside = (b > -1e-9).all(axis=1) & (b.sum(axis=1) < 1 + 1e-9)
    found[todo[inside]] = t[inside]
picture = np.where(found >= 0, speed[found], np.nan).reshape(ny, nx)
print("empty pixels:", int(np.isnan(picture).sum()), "speed", np.nanmin(picture), np.nanmax(picture))
for pal in ("cool", "warm"):
    fig = plt.figure(figsize=(nx / 100, ny / 100), dpi=100)
    ax = fig.add_axes([0, 0, 1, 1])
    ax.set_axis_off()
    ax.imshow(picture, extent=BOX, origin="lower", vmin=0, vmax=20, aspect="auto",
              cmap=LinearSegmentedColormap.from_list(pal, MAP[pal]), interpolation="bilinear")
    png = io.BytesIO()
    fig.savefig(png, dpi=100)
    plt.close(fig)
    Image.open(png).convert("RGB").save(ASSETS / f"case-delta-{pal}.webp", quality=84, method=6)
