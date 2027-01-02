# LG-Flow: open-source flow simulation

Website: <https://lgflow.leongorecki.eu>, with a [download for Windows](https://lgflow.leongorecki.eu/install.html)
and a [first run](https://lgflow.leongorecki.eu/guide.html).

LG-Flow is a free flow simulator with a desktop app for Windows, Linux and the Mac. It solves flow in 2D
and 3D, slow or faster than sound, with turbulence and heat. It is made for teaching and research, and its
results are compared with published ones in the [test suite](#test-suite) below.

![The app with the flow in a cube whose lid slides](site/assets/app-cube-cool-dark.webp)

| Kind of flow | What it covers |
|---|---|
| Constant density | 2D and 3D, steady or in time, heat and buoyancy, fans and rotors, Spalart-Allmaras, SST and k-epsilon |
| Compressible | 2D, around an axis and 3D, steady or in time, shocks, SST |

Shapes come from the sketch editor of the app (2D), from STL files (3D) or from Gmsh. The same cases also run
without the app, with the command-line program `lgflow`.

It is written in C++20 and uses the finite volume method: SIMPLE (Semi-Implicit Method for Pressure-Linked
Equations) with Rhie-Chow interpolation for constant density, and a density-based solver with HLLC fluxes for
compressible flow.

## Dependencies

| Dependency | Version | Purpose |
|---|---|---|
| CMake | 3.20 or newer | Build system |
| C++ compiler | GCC 11 / Clang 14 / MSVC 19.29 or newer | C++20 support |
| [Eigen3](https://eigen.tuxfamily.org) | no minimum set in `find_package` | Linear algebra: sparse LU, conjugate gradient |
| [Gmsh](https://gmsh.info) | 4.x | Meshes around shapes (optional) |
| [GoogleTest](https://github.com/google/googletest) | no minimum set in `find_package` | Unit tests (required by the build) |
| [Qt](https://www.qt.io) | 6.8 or newer, Widgets and Network | Desktop app (`lgflow_app`), optional |
| [VTK](https://vtk.org) | 9.1 or newer | 3D view of the desktop app, optional |
| [SFML](https://www.sfml-dev.org) | 3.x | Older GUI (`lgflow_ui`), optional |

The compiler versions in the table are the ones the project was developed
against; CMake itself only requires C++20 support.

If Qt 6 or SFML 3 is not found at configure time, its app is skipped and
everything else still builds. When Qt is outside the default search path, add
its folder to the configure command, for example
`-DCMAKE_PREFIX_PATH=C:/Qt/6.8.3/msvc2022_64`.

### Installing dependencies (Ubuntu/Debian)
```bash
sudo apt install cmake libeigen3-dev libgtest-dev libgmsh-dev
```

### Installing dependencies (macOS via Homebrew)
```bash
brew install cmake eigen googletest gmsh
```

### Installing dependencies (Windows, MSVC + vcpkg)
```powershell
# Core tools
winget install --id Kitware.CMake -e
winget install --id Microsoft.VisualStudio.2022.BuildTools -e

# Dependencies (Eigen3 + GoogleTest; add sfml:x64-windows for the GUI)
git clone https://github.com/microsoft/vcpkg C:\vcpkg
C:\vcpkg\bootstrap-vcpkg.bat
C:\vcpkg\vcpkg.exe install eigen3:x64-windows gtest:x64-windows
# Optional, for cases with a shape (run from FlowCore; the port of vcpkg cannot mesh)
C:\vcpkg\vcpkg.exe install gmsh:x64-windows --overlay-ports=packaging/vcpkg
# Optional, for the 3D view of the app; takes a while to build
C:\vcpkg\vcpkg.exe install vtk:x64-windows --overlay-ports=packaging/vcpkg
```

The older `lgflow_ui` needs SFML 3: `sfml:x64-windows` with vcpkg, `sfml` with Homebrew, or
`libsfml-dev` from Ubuntu 26.04 on. Earlier releases of Ubuntu and Fedora have SFML 2, which does
not work, and the build then leaves `lgflow_ui` out.

## Build instructions

```bash
# Configure (Debug build; adds ASan/UBSan on GCC and Clang)
cmake -B build -DCMAKE_BUILD_TYPE=Debug

# Configure (Release build; -O3 -march=native on GCC/Clang, /O2 /GL on MSVC)
cmake -B build-release -DCMAKE_BUILD_TYPE=Release

# Build
cmake --build build

# Run tests
cd build && ctest --output-on-failure

# Run the solver (from the repository root)
./build/lgflow cases/lid_driven_cavity/case.cfg
```

AddressSanitizer and UndefinedBehaviorSanitizer are only enabled for Debug
builds with GCC or Clang. MSVC builds use `/W4 /WX /permissive- /EHsc /utf-8`
instead and get no sanitizers. On GCC and Clang the warning flags are `-Wall
-Wextra -Wpedantic`.

### Build on Windows (PowerShell + vcpkg toolchain)
```powershell
cmake -S . -B build `
  -DCMAKE_BUILD_TYPE=Debug `
  -DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake `
  -DVCPKG_TARGET_TRIPLET=x64-windows

cmake --build build --config Debug
ctest --test-dir build --output-on-failure -C Debug
.\build\Debug\lgflow.exe cases\lid_driven_cavity\case.cfg
```

### Build targets

| Target | Source | Description |
|---|---|---|
| `flowcore_lib` | `src/core`, `src/solver`, `src/io`, `src/mesh`, `src/utils` | Static library shared by every executable below |
| `lgflow` | `src/main.cpp` | Solver driven by a config file; `mesh.file` selects the unstructured solver |
| `lgflow_validate_lid` | `src/validate/lid_driven_cavity_validate.cpp` | Lid-driven cavity run with comparison to Ghia et al. (1982) |
| `lgflow_app` | `src/app` | Qt 6 desktop app, built only if Qt 6 is found |
| `lgflow_ui` | `src/ui/main_ui.cpp` | SFML 3 GUI, built only if SFML 3 is found |
| `lgflow_tests` | `tests/*.cpp` | GoogleTest unit tests |
| `lgflow_validation_tests` | `tests/validation/test_ghia_re100.cpp` | Ghia Re = 100 regression test, registered in CTest as `GhiaRe100` |
| `lgflow_poiseuille_validation` | `tests/validation/test_poiseuille_channel.cpp` | Poiseuille channel grid-refinement study, registered in CTest as `PoiseuilleChannel` (slow) |

All commands that read `cases/...` should be run from the repository root. CTest
sets the working directory for the validation tests itself.

## Running the solver

```bash
lgflow <config-file>
lgflow --check
lgflow --help
```

`lgflow --check` is a self-test of about a second that needs no files: three
operators on fields they must reproduce exactly, and a 32 x 32 cavity whose error
against Ghia et al. must stay in a known band. The exit code is the number of
failed checks.

`lgflow` loads the config, runs up to `solver.max_iter` SIMPLE iterations
(1000 if the key is absent) and stops early when the convergence criterion below
is met. It returns 1 on a missing config file or any exception, and 0
otherwise. Reaching `solver.max_iter` without converging only logs a warning and
still returns 0.

Files written to `output.dir` (default `output`):

| File | Description |
|---|---|
| `history.csv` | One row per iteration with columns `iter,vel_residual,cont_residual,pressure_residual` |
| `iter_<N>.vtu` | VTK snapshot every `output.vtk_interval` iterations |
| `result.vtu` | Final fields, written by `lgflow` after the run |
| `forces.csv` | Force on each wall and their sum, written by `lgflow` after the run |
| `restart.lgf` | State of the run, for `lgflow --continue` |

The `.vtu` files are XML (UnstructuredGrid), one vertex per cell centre, with cell
data `pressure` and `velocity`, for use in ParaView. `output.vtk_format = binary`
stores the values as base64 in full precision. At 128 x 128 this gives 1.4 MB
instead of 2.1 MB.

### Continuing a run

```
lgflow --continue cases/cube_cavity/case.cfg
```

goes on with a run that was stopped or had too few steps. `lgflow` saves the state in `restart.lgf` in `output.dir` every
10 minutes and at the end of a run, also after Ctrl+C. The result is that of a run without a break, apart from rounding
in the last digits.

- `solver.max_iter` counts from the start of the run. A run that had done all of its steps takes as many again.
- `history.csv` and the other tables go on where the state was saved.
- Settings may change in between: a smaller tolerance, second order after first, or `bdf2` from a steady flow, which then
  starts at time 0. The mesh must stay the same. It is in
  `restart.lgf`, as Gmsh does not always make the same one twice. A turbulence model other than before starts anew.
- A run on a mesh that refines itself (`mesh.adapt`) cannot be continued.
- A new run without `--continue` removes the state of the one before.

### Wall forces

`forces.csv` holds the force of the fluid on every `WALL` side, per metre of depth [N/m]:
`wall,pressure_x,pressure_y,viscous_x,viscous_y,total_x,total_y`. The friction uses the
same half-cell gradient as the momentum equation. In the test channel (32 x 32 cells) it is
0.3 % below the exact value.

- Pressure counts from 0 at the outlet. In a closed box its level is arbitrary, so only the
  sum over all walls has a meaning.
- In a converged closed cavity the forces cancel, with every convection scheme and on any
  mesh.
- The friction on a sliding lid grows with the mesh, because the velocity jumps in its
  corners.

### Convergence criterion

The run stops only when both residuals are below their tolerances
(`NavierStokesSolver::isConverged()`, also used by the GUI):

- Velocity residual `||u_new - u_old|| / max(||u_old||, 1e-12)` below
  `solver.tolerance`.
- Relative continuity residual `R_k / R_0` below `solver.tolerance_continuity`.
  `R_k` is the L2 norm of the Rhie-Chow divergence of the predicted velocity
  (before the pressure correction), with exact fluxes on wall and inlet faces.
  `R_0` is the largest `R_k` of the first 5 iterations; until then the value is
  reported as 1. Being a ratio of norms over the same cells, it does not grow
  with the cell count, so it is comparable across mesh refinements.

Both values are written to `history.csv` and the log.

## Algorithm summary (structured solver)

- Grid: uniform Cartesian, `mesh.Nx` by `mesh.Ny` cells over `mesh.Lx` by
  `mesh.Ly`. Cell index is `i * Ny + j`. Velocity and pressure are both at cell
  centres.
- Momentum predictor: implicit viscous term, explicit convection and pressure
  gradient. Velocity under-relaxation `alpha_u` is built into the matrix
  diagonal and right-hand side. The matrix is symmetric positive-definite and
  is solved with Eigen's conjugate gradient (incomplete-Cholesky
  preconditioner, relative tolerance 1e-12, warm-started from the previous
  iterate), with sparse LU as a fallback if CG does not converge. It is
  rebuilt only when `dt_eff`, `nu` or `alpha_u` change.
- Convection, evaluated explicitly: `upwind` (first-order donor cell), `central`
  (face average) or `van_leer` (second-order TVD scheme with the van Leer (1974)
  limiter, bounded where `central` is not). All three carry momentum with the Rhie-Chow
  face fluxes that the pressure correction makes divergence-free, so a converged solution
  conserves it.
- Pressure correction: Poisson equation for `p'` with Rhie-Chow face
  velocities in the divergence, solved with sparse LU. The matrix depends only
  on the mesh and the boundaries, so it is factorised once per run.
  `solver.pressure_corrections_per_step` repeats this solve within one SIMPLE
  step. The pressure is updated with `alpha_p`.
- Boundary conditions are applied as boundary-face fluxes: walls and inlets
  prescribe the velocity on the boundary face (half a cell from the first cell
  centre), outlets fix the pressure on the outlet face. No cell values are
  overwritten, so the walls sit exactly at the domain edges.
- Pressure reference: p' = 0 on OUTLET faces. If the case has no OUTLET,
  cell 0 is pinned.
- The time step is clamped each iteration to
  `min(dt, max_cfl_conv * h / max|u|, max_cfl_diff * h^2 / nu)`, with `h` the
  smaller cell size. The effective value is shown as `dt_eff` in the log.

## Configuration reference

Config files are plain text, one `key = value` per line. Lines starting with `#`
are comments, and a comment may follow a number. A number that cannot be read as
a whole is an error, so `solver.max_iter = 1e5` is refused (write `100000`). A key that nothing reads has no
effect; `lgflow` and the app name it, with the one that was probably meant.

Case files are plain text and stay readable:

- A newer version opens the case files of every version from 0.8.0 on. When a setting gets a new
  name, the old one keeps working. `tests/data` has the example cases of that release, and a test
  opens them all.
- From 1.0 on, a file means the same within one major version: the same settings, defaults and
  units. If a default changes, that is a new major version, and the changelog says so. Results may
  still change a little when a scheme gets better.
- An older version may meet settings that it does not know in a newer file. It ignores them.

### Mesh and solver (structured grid, `lgflow`)

| Key | Default | Description |
|---|---|---|
| `mesh.Nx`, `mesh.Ny` | `16`, `16` | Cells in x and y |
| `mesh.Lx`, `mesh.Ly` | `1.0`, `1.0` | Domain size |
| `solver.dt` | `0.01` | Time step (must be > 0) |
| `solver.max_iter` | `1000` in `lgflow` | Maximum SIMPLE iterations |
| `solver.tolerance` | `1e-6` | Velocity residual convergence threshold (must be > 0) |
| `solver.tolerance_continuity` | `1e-4` | Relative continuity residual threshold (must be > 0); both thresholds must be met to stop |
| `solver.rho` | `1.0` | Density (must be > 0) |
| `solver.nu` | `0.01` | Kinematic viscosity (must be >= 0) |
| `solver.alpha_u` | `0.7` | Velocity under-relaxation, in (0, 1] |
| `solver.alpha_p` | `0.3` | Pressure under-relaxation, in (0, 1] |
| `solver.convection_scheme` | `upwind` | `upwind`, `central` or `van_leer` (case-insensitive) |
| `solver.max_cfl_conv` | `0.5` | Convective CFL limit used to clamp dt (must be > 0) |
| `solver.max_cfl_diff` | `0.5` | Diffusive CFL limit used to clamp dt (must be > 0) |
| `solver.pressure_corrections_per_step` | `1` | Pressure Poisson solves per SIMPLE step (must be >= 1) |
| `solver.turbulence` | `LAMINAR` | `SA` or `SST` moves the case to the unstructured solver, see below |

### Output

| Key | Default | Description |
|---|---|---|
| `output.dir` | `output` | Directory for `history.csv` and `.vtu` files |
| `output.vtk_interval` | `100` | Write `iter_<N>.vtu` every N iterations (must be > 0) |
| `output.vtk_format` | `ascii` | `ascii` or `binary` (case-insensitive) |
| `output.restart_minutes` | `10` | Minutes between two saves of `restart.lgf`; `0` writes none |

### Boundary conditions

Boundaries are named `left`, `right`, `bottom` and `top`. Each is configured
with:

```
bc.<left|right|bottom|top>.type    = WALL | INLET | OUTLET | SYMMETRY | PARABOLIC_INLET | PRESSURE_INLET
bc.<side>.value                    = <x-component>     # shorthand for value_x
bc.<side>.value_x                  = <x-component>
bc.<side>.value_y                  = <y-component>
```

A side without a `.type` key gets no boundary treatment. Type names are
case-insensitive. `value_x` takes precedence over `value`; both default to 0.

| Type | Velocity | Pressure |
|---|---|---|
| `WALL` | Dirichlet on the boundary face: `(value_x, value_y)`, so a non-zero value gives a moving wall (the lid in the cavity) | zero gradient |
| `INLET` | Dirichlet on the boundary face: `(value_x, value_y)` | zero gradient |
| `PARABOLIC_INLET` (`left` or `right` only) | Poiseuille profile `6 U y (Ly - y) / Ly^2` with `U = value_x`, averaged over each face so the inflow is exactly `U * Ly` | zero gradient |
| `OUTLET` | zero gradient | fixed on the outlet face: `bc.<side>.pressure` [Pa], 0 by default |
| `PRESSURE_INLET` | normal to the face, from the flow rate that results | total pressure `bc.<side>.pressure` [Pa]; the static one is lower by ρu²/2 |
| `SYMMETRY` | zero gradient | zero gradient |

`SYMMETRY` leaves the boundary values unchanged. It does not zero the normal
velocity component, so it acts as a zero-gradient (slip-like) boundary only.

Each boundary face belongs to exactly one side, so there are no corner
conflicts.

### Unstructured solver (cases with `mesh.file`, a shape, heat or turbulence)

| Key | Default | Description |
|---|---|---|
| `mesh.file` | none | Path to a Gmsh `.msh` file (format 2, ASCII) of triangles and quadrilaterals. It may be relative to the case file |
| `solver.rho`, `solver.nu`, `solver.tolerance`, `solver.tolerance_continuity`, `solver.alpha_u`, `solver.alpha_p` | as above | Same meaning as in the structured solver |
| `solver.convection_scheme` | `linear_upwind` | `linear_upwind` (second order) or `upwind` (first order) |
| `solver.pressure_solver` | `auto` | Unstructured solver: `direct`, `multigrid`, or `auto` (multigrid above 40 000 cells, 2 000 in 3D) |
| `solver.threads` | `0` | Unstructured solver: number of threads; 0 takes half the logical cores, 8 at most. The result is the same for any number, on the same mesh |
| `solver.time_scheme` | `steady` | `steady`, or `bdf2` for a time-accurate run (second-order backward differences) |
| `solver.dt` | `0.01` | Time step, `bdf2` only |
| `solver.max_inner` | `50` | Most iterations per time step, `bdf2` only |
| `solver.max_iter` | `1000` | Iterations, or time steps with `bdf2` |
| `output.dir`, `output.vtk_interval` | as above | Same meaning as above |
| `mesh.dimensions` | `2` | `3` for a 3D case: `mesh.file` with tetrahedra, pyramids, prisms or hexahedra, or a box of `mesh.Nx`, `mesh.Ny`, `mesh.Nz` cells and size `mesh.Lx`, `mesh.Ly`, `mesh.Lz` with the patches `left`, `right`, `bottom`, `top`, `back` and `front`. No `PARABOLIC_INLET` or solid shapes; velocities also have `.value_z` |
| `bc.<patch>.type`, `.value` or `.value_x`, `.value_y` | none | `<patch>` is the Gmsh physical group name (for example `inlet`, `wall_top`). Types: `WALL`, `INLET`, `PARABOLIC_INLET` (the value is the mean velocity), `OUTLET`, `PRESSURE_INLET`, `SYMMETRY`. `.pressure` [Pa] is the static pressure at an outlet and the total pressure at a pressure inlet, 0 by default |

Every patch of the mesh needs a condition. A run writes `result.vtk`, `history.csv` and
`forces.csv`, and with `bdf2` also the wall forces of every time step in
`forces_history.csv`. Ctrl+C ends a run after its current step and still writes the results; a second one ends it at once.

Instead of a mesh file, a case can describe a shape in the rectangular domain
(`mesh.Lx`, `mesh.Ly`), and Gmsh makes a triangle mesh around it:

| Key | Default | Description |
|---|---|---|
| `shape.type` | `none` | `none`, `circle`, `rectangle` or `outline` |
| `shape.x`, `shape.y` | middle of the domain | Centre of the shape, or where the origin of an outline goes [m] |
| `shape.width`, `shape.height` | `0.2` | Diameter of a circle (width only), or sides of a rectangle [m] |
| `shape.angle` | `0` | Counter-clockwise rotation [degrees] |
| `shape.file`, `shape.scale` | none, `1` | Outline: a text file with one `x y` point per line, here or beside the case file, and a scale factor |
| `shape.refinement` | `4` | How many times smaller the cells at the shape are than `mesh.Lx / mesh.Nx` |

A rectangle at 0 degrees may reach the edge of the domain and is cut off there, which makes a
step or a rib in a channel. The mesh is then a regular grid of quadrilaterals with lines along the
rectangle. It needs no Gmsh, and `shape.refinement` has no effect.

The patches are `left`, `right`, `bottom`, `top` and `shape`, which is a wall unless
`bc.shape.type` says otherwise. `cases/cylinder` has two examples.

A steady 2D case can have a rotor, such as the wheel of a fan. The flow in a circle around it is
then solved in a frame that turns with it, while the mesh stands still (a frozen rotor):

| Key | Default | Description |
|---|---|---|
| `rotor.speed` | `0` | Speed of rotation, counter-clockwise [rad/s]; 0 for no rotor |
| `rotor.x`, `rotor.y` | `0` | Axis [m] |
| `rotor.radius` | `1` | Radius of the turning zone [m]. Edges of the mesh should follow this circle |

Walls in the zone turn with it. `lgflow` prints the torque and the flow rate at the end; the app
shows them under Forces. `rotor.inner_radius` [m] leaves the middle of the circle standing still.

### Around an axis

With `mesh.axis = x` a 2D case is the cross-section of something round, such as a pipe. The flow is the
same all around the line y = 0, and y is the distance from it. The side on that line has to be of the
type `SYMMETRY`, and nothing may lie below it. Forces [N] and flow rates [m³/s] are those all the way
around. There is no swirl, and it does not work together with a rotor or a solid that conducts heat.

### Compressible flow

With `solver.compressible = true` the fluid is an ideal gas whose density follows the pressure and the
temperature, in 2D, around an axis or in 3D, steady or in time. It covers speeds from about Mach 0.1 to well past the
speed of sound, with shocks. The solver is density-based: mass, momentum and energy are solved together,
with HLLC fluxes and implicit steps.

All pressures are absolute. `bc.<patch>.pressure` is needed at a `PRESSURE_INLET` (of the gas at rest) and
an `OUTLET`, and `bc.<patch>.temperature` [K] belongs to inlets and is 293.15 by default. At an `INLET`
the pressure only counts for gas that comes in faster than sound, and a shock can leave through it. An `OUTLET` whose
pressure is too low for gas slower than sound lets it out at the speed of sound. A wall is insulated unless it has a
`bc.<patch>.temperature` or a `bc.<patch>.heat_flux` [W/m²] into the gas; `bc.<patch>.thermal` chooses, as in the
table for heat. `lgflow` then writes `heat.csv`. Turbulence is `laminar` or `SST`.
`solver.rho` and `solver.nu` have no effect. There are no rotors, fans, solids or inlet profiles.

In 3D the mesh comes from the same places as for slow flow: a box, a Gmsh file, an STL file or thin walls.

| Key | Default | Description |
|---|---|---|
| `solver.compressible` | `false` | `true` for a gas |
| `gas.constant` | `287.05` | Gas constant [J/(kg K)] |
| `gas.gamma` | `1.4` | Ratio of the specific heats |
| `gas.viscosity` | `1.789e-5` | Dynamic viscosity [Pa s]; 0 lets the gas slip along walls |
| `gas.prandtl` | `0.72` | Prandtl number |
| `solver.cfl` | `100` | Courant number of the steps. About 30 with `linear_upwind`, up to 300 with `upwind` |
| `solver.tolerance` | `1e-6` | Limit for the imbalance of the mass, relative to the first steps |
| `solver.time_scheme` | `steady` | `bdf2` follows the flow in time, also with `SST`, but not on a mesh that refines itself |
| `solver.dt`, `solver.max_inner` | `0.01`, `50` | Time step [s] and most iterations in one, `bdf2` only. The default step is far too long for most gas flows: sound crosses a metre in 0.003 s |
| `solver.steady_start` | `0` | `bdf2` only: start from the steady flow, found in this many steps at most |

A steady run in `lgflow` keeps the flow so far in `unfinished.vtk`, renewed every `output.vtk_interval` steps, and
replaces it by `result.vtk` at the end. If second order (`linear_upwind`) fails, as it can from about Mach 4 on behind
a body, the run stops with an error; `upwind` still works there.

In time `lgflow` also writes `forces_history.csv` and `flow_history.csv`, the mass flow through every inlet and
outlet. An outlet holds its pressure, so sound that arrives there is reflected. With `bc.<patch>.sound = leave`
(default `reflect`) a run in time lets it out, and only the mean pressure is held.

#### A mesh that refines itself

In a steady run, the mesh can follow the flow: in 2D with a gas or without, and in 3D with a gas that can be squeezed.
It does not work with a rotor or a solid that conducts heat.

| Key | Default | Description |
|---|---|---|
| `mesh.adapt` | `false` | `true` refines the mesh during the run where the flow changes much |
| `mesh.adapt_by` | `auto` | What to look at: `pressure`, `velocity` or `temperature`. `auto` is the pressure in a gas and the velocity otherwise |
| `mesh.adapt_every` | `100` | Steps between two changes of the mesh. There are 10 at most |
| `mesh.adapt_levels` | `2` | How often a cell can be split |
| `mesh.adapt_refine`, `mesh.adapt_coarsen` | `2`, `0.5` | Cells are split above the first and joined again below the second. The measure is the gradient times the cell size, over its mean |

A split triangle or quadrilateral becomes four cells. The thin cells at a wall are only halved along it,
through the whole layer. New points on a curved wall lie on a curve through the points of the first mesh.

In 3D a cell becomes eight, or ten if it is a pyramid, so two levels can make a mesh many times as large. A curved
wall stays as coarse as in the first mesh. Thin cells at a wall are split in all directions, through the whole layer. On
fine meshes of tetrahedra a second-order run with a shock often stops improving before it reaches `solver.tolerance`,
also without `mesh.adapt`; the forces are steady by then. `upwind` settles, and so do meshes of hexahedra.

Every 3D run says how steep the worst face of its mesh is: the angle between the face and the line through the two
cells beside it, 0 at best. Above 75 degrees it warns and says where.

### Inlet profiles

`bc.NAME.profile` names a file with the velocity along an inlet, for 2D cases of this solver:

```
# y [m], speed [m/s], k [m2/s2], epsilon [m2/s3]
y, speed, k, epsilon
0, 5.6, 0.05, 0.25
0.02, 5.4, 0.08, 0.75
```

The columns are `y` or `x`, then `speed` (straight into the domain) or `u` and `v`, and for the
k-epsilon model `k` and `epsilon` if they are known. Between the points the values are linear. Fluent
profile files (`.prof`) with one profile work too. `cases/expansion` is an example.

### Thin walls and fans

In a 3D box, drawings can stand as surfaces without thickness: walls such as a wing or a sail, or
fans. Up to six, `sheet.1` to `sheet.6`. They may cross each other and touch the sides of the box. This
needs Gmsh.

A solid (`shape.type = stl`) can stand in the same box, as long as no sheet touches it. With `mesh.wall_cell`
both sides of the walls get thin cells, which also go around their free edges. So do the solid and the sides of the
box that are walls. Keep the cells on a wall less than about 50 000 times as long as the first one is thick; beyond
that, runs can diverge.

| Key | Default | Description |
|---|---|---|
| `sheet.K.file` | none | A drawing (`.draw`) or a sketch (`.sketch`), beside the case |
| `sheet.K.name` | `sheetK` | Name of its side, for `bc.NAME.*` |
| `sheet.K.plane` | `xy` | `xy`, `xz` or `yz`: the directions of the two axes of the drawing before it is turned |
| `sheet.K.x`, `.y`, `.z` | `0` | Where the origin of the drawing goes [m] |
| `sheet.K.angle_x`, `.angle_y`, `.angle` | `0` | Turns it about x, then y, then z, around its origin [°] |
| `sheet.K.cell` | a 20th of its length | Size of the cells on it [m], if smaller than those of the box |
| `bc.NAME.type` | `WALL` | `WALL` or `FAN` |
| `bc.NAME.pressure_jump` | `0` | By how much the pressure behind the fan is above that in front of it [Pa]. Before it is turned, the fan blows towards the positive axis across it |
| `bc.NAME.curve` | none | A file with the pressure rise at each flow, in place of `pressure_jump` |

A fan curve is a table such as `cases/delta_wing/fan_curve.csv`. Its first line names the columns, `flow`
[m³/s] and `pressure` [Pa]. Between the points it is linear, and past them constant. It counts for the part
of the fan in the box: for half a fan at a `SYMMETRY` side, halve the flows. The run is over when the
pressure rise fits the flow.

`lgflow` reports the flow through each fan, its pressure rise, its thrust and its power. `cases/delta_wing` has a wing and
a fan, with a [tutorial](docs/tutorials/delta_wing.md).

### Drawings

`mesh.file` also takes a drawing, a text file that ends in `.draw`, and meshes it with triangles
(this needs Gmsh). It has an outline and any number of holes, one statement per line:

```
unit 0.01                    # lengths in this file times 0.01 are metres
outline
from 0 0
line 40 0 floor              # to the point (40, 0); this side is called floor
arc 40 10 180 end            # around (40, 10), 180 degrees counter-clockwise
line 0 20 lid
line 0 0 inlet               # the last one ends at the first point
circle 10 10 2 pipe          # a round hole: centre, radius, name
repeat 3 20 10               # that hole 3 times in all, evenly around (20, 10)
```

`hole` starts a hole with an outline of its own, written like `outline`.

`thin` starts a line in the fluid without thickness, such as a plate or a blade. It has a `from` and any
number of lines and arcs, and does not close:

```
thin
from 25 0
line 25 12 plate             # a plate that stands on the floor
```

- The flow passes it on both sides. Its force is that on both together.
- Its ends may touch the outline, a hole or another thin line. Apart from that it crosses nothing.
- `repeat` after it repeats the line.
- With `mesh.wall_cell` it gets thin cells on both sides and around its free ends, where the cells along
  it get shorter too. If such a run diverges, try smaller relaxation factors (`solver.alpha_u = 0.4`).
- With `bc.NAME.type = FAN` a straight one is a fan, which blows to the right, or up if it lies flat. It
  takes `bc.NAME.pressure_jump` or `bc.NAME.curve` as [in 3D](#thin-walls-and-fans); flows are in m²/s,
  per metre of depth, or in m³/s around an axis. Compressible flow has no fans.

`cases/ventilated_box` has two plates and a fan.

A sketch, a file that ends in `.sketch`, is a drawing whose points are held in place by constraints
and dimensions. Sizes have names and can be formulas, so changing one moves everything that depends
on it:

```
sketch 1
point p1 0.4 0               # in metres; p0 is the origin
point p2 0.4 0.2
point p3 0 0.2
line c1 p0 p1 floor          # from p0 to p1; this side is called floor
line c2 p1 p2 outlet
line c3 p2 p3 lid
line c4 p3 p0 inlet          # with "thin" after the name it would be a thin wall
rule horizontal c1
rule horizontal c3
rule vertical c2
rule vertical c4
size width distance c1 = 0.4
size height distance c2 = width / 2
```

An outline of many points, such as an airfoil, is one `shape`. Its two points carry it, so that it
moves, turns and scales with them. The corners follow, with (0, 0) at the first point and (1, 0) at the
second:

```
shape c5 p4 p5 wing
  corner 1 0
  corner 0.95 0.012          # and so on, all the way round
size chord distance c5 = 0.3
size angle angle c5 c1 = 4   # with the floor, nose up
```

The largest closed outline is the outside of the domain and the others are holes in it.
`cases/fan` is an example. A size can
end in ` @ x y`, the place of its text in the drawing, and an angle can have the word `turned` before
its `=`, which measures it from the other end of one line. The app writes both; by hand they can be
left out.

The app draws these files: **Draw** or **Edit sketch** in the Geometry stage of a 2D case.

- Lines, arcs, circles and rectangles snap to points, middles, other curves, horizontal and vertical.
  What they snap to becomes a constraint. Ctrl switches snapping off. Typing a number while drawing
  gives the size.
- An outline of many points comes in from a file with one `x y` per line, in metres. Drag its edge to
  move it and its ends to turn and scale it. The size tool gives it a length, or an angle with a line.
- Select things to give them a constraint, a side, a mirror image or copies around a point. Drag
  them to see what can still move: that is drawn in another colour than what is fixed.
- The size tool measures a line, a circle, or the distance or angle between two things. Double-click a size to change
  it; `width = 0.4` renames it at the same time.
- **Thin wall** makes selected lines and arcs walls without thickness, or fans.
- Fillet rounds a corner, and trim cuts away a piece up to where other curves cross it.
- Sides and sizes are listed on the left, where both can be renamed. What was set for a side stays
  with it. Circles mark the ends of an outline that is still open.

Under **Mesh** each side has a cell size of its own; a click on a side in the picture leads to it. The
picture shows a quick mesh while sizes are changed. **Make the mesh** makes the one a run would use,
with the thin cells at walls, and **Show > Worst cells** marks the ten cells with the sharpest corners.

A case without a drawing starts with its own rectangle and shape, with constraints and sizes. A block
that reaches a side is cut out of the outline. An airfoil or
another outline of more than 80 points is one piece with a chord and an angle. A `.draw` file opens as a sketch, and
is kept. Mesh files from Gmsh cannot be opened this way.

| Key | Default | Description |
|---|---|---|
| `mesh.cell` | a 40th of the drawing | Size of the cells [m] |
| `mesh.cell.NAME` | `mesh.cell` | Size of the cells along the side NAME [m], if smaller. They grow back to the normal size away from it |
| `mesh.region.K.shape` | `none` | `box`, or `circle` in 2D and `sphere` in 3D, for a region with finer cells. K goes from 1 to 4. In 3D only together with [thin walls and fans](#thin-walls-and-fans) |
| `mesh.region.K.x`, `.y`, `.z` | middle of the domain | Centre of the region [m]; `z` in 3D |
| `mesh.region.K.width`, `.height`, `.depth`, `.radius` | half the domain, a quarter of its smallest size | Size of a box, circle or sphere [m]. It may reach out of the domain |
| `mesh.region.K.cell` | half of `mesh.cell` | Size of the cells in it [m] |
| `rotor.cell` | `mesh.cell` | Size of the cells in the rotor zone, whose circles the mesh follows [m] |
| `mesh.wall_cell` | `0` | Thickness of the first cell at walls [m]; 0 for no thin cells |

In 3D the shape comes from an STL file, text or binary, and tetrahedra fill the box around it:

| Key | Default | Description |
|---|---|---|
| `shape.type` | `none` | `none` or `stl` |
| `shape.file`, `shape.scale` | none, `1` | STL file, here or beside the case file, and a factor; files in millimetres need `0.001` |
| `shape.x`, `shape.y`, `shape.z` | middle of the domain | Where the middle of the solid goes [m] |
| `shape.angle_x`, `shape.angle_y`, `shape.angle` | `0` | Rotation about x, then y, then z [degrees] |
| `shape.refinement` | `4` | How many times smaller the cells at the solid are than those of the grid `mesh.Nx`, `mesh.Ny`, `mesh.Nz` |

The surface has to be closed, and the solid must not touch the sides of the domain.
`mesh.wall_cell` puts thin cells on it, which turbulent flow needs; the sides of the domain get none
then, unless there are [thin walls](#thin-walls-and-fans) too. The same case gives a slightly different mesh every time, by less than 1 % of the cells.
`cases/doughnut` is an example. The desktop app runs these cases too; it draws the result on a
uniform grid, and Export results writes that grid.

A steady run can use the Spalart-Allmaras model (`solver.turbulence = SA`), Menter's k-omega
SST model of 2003 (`SST`) or the standard k-epsilon model (`KE`). For the first two, the first cells
at the walls have to be thin, with y+ of about 1 or less; `lgflow` logs the largest y+, and the app
shows it in the status bar. Turbulence does not work together with heat yet.

With k-epsilon there is a choice of what happens at walls:

- `wall_functions`: the law of the wall bridges the first cell, whose y+ should lie between 30 and
  300 (Launder and Spalding, 1974). No thin cells are needed.
- `two_layer`: near walls epsilon and the eddy viscosity follow from k and the distance to the wall
  (Wolfshtein, 1969). This needs thin cells, with y+ of about 1.

k, epsilon and omega are carried along with upwind differences for every `solver.convection_scheme`.

| Key | Default | Description |
|---|---|---|
| `solver.turbulence` | `laminar` | `laminar`, `SA`, `SST` or `KE` |
| `turbulence.inlet_ratio` | `3` | At inlets, relative to `solver.nu`: the Spalart-Allmaras variable, or with the other models the eddy viscosity |
| `turbulence.intensity` | `0.01` | Turbulence intensity at inlets, for SST and k-epsilon |
| `turbulence.hydraulic_diameter` | `0` | Of the inlet [m], for k-epsilon. The eddies there are 7 % of it in size; 0 takes `turbulence.inlet_ratio` instead |
| `turbulence.wall_treatment` | `wall_functions` | For k-epsilon: `wall_functions` or `two_layer` |
| `turbulence.alpha` | `0.7` | Under-relaxation of the model, in (0, 1] |
| `mesh.wall_cell` | `0` | Thickness of the first cell at walls [m]. The cells grow by 20 % each until they have the normal size; 0 leaves the mesh uniform. For rectangles and boxes, without a mesh file; with a shape in 2D, not at walls on the left or right; with a solid in 3D, only on the solid; with thin walls in 3D, on all walls |

With `heat.enabled = true` the solver also computes the temperature, and warm fluid rises
(Boussinesq approximation). Without a mesh file or a shape it uses the rectangle of
`mesh.Nx` x `mesh.Ny` cells.

| Key | Default | Description |
|---|---|---|
| `heat.enabled` | `false` | `true` or `false` |
| `heat.conductivity` | `0.01` | Thermal conductivity [W/(m K)] |
| `heat.specific_heat` | `1` | Specific heat at constant pressure [J/(kg K)] |
| `heat.expansion` | `0.0034` | Thermal expansion coefficient [1/K] |
| `heat.reference_temperature` | `293.15` | Temperature at the start, at which there is no buoyancy [K] |
| `heat.gravity_x`, `heat.gravity_y`, `heat.gravity_z` | `0`, `-9.81`, `0` | Gravity [m/s²]; z in 3D only |
| `solver.alpha_t` | `1` | Temperature under-relaxation, in (0, 1] |
| `bc.<patch>.temperature` | none | Temperature of a wall or of the fluid at an inlet [K] |
| `bc.<patch>.heat_flux` | none | Heat through a wall into the fluid [W/m²] |
| `bc.<patch>.thermal` | from the keys above | `insulated`, `temperature` or `heat_flux`; for the shape also `solid` |
| `solid.conductivity` | `1` | Thermal conductivity of the solid [W/(m K)] |
| `solid.density` | `1` | Density of the solid [kg/m³], for time-accurate runs |
| `solid.specific_heat` | `1` | Specific heat of the solid [J/(kg K)], for time-accurate runs |
| `solid.heat_source` | `0` | Heat made inside the solid [W/m³] |

A wall with no thermal key is insulated, and an inlet brings fluid at the reference
temperature. `lgflow` writes the heat through every wall to `heat.csv` [W per metre of depth, in 3D W].
The pressure is then relative to the hydrostatic pressure at the reference temperature.
Viscous heating is neglected.

With `bc.shape.thermal = solid` heat is conducted through the shape. Its inside is meshed as
well, with the same edges along the wall, and its temperature is solved in one matrix with
that of the fluid. `lgflow` writes it to `result_solid.vtk`.

Diffusion is corrected for non-orthogonal faces and interpolation for skewed ones; the
gradients are weighted least squares. The keys of the structured solver that are not listed
here, such as `solver.cfl_max`, are not read.

## Validation: lid-driven cavity at Re = 100 and Re = 1000

The validation benchmark is the lid-driven cavity at Re = 100 (`nu = 0.01`,
lid speed 1, unit square), compared with the centreline data in
`cases/lid_driven_cavity/ghia1982_re100.csv`:

> Ghia, U., Ghia, K.N., Shin, C.T. (1982). *High-Re solutions for
> incompressible flow using the Navier-Stokes equations and a multigrid
> method.* Journal of Computational Physics, 48(3), 387-411.

The Re = 1000 case (`case_validate_re1000.cfg`, `nu = 0.001`) uses
`cases/lid_driven_cavity/ghia1982_re1000.csv` from the same paper (Tables I and
II). The config key `validation.reference` selects the reference file. The
default is the Re = 100 file.

### Running the validation executable

Run from the repository root so the relative paths to `cases/` resolve:

```powershell
# Default: cases/lid_driven_cavity/case_validate.cfg, at most 500 iterations
.\build\Debug\lgflow_validate_lid.exe

# Custom config and/or iteration count
.\build\Debug\lgflow_validate_lid.exe cases\lid_driven_cavity\case_validate.cfg 2000
```

The default iteration cap is `min(solver.max_iter, 500)`. `case_validate.cfg`
sets `solver.max_iter = 2000`, which is also the count the `GhiaRe100` CTest
uses, so pass `2000` explicitly to match it.

`case_validate.cfg` uses a 32 x 32 mesh, upwind convection, `dt = 0.01`,
`alpha_u = 0.7` and `alpha_p = 0.3`.

Files written to `output/lid_driven_cavity/`:

| File | Description |
|---|---|
| `history.csv` | Per-iteration residuals (`iter,vel_residual,cont_residual,pressure_residual`) |
| `centerline.csv` | Sampled u along the vertical centreline and v along the horizontal centreline, columns `axis,coord,value` |
| `validation_metrics.csv` | `metric,value` rows: `ref_available`, `final_vel_residual`, `final_cont_residual`, `u_l2`, `u_linf`, `v_l2`, `v_linf`, `iterations` |
| `iter_*.vtu` | VTK snapshots every `output.vtk_interval` iterations |

The profiles are interpolated linearly to each reference point, with the wall
velocities as end points. The executable computes both the L2 error (root mean square) and the L-infinity
error (maximum absolute) for u and v, prints them, and writes them to
`validation_metrics.csv`. Only the L2 errors and the continuity residual can be
checked against thresholds. L-infinity is reported and never compared with a
limit. If the reference CSV is missing, the four error rows are written as
`nan`.

### Pass/fail thresholds

| Key | Description |
|---|---|
| `validation.reference` | Reference CSV to compare with (default `cases/lid_driven_cavity/ghia1982_re100.csv`). |
| `validation.max_u_l2` | Fails if the u-centreline L2 error is larger. Ignored when the reference CSV is missing. |
| `validation.max_v_l2` | Fails if the v-centreline L2 error is larger. Ignored when the reference CSV is missing. |
| `validation.max_cont_residual` | Fails if the final relative continuity residual is larger. |

The limits in the case files are about 45 % above the measured errors. They
detect a solver that has become worse and are not taken from Ghia et al.
`case_validate.cfg` sets `validation.max_u_l2 = 0.019` and
`validation.max_v_l2 = 0.0125`.

Measured on 2026-12-24 (Release, MSVC) with
`lgflow_validate_lid cases/lid_driven_cavity/case_validate.cfg 2000`:

| Metric | Value |
|---|---|
| Iterations to convergence | 1429 |
| Final velocity residual | 9.99e-6 |
| Final relative continuity residual | 7.29e-6 |
| u centreline L2 / Linf | 0.0134 / 0.0235 |
| v centreline L2 / Linf | 0.0085 / 0.0230 |

Exit codes of `lgflow_validate_lid`:

| Code | Meaning |
|---|---|
| `0` | Run completed, and no threshold was set or none was exceeded |
| `1` | Fatal error (config missing, solver exception, file write failure) |
| `2` | At least one threshold was exceeded (`FAIL` is printed with the values) |

When thresholds are present and all pass, the executable still prints a line
saying the metrics are informational. The exit code is what indicates the
result. The other executables (`lgflow`, `lgflow_flat_plate`)
only return 0 or 1 and never fail on accuracy.

`lgflow_validation_tests` (CTest name `GhiaRe100`) runs the same case and has
three tests: the velocity residual must fall below `1e-4`, and the u and v
centreline L2 errors must be below 0.019 and 0.0125. It is skipped if the case
files are not found.

### Re = 1000

CTest `GhiaRe1000` (labels `slow` and `validation`, about 35 s) runs
`lgflow_validate_lid cases/lid_driven_cavity/case_validate_re1000.cfg 20000`
and fails on a non-zero exit code. The config uses a 64 x 64 mesh with upwind
convection and sets `validation.max_u_l2 = 0.092`, `validation.max_v_l2 = 0.113`
and `validation.max_cont_residual = 1e-4`.

Measured on 2026-12-24 (Release, MSVC), upwind convection:

| Mesh | u L2 / Linf | v L2 / Linf | Iterations |
|---|---|---|---|
| 32 x 32 | 0.098 / 0.197 | 0.125 / 0.200 | 3992 |
| 64 x 64 | 0.064 / 0.128 | 0.078 / 0.127 | 4551 |
| 128 x 128 | 0.039 / 0.080 | 0.048 / 0.082 | 8976 |

The errors are about ten times larger than at Re = 100 on the same mesh and fall by
only about 1.6 per mesh doubling. The numerical diffusion of first-order upwind
convection is large compared with the physical viscosity at Re = 1000. Central
differencing converges on the 64 x 64 mesh, with L2 errors of 0.0143 (u) and 0.0150 (v),
but the cell Péclet number U·dx/ν = 16 is above the limit of 2 for a bounded scheme, so
over- and undershoots are possible.

With `solver.convection_scheme = van_leer` the errors are much smaller:

| Mesh | Velocity tolerance | u L2 / Linf | v L2 / Linf | Iterations |
|---|---|---|---|---|
| 32 x 32 | 1e-5 | 0.0402 / 0.0812 | 0.0455 / 0.0870 | 5288 |
| 64 x 64 | 1e-5 | 0.0127 / 0.0238 | 0.0109 / 0.0198 | 5363 |
| 128 x 128 | 1e-5 | 0.0073 / 0.0149 | 0.0057 / 0.0098 | 10094 |
| 64 x 64 | 1e-6 | 0.0102 / 0.0188 | 0.0080 / 0.0173 | 7759 |
| 128 x 128 | 1e-6 | 0.0028 / 0.0052 | 0.0043 / 0.0090 | 14754 |

With the tolerance at 1e-6 (continuity 1e-5), the 128 x 128 centrelines agree
with Ghia et al. to within 0.5 % of the lid speed (L2). CTest `GhiaRe1000VanLeer`
checks the 64 x 64 case at 1e-5. Upwind remains the default.

## Validation: Poiseuille channel flow (grid refinement)

`lgflow_poiseuille_validation` (CTest name `PoiseuilleChannel`, labels `slow`
and `validation`) solves `cases/channel_flow/case_validate.cfg`: a uniform
inflow U = 1 m/s between two no-slip walls at Re_H = U·H/ν = 100. It checks that
the flow develops into the analytical plane Poiseuille profile
u(y) = 6·U·(y/H)·(1 − y/H) (White 2006, §6-2).

The domain length is 4.5 times the parallel-plate entrance length of Chen (1973),
rounded up to whole coarse cells (Lx = 20.5 H). The test runs the case on meshes
with Ny = 8, 16, 32, … cells across the channel and the same cell aspect ratio
dx/dy = 4 on every level. It checks the following on each level:

- the solver converges (velocity residual < 1e-10, relative continuity < 1e-6);
- the flow rate Q = Σ u·dy, summed from cell-centre velocities, equals U·H
  within `validation.max_q_error` at mid-channel, the profile station and the
  last cell column;
- the Q error at x = 1 H and the RMSE of u(y) against the analytical profile at
  x = 0.9 Lx (divided by u_max = 1.5 U) are both lower than on the previous
  level.

Cell-centre velocities match the conserved face fluxes only up to a term of
order dx²·∂²u/∂x². That term is large near the inlet, where the uniform inflow
meets the walls, so x = 1 H only has to converge under refinement. It has to
meet the tolerance on the finest level only.

After the last level, the observed order of accuracy of the two finest levels,
p = log2(E_coarse / E_fine), must lie between `validation.min_order` and
`validation.max_order`. The finest RMSE must be below `validation.max_rel_rmse`,
and the finest Q error at x = 1 H below `validation.max_q_error`. The first three levels always run and at most four
(`validation.max_levels`). The fourth runs only if its predicted time fits the
budget set by the environment variable `LGFLOW_VALIDATION_BUDGET_S` (default
1800 s). The CTest timeout is 2400 s, so a
larger budget also needs `ctest --timeout <s>`.

```bash
ctest --test-dir build -C Release -R PoiseuilleChannel --output-on-failure
```

Measured on 2026-12-24 (Release, MSVC, default budget). Q error columns are
|Q − U·H| / (U·H):

| Ny | Nx | Time [s] | Relative RMSE | Q error at 1 H | Q error, developed stations (max) |
|---|---|---|---|---|---|
| 8 | 41 | 0.2 | 1.01e-2 | 3.1e-3 | 3.8e-7 |
| 16 | 82 | 2.0 | 2.63e-3 | 3.2e-4 | 2.7e-8 |
| 32 | 164 | 16 | 6.65e-4 | 9.2e-6 | 2.7e-9 |
| 64 | 328 | 152 | 1.67e-4 | 1.0e-6 | 3.0e-10 |

The observed order of the finest pair is 1.995. It is second order, as expected
from the central-differenced diffusion term, which dominates in fully developed
flow, where convection vanishes. The four levels take about 3 minutes in total. A
fifth level (Ny = 128, about 30 minutes) gives a relative RMSE of 4.2e-5 and again
an order of 1.995.

This was checked at Re_H = 100 only. To skip the test in a quick run, use
`ctest -LE slow`.

## Test suite

`lgflow_tests` covers the mesh, field algebra, discretisation operators,
boundary conditions, config parsing, logger, momentum and pressure solvers,
solver parameter checks and run loop, convection schemes, VTK writer and the
unstructured solver with heat and turbulence. When Qt is found,
`lgflow_app_tests` covers the logic of the desktop app and `LgflowAppWindow` drives
its window with clicks and key presses, without needing a screen.

A Release `ctest` run on 2026-12-25 (Windows, MSVC, default options, with Qt)
passed all 384 tests, one of them skipped. `ctest -LE slow` skips the slow cases, and
`ctest -LE validation` skips every validation case, which is what the Debug CI jobs
do (in Debug, `GhiaRe100` exceeds its 120 s timeout).

The tests of the unstructured solver run on orthogonal quadrilaterals, distorted
quadrilaterals and triangles: Couette flow is exact, developed channel flow converges at
second order (`UnstructuredChannel`, measured 1.98, 2.01 and 1.96), forces on a closed cavity cancel, and a
Taylor-Green vortex shows second order in time.

### Cylinder in a channel

`CylinderRe20` is the first DFG cylinder benchmark (Schäfer and Turek 1996), a steady flow at
Re = 20:

| Cells | Drag coefficient | Lift coefficient | Pressure difference |
|---|---|---|---|
| 2 400 | 5.5835 | 0.00831 | 0.11768 |
| 9 600 | 5.5805 | 0.00992 | 0.11761 |
| Reference | 5.5795 | 0.01062 | 0.11752 |

`CylinderRe100` is the second one, vortex shedding at Re = 100, with `bdf2` and a time step
of 0.005 s:

| Cells | Largest drag | Lift, smallest to largest | Strouhal number |
|---|---|---|---|
| 2 400 | 3.160 | -0.833 to 0.780 | 0.272 |
| 5 400 | 3.214 | -0.993 to 0.949 | 0.289 |
| 9 600 | 3.225 | -1.018 to 0.977 | 0.294 |
| 21 600 (0.0025 s) | 3.229 | -1.026 to 0.988 | 0.299 |
| Reference | 3.220 | -1.021 to 0.986 | 0.302 |

With `bdf2`, a pressure relaxation (`solver.alpha_p`) of 0.6 diverged on the finer meshes;
0.3, the default, did not.

### Heated cavity

Air (Pr = 0.71) in a square box with a warm and a cold side wall, compared with the average
Nusselt numbers of de Vahl Davis (1983), Int. J. Numer. Methods Fluids 3(3), 249-264. CTest
`HeatedCavity`, slow. The last column extrapolates the two meshes for a second-order method.

| Ra | 40 x 40 | 80 x 80 | Extrapolated | Reference |
|---|---|---|---|---|
| 10³ | 1.119 | 1.118 | 1.118 | 1.118 |
| 10⁴ | 2.257 | 2.248 | 2.245 | 2.243 |
| 10⁵ | 4.611 | 4.544 | 4.522 | 4.519 |
| 10⁶ | 9.406 | 8.975 | 8.831 | 8.800 |

With a conducting square block of half the side in the middle, at Ra = 10⁵ (CTest
`HeatedCavityBlock`). The reference is Table 3 of House, Beckermann and Smith (1990),
Numer. Heat Transfer A 18, 213-225, as quoted in
[another project](https://github.com/tangency-labs/fieldcraft/pull/609); the paper itself was
not at hand.

| Block / fluid conductivity | 40 x 40 | 80 x 80 | Extrapolated | Reference |
|---|---|---|---|---|
| 0.2 | 4.721 | 4.647 | 4.623 | 4.626 |
| 1 | 4.597 | 4.527 | 4.503 | 4.506 |
| 5 | 4.408 | 4.341 | 4.319 | 4.322 |

### Step in a channel

Flow over a backward-facing step that blocks half of the channel, Re = 800 on the channel height,
compared with Gartling (1990), Int. J. Numer. Methods Fluids 11(7), 953-967. The table gives
distances behind the step in channel heights. CTest `Step`, slow.

| Cells across | Back on the floor | Leaves the ceiling | Back on the ceiling |
|---|---|---|---|
| 20 | 5.372 | 4.157 | 10.076 |
| 40 | 5.941 | 4.705 | 10.404 |
| Extrapolated | 6.130 | 4.888 | 10.514 |
| Reference | 6.10 | 4.85 | 10.48 |

### Pipe and sphere, around an axis

With `mesh.axis = x`. Laminar flow in a pipe has an analytical solution (Hagen-Poiseuille); the
velocity is second order in the cell size (unit test `Axisymmetric.Pipe_DevelopedFlow_IsSecondOrder`).
A sphere at Re = 100 is half a circle on the axis. CTest `AxisymmetricSphere`, slow.

| | 4 449 cells | Reference |
|---|---|---|
| Drag coefficient | 1.093 | 1.09, Clift, Grace and Weber (1978) |
| Length of the eddy behind it, in diameters | 0.865 | 0.87, Johnson and Patel (1999) |

### Pipe that widens suddenly, turbulent

Water in a pipe that widens from 0.0788 m to 0.1524 m, Re = 200 000 on the wide pipe, with the k-epsilon
model. The measurements come with an [exercise](https://ccfd.github.io/courses/momp_lab03.html) of a
university course. The eddy ends where the flow at r = 0.0727 m, 3.5 mm from the wall, turns forward, read
from the cells within 1 mm of that line.
The backflow is the largest speed towards the inlet there, over the speed on the axis before the step.
CTest `Expansion`, slow.

| | Cells | Largest y+ | Length of the eddy | Backflow |
|---|---|---|---|---|
| Wall functions, `case.cfg` | 17 122 | 243 | 0.344 m | 0.161 |
| Two layers, `case_walls.cfg` | about 23 000 | 5 | 0.342 m | 0.143 |
| Measured | | | 0.331 m | 0.131 |

Close to the edge the computed k is about half of the measured one. In a straight pipe at
Re = 100 000 the friction factor is within 5 % of Prandtl's 0.0180 with either wall treatment (unit tests
`KEpsilon.*`).

### Flat plate, turbulent

Boundary layer at 5 million per unit length, compared with
the skin friction coefficient at x = 0.97 of the
NASA Turbulence Modeling Resource ([SA](https://tmbwg.github.io/turbmodels/flatplate_sa.html),
[SST](https://tmbwg.github.io/turbmodels/flatplate_sst.html)). CTest `FlatPlate`, slow. NASA's codes ran at Mach 0.2; LG-Flow is incompressible.

| | Cells | y+ | SA | SST |
|---|---|---|---|---|
| LG-Flow | 2 688 | 0.37 | 0.002728 | 0.002615 |
| LG-Flow | 10 752 | 0.19 | 0.002728 | 0.002666 |
| CFL3D, finest grid | | | 0.002706 | 0.002691 |
| FUN3D, finest grid | | | 0.002705 | 0.002691 |

The compressible solver at Mach 0.2 gives 0.00259 and 0.00264 with SST on these two meshes (CTest
`CompressibleFlatPlate`, slow). With a plate 10 K warmer, the heat transfer is 6 % below Colburn's relation
St Pr^(2/3) = cf / 2.

### Shock in a nozzle

A slender 2D nozzle without friction, 200 x 12 cells, with the outlet pressure at which one-dimensional
theory (Anderson, *Modern Compressible Flow*) puts a shock where the nozzle is 1.25 times as high as its
throat. CTest `NozzleShock`, slow.

| | Place of the shock | Mach number before it | Mass flow |
|---|---|---|---|
| LG-Flow | 8.25 m | 1.591 | 233.27 kg/(s m) |
| Theory | 8.24 m | 1.600 | 233.34 kg/(s m) |

The Mach number is the mean over the height. A wedge of 10 degrees at Mach 2 gives a pressure ratio of
1.707, as in theory (unit test).

### NACA 0012, turbulent

Re = 6 million, 28 000 cells, compared with the codes of the NASA Turbulence Modeling Resource
([SA](https://tmbwg.github.io/turbmodels/naca0012_val_sa.html),
[SST](https://tmbwg.github.io/turbmodels/naca0012_val_sst.html)).
CTest `Naca0012`, slow. NASA's meshes reach about 500 chords away, this one 50.

| | Drag at 0° | Lift at 10° | Drag at 10° |
|---|---|---|---|
| LG-Flow, SA | 0.00839 | 1.076 | 0.01263 |
| Seven codes, SA | 0.00812 to 0.00830 | 1.089 to 1.100 | 0.01225 to 0.01245 |
| LG-Flow, SST | 0.00805 | 1.070 | 0.01220 |
| Three codes, SST | 0.00808 to 0.00809 | 1.077 to 1.084 | 0.01236 to 0.01253 |

### Bump on a channel floor, turbulent

Re = 3 million per unit length, compared with the finest grid of the
[NASA Turbulence Modeling Resource](https://tmbwg.github.io/turbmodels/bump.html). CTest `Bump`,
slow, runs the small mesh for 8 000 iterations; the values below are after 20 000, because the
lift settles slowly. Friction is the coefficient on top of the bump, x = 0.75.

| | Cells | Lift | Drag | Friction |
|---|---|---|---|---|
| LG-Flow, SA | 4 032 | 0.02488 | 0.003699 | 0.007146 |
| LG-Flow, SA | 16 128 | 0.02538 | 0.003601 | 0.006455 |
| NASA, SA | | 0.0249 | 0.003567 | 0.00615 |
| LG-Flow, SST | 16 128 | 0.02521 | 0.003544 | 0.006059 |
| NASA, SST | | 0.02506 | 0.003598 | 0.005851 |

### Cube with a moving lid, 3D

Smallest velocities on the centrelines of the middle plane, compared with Table 1 of Oueslati,
Ben Beya and Lili (2011), [C. R. Mecanique 339, 655-665](https://doi.org/10.1016/j.crme.2011.06.002).
CTest `CubeCavity`, slow. LG-Flow solves half the cube with symmetry in the middle.

| Re | Cells | Along the lid | Reference | Across the lid | Reference |
|---|---|---|---|---|---|
| 100 | 16 384 | -0.2156 | -0.2136 | -0.2525 | -0.2497 |
| 400 | 16 384 | -0.2302 | -0.2298 | -0.3855 | -0.3769 |
| 1000 | 55 296 | -0.2763 | -0.2745 | -0.4385 | -0.4295 |

### Heated cube, 3D

Air (Pr = 0.71) in a cube with a warm and a cold side wall and four insulated sides, compared
with the average Nusselt numbers of Tric, Labrosse and Betrouni (2000), Int. J. Heat Mass
Transfer 43, 4043-4056, as quoted by
[Wang, Sadat and Prax (2012)](https://arxiv.org/abs/1809.02502). CTest `HeatedCube`, slow. The
cells are thinner at the walls, and LG-Flow solves half the cube with symmetry in the middle.

| Ra | Cells per side | LG-Flow | Reference |
|---|---|---|---|
| 10³ | 20 | 1.0697 | 1.0700 |
| 10⁴ | 40 | 2.0526 | 2.0542 |
| 10⁵ | 40 | 4.3371 | 4.3371 |
| 10⁶ | 48 | 8.6682 | 8.6407 |

At Ra = 10⁶ the solution did not settle with 20 or 40 cells per side. With 56 it gives 8.6607.

### Bump whose place varies across the channel, turbulent, 3D

The same bump, shifted along the flow by up to 0.3 across the channel, compared with
[NASA's 3D case](https://tmbwg.github.io/turbmodels/bump3d_sa.html). CTest `Bump3D`, slow, runs the
small mesh. Both meshes ran for 3 000 iterations, after which the lift still falls slowly.

| | Cells | Lift | Drag | Of it friction |
|---|---|---|---|---|
| LG-Flow, SA | 32 256 | 0.02516 | 0.004055 | 0.003197 |
| LG-Flow, SA | 258 048 | 0.02567 | 0.003671 | 0.003213 |
| CFL3D, SA | 28 160 | 0.02347 | 0.005169 | 0.003188 |
| CFL3D, SA | 225 280 | 0.02461 | 0.003892 | 0.003196 |
| CFL3D, SA | 14 417 920 | 0.02501 | 0.003590 | 0.003206 |

### Square duct, turbulent, 3D

Friction factor far from the inlet of a square duct at Re = 40 000, compared with the correlation
of Jones (1976), J. Fluids Eng. 98, 173-181, around which measurements scatter by about 5 %. CTest
`SquareDuct`, slow. LG-Flow solves a quarter of the duct. The first cell is in duct widths.

| | First cell | Cells | y+ | Friction factor | Of the reference |
|---|---|---|---|---|---|
| SA | 5e-4 | 38 532 | 1.2 | 0.02097 | 98 % |
| SST | 5e-4 | 38 532 | 1.2 | 0.01968 | 92 % |
| SST | 2.5e-4 | 47 937 | 0.6 | 0.02014 | 94 % |
| SST | 1.25e-4 | 58 368 | 0.3 | 0.02048 | 96 % |
| Jones | | | | 0.02139 | |

SST needs thinner cells at the walls than SA for the same accuracy.

### Sphere, 3D mesh file

Drag coefficient of a sphere at Re = 100, compared with the fit of Schiller and Naumann (1933) to
measurements, C_D = 24/Re (1 + 0.15 Re^0.687). The meshes are tetrahedra from Gmsh around a quarter
of the sphere. CTest `Sphere`, slow, runs the coarse one, which is `cases/sphere/sphere.msh`.

| Cells | C_D | Above the reference |
|---|---|---|
| 6 442 | 1.161 | 6.3 % |
| 20 470 | 1.124 | 3.0 % |
| 65 494 | 1.109 | 1.6 % |
| Schiller and Naumann | 1.092 | |

### Thin plate, 2D

A plate of 1 m without thickness, along the flow at Re = 1000. The drag of both sides together, against
the boundary layer theory of Blasius with the correction for the trailing edge (Stewartson, Messiter),
which gives 0.0483 N/m:

| Cells along the plate | First cell | Drag [N/m] | Difference |
|---|---|---|---|
| 25 | 4 mm | 0.0496 | 2.6 % |
| 50 | 2 mm | 0.0492 | 1.9 % |
| 50 | 0.5 mm | 0.0490 | 1.4 % |

### Sphere at Mach 2, 3D

Air without friction on the front half of a sphere, a quarter of it, on hexahedra. CTest `BluntSphere`,
slow, runs the middle mesh. The pressure at the nose is over that of the free stream, and behind a normal shock it is
known exactly (Rayleigh's formula in Anderson, *Modern Compressible Flow*). The distance of the shock is from
[Billig's fit](https://doi.org/10.2514/3.28969) to measurements (1967).

| Cells | Pressure at the nose | Shock distance, radii |
|---|---|---|
| 24 x 10 x 10 | 5.40 | 0.349 |
| 48 x 20 x 20 | 5.57 | 0.349 |
| 72 x 30 x 30 | 5.60 | 0.349 |
| reference | 5.640 | 0.321 |

The shock stands 9 % further out than the fit on every mesh, and still 10 % with the outer boundary twice as far
away. The fit is low at this speed: [Prust and Bildsten](https://arxiv.org/abs/2310.20315) (2023) compute
0.354 radii without friction, and LG-Flow is within 1.5 % of that. The test uses their value.

### Thin walls and fans, 3D

A flat delta wing of aspect ratio 1 at 20 degrees, half of it in a box with slip walls, Re = 1e6 on
its length, Spalart-Allmaras. The lift comes to a large part from the vortices above its sharp front edges.
Measured by Tosti (1947) and read from fig. 12 of Polhamus, NASA TN D-3767 (1966). His formula is
eq. 15 there. CTest `DeltaWing`, slow, runs the coarse mesh.

| | Cells | Lift coefficient |
|---|---|---|
| Cells of 0.03 on the wing | 37 923 | 0.694 |
| Cells of 0.02 | 79 739 | 0.747 |
| Measured | | 0.71 |
| Formula of Polhamus | | 0.74 |

The two meshes are 8 % apart, so the lift still depends on the cells. At 15 degrees the finer one
gives 0.527, where 0.49 was measured.

A plate of 1 m along the flow and as wide as the box, Re = 1000, laminar. Theory is that of the
plate [in 2D](#thin-plate-2d), 0.0193 N for a width of 0.4 m.

| Cells on the plate | First cell | Drag [N] | Off by |
|---|---|---|---|
| 60 mm | no thin cells | 0.0240 | 24 % |
| 60 mm | 2 mm | 0.0201 | 3.7 % |
| 30 mm | 0.2 mm | 0.0200 | 3.2 % |
| 60 mm | 0.02 mm | 0.0200 | 3.6 % |

A fan alone in air at 10 m/s with a pressure rise of 200 Pa: the mean speed through it is 15.73 m/s, and
actuator disc theory gives 15.41 m/s. The same CTest runs it.

## Desktop app (`lgflow_app`)

`lgflow_app` is the Qt 6 app. It opens the cases under `cases/` or any other case file,
and runs the solver on a worker thread with a live flow view and
residual plot.

- **Four stages:** Geometry, Physics, Solve and Results in the title bar (Ctrl+1 to 4). Each has
  its own settings on the left and remembers what its picture shows. Under its name stands how it
  is doing: the number of cells, the Reynolds number, the step of a run, or what has to be fixed.
- **Settings:** one row for each thing, such as the fluid or a side, with a line on what it is set
  to. Click it for its fields. Invalid values are explained next to the field and have to be fixed
  before a run. Changes can be undone, and the case saved as a new file. New ones end in
  `.lgflow`, which the Windows installer links to the app, so a double-click opens them. `.cfg`
  files hold the same text.
- **Flow:** speed, u, v, pressure or vorticity from one menu, and streamlines, mesh, vectors and
  plots from another. The plots stand beside a square case and below a long one. In 2D the
  wheel zooms, dragging moves the view, and a double-click shows everything again (keys +, - and 0).
- **Meshes from Gmsh**, in 2D and 3D: choose the file under Mesh, and its sides appear under
  Physics. Lengths in the 2D view start at the lower left corner of the mesh.
- **3D:** boxes, solids from STL files and Gmsh mesh files, with a slice, streamlines and the pressure on bodies.
  Clicking a side in the view shows its settings; a second click takes the side behind it.
- **New case** (Ctrl+N): name, shape, fluid, and the app writes a case file in a folder of its own.
  Choose to draw the shape and the sketch editor opens. The app says which sides still need a
  condition, and does not run a case in which nothing moves the fluid. Fast air, for about 100 m/s and more, is a gas
  that can be squeezed; a rectangle or a box of it starts with an inlet and an outlet and runs at once.
- **Runs that do not settle:** a steady run that used up its steps says whether it still gets better, goes up and down
  or stands still, and what to try. With a gas it also says when more flows in than out.
- **Sketches:** the shape of a 2D case can be drawn with lines, arcs, constraints and sizes (see `mesh.file` above).
- **Section:** a line that can be dragged through the flow, with the profile along it.
  Where they apply, the Ghia et al. (1982) points or the plane Poiseuille profile are
  drawn over it with the RMS difference. Points from a text file can be compared the same way.
  The section can also plot the friction on the nearest wall, and names the places where it changes
  sign: there the flow leaves the wall or comes back to it.
- **Search** (Ctrl+K) for settings, cases and commands, and a **console** that takes
  the same `key = value` lines as the case file.
- **Forces** on every wall, split into friction and pressure.
- **Runs** of the session, which can be shown again and compared on the section plot.
- **Runs in time** can be played again under the picture, or moved through with a slider; the forces and the section
  plot follow. The colours keep one range for the whole run. A run keeps 512 MB of frames at most: when they no longer
  fit, every second one goes. Export frames writes them as numbered files with a `frames.vtu.series` (`frames.vtk.series`
  in 3D), which ParaView opens as one animation.
- **Export results** writes `result.vtu`, `history.csv` and `forces.csv` of the time shown to a chosen folder. Nothing
  is written during a run, so use `lgflow` for snapshots of a steady one.
- **Write a report** saves one HTML page with the pictures, residuals, forces and the case file.
  A browser can print it to PDF.

F5 starts a run, Shift+F5 stops it, and F6 or Continue goes on with the last one, also with other settings on the same
mesh. The app keeps that state until it closes. Ctrl+S saves the case, and Ctrl+Shift+S saves it as another
one; the cases that come with the program are never written over. Ctrl+B hides the settings, Ctrl+J the residual, forces and
runs, and F11 all but the picture. A case file can be dropped on the window. On Windows the
toolbar doubles as the title bar; elsewhere the window manager draws its own. Preferences has a light and a dark appearance and
two colour sets, Cool and Warm. The fonts are Atkinson Hyperlegible Next and Mono, under
the SIL Open Font License (`src/app/fonts/`).

### Installing on Windows

`LG-Flow-<version>-setup.exe` installs the app, the command-line programs and the example
cases, with a Start menu entry and an uninstaller. It needs no administrator rights unless
it is installed for all users. Cases saved from the installed app go to `Documents\LG-Flow`
by default, since an update replaces the example cases. The installer is not signed, so
Windows may show a SmartScreen warning.

To build it from a Release build with Qt, with [Inno Setup 6](https://jrsoftware.org/isinfo.php):

```powershell
powershell -ExecutionPolicy Bypass -File packaging\windows\package.ps1
```

The installer and a zip are written to `build\package`.

### Installing on Linux

`lgflow-<version>-linux-x64.tar.gz` needs no installation: unpack it and start `lgflow_app` in its
folder. It is built on Ubuntu 24.04 and should run on systems that are not older (glibc 2.39). Most
desktops have everything it needs. If the app does not start on Ubuntu or Debian, these may be
missing:

```bash
sudo apt install libopengl0 libgl1 libegl1 libgssapi-krb5-2
```

To build it, configure a Release build with `-DLGFLOW_NATIVE=OFF` and run
`packaging/linux/package.sh`. `.github/actions/linux-package` has all the steps.

### Installing on a Mac

`lgflow-<version>-mac-arm64.zip` is for Macs with an Apple processor and macOS 13.3 or later. Unpack
it and move `LG-Flow.app` to Applications. The app is not signed with an Apple certificate, so macOS
blocks the first start. Allow it under System Settings, Privacy & Security, with "Open Anyway". The
command-line programs are in `LG-Flow.app/Contents/MacOS`.

To build it, configure a Release build with `-DLGFLOW_NATIVE=OFF` and run
`packaging/mac/package.sh`. `.github/actions/mac-package` has all the steps.

### Updates

Once a day an installed copy asks GitHub for the newest release, and offers to install it now, when
the app closes, or not at all. The download is checked against the checksum GitHub lists before it
runs. GitHub sees the version of LG-Flow and nothing else about the app. The daily check can be
turned off in Preferences, which also has "Look now". The zip and the packages for Linux and the
Mac cannot update themselves and open the download page instead. Versions up to 0.6.0 have to be updated by hand once.

## Older GUI (`lgflow_ui`)

`lgflow_ui` is an SFML 3 front end for the structured solver. It is built only if
`find_package(SFML 3 ...)` succeeds. The solver runs on a worker thread and the
window shows a live convergence plot (velocity and continuity residuals) and the
field, refreshed every 25 iterations, with a pressure or velocity colormap and a
streamline display mode. The side panel lists every structured case config
under `cases/` (those with `mesh.Nx` and `mesh.Ny` and no `mesh.file`), titled by
the optional `case.title` key and scrollable with the mouse wheel, and lets you
override `Nx`, `Ny`, Re and the iteration limit. It looks for `cases/` in the working directory and then
in the source directory compiled into the binary. It does not run the
unstructured solver or the turbulence cases.

## Example cases

| Case | Solver | Description |
|---|---|---|
| `cases/lid_driven_cavity/case.cfg` | structured | 64 x 64 cavity, Re = 100, `max_iter = 5000`, `tolerance = 1e-6` |
| `cases/lid_driven_cavity/case_validate.cfg` | structured | 32 x 32 cavity with validation thresholds |
| `cases/channel_flow/case.cfg` | structured | 64 x 16 plane channel, Re = 100 (based on mean velocity and height), `PARABOLIC_INLET` on the left, `OUTLET` on the right |
| `cases/flat_plate/case.cfg` | unstructured | Turbulent boundary layer, 5 million per metre |
| `cases/cube_cavity/case.cfg` | unstructured, 3D | Cube with a moving lid, Re = 100, 24 cells per side |
| `cases/heated_cube/case_ra1e5.cfg` | unstructured, 3D | Air in a cube with a warm and a cold side wall, Ra = 10⁵, 32 cells per side |
| `cases/square_duct/case_sa.cfg` | unstructured, 3D | Turbulent air into a square duct, Re = 40 000, a quarter of it |
| `cases/sphere/case_re100.cfg` | unstructured, 3D | Flow past a sphere, Re = 100, on the Gmsh mesh `cases/sphere/sphere.msh` |
| `cases/sphere/case_mach2.cfg` | compressible, 3D | The same mesh in air at Mach 2, without friction |
| `cases/doughnut/case.cfg` | unstructured, 3D, needs Gmsh | Flow through and around a ring from the STL file `cases/doughnut/doughnut.stl`, Re = 136 |
| `cases/airfoil/case.cfg` | unstructured | Turbulent flow around a NACA 0012 at Re = 1 million |
| `cases/cylinder/case_re20.cfg` | unstructured, needs Gmsh | Steady flow around a cylinder in a channel, DFG benchmark 2D-1. Drag 0.01114 N/m on 8 332 triangles, reference 0.01116 |
| `cases/cylinder/case_re100.cfg` | unstructured, needs Gmsh | Vortex shedding, DFG benchmark 2D-2 |
| `cases/step/case.cfg` | unstructured | Water over a step of 1 cm in a channel, Re = 230 on the step height. [Tutorial](docs/tutorials/step.md) |
| `cases/expansion/case.cfg`, `case_walls.cfg` | unstructured, needs Gmsh | Turbulent water flow through a pipe that widens suddenly, with wall functions or resolved walls. [Tutorial](docs/tutorials/expansion.md) |
| `cases/nozzle/case.cfg` | compressible, needs Gmsh | Turbulent air through a round nozzle, at up to Mach 1.1, or with a shock. [Tutorial](docs/tutorials/nozzle.md) |
| `cases/fan/case.cfg` | unstructured, needs Gmsh | A radial fan with 11 blades at 300 rad/s, 12.0 to 12.5 m²/s per metre of depth. [Tutorial](docs/tutorials/fan.md) |
| `cases/ventilated_box/case.cfg` | unstructured, needs Gmsh | Air drawn through a box by a fan with a curve, around two thin plates |
| `cases/delta_wing/case.cfg` | unstructured, 3D, needs Gmsh | Half a delta wing at 30 degrees in a wind tunnel, with a fan. [Tutorial](docs/tutorials/delta_wing.md) |
| `cases/heated_cavity/case_ra1e5.cfg` | unstructured | Air in a box with a warm and a cold side wall, Ra = 1e5. 1.179 W/m on 60 x 60 cells, reference 1.169 W/m |
| `cases/heated_block/case.cfg` | unstructured | Air cooling an aluminium block that makes 5 W per metre of depth, Re = 100 |
| `cases/channel_unstruct/case.cfg` | unstructured | Channel on the Gmsh mesh `cases/channel_unstruct/channel.msh`, patches `inlet`, `outlet`, `wall_bottom`, `wall_top` |

`case.cfg` starts from the analytical Poiseuille profile at the inlet. The
automated comparison uses `case_validate.cfg` instead, which has a uniform inlet
(see "Validation: Poiseuille channel flow").

## Project structure

Regenerated from `git ls-files` (the repository is `LG-FLOW`):

```
LG-FLOW/
├── CMakeLists.txt
├── HISTORY.md                 # engineering log (last entry covers Phase 9)
├── README.md
├── cases/
│   ├── channel_flow/          # case.cfg, case_validate.cfg
│   ├── channel_unstruct/      # case.cfg, channel.msh
│   ├── flat_plate/            # case.cfg
│   └── lid_driven_cavity/     # case.cfg, case_validate.cfg, ghia1982_re100.csv
├── src/
│   ├── main.cpp               # lgflow
│   ├── core/                  # Mesh, Field, BoundaryCondition (structured)
│   ├── mesh/                  # UnstructuredMesh, UnstructuredField, UnstructuredBoundaryCondition
│   ├── solver/                # NavierStokesSolver, MomentumSolver, PressureSolver, Discretization,
│   │                          #   UnstructuredNavierStokesSolver, UnstructuredDiscretization,
│   │                          #   EddyViscosity, KOmegaSst
│   ├── io/                    # GmshReader, VTKWriter
│   ├── utils/                 # Logger, Config
│   ├── validate/              # SelfCheck (lgflow --check) and the validation executables
│   ├── app/                   # Qt 6 desktop app: core/ (logic), ui/ (widgets), fonts/
│   └── ui/                    # SFML 3 GUI (main_ui.cpp and header-only widgets)
└── tests/
    ├── CMakeLists.txt
    ├── test_*.cpp             # GoogleTest unit tests (lgflow_tests)
    └── validation/            # test_ghia_re100.cpp (lgflow_validation_tests)
```

## Project status

| Area | Status |
|---|---|
| Structured mesh, fields, discretisation operators, BCs | Implemented and unit tested |
| SIMPLE loop with implicit viscous term, Rhie-Chow, CFL clamp, upwind, central and van Leer convection | Implemented and unit tested. Order of accuracy checked with a manufactured solution (`ManufacturedSolution`) |
| Lid-driven cavity vs Ghia et al. (1982), Re = 100 and Re = 1000 | Compared. Re = 1000 agrees to within 0.5 % of the lid speed (L2) with van Leer on 128 x 128; default upwind is off by 4 to 5 % on that mesh. Regression limits enforced by `GhiaRe100`, `GhiaRe1000` and `GhiaRe1000VanLeer` |
| INLET, OUTLET, PARABOLIC_INLET with pressure reference cells; `channel_flow` case | Implemented. Developed profile vs analytical Poiseuille, second-order grid convergence enforced by `PoiseuilleChannel` |
| Desktop app (`lgflow_app`) | Runs all the solvers below, in 2D and 3D, with window tests (`LgflowAppWindow`) |
| Older GUI (`lgflow_ui`) | Implemented for the structured cases under `cases/` |
| Unstructured-mesh solver and Gmsh reader | Implemented for laminar flow, steady or time-accurate, in `lgflow`; the desktop app runs it for cases with a shape. Drag at Re = 20 within 0.02 % of the DFG reference (`CylinderRe20`), vortex shedding at Re = 100 compared in `CylinderRe100` |
| Heat: temperature, buoyancy, conduction in a solid shape | Implemented in the unstructured solver and the desktop app. Buoyancy compared with de Vahl Davis (1983) in `HeatedCavity`, with a conducting block with House et al. (1990) in `HeatedCavityBlock` |
| Spalart-Allmaras and k-omega SST in the unstructured solver | Implemented for steady flow without heat, in `lgflow` and the desktop app. Skin friction of a flat plate within 1 % of the NASA reference (`FlatPlate`), lift and drag of a NACA 0012 within 2 % of the range of NASA's codes (`Naca0012`), lift and drag over a bump within 2 % (`Bump`) |
| Compressible flow | 2D, axisymmetric and 3D flow of an ideal gas, steady or in time, with k-omega SST. In steady 2D flow also a mesh that refines itself. A shock tube in time matches the exact solution within 1 % (unit test). Shock in a nozzle within 1 % of theory (`NozzleShock`), skin friction of a flat plate within 2 % of the NASA reference (`CompressibleFlatPlate`) |
| Three dimensions | Laminar flow, heat and turbulence on tetrahedra, pyramids, prisms and hexahedra. Boxes and mesh files, in `lgflow` and the desktop app. Drag of a sphere within 1.6 % (`Sphere` runs a coarser mesh). Cube with a moving lid within 2.5 % of published values (`CubeCavity`), heated cube within 0.4 % (`HeatedCube`), friction in a turbulent square duct within 2 % with SA and 4 % with SST (`SquareDuct`), lift and drag of NASA's 3D bump within 3 % (`Bump3D` runs a coarser mesh) |
| SYMMETRY boundary | Zero-gradient only (see the boundary table) |

`HISTORY.md` is the engineering log, with one entry per change. Open work and
decisions are in [ROADMAP.md](ROADMAP.md); released versions are listed in
[CHANGELOG.md](CHANGELOG.md).

## License

Copyright © 2026 Leon Górecki

LG-Flow is free software under the GNU General Public License, version 3 or
later (GPL-3.0-or-later). See [LICENSE](LICENSE), and
[THIRD-PARTY.md](THIRD-PARTY.md) for the software it uses. You may use, study, share and
change it, but if you distribute a modified or derived version it must stay
open under the same licence, with its source code.
