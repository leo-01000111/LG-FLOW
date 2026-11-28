# Changelog

All notable changes to LG-Flow are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/). The version has a
single source: `project(... VERSION ...)` in `CMakeLists.txt`, currently 0.1.0.

## [0.1.0] - unreleased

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
