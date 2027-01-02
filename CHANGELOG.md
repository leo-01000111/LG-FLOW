# Changelog

All notable changes to LG-Flow are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/). The version has a
single source: `project(... VERSION ...)` in `CMakeLists.txt`, currently 0.13.0.

## [Unreleased]

## [0.13.0] - 2027-01-02

### Added

- `lgflow --continue case.cfg` goes on with a run that was stopped or had too few steps. Its state is saved every 10
  minutes (`output.restart_minutes`) and at the end, in `restart.lgf`.
- The app has a Continue button (F6) for the last run, also after a change of settings on the same mesh.
- The app keeps the frames of a run in time. They can be played and moved through under the picture, and exported for
  ParaView as one animation.
- `lgflow` and the app name the keys of a case file that nothing reads, such as misspelt ones, with the nearest one
  that exists.
- The mesh of a steady 3D run with a gas can refine itself at shocks (`mesh.adapt`).
- 3D runs report the steepest face of their mesh, and the app shows it for mesh files.
- New case has fast air, for about 100 m/s and more.
- The app says what to do with a steady run that used up its steps before it settled.

### Changed

- Compressible flow uses all cores for its matrix too. With 8 threads a run takes about half the time it did, or less.

## [0.12.1] - 2027-01-01

### Added

- `lgflow`: Ctrl+C ends a run after its current step and writes the results so far. A second one ends it at once.
- `lgflow`: a steady run of compressible flow keeps the flow so far in `unfinished.vtk`, renewed every
  `output.vtk_interval` steps.
- The app asks before it closes when a run of more than a minute is going or has not been exported.
- Export results also writes the Mach number, density, eddy viscosity and k of 2D runs, and the eddy viscosity in 3D.
- A warning when compressible flow is slower than Mach 0.1, where a run may not settle.
- The packages contain the licences of Qt and of all the libraries inside them.

### Changed

- Compressible flow with second order (`linear_upwind`) is first order through a shock, but not along it. Runs with a
  shock in front of a blunt body settle now, whatever the shape of the cells, and most on a mesh that refines itself.
  The limiter is looser away from shocks and tighter at them, so separated flow behind a shock settles on more meshes.

### Fixed

- Compressible flow: a run whose cells ran empty, as at Mach 5 with `linear_upwind`, could end like any other and write
  its result. It stops with an error now, which suggests `upwind`.
- Compressible flow with second order: the result depended a little on where the mesh lay.
- `lgflow` crashed on a structured mesh of more than two billion cells. More than 100 million are refused now.
- A sketch with a long chain of sizes that use each other several times could hang the program.
- The Windows zip had two DLLs of DirectX that nothing uses.
- Compressible flow: gas slower than sound was held back by an outlet with a very low pressure, and a nozzle could end up
  without its supersonic part. It leaves at the speed of sound now.
- Compressible flow: a shock that reached an inlet faster than sound stayed there and the pressure behind it kept
  growing. It can leave now. Such an inlet also works on a slanted or curved side.

## [0.12.0] - 2026-12-31

### Added

- Thin cells (`mesh.wall_cell`) on walls without thickness in 3D, on both sides and around their free edges, and
  on the walls of the box around them.
- A solid from an STL file and thin walls or fans in the same box.
- Compressible flow in time (`solver.time_scheme = bdf2`), laminar or with k-omega SST, in `lgflow` and in the app.
  `solver.steady_start` begins with the steady flow. An outlet can let sound out (`bc.NAME.sound = leave`).
- Compressible flow in 3D, on boxes, Gmsh meshes, STL solids and thin walls, in `lgflow` and in the app.
  `cases/sphere/case_mach2.cfg` is an example.
- Heat through walls in compressible flow: a wall can have a temperature or a heat flux, also in the app, which
  shows the heat of every wall under Forces.

### Changed

- 3D runs on large unstructured meshes take about 40 % less time per iteration, with the same results.
- Turbulent compressible runs need up to half as many steps, and second order (`linear_upwind`) now settles with a
  shock and separated flow.

## [0.11.0] - 2026-12-31

### Added

- Compressible flow (`solver.compressible = true`): air and other gases up to speeds past that of sound,
  with shocks, in 2D and around an axis, laminar or with k-omega SST. In `lgflow` and in the app, with
  the Mach number and the density as pictures and the mass flow under Forces.
- A mesh that refines itself in steady 2D flow (`mesh.adapt`), where the pressure, the velocity or the
  temperature changes much. New points follow the curve of the wall.
- `cases/nozzle`, air through a round nozzle, with a tutorial.
- Walls without thickness and fans in 2D: `thin` lines in drawings, and **Thin wall** in the sketch editor.
  They get thin cells on both sides.
- `cases/ventilated_box`, a box with two plates and a fan.
- Turbulent flow that only a pressure or a fan drives.
- Fan curves (`bc.NAME.curve`): a file with the pressure rise at each flow through a fan. The pressure rise
  also stands in the results of `lgflow` and of the app.

## [0.10.0] - 2026-12-30

### Added

- A sketch editor for the shape of 2D cases: lines, arcs and circles that snap, constraints, sizes
  with names and formulas, fillets, trimming, mirror images and copies around a point. Sketches are
  `.sketch` files, which `lgflow` reads too.
- Outlines of many points in sketches, such as airfoils, as one piece with a length and an angle.
- New case (Ctrl+N): name, shape, size and fluid, then the sketch editor.
- Drawings (`.draw`) as `mesh.file`, with any number of holes.
- A rotating zone in 2D (`rotor.*`), and the example `cases/fan`, a radial fan with 11 blades, with a
  tutorial that draws it from nothing.
- Flow around an axis (`mesh.axis = x`), for pipes and other round things.
- The k-epsilon model, with wall functions or two layers at walls, and k in the result file.
- Inlet profiles from a file (`bc.NAME.profile`), also those of Fluent.
- `cases/expansion`, a pipe that widens suddenly, with a tutorial.
- Walls without thickness and fans in 3D (`sheet.K.*`), placed from drawings, with finer cells on them
  and inside boxes and spheres.
- `cases/delta_wing`, half a delta wing with a fan, with a tutorial.
- Pressure inlets, and a given pressure at outlets.
- `cases/step`, water over a step, with a tutorial. A rectangle may touch the sides of the domain.
- Friction along a wall and measured points from a file on the section plot, k and the velocity along
  the line, and values divided by a speed.
- Zooming and dragging in the flow view.
- The names of the sides on the picture.
- A colour range set by hand for each quantity, which stays for the next runs.
- A choice of where the plots go: automatic, beside or below the picture.
- Up to four regions of a drawing with finer cells (`mesh.region.K.*`). The picture shows them, and the
  zone of a rotor, while their settings are open.
- A cell size for each side of a drawing (`mesh.cell.NAME`), the mesh of a run before running it, its
  smallest angle, and marks on its worst cells.

### Changed

- The app has four stages, Geometry, Physics, Solve and Results, in place of the tree.
- Ctrl+S saves your own case in its file. Ctrl+Shift+S asks for a name.
- A case in which nothing moves the fluid is not run, and the app says why.

## [0.9.0] - 2026-12-26

### Added

- 3D mesh files from Gmsh in the app: choose one under Mesh, and its sides appear in the tree. The
  example `cases/sphere` is compared with the measured drag of a sphere.
- Solids from STL files in 3D (`shape.type = stl`), in `lgflow` and the app. The mesh around them is
  made with Gmsh. The example `cases/doughnut`.
- Thin cells around these solids (`mesh.wall_cell`), for turbulent flow.
- Write a report, under Export: one page with the pictures, residuals, forces and settings of a run.
- Cases can end in `.lgflow`, and the installer links them to the app: a double-click opens them.
  `.cfg` files still work, and `lgflow` reads both.
- Clicking a side in the 3D view shows its settings. A second click takes the side behind it.
- Packages for Linux and for Macs with an Apple processor, with everything inside.
- 2D mesh files in the app too. It used to leave these cases out.
- A promise in the README about which versions open which case files.

### Changed

- A 3D case with a 2D shape is refused. The shape used to be ignored.
- `lgflow` also looks for `mesh.file` beside the case file. Both programs also try the bare name
  of the file there.
- The Reynolds number of an outline uses its chord instead of its height, so the aerofoil example
  shows 1 million however it is tilted.

### Fixed

- On Windows a case did not find its outline or mesh file in a folder with a letter outside the
  system's own alphabet in its name, such as a Polish user name on an English system.
- The app showed the size of the starting grid as the number of cells of a mesh around a shape.
- Runs could diverge when a wake reached the outlet and fluid came back in through it. This fluid
  now starts from rest, if the case has an inlet.
- Without a graphics card that VTK can use, a window with its messages opened beside the app.
- The app showed a Reynolds number of 0 for heated 3D cases, where it now has the Rayleigh number.

## [0.8.0] - 2026-12-26

### Added

- Heat and buoyancy in 3D, in `lgflow` and the app, compared with a published heated cube.
  `heat.gravity_z`, the temperature in the 3D view, and the example `cases/heated_cube`.

- Turbulence in 3D, in `lgflow` and the app, with both models. `mesh.wall_cell` also works for
  boxes. The example `cases/square_duct`.

### Changed

- Runs in 3D take at least 30 % less time, and turbulent runs less than half.

- The unstructured solver uses several cores (`solver.threads`). Results do not depend on how many.

### Fixed

- The aerofoil example diverged at once when tilted. Turbulent runs now start from the speed at the
  inlet instead of from rest, which also makes them settle sooner.
- The list of runs compared channels with a shape in them with an empty channel.
- Runs with Spalart-Allmaras could jump between two states and never settle, for example in a
  short channel.

## [0.7.0] - 2026-12-25

### Added

- The app looks for a new version once a day and can install it, on Windows, right away or when it
  closes. Can be turned off in Preferences.
- 3D cases in the app: a box with six sides, and a 3D view with a slice that can be moved,
  streamlines, the mesh and the forces on all walls. `mesh.dimensions` in the Domain settings.

## [0.6.0] - 2026-12-25

### Added

- The k-omega SST turbulence model (`solver.turbulence = SST`, `turbulence.intensity`), compared
  with NASA's flat plate, bump and NACA 0012.
- Laminar flow in 3D in `lgflow` (`mesh.dimensions = 3`), on Gmsh meshes or a plain box, compared
  with a published cube with a moving lid. Example `cases/cube_cavity`. Not in the app yet.
- A multigrid pressure solver for meshes above 40 000 cells (`solver.pressure_solver`).

### Removed

- The experimental Spalart-Allmaras model of the structured solver, with `LGFLOW_EXPERIMENTAL`,
  `lgflow_flat_plate` and the `solver.sa.*` keys.

### Fixed

- Turbulent runs could diverge in thin cells along a curved wall.
- The Windows downloads left out `cases/flat_plate` and `cases/channel_unstruct`.

## [0.5.0] - 2026-12-25

### Added

- Heated cavity with a conducting block compared with House, Beckermann and Smith (1990),
  CTest `HeatedCavityBlock`.
- Turbulence: the Spalart-Allmaras model for steady flow in the unstructured solver
  (`solver.turbulence = SA`), compared with NASA's flat plate and NACA 0012, CTest `FlatPlate`
  and `Naca0012`. In the app the eddy viscosity can be shown, and the status bar has the largest y+.
- Thin cells along walls (`mesh.wall_cell`), also around shapes.
- Example cases: `cases/airfoil`, and `cases/flat_plate`, which now runs in every build.

### Fixed

- Rows in the settings pane left copies of themselves behind when they moved.
- Centres of very small cells far from the origin were wrong by more than the cell.

## [0.4.0] - 2026-12-24

### Added

- Heat: temperature, buoyancy, and walls that are insulated, at a temperature or heated
  (`heat.*` and `bc.<patch>.temperature` keys). The heat through every wall goes to
  `heat.csv`. Works in a plain rectangle and around shapes, steady or time-accurate.
- In the app: a Heat entry, thermal conditions on walls, the temperature in the flow view and
  the section plot, and the heat through the walls in the Forces tab.
- Heated cavity compared with de Vahl Davis (1983) for Ra = 10³ to 10⁶, CTest `HeatedCavity`,
  and an example case, `cases/heated_cavity`.
- Heat conduction inside the shape, with an optional heat source
  (`bc.shape.thermal = solid` and `solid.*` keys), in `lgflow` and the app. Example case:
  `cases/heated_block`.

## [0.3.0] - 2026-12-24

### Added

- Forces on walls, split into pressure and friction: `forces.csv` and the log of `lgflow`,
  a Forces tab in the app, and `NavierStokesSolver::wallForces()`.
- `lgflow` runs cases on Gmsh meshes (`mesh.file`). The unstructured solver is new: second
  order in space on triangles and quadrilaterals, steady or time-accurate
  (`solver.time_scheme = bdf2`), with wall forces. Drag of the DFG cylinder at Re = 20 is
  within 0.02 % of the reference, and vortex shedding at Re = 100 is compared as well.
- Shapes in the flow: a circle, a rectangle or an outline from a text file (`shape.*` keys, and
  the Shape entry in the app). Gmsh, a new optional dependency, meshes the domain around it.
- Two cylinder cases in `cases/cylinder`: steady flow at Re = 20 and vortex shedding at
  Re = 100.

### Changed

- Convection conserves momentum: `upwind`, `central` and `van_leer` use the face fluxes of
  the pressure correction. Results change slightly. In the Re = 1000 cavity the upwind
  errors fall by about a third, and `central` now converges on 64 x 64. At Re = 100 on
  32 x 32 the u error rises from 0.0115 to 0.0134 and the v error falls from 0.0094 to
  0.0085.

### Removed

- `lgflow_unstruct`, replaced by `lgflow`.

## [0.2.0] - 2026-12-24

### Added

- GUI case browser: `lgflow_ui` lists every structured `*.cfg` under `cases/`
  (unstructured `mesh.file` configs and ones without `mesh.Nx`/`mesh.Ny` are
  skipped), titled by the new optional `case.title` key, in a scrollable list.
- Desktop app `lgflow_app` (Qt 6.8, optional): edit, run and view structured cases,
  with a draggable section compared with Ghia et al. or Poiseuille, search, console,
  undo, run comparison, export, light and dark appearance and two colour sets.
  On Windows the toolbar is the title bar. Panes can be hidden, case files dropped on
  the window, and the layout and last case return at the next start.
- Windows installer (`LG-Flow-<version>-setup.exe`), attached to releases beside the zip.
- `van_leer` convection scheme, a bounded second-order TVD scheme.
- `lgflow --check` self-test and `lgflow --help`.
- `output.vtk_format = binary` for smaller, full-precision `.vtu` files.
- Manufactured-solution order test (CTest `ManufacturedSolution`) and an optional
  momentum source in the solver.
- Release workflow: each `v*` tag gets a GitHub release with the installer and a
  Windows x64 zip of the executables, their DLLs and `cases/`.

### Changed

- The unstructured solver and the Spalart-Allmaras model are only built with
  `-DLGFLOW_EXPERIMENTAL=ON`. In a default build `solver.turbulence = SA` is an error.
- The Ghia comparisons interpolate to the reference points; they used to take the
  nearest cell, which overstated the error (Re = 1000, 64 x 64, van Leer: u L2 0.041
  before, 0.013 now, same solution). The limits are tightened to match, and
  `centerline.csv` now includes the wall values.
- An unknown `solver.turbulence` value is an error; it used to run laminar.
- The release zip carries only the DLLs that its programs load.

### Fixed

- `Config::get<std::string>` returned only the first word of a value with
  spaces; it now returns the whole value.
- Numbers followed by other text are refused. `solver.max_iter = 1e5` used to be
  read as 1.
- `PoiseuilleChannel` sampled the profile before the flow was fully developed,
  which hid second-order convergence on fine meshes.

## [0.1.0] - 2026-11-28

### Added

- Structured 2D finite volume solver with SIMPLE pressure-velocity coupling on
  a collocated grid, Rhie-Chow face interpolation and an implicit viscous term.
- Upwind and central convection schemes, and a CFL clamp on the time step.
- Boundary conditions applied as boundary-face fluxes: WALL, INLET,
  PARABOLIC_INLET, OUTLET and SYMMETRY (zero-gradient only).
- VTK `.vtu` field output and a `history.csv` residual log.
- Validation: lid-driven cavity against Ghia et al. (1982) at Re = 100 and
  Re = 1000 (CTest `GhiaRe100`, `GhiaRe1000`), and a channel flow against the
  analytical Poiseuille profile with second-order grid convergence
  (CTest `PoiseuilleChannel`).
- SFML 3 GUI (`lgflow_ui`) for the structured cases, built only if SFML 3 is
  found.
- Experimental, not validated: unstructured-mesh solver with a Gmsh reader, and
  the Spalart-Allmaras turbulence model with wall distance (structured solver
  only).
- GPL-3.0-or-later licence (`LICENSE`).
- GitHub Actions CI: Linux (GCC, Clang) and Windows (MSVC) builds with tests,
  and a nightly validation job.
- `LGFLOW_WERROR` CMake option to treat warnings as errors on GCC and Clang.

### Changed

- Faster linear solves, with unchanged results: the pressure-correction
  matrix is factorised once per run, and the momentum system is solved with
  preconditioned conjugate gradient (SparseLU fallback). Ghia Re = 1000 at
  64 x 64 runs in 37 s instead of 189 s; Re = 100 at 32 x 32 in about 1 s
  instead of 10 s.
