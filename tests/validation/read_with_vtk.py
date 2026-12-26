"""Reads result files with VTK, the library behind ParaView, and checks what arrives.

Usage: read_with_vtk.py <lgflow> <scratch folder>, from the source directory. Needs VTK's Python
bindings (python3-vtk9 on Ubuntu).
"""
import math
import pathlib
import subprocess
import sys

import vtk

lgflow, scratch = pathlib.Path(sys.argv[1]).resolve(), pathlib.Path(sys.argv[2]).resolve()


def solve(name, text):
    """Runs a small case and returns its output folder."""
    out = scratch / name
    out.mkdir(parents=True, exist_ok=True)
    case = out / "case.cfg"
    case.write_text(text + f"\noutput.dir = {out.as_posix()}\n", encoding="utf-8")
    subprocess.run([lgflow, case], check=True, stdout=subprocess.DEVNULL)
    return out


def read(reader, path, cells):
    """@return Values of each cell array, after checking their number."""
    problems = []
    reader.AddObserver("ErrorEvent", lambda *_: problems.append("VTK reports an error"))
    reader.SetFileName(str(path))
    if hasattr(reader, "ReadAllScalarsOn"):
        reader.ReadAllScalarsOn()
        reader.ReadAllVectorsOn()
    reader.Update()
    grid = reader.GetOutput()
    if problems or grid.GetNumberOfCells() != cells:
        sys.exit(f"{path}: {problems}, {grid.GetNumberOfCells()} cells instead of {cells}")
    data, arrays = grid.GetCellData(), {}
    for k in range(data.GetNumberOfArrays()):
        array = data.GetArray(k)
        values = [array.GetComponent(t, c) for t in range(array.GetNumberOfTuples())
                  for c in range(array.GetNumberOfComponents())]
        if array.GetNumberOfTuples() != cells or not all(map(math.isfinite, values)):
            sys.exit(f"{path}: the array {array.GetName()} is damaged")
        arrays[array.GetName()] = values
    if not {"pressure", "velocity"} <= arrays.keys():
        sys.exit(f"{path}: only has {list(arrays)}")
    print(f"{path.name}: {cells} cells, {', '.join(arrays)}")
    return arrays


CAVITY = """
mesh.Nx = 12
mesh.Ny = 9
solver.nu = 0.01
solver.max_iter = 20
bc.top.type = WALL
bc.top.value_x = 1
bc.bottom.type = WALL
bc.left.type = WALL
bc.right.type = WALL
"""
results = [read(vtk.vtkXMLUnstructuredGridReader(),
                solve(form, CAVITY + f"output.vtk_format = {form}") / "result.vtu", 108)
           for form in ("ascii", "binary")]
for name, values in results[0].items():
    scale = max(map(abs, values)) or 1.0
    if max(abs(a - b) for a, b in zip(values, results[1][name])) > 1e-5 * scale:
        sys.exit(f"ascii and binary differ in {name}")
if max(map(abs, results[1]["velocity"])) < 0.1:
    sys.exit("the lid does not move the fluid")

cube = CAVITY + """
mesh.dimensions = 3
mesh.Nz = 5
solver.convection_scheme = upwind
bc.front.type = WALL
bc.back.type = WALL
"""
read(vtk.vtkUnstructuredGridReader(), solve("cube", cube) / "result.vtk", 540)
