# Changelog

All notable changes to LG-Flow are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/). The version has a
single source: `project(... VERSION ...)` in `CMakeLists.txt`, currently 0.1.0.

## [Unreleased]

### Added

- GUI case browser: `lgflow_ui` lists every structured `*.cfg` under `cases/`
  (unstructured `mesh.file` configs and ones without `mesh.Nx`/`mesh.Ny` are
  skipped), titled by the new optional `case.title` key, in a scrollable list.
- Release workflow: each `v*` tag gets a GitHub release with a Windows x64 zip
  of the executables, their DLLs and `cases/`.

### Fixed

- `Config::get<std::string>` returned only the first word of a value with
  spaces; it now returns the whole value.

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
