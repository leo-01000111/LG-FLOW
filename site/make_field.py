"""Packs a 128 x 128 ASCII .vtu of the Re = 1000 cavity into assets/cavity.bin.

Usage: python site/make_field.py <iter_N.vtu>
Case: cases/lid_driven_cavity/case_validate_re1000_van_leer.cfg with a 128 x 128 mesh,
solver.tolerance = 1e-6 and solver.tolerance_continuity = 1e-5.
"""
import array
import re
import sys
from pathlib import Path

N, SCALE = 128, 30000
text = Path(sys.argv[1]).read_text()


def values(name):
    body = re.search(rf'<DataArray[^>]*Name="{name}"[^>]*>(.*?)</DataArray>', text, re.S)
    if body is None:
        sys.exit(f"no array called {name}")
    return [float(v) for v in body[1].split()]


velocity, pressure = values("velocity"), values("pressure")
if len(pressure) != N * N or len(velocity) != 3 * N * N:
    sys.exit("expected cell data on 128 x 128 cells")
mean = sum(pressure) / len(pressure)
data = velocity[0::3] + velocity[1::3] + [p - mean for p in pressure]
# The solver numbers its cells column by column; the page reads them row by row.
data = [part[i * N + j] for part in (data[k:k + N * N] for k in range(0, 3 * N * N, N * N))
        for j in range(N) for i in range(N)]
packed = array.array("h", (max(-32767, min(32767, round(v * SCALE))) for v in data))
if sys.byteorder == "big":
    packed.byteswap()
Path(__file__).with_name("assets").joinpath("cavity.bin").write_bytes(packed.tobytes())
