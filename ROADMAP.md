# LG-Flow roadmap

What is still open, the decisions that stand, and the order of work. What was built,
and why, is in [`HISTORY.md`](HISTORY.md); released versions are in
[`CHANGELOG.md`](CHANGELOG.md).

Written 2026-11-28. It replaces the old `PLAN.md` (2026-03-19, never committed), whose
phases 10 to 15 are done or overtaken: the cavity converges, Rhie-Chow and the
both-criteria stopping rule are in, and the validation thresholds are enforced in CTest.

**How this file is kept.**
- **Only open work lives here,** as `[ ]` items. When an item is done, its notes move
  to `HISTORY.md` and it leaves this file.
- **Nothing open hides behind a tick.** A finished item that left part of itself
  unbuilt leaves that part here as its own `[ ]` item.
- **Decisions are marked *Decided* with a date** and are not reopened in a coding
  session.
- **Every open item has a fixed id,** such as `#mesh-drawing`, right after its bold title. Titles
  can be reworded; ids stay the same and are never used again. Leon's dashboard finds items by them.
  *Needs Leon* after the id marks what waits for a decision of Leon's.
- **New physics needs Leon's go-ahead first** (CLAUDE.md, "What Claude Code must NOT
  do"). Items that add physics say so.

Sizes: **S** under a day, **M** a few days, **L** a week or more.

## At a glance (2026-12-24)

| Section | Open | Next |
|---|---|---|
| 1. Project basics | 1 | README notes |
| 2. Speed | 2 | profile again (the main solver change is done) |
| 3. Verification | 0 | |
| 4. Accuracy | 0 | |
| 5. Experimental code (Milestones 5 and 6) | 0 | |
| 6. Desktop app | 3 | use it on a real screen |
| 7. Site | 0 | |
| 8. Towards an open workbench | 7 stages | stage 1, laminar unstructured solver |

---

## Decided

- **Licence: GPL-3.0-or-later** (*Decided 2026-11-28*), the same as Evans. It replaces
  "Proprietary / Research Use Only".
- **One version source:** `project(LG-Flow VERSION …)` in `CMakeLists.txt`. Do not copy
  the number anywhere else by hand.
- **Dependencies:** Eigen and GoogleTest are approved, Qt 6 (*Decided 2026-12-23*) and
  SFML 3 are optional for the GUIs. Anything else is asked for first.
- **The structured solver is the main code path.** It has no shapes, heat or
  turbulence; those are in the unstructured solver.
- **The Qt app replaces the SFML GUI,** with its own look and two colour sets, Cool and
  Warm (*Decided 2026-12-24*). `lgflow_ui` stays until the app covers what it does.

## 1. Project basics

Done 2026-11-28: GPL licence, CI (green on GCC, Clang and MSVC on its first run),
this roadmap, the changelog, tag `v0.1.0`, and the release workflow
(`.github/workflows/release.yml`) that attaches a Windows installer and zip to each tag's release.

- [x] The README's two `TODO` notes, on SFML 3 and `flat_plate`: done 2026-12-26.

## 2. Speed

Done 2026-11-28: the pressure matrix is factorised once per run and the momentum
system is solved with preconditioned CG (see `HISTORY.md`). Re = 1000 at 64 x 64
went from 189 s to 37 s with unchanged results. What is left:

- [x] **Profile again before more solver work.** `#profile-solver` The unstructured solver, on a wing with
      174 351 cells: multigrid a third, turbulence a quarter, momentum a quarter. Cells in spatial order,
      multigrid in single precision and shared turbulence loops took 100 iterations from 59 s to 36 s. **S–M**

## 3. Verification

Validation compares with experiments and reference solutions; verification checks that
the code solves its own equations to the order it claims.

Done 2026-12-23: the manufactured-solution order test, the Poiseuille error floor and
`lgflow --check` (see `HISTORY.md`).

- [x] **Open the results with VTK**, the library behind ParaView: done 2026-12-26 in the
      validation job (`tests/validation/read_with_vtk.py`), for ASCII, binary and 3D.

## 4. Accuracy

Done 2026-12-23: van Leer TVD convection, `solver.convection_scheme = van_leer`. Nothing
is open.

## 5. Experimental code: Milestones 5 and 6

Both were behind the CMake option `LGFLOW_EXPERIMENTAL` until they were validated.

- [x] **Unstructured solver:** rewritten with face-based boundary conditions and
      non-orthogonal correction, tested, validated, and out of the option (2026-12-24).
- [x] **`io/MeshReader`:** removed 2026-12-26. Nothing used the stub.
- [x] **Spalart-Allmaras:** rewritten in the unstructured solver and validated; the structured
      version and the option are gone (2026-12-25).

## 6. Desktop app

Done 2026-12-24: `lgflow_app` with the features of the approved prototype
(`design/lgflow-ui/`, outside this repository), in CI and in the release zip. An
integrated title bar and a Windows installer (`packaging/windows/`) followed the same day.

- [ ] **Use it on a real screen for a while.** `#real-screen` *Needs Leon.* (High-DPI, the Open, Save and Export
      dialogs.) Collect what is awkward. **S**
- [x] **Updates:** done 2026-12-25. The app finds new releases and runs their installer.
- [ ] **Sign the installer.** `#sign-installer` *Needs Leon.* So that Windows does not warn about
      it. A certificate costs money. **S**
- [ ] **Remove `lgflow_ui` and SFML.** `#remove-sfml` *Needs Leon.* Once Leon is happy with the
      app. **S**

### New layout, and drawing your own geometry (*2026-12-26*)

The prototype `design/lgflow-ui2/` shows the layout. The aim behind it: someone with a problem of
their own can go from an empty case to a result in the app, without editing text files. That takes
a sketch editor that works like the ones in Ansys and CAD programs.

- [x] **Sketches underneath** (`src/sketch/`): done 2026-12-26. Lines, arcs and circles held
      together by constraints and dimensions, sizes with names and formulas, sides that can be
      renamed, copies around a point, and `.sketch` files that a case can use as its mesh file.
- [x] **Four stages in the title bar:** done 2026-12-29. Geometry, Physics, Solve and Results, one
      settings panel with a line on what each thing is set to, colours and layers remembered per
      stage, plots beside or below the picture.
- [x] **Rest of the layout.** `#layout-rest` Done 2026-12-29. A colour range set by hand for each
      quantity, a choice of where the plots go, and the names of the sides on the picture in Physics.
- [x] **The sketch editor** in the Geometry stage: done 2026-12-29. Drawing with snapping and typed
      sizes, constraints and sizes on the drawing, colours for what can still move, marks where an
      outline is open, fillet, trim, mirror, copies around a point, construction lines, undo, and
      lists of sides and sizes that can be renamed.
- [x] **A new case from nothing:** done 2026-12-29. Name, shape, size and fluid, then the sketch
      editor. Sides called inlet, outlet, wall or symmetry get that condition, and the app says what
      is missing before it runs.
- [x] **Meshing on the drawing.** `#mesh-drawing` Done 2026-12-29. A cell size for each side, the
      mesh of the run to look at before running, its smallest angle and its worst cells.
- [x] **Finer cells in a region.** `#mesh-regions` Done 2026-12-29. Up to four boxes or circles on the
      drawing with cells of their own, for a wake for example. **S**
- [x] **The shipped cases as sketches.** `#cases-as-sketches` Done 2026-12-29 without converting
      their files: **Draw** opens the 2D cases as closed sketches with constraints and sizes, also
      with a block at a side. Until then they keep their regular grids, which suit them better.
- [x] **Long outlines in sketches.** `#sketch-outlines` Done 2026-12-29. An outline of many points,
      such as an airfoil, is one piece with a chord and an angle. It comes from the case or from a
      file of points, and can be moved, turned, scaled, mirrored and copied around. **M**
- [ ] **3D shapes.** `#shapes-3d` *Needs Leon.* Sketches pulled into a solid or turned around an
      axis. Joining and cutting solids needs a geometry kernel such as Open CASCADE. **L+**

Done when someone who has not seen the app draws the fan of lab 6 from an empty case, runs it, and
gets the flow rate of `cases/fan`.

## 7. Site

The front page is in `site/`, published by `.github/workflows/pages.yml`.

- [x] **Install page:** done 2026-12-26 (`site/install.html`), with the first run in `guide.html`.
- [x] **Documentation pages:** done 2026-12-26. Settings and accuracy are made from the README of
      the newest release (`site/make_docs.py`), with tutorials for a hot block, a wing and a
      cube in 3D. The accuracy page has plots (`site/make_plots.py`).

### Around the program (*proposed 2026-12-26, not agreed*)

From a comparison with Evans, SimFlow, SimScale, SU2, FEATool, Energy2D and AirShaper.

- [x] **Known issues and patch notes** as pages: done 2026-12-26. The form to report a problem
      still needs a GitHub account; one without needs an outside service (*ask first*).
- [x] **Double-click a case:** done 2026-12-26, with `.lgflow` files.
- [x] **Mac and Linux packages:** done 2026-12-26 (`packaging/linux`, `packaging/mac`), attached to
      releases from the next one on. A Mac asks before the first start, because signing needs an
      Apple certificate, which costs money (*ask first*).
- [x] **A report of a run:** done 2026-12-26, one HTML page with everything inside.
- [ ] **Import STEP.** `#import-step` *Needs Leon.* For 3D shapes, as STL is since 2026-12-26
      (`SolidMesher`). Needs Open CASCADE (LGPL), a large new dependency. **L**
- [x] **A promise about case files:** done 2026-12-26, in the README. A test opens the cases of
      0.8.0.

## 8. Towards an open workbench (*Decided 2026-12-24*)

The long-term aim is an open-source counterpart to Ansys. Ansys is a family of separate
products: Fluent and CFX for flow, Mechanical and LS-DYNA for structures, Maxwell and HFSS
for electromagnetics, Zemax and Speos for optics, with Workbench and optiSLang tying them
together [1]. One project cannot match all of it. Good open solvers already exist for much of it:
OpenFOAM and SU2 for flow, CalculiX for structures, Elmer for multiphysics.

What appears to be missing is one application that is easy to install, covers the whole
path from geometry to result, and shows how far each result can be trusted. FreeCAD comes
closest, by calling Gmsh, Netgen and CalculiX as external programs [2]. That is the gap
LG-Flow aims at.

**Rules for every stage**
- A stage is done when its benchmark runs in CTest with a fixed limit, and the feature can
  be used from the app. Code without a benchmark stays on its branch.
- Flow and heat are solved by LG-Flow's own code. Geometry kernels and mesh generators are
  not rewritten: existing ones are used. Meshes come from Gmsh (GPL version 2 or later [7]),
  approved as a dependency with this plan.
- Each stage ends in a release.

| Stage | Adds | Done when | Size |
|---|---|---|---|
| 1. Flow around things | Forces on walls, body-fitted 2D meshes (section 5), time-accurate runs | Cylinder in a channel: drag and lift at Re = 20, then vortex shedding at Re = 100 [3] | L |
| 2. Heat | Temperature, buoyancy, conduction in solids | Heated square cavity, Ra = 10³ to 10⁶, Nusselt numbers of de Vahl Davis (1983) [4] | M |
| 3. Turbulence | Spalart-Allmaras finished, then k-omega SST | NASA flat plate, bump and NACA 0012 [5] | L |
| 4. Three dimensions | 3D meshes and view, multigrid, several cores | 3D cavity, and stages 1 to 3 repeated on 3D meshes | L+ |
| 5. Real geometry | STEP import, automatic mesh with wall layers | A STEP file to a converged result without leaving the app | L+ |
| 6. Structures | Linear stress, vibration, thermal stress | NAFEMS LE1 (92.7 MPa) and a vibration benchmark | L |
| 7. Everything together | Coupled flow, heat and structures, parameter studies, optimisation | Elastic flap behind a cylinder (Turek and Hron) [6] | L+ |

**Later, or never.** Multiphase flow and low-frequency electromagnetics are possible after
stage 7; compressible flow comes earlier, with the course below. Crash, high-frequency electromagnetics, optics and chip design
are not planned.

### Stage 1 in detail

- [x] **Unstructured solver, laminar:** done 2026-12-24, second order on quadrilaterals,
      distorted quadrilaterals and triangles.
- [x] **Cylinder at Re = 20:** done 2026-12-24, drag within 0.02 % of the reference on
      9 600 cells (`CylinderRe20`).
- [x] **Time-accurate mode:** done 2026-12-24 for the unstructured solver (`bdf2`), second
      order on a Taylor-Green vortex. Cylinder at Re = 100 on 9 600 cells: largest drag within
      0.2 %, lift within 1 %, Strouhal number 2.5 % low and converging (`CylinderRe100`).
- [x] **Shapes in the app:** done 2026-12-24. A circle, a rectangle or an outline from a file,
      meshed with Gmsh. Placing the shape with the mouse is still open.

### Stage 2 in detail

- [x] **Temperature and buoyancy:** done 2026-12-24, in the solver and the app. Heated cavity
      on 80 x 80 cells: Nusselt numbers within 0.6 % up to Ra = 10⁵ and 2 % at 10⁶
      (`HeatedCavity`).
- [x] **Conduction in solids:** done 2026-12-24, in the solver and the app. Exact for two slabs
      in series; checked for a disc with a heat source.
- [x] **Benchmark for flow and a conducting solid together:** done 2026-12-24. Cavity with a
      conducting block of House, Beckermann and Smith (1990): within 0.5 % on 80 x 80 cells
      (`HeatedCavityBlock`).

### Stage 3 in detail

- [x] **Spalart-Allmaras, flat plate:** done 2026-12-24 in the unstructured solver. Skin
      friction 0.8 % above the NASA reference (`FlatPlate`).
- [x] **Thin cells along walls:** done 2026-12-25 (`mesh.wall_cell`), for rectangles and shapes.
- [x] **Turbulence in the app:** done 2026-12-25, with the eddy viscosity and y+.
- [x] **NACA 0012:** done 2026-12-25 at 0 and 10 degrees. Lift and drag within 2 % of the range
      of NASA's codes (`Naca0012`).
- [x] **NASA bump:** done 2026-12-25 with both models. Lift and drag within 2 %, friction on top
      5 % high on 16 128 cells and falling with the mesh (`Bump`).
- [x] **k-omega SST:** done 2026-12-25, on the flat plate and the NACA 0012.
- [x] **Remove the experimental model** of the structured solver: done 2026-12-25.

### Stage 4 in detail

- [x] **Multigrid:** done 2026-12-25 for the pressure of the unstructured solver
      (`solver.pressure_solver`). One solve for 91 000 cells in three dimensions takes 0.25 s;
      factorising that matrix takes 68 s.
- [x] **3D meshes:** done 2026-12-25 (`VolumeMesh`): tetrahedra, pyramids, prisms and
      hexahedra, read from Gmsh.
- [x] **The solver in three dimensions:** done 2026-12-25 for laminar flow. Cube with a moving
      lid at Re = 100, 400 and 1000 within 2.5 % of Oueslati et al. (2011) (`CubeCavity`).
- [x] **3D cases in `lgflow`:** done 2026-12-25 (`mesh.dimensions = 3`), with mesh files, boxes
      and forces.
- [x] **Heat in 3D:** done 2026-12-25. Heated cube at Ra = 10³ to 10⁶ within 0.4 % of Tric et al.
      (2000) (`HeatedCube`). Solid bodies in 3D wait for 3D shapes.
- [x] **Turbulence and wall layers in 3D:** done 2026-12-26. Both models and layers in boxes since 2026-12-25,
      tested on a square duct (`SquareDuct`). Layers around solids since 2026-12-26 (`WallLayers`).
      NASA's 3D bump on 258 048 cells: lift and drag within 3 %, friction within 0.3 % (`Bump3D`).
- [x] **Gentler start of turbulent runs:** done 2026-12-26. They start from the inlet velocity, and
      the aerofoil example converges from -8 to 10 degrees with the default relaxation.
- [x] **Several cores:** done 2026-12-26 for everything but the set-up of multigrid and the
      source terms of the turbulence models. A turbulent duct with 134 480 cells takes 5.8 s
      instead of 21 s for 15 iterations.
- [x] **3D view** in the app, with VTK (BSD licence [8]): done 2026-12-26. Boxes and mesh files,
      slice, streamlines, mesh, pressure on bodies, and picking sides with a click.
- [ ] **Long slanted cells.** `#slanted-cells` Second-order convection does not settle where cells are 100 times
      longer than wide and their rows are shifted against each other. First order does. **M**

### After the audit (*2026-12-31*)

Eighteen reviewers went through 0.12.0 on 2026-12-31 (grade 6.7, nothing critical). The urgent findings were fixed at
once, see `HISTORY.md`. These are the larger ones, in order.

- [x] **A limiter constant for every mesh.** `#limiter-constant` K is 30 away from shocks and falls to 5 at them. 31 of
      32 separated nozzles, 8 of 8 spheres and 30 of 30 cylinders settle; with 10 everywhere it was 23 nozzles. **S**
- [x] **Continue a run.** `#restart` `lgflow --continue` and a Continue button in the app. Left out: a mesh that refines
      itself, and keeping the state when the app closes. **L**
- [x] **Compressible flow on all cores.** `#gas-threads` 8 threads give 3 to 4 times the speed of one. The turbulence
      equations gain less. **M**
- [ ] **Try it on people.** `#first-users` *Needs Leon.* Three people outside do one tutorial while somebody watches, and
      a lecturer sees it. **S**
- [x] **Keep the frames of a run in time.** `#app-frames` Played or moved through under the picture once the run has
      ended, and exported for ParaView. **L**
- [x] **Gas in New case.** `#new-gas-case` Fast air is one of the fluids, and the app says when a result has not settled
      and what to try. **M**
- [x] **Fine cells at a shock in 3D.** `#shock-cells-3d` The mesh of a steady 3D gas refines itself, and every 3D run
      reports the quality of its mesh. **M**
- [ ] **Shocks on fine tetrahedra settle.** `#shock-tets` A second-order run stops improving at a residual of about
      0.003 there. Hexahedra and first order settle. **M**
- [x] **Say when a key is misspelt.** `#unknown-keys` `lgflow` and the app name keys that nothing reads, with the
      nearest one that exists. **M**
- [ ] **How compressible flow is solved.** `#gas-theory` A page on the equations and schemes, and a 3D tutorial. **M**
- [ ] **A viscous test faster than sound.** `#viscous-shock-test` All tests with a shock and published numbers are without
      friction. **M**
- [ ] **One way to run a case.** `#one-driver` `lgflow` and the app each choose and drive the solvers with their own
      code. **M**
- [ ] **Sketch and text size without a mouse.** `#access` The sketch editor needs a mouse, and the text does not follow
      the size set in the system. **M**

### A first course, start to finish

*Decided 2026-12-26.* A goal along the way: the six lab exercises of a university course on Ansys
[9], done in LG-Flow alone, from the drawing to the plots, with the right results. A student should
be able to follow them in the app. They come before stage 6. Each lab becomes a case with a test
and a tutorial.

| Lab | Exercise | Missing in LG-Flow | Size |
|---|---|---|---|
| 1. Geometry and mesh | Channel with a step, regular mesh, thin cells at the walls | Done: `cases/step`. A rectangle may touch the sides. Still open: sides that are split into parts | S |
| 2. Laminar step | Water at Re = 230, first against second order on two meshes, compared with measurements | Done: friction along a wall, measured points from a file, zooming in on a long channel, `docs/tutorials/step.md` | done |
| 3. Turbulent pipe expansion | Re = 200 000, k-epsilon, with wall functions and without | Done: `cases/expansion`. Pipes (axisymmetric flow), k-epsilon, wall functions or two layers at walls, inlet profiles from a file. The eddy is 2 to 7 % longer than measured. [Tutorial](docs/tutorials/expansion.md) | done |
| 4. Delta wing with a fan | 3D, half a wing at 30 degrees in a wind tunnel, fan as a pressure jump | Done: `cases/delta_wing`. Walls without thickness, fans as a pressure jump, finer cells inside a sphere or a box. The lift of a slender delta wing is within 6 % of the measured one. [Tutorial](docs/tutorials/delta_wing.md) | done |
| 5. Nozzle | Air at up to supersonic speed, k-omega SST, mesh that refines itself | Done: `cases/nozzle`. Compressible flow, 2D or around an axis, and a mesh that refines itself where the pressure changes. A shock in a slender nozzle stands within 1 % of theory. [Tutorial](docs/tutorials/nozzle.md) | done |
| 6. Radial fan | 2D, 11 blades, 300 rad/s, steady | Done: `cases/fan`, drawings with any number of holes, a rotating frame, pressures at inlets and outlets. The slip factor of the wheel matches Stanitz and Wiesner. [Tutorial](docs/tutorials/fan.md) | L |

- [x] **Tutorial for the radial fan.** `#lab-6-tutorial` From the drawing to the flow rate. **S**
- [x] **Turbulent pipe expansion.** `#lab-3` Axisymmetric flow, k-epsilon, wall functions, inlet
      profiles from a file. **L**
- [x] **Delta wing with a fan.** `#lab-4` Surfaces without thickness, a pressure jump, finer cells
      inside a sphere or a box. **L**
- [x] **More for thin walls and fans.** `#thin-walls` Fan curves, both in 2D drawings and sketches, and thin
      cells on them. In 3D also a solid in the same box. **M**
- [x] **Nozzle.** `#lab-5` Compressible flow, a mesh that refines itself. **L+**
- [x] **More for compressible flow.** `#compressible` Second order that settles with a shock and separated
      flow, runs in time, heat through walls, outlets that let sound out, and 3D. **L**
- [x] **Shocks on more kinds of cells.** `#shock-cells` Second order that settles in front of a blunt body on
      cells much wider than deep, and on most meshes that refine themselves. **M**
- [x] **Self-refining mesh for all flows.** `#adapt-everywhere` Also in the incompressible solver, with a
      choice of quantity, and new points on the curve of a wall. **M**

- The course has no numbers to match for labs 4 and 6. They need another reference, or the same
  exercise in Fluent.
- Some dimensions are only in its pictures.
- Lab 2: with finer meshes the flow comes back to the floor about 12 step heights behind the step,
  where the measurement says 9.8. The solver agrees with a published 2D solution (`Step`), so the
  result to match is the one that no longer changes with the mesh.
- Lab 5 brings compressible flow forward, which was planned for after stage 7.
- Order: 1 and 2, 6, 3, 4, 5.

### To decide

- **Structures** (stage 6). Own finite elements, or CalculiX run in the background.

### Sources

1. Ansys product list, <https://www.ansys.com/llms.txt>
2. FreeCAD FEM workbench, <https://wiki.freecad.org/FEM_Workbench>
3. DFG cylinder benchmarks, <https://wwwold.mathematik.tu-dortmund.de/~featflow/en/benchmarks/cfdbenchmarking/flow/dfg_benchmark1_re20.html>
4. de Vahl Davis (1983), Int. J. Numer. Methods Fluids 3(3), 249-264
5. NASA Turbulence Modeling Resource, <https://tmbwg.github.io/turbmodels/>
6. FSI benchmark, <https://wwwold.mathematik.tu-dortmund.de/~featflow/en/benchmarks/cfdbenchmarking/fsi_benchmark.html>
7. Gmsh, <https://gmsh.info/>
8. VTK, <https://vtk.org/about/>
9. Lab instructions of the course, <https://ccfd.github.io/courses/momp_lab01.html> to `momp_lab06.html`
