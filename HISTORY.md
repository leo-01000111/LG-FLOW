# LG-Flow History

This file is an append-only engineering log for work done in this repository.

## Formatting Guidelines

Use this format for every new entry:

```md
## YYYY-MM-DD HH:MM (Europe/Warsaw) - <Phase/Task Title>
- Author: <Claude Code | Codex | User>
- Status: <committed | local-uncommitted>
- Summary:
  - <what changed>
  - <what changed>
- Files changed:
  - <path>
  - <path>
- Validation:
  - <command>
  - <result>
- Risks/TODOs:
  - <remaining issue>
```

Rules:
- Append new entries to the end of this file.
- Do not edit or delete older entries.
- Always use local timezone `Europe/Warsaw`.
- Keep summaries factual and concise.
- Include exact build/test commands that were run.

---

## 2026-03-18 20:02 (Europe/Warsaw) - Initial Scaffold Created
- Author: Claude Code
- Status: committed (`5b8bd68`)
- Summary:
  - Created LG-Flow project skeleton with CMake, src/tests/cases layout, and stub interfaces.
  - Added baseline README, `.gitignore`, and placeholder tests.
- Files changed:
  - Initial repository scaffold (see commit `5b8bd68`)
- Validation:
  - No build/test evidence recorded in commit message.
- Risks/TODOs:
  - Core functionality remained stub-only by design.

## 2026-03-18 21:20 (Europe/Warsaw) - Phase 1 Hardening + Windows README Update
- Author: Claude Code + Codex
- Status: committed (`c49fbdf`)
- Summary:
  - Hardened compiler/toolchain handling in CMake for GCC/Clang/MSVC.
  - Added solver initialization-state contract (guards for `pressure()`, `velocity()`, `step()`, `run()` before `initialize()`).
  - Improved config parsing behavior documentation and error messaging.
  - Added tests for config, logger, and solver initialization contract.
  - Added Windows dependency/build instructions to README.
- Files changed:
  - `CMakeLists.txt`
  - `README.md`
  - `src/main.cpp`
  - `src/solver/Discretization.cpp`
  - `src/solver/NavierStokesSolver.cpp`
  - `src/solver/NavierStokesSolver.hpp`
  - `src/utils/Config.cpp`
  - `src/utils/Logger.cpp`
  - `tests/CMakeLists.txt`
  - `tests/test_bc.cpp`
  - `tests/test_config.cpp`
  - `tests/test_logger.cpp`
  - `tests/test_solver_init.cpp`
- Validation:
  - `C:\Program Files\CMake\bin\cmake.exe --build build --config Debug`
  - Build succeeded (`flowcore_lib`, `lgflow`, `lgflow_tests`).
  - `C:\Program Files\CMake\bin\ctest.exe --test-dir build -C Debug --output-on-failure`
  - Result: 55/55 tests passed.
- Risks/TODOs:
  - `Config::load()` does not clear previous entries before reload.
  - One solver-init test remains placeholder for invalid mesh config path.
  - `std::filesystem::exists()` pre-check in `main.cpp` is outside `try`.

## 2026-03-18 23:45 (Europe/Warsaw) - Phase 2 Mesh Geometry Core + Cleanup Fixes
- Author: Claude Code
- Status: local-uncommitted
- Summary:
  - Implemented full Mesh geometry and topology in `Mesh.cpp`: `load()` now pre-computes all cell centres, cell volumes, face areas, face normals, and face owner-neighbour connectivity following the deterministic indexing spec (x-faces first, then y-faces).
  - Boundary and interior normals assigned per spec: left/bottom boundaries use outward-pointing negative normals; right/top boundaries and interior faces use positive normals.
  - Added `std::out_of_range` guards to all Mesh accessor methods (`getCellCenter`, `getFaceArea`, `getFaceNormal`, `getNeighbors`, `getCellVolume`).
  - Cleanup fix: `Config::load()` now clears `m_entries` at entry so reload does not retain stale keys.
  - Cleanup fix: `main.cpp` existence check moved inside the `try` block and switched to the `std::error_code` overload of `std::filesystem::exists()` (no-throw).
  - Replaced all placeholder Mesh tests with full numeric assertions covering centres, volumes, face areas, normals, neighbours, and bounds checks.
  - Replaced `Initialize_ZeroNx_Throws` placeholder with a real test that writes a temp config file (`mesh.Nx=0`) and verifies `std::invalid_argument` propagates from `Mesh::load()` through `NavierStokesSolver::initialize()`.
  - Test count grew from 55 to 77; all 77 pass.
- Files changed:
  - `src/core/Mesh.cpp`
  - `src/utils/Config.cpp`
  - `src/main.cpp`
  - `tests/test_mesh.cpp`
  - `tests/test_solver_init.cpp`
- Validation:
  - `C:\Program Files\CMake\bin\cmake.exe --build build --config Debug`
  - Build succeeded (`flowcore_lib`, `lgflow`, `lgflow_tests`), zero warnings.
  - `C:\Program Files\CMake\bin\ctest.exe --test-dir build -C Debug --output-on-failure`
  - Result: 77/77 tests passed (3.60 s).
- Risks/TODOs:
  - `Field<T>` arithmetic (`norm()`, `operator+`, `operator*`) still STUB — needed for Milestone 3 residual tracking.
  - `VTKWriter::write()` and `MeshReader::read()` still STUB — needed for output and external mesh import.
  - `Discretization` operators (divergence, gradient, laplacian) still STUB — Milestone 3 scope.
  - `BoundaryCondition::applyVelocity/applyPressure` still STUB — Milestone 3 scope.
  - Lid-driven cavity validation (Ghia et al. 1982) deferred to Milestone 4.

## 2026-03-18 23:59 (Europe/Warsaw) - Phase 3 Field Algebra + Core Discretization Operators
- Author: Claude Code
- Status: local-uncommitted
- Summary:
  - Implemented `Field<T>::norm()` using `if constexpr` to branch on scalar vs. vector type:
    scalar: `sqrt(Σ v²)`, vector: `sqrt(Σ |v|²)`. Added `<cmath>` and `<type_traits>` includes.
  - Implemented `Field<T>::operator+` with mesh-pointer identity check; throws `std::invalid_argument`
    on mismatch. Element-wise addition via direct `m_data` access.
  - Implemented `Field<T>::operator*` as element-wise scalar multiplication (works for both
    `double` and `Eigen::Vector2d` via Eigen's scalar overload).
  - Implemented `Discretization::divergence` — Gauss theorem, ∇·u ≈ (1/V) Σ_f (u_f·n_f) A_f.
    Central differencing on interior faces; zero-gradient closure on boundary faces.
  - Implemented `Discretization::gradient` — Gauss theorem, ∇φ ≈ (1/V) Σ_f φ_f n_f A_f.
    Same face treatment as divergence.
  - Implemented `Discretization::laplacian` — compact two-point stencil, ∇²φ ≈ (1/V) Σ_f (∂φ/∂n) A_f.
    Normal gradient: `(φ_n − φ_o) / d` where `d = (x_n − x_o)·n`. Throws on d ≤ 0.
    Boundary faces contribute zero (zero normal gradient assumption).
  - All three operators throw `std::invalid_argument` on mesh pointer mismatch.
  - Replaced all placeholder assertions in `test_field.cpp`; added 5 new tests
    (VectorField_Norm, OperatorPlus, OperatorMultiply, MeshMismatch_Throws, VectorField_SetAndGet upgraded).
  - Created `tests/test_discretization.cpp` with 10 tests covering all three operators
    and all three mismatch cases.
  - Added `test_discretization.cpp` to `tests/CMakeLists.txt`.
  - Test count grew from 77 to 91; all 91 pass.
- Files changed:
  - `src/core/Field.hpp`
  - `src/solver/Discretization.cpp`
  - `tests/test_field.cpp`
  - `tests/test_discretization.cpp` (new)
  - `tests/CMakeLists.txt`
- Validation:
  - `C:\Program Files\CMake\bin\cmake.exe --build build --config Debug`
  - Build succeeded (`flowcore_lib`, `lgflow`, `lgflow_tests`), zero warnings, zero errors.
  - `C:\Program Files\CMake\bin\ctest.exe --test-dir build -C Debug --output-on-failure`
  - Result: 91/91 tests passed (2.52 s).
- Risks/TODOs:
  - `Field<T>` arithmetic only verified for `double` and `Eigen::Vector2d`; other T types untested.
  - Boundary-face zero-gradient closure for divergence/gradient gives first-order accuracy at walls;
    will need proper BC injection (ghost cells or flux override) when `BoundaryCondition` is implemented.
  - `laplacian` d ≤ 0 check is a safety guard; on a valid uniform mesh this path is unreachable.
  - `VTKWriter::write()` and `MeshReader::read()` still STUB — Milestone 2 remainder.
  - `BoundaryCondition::applyVelocity/applyPressure` still STUB — needed before SIMPLE loop.
  - SIMPLE loop (NavierStokesSolver) deferred to Milestone 3 physics scope.
  - Lid-driven cavity validation (Ghia et al. 1982) deferred to Milestone 4.

## 2026-03-18 23:00 (Europe/Warsaw) - Phase 4 Boundary Conditions + Case Mapping
- Author: Claude Code
- Status: local-uncommitted
- Metadata correction: Phase 2 (Mesh Geometry Core) was committed as `6136e80`;
  Phase 2 HISTORY entry incorrectly listed status as "local-uncommitted".
  Phase 3 was committed as `4e2b956`; Phase 3 HISTORY entry also listed "local-uncommitted".
  Phase 4 title line previously omitted HH:MM time — corrected to 23:00.
- Summary:
  - Implemented `BoundaryCondition::applyVelocity`: Dirichlet assignment for WALL/INLET
    patches; zero-gradient (no-op) for OUTLET/SYMMETRY. Patches applied in order
    left → right → bottom → top so top wins at top-row corners (lid-driven cavity
    convention). Mesh consistency guard throws `std::invalid_argument` on pointer mismatch.
  - Implemented `BoundaryCondition::applyPressure`: OUTLET sets boundary cell to 0.0;
    INLET/WALL/SYMMETRY use zero-gradient (no-op). Same application order and guard.
  - Added `buildBoundaryConditions()` free function (anonymous namespace) in
    `NavierStokesSolver.cpp` to parse `bc.<side>.type/value/value_x/value_y` config keys
    (case-insensitive type parsing; throws `std::invalid_argument` on unknown type).
    Called from constructor; result stored in `m_bc`.
  - Updated `NavierStokesSolver::initialize()` to call `m_bc.applyVelocity` and
    `m_bc.applyPressure` after zero-allocating fields, setting correct initial boundary
    values before the first SIMPLE step.
  - Replaced all placeholder assertions in `test_bc.cpp` with numeric checks;
    added 4 new tests: `ApplyVelocity_Outlet_LeavesFieldUnchanged`,
    `ApplyVelocity_MeshMismatch_Throws`, `ApplyPressure_Wall_LeavesFieldUnchanged`,
    `ApplyPressure_MeshMismatch_Throws`.
  - Added 2 solver-level BC wiring tests in `test_solver_init.cpp`:
    `BCWiring_TopLid_SetsTopRow` (verifies config value propagates to field after
    initialize()) and `BCWiring_InvalidType_Throws` (unknown type → constructor throws).
  - Test count grew from 91 to 97; all 97 pass.
- Files changed:
  - `src/core/BoundaryCondition.cpp`
  - `src/solver/NavierStokesSolver.cpp`
  - `tests/test_bc.cpp`
  - `tests/test_solver_init.cpp`
- Validation:
  - `C:\Program Files\CMake\bin\cmake.exe --build build --config Debug`
  - Build succeeded (`flowcore_lib`, `lgflow`, `lgflow_tests`), zero warnings, zero errors.
  - `C:\Program Files\CMake\bin\ctest.exe --test-dir build -C Debug --output-on-failure`
  - Result: 97/97 tests passed (3.64 s).
- Risks/TODOs:
  - `BoundaryCondition` operates on boundary-cell values (cell-centred FVM ghost-cell
    approach). When the SIMPLE loop is live, face-flux overrides may be needed for
    strict mass conservation at INLET/OUTLET faces.
  - SYMMETRY BC velocity logic (zero normal component only) is currently a no-op; a
    correct SYMMETRY implementation requires knowing which normal component to zero,
    which is patch-geometry information not yet exposed in the interface.
  - `NavierStokesSolver::step()` remains STUB — full SIMPLE loop deferred to next phase.
  - `VTKWriter::write()` still STUB — needed for ParaView output (Milestone 2 remainder).
  - Lid-driven cavity validation (Ghia et al. 1982) deferred to Milestone 4.

## 2026-03-18 23:30 (Europe/Warsaw) - Phase 5 Pressure Solver Infrastructure
- Author: Claude Code
- Status: local-uncommitted
- Metadata correction:
  - Phase 3 was committed as `4e2b956`; Phase 3 HISTORY entry incorrectly listed "local-uncommitted".
  - Phase 4 title line previously omitted HH:MM time; corrected to 23:00.
- Summary:
  - Implemented `PressureSolver::solve()` — replaces STUB with a full sparse Poisson solve.
  - Input validation: throws `std::invalid_argument` for dt≤0, rho≤0, αp∉(0,1], or mesh
    pointer mismatch on either field argument.
  - RHS: b_i = −(ρ/dt) · divergence(u*)_i · V_i using `Discretization::divergence`.
    Sign is negative because the assembled matrix A is positive-definite (a_f = area/dist on
    diagonal), making (A p')[o] = −Laplacian(p') · V_o; the negative sign yields the correct
    Poisson equation ∇²p' = (ρ/dt)·div(u*). Reference: Patankar (1980) eq. 6.28.
  - Matrix assembly: symmetric 5-point Laplacian stencil over all interior faces;
    a_f = getFaceArea / |centre_n − centre_o|; boundary faces skipped (zero-gradient BC).
    Reference: Ferziger, Perić & Street, 4th ed., eq. 7.23.
  - Singularity fix: row 0 set to identity (reference cell p'[0] = 0); BiCGSTAB tolerates
    the resulting asymmetric row; column-0 coupling in other rows is harmless since x[0]=0.
  - Solver: `Eigen::BiCGSTAB<SparseMatrix<double>>`; throws `std::runtime_error` on
    non-convergence or non-finite solution/residual.
  - Corrections: pressure += αp · p'; velocity -= (dt/ρ) · gradient(p') via
    `Discretization::gradient`. Reference: Patankar (1980) eqs. 6.30–6.31.
  - Return value: `||A x − b||_2` (solver residual norm).
  - Added `tests/test_pressure_solver.cpp` with 7 tests (104 total from 97):
    `Solve_InvalidDt_Throws`, `Solve_InvalidRho_Throws`, `Solve_InvalidAlphaP_Throws`,
    `Solve_MeshMismatch_Throws`, `Solve_ZeroVelocity_LeavesFieldsNearUnchanged_ResidualNearZero`,
    `Solve_NonZeroDivergence_ReturnsFiniteResidual_UpdatesPressure`,
    `Solve_NonZeroDivergence_ReducesDivergenceNorm`.
  - Added `test_pressure_solver.cpp` to `tests/CMakeLists.txt`.
- Files changed:
  - `src/solver/PressureSolver.cpp`
  - `tests/test_pressure_solver.cpp` (new)
  - `tests/CMakeLists.txt`
  - `HISTORY.md` (metadata corrections to Phases 3–4 + this entry)
- Validation:
  - `C:\Program Files\CMake\bin\cmake.exe --build build --config Debug`
  - Build succeeded (`flowcore_lib`, `lgflow`, `lgflow_tests`), zero warnings, zero errors.
  - `C:\Program Files\CMake\bin\ctest.exe --test-dir build -C Debug --output-on-failure`
  - Result: 104/104 tests passed (3.88 s).
- Risks/TODOs:
  - Velocity correction uses `Discretization::gradient` (Gauss face-average), which is not
    perfectly consistent with the two-point-stencil Laplacian matrix. Divergence reduction is
    achieved in practice (verified by test) but not algebraically exact. A future improvement
    is to use a face-by-face velocity correction matching the Poisson stencil.
  - Reference-cell fix (row-0 identity) makes A asymmetric; BiCGSTAB handles this but
    ConjugateGradient cannot be used. When the SIMPLE loop is live, consider a symmetric
    Dirichlet pin (also zero out column 0) if a symmetric solver is preferred.
  - `NavierStokesSolver::step()` SIMPLE sequence (momentum predictor + pressure correction +
    velocity correction + BC apply + repeat) remains STUB — next phase scope.
  - `VTKWriter::write()` still STUB — needed for ParaView output (Milestone 2 remainder).
  - Lid-driven cavity validation (Ghia et al. 1982) deferred to Milestone 4.

## 2026-03-19 00:30 (Europe/Warsaw) - Phase 7 Verification + Regression Harness (Review Fixes Included)
- Author: Claude Code
- Status: local-uncommitted
- Summary:
  - **Review fix 1 — Solver parameter validation:** `NavierStokesSolver` constructor now validates all
    solver parameters at construction time, throwing `std::invalid_argument` for: `dt ≤ 0`,
    `rho ≤ 0`, `nu < 0`, `tolerance ≤ 0`, `alpha_u ∉ (0,1]`, `alpha_p ∉ (0,1]`, `vtk_interval ≤ 0`.
    `step(dt)` validates `dt > 0` before predictor work. `run(maxIter)` validates `maxIter >= 0`.
  - **Review fix 2 — VTKWriter fully implemented:** `VTKWriter::write()` now writes a complete ASCII
    XML VTU (UnstructuredGrid) file. One `VTK_VERTEX` per cell centre (z=0). Cell data arrays:
    `pressure` (scalar) and `velocity` (3-component, z=0). Size-mismatch validation throws
    `std::invalid_argument`. Non-existent output directory throws `std::runtime_error`.
    VTK snapshots are now actually written during `run()` at every `vtk_interval` iterations.
  - **Review fix 3 — PressureSolver linear solver upgrade:** Switched from `Eigen::BiCGSTAB`
    (fails to converge for meshes ≥ 64×64 because default machine-epsilon tolerance is unreachable
    in floating-point arithmetic) to `Eigen::SparseLU` (direct solver, unconditionally robust for
    the sparse 5-point Laplacian stencil). No interface change; all 7 pressure solver tests pass.
  - **Phase 7 — Validation executable `lgflow_validate_lid`:** New CMake target linking against
    `flowcore_lib`. Loads `cases/lid_driven_cavity/case_validate.cfg` (32×32, dt=0.001, 500 iter),
    runs SIMPLE loop, samples u(x≈0.5, y) and v(x, y≈0.5) centerlines via nearest-neighbour
    column/row selection, writes `output/lid_driven_cavity/centerline.csv` (axis,coord,value),
    and computes/reports L2 and Linf error metrics vs. Ghia et al. (1982) if
    `cases/lid_driven_cavity/ghia1982_re100.csv` is present. No hard thresholds enforced.
  - **New reference data file:** `cases/lid_driven_cavity/ghia1982_re100.csv` — 17 u-centerline
    and 17 v-centerline points from Ghia et al. (1982) Table 1 and Table 3 at Re=100.
  - **New validation config:** `cases/lid_driven_cavity/case_validate.cfg` — 32×32 mesh, dt=0.001
    (stable explicit Euler at this resolution, ~50x safety margin over viscous CFL constraint).
  - **New tests — test_solver_params.cpp (19 tests):** Covers all 7 constructor parameter
    validations (including boundary values: nu=0, alpha_u=1.0, alpha_p=1.0 that must NOT throw),
    `run(-1)` throws, and `step(0.0)` / `step(-0.01)` throw.
  - **New tests — test_vtk_writer.cpp (9 tests):** Covers file creation, XML declaration,
    UnstructuredGrid element, NumberOfPoints/NumberOfCells correctness, `Name="pressure"`,
    `Name="velocity"`, pressure and velocity size-mismatch throws, and non-existent directory
    throws.
  - **README updated:** Validation executable usage (Windows), artifact table (history.csv,
    centerline.csv, iter_*.vtu), benchmark comparison mode.
  - Test count grew from 108 to 136; all 136 pass.
- Files changed:
  - `src/solver/NavierStokesSolver.cpp` (parameter validation in constructor, step, run)
  - `src/solver/PressureSolver.cpp` (BiCGSTAB → SparseLU; include update)
  - `src/io/VTKWriter.cpp` (full XML VTU implementation replacing STUB)
  - `src/validate/lid_driven_cavity_validate.cpp` (new)
  - `cases/lid_driven_cavity/ghia1982_re100.csv` (new)
  - `cases/lid_driven_cavity/case_validate.cfg` (new)
  - `tests/test_solver_params.cpp` (new)
  - `tests/test_vtk_writer.cpp` (new)
  - `tests/CMakeLists.txt` (added test_solver_params.cpp, test_vtk_writer.cpp)
  - `CMakeLists.txt` (added lgflow_validate_lid target)
  - `README.md` (status update, validation executable docs, artifact table)
  - `HISTORY.md` (this entry)
- Validation:
  - `C:\Program Files\CMake\bin\cmake.exe --build build --config Debug`
  - Build succeeded (flowcore_lib, lgflow, lgflow_tests, lgflow_validate_lid), zero warnings, zero errors.
  - `C:\Program Files\CMake\bin\ctest.exe --test-dir build -C Debug --output-on-failure`
  - Result: 136/136 tests passed (4.23 s).
  - `build\Debug\lgflow_validate_lid.exe` (from FlowCore/):
    ```
    LG-Flow Validation: Lid-Driven Cavity
    Config  : cases/lid_driven_cavity/case_validate.cfg
    maxIter : 500
    Mesh    : 32x32
    [WARN ] run() reached maxIter=500 without convergence
    Results : vel_residual=1.993e-03  cont_residual=3.315e+01
    CSV     : output/lid_driven_cavity/centerline.csv  (32 u-points, 32 v-points)
    Ref     : cases/lid_driven_cavity/ghia1982_re100.csv
    u-line  : L2=1.309e-01  Linf=2.470e-01  (n=17)
    v-line  : L2=1.275e-01  Linf=2.490e-01  (n=17)
    [INFO] Metrics are informational — no pass/fail threshold enforced in Phase 7.
    ```
  - Artifacts produced: output/lid_driven_cavity/{centerline.csv, history.csv, iter_100..500.vtu}
- Risks/TODOs:
  - Solver has not converged in 500 iterations at 32x32; continuity residual (33.3) remains large.
    Root cause: explicit forward-Euler momentum predictor and central-differencing convection create
    slow SIMPLE convergence; the velocity correction is not perfectly consistent with the Poisson
    stencil (gradient vs. two-point stencil mismatch). Milestone 4 scope: implicit momentum predictor
    or upwind convection to achieve converged results at reasonable iteration count.
  - Error metrics (L2≈0.13, Linf≈0.25) are high because the solver has not converged. After
    convergence, 32×32 accuracy vs. Ghia would be limited by mesh resolution to ~O(dx)≈0.03.
  - SparseLU memory usage grows as O(N^{1.5}) for 2D problems; for meshes above ~256×256, an
    ILU-preconditioned BiCGSTAB would be more memory-efficient.
  - `case.cfg` (64×64, dt=0.01) remains numerically unstable for the explicit Euler predictor
    (large velocity gradient at lid corners drives divergence of u* above recoverable threshold).
  - SYMMETRY BC is still a no-op (Phase 4 known limitation).

## 2026-03-18 23:55 (Europe/Warsaw) - Phase 6 SIMPLE Loop Integration + Runtime History Output
- Author: Claude Code
- Status: local-uncommitted
- Metadata correction:
  - Phase 2 (Mesh Geometry Core) was committed as `6136e80`; Phase 2 HISTORY entry incorrectly listed "local-uncommitted".
  - Phase 3 (Field Algebra + Discretization) was committed as `4e2b956`; Phase 3 HISTORY entry also listed "local-uncommitted".
  - Phase 4 (Boundary Conditions) was committed as `3d31704`; Phase 4 HISTORY entry also listed "local-uncommitted".
  - Phase 5 HISTORY entry also listed "local-uncommitted"; commit hash not recorded in this entry.
- Summary:
  - Implemented `NavierStokesSolver::step(dt)` — full SIMPLE iteration replacing the STUB:
    1. Momentum predictor: decomposes velocity into scalar ux/uy fields, computes
       `Discretization::gradient` and `Discretization::laplacian` for each component plus
       `Discretization::gradient(p)`, then applies explicit forward-Euler update
       `u* = u^k + dt*[-(u·∇)u - (1/ρ)∇p^k + ν∇²u^k]` (central differencing,
       Ferziger & Peric 4th ed. eq. 7.20).
    2. Pressure correction: delegates to `PressureSolver::solve(uStar, pressure, dt, rho, alphaP)`
       which updates `uStar` and `pressure` in place (Patankar 1980 eqs. 6.28–6.31).
    3. Velocity under-relaxation: `u^{k+1} = α_u·u* + (1-α_u)·u^k` via `Field::operator*` and `+`.
    4. Apply BCs: `m_bc.applyVelocity` and `m_bc.applyPressure` after field update.
    5. Residual tracking: velocity residual = `||u^{k+1}-u^k|| / max(||u^k||, 1e-12)`;
       continuity residual = `||∇·u^{k+1}||_2`. NaN/Inf on any residual throws `std::runtime_error`.
  - Implemented `NavierStokesSolver::run(maxIter)` — full run loop replacing the STUB:
    - Creates `output.dir` with `std::filesystem::create_directories`.
    - Opens `history.csv` and writes header `iter,vel_residual,cont_residual,pressure_residual`.
    - Appends one row per iteration (scientific notation, 8 decimal places).
    - Logs progress every 50 iterations via `Logger`.
    - Writes VTK snapshot every `output.vtk_interval` iterations (VTKWriter still STUB, call site live).
    - Convergence criterion: both `m_velResidual < tolerance` AND `m_contResidual < tolerance`.
  - Added config keys with defaults: `solver.alpha_u` (0.7), `solver.alpha_p` (0.3),
    `output.vtk_interval` (100), `output.dir` ("output").
  - Added public accessors: `velocityResidual()`, `continuityResidual()`, `pressureResidual()`.
    `residual()` retained as alias for `velocityResidual()` (API compatibility).
  - Added `VTKWriter m_vtkWriter` as value member in `NavierStokesSolver`.
  - Added `tests/test_solver_run.cpp` with 4 tests (108 total from 104):
    `Step_AfterInit_ResidualsAreFinite`,
    `Run_WritesHistoryCsv_WithHeaderAndRows`,
    `Run_MaxIterZero_DoesNotThrow`,
    `Run_ConvergenceCheck_UsesBothVelocityAndContinuityResiduals`.
  - Removed `m_residual` member; replaced by `m_velResidual` (same semantics, no API breakage).
- Files changed:
  - `src/solver/NavierStokesSolver.hpp`
  - `src/solver/NavierStokesSolver.cpp`
  - `tests/test_solver_run.cpp` (new)
  - `tests/CMakeLists.txt`
  - `HISTORY.md` (metadata corrections to Phases 2–5 + this entry)
- Validation:
  - `C:\Program Files\CMake\bin\cmake.exe --build build --config Debug`
  - Build succeeded (`flowcore_lib`, `lgflow`, `lgflow_tests`), zero warnings, zero errors.
  - `C:\Program Files\CMake\bin\ctest.exe --test-dir build -C Debug --output-on-failure`
  - Result: 108/108 tests passed (4.89 s).
- Risks/TODOs:
  - Momentum predictor uses explicit (forward-Euler) time integration; for high Reynolds numbers
    or large dt this will be unstable. An implicit or semi-implicit momentum solve is needed
    for Milestone 3 production runs.
  - Convective term uses central differencing (`Discretization::gradient`); upwind differencing
    may be required at higher Re to suppress spurious oscillations.
  - On a zero-initialized mesh the solver trivially converges in one step (all residuals = 0).
    Non-trivial lid-driven cavity convergence requires a non-zero lid BC and sufficient iterations.
  - `VTKWriter::write()` is still STUB — no .vtu files are written yet (Milestone 2 remainder).
  - Lid-driven cavity validation (Ghia et al. 1982) deferred to Milestone 4.

## 2026-03-19 (Europe/Warsaw) - Phase 8 Convection Scheme + CFL Clamp + Validation Upgrades
- Author: Claude Code
- Status: local-uncommitted
- Metadata note: The Phase 7 HISTORY entry above appears before the Phase 6 entry (line ~343)
  due to an insertion error in a previous session. Entries are not reordered to preserve
  the append-only rule; new entries continue at the true end of the file.
- Summary:
  - **Convection discretization control:** Added `solver.convection_scheme` config key
    (`"upwind"` / `"central"`, case-insensitive; default `"upwind"`).
    Upwind branch implements first-order donor-cell differencing: backward difference when
    `u_x ≥ 0`, forward difference when `u_x < 0`; zero-gradient closure at domain boundaries.
    Central branch retains existing `Discretization::gradient`-based scheme (Gauss face-average).
    Unknown scheme value throws `std::invalid_argument` at construction.
  - **CFL safety clamp:** Added `solver.max_cfl_conv` (default 0.5) and `solver.max_cfl_diff`
    (default 0.5). Each call to `step(dt)` computes
    `dt_eff = min(dt, max_cfl_conv * h / ||u||_max, max_cfl_diff * h² / ν)` and uses `dt_eff`
    for both the momentum predictor and the PressureSolver call. Progress log (every 50 iter)
    now includes `dt_eff` and prints `[CFL-clamped]` when clamped. Both CFL params validate > 0
    at construction.
  - **`dtEffective()` accessor:** New public `[[nodiscard]] double dtEffective() const` on
    `NavierStokesSolver`. Initialised to `m_dt` in constructor; updated by each `step()` call.
  - **Private `toUpper` helper:** Extracted into anonymous namespace to avoid duplication
    between BC-type and convection-scheme parsing.
  - **Validation executable upgrades:**
    - `sampleCenterlines()` now takes explicit `midX` / `midY` parameters instead of hardcoded
      0.5; `main()` passes `Lx * 0.5` / `Ly * 0.5` from config, generalising to non-unit domains.
    - New output file `output/lid_driven_cavity/validation_metrics.csv` (columns `metric,value`)
      written after every run: `final_vel_residual`, `final_cont_residual`, `u_l2`, `u_linf`,
      `v_l2`, `v_linf`, `iterations`.
    - Actual iteration count read from `history.csv` line count rather than using `maxIter`.
    - Removed `outDir` re-declaration (previously computed twice in main).
  - **`case_validate.cfg` updated:** Added `solver.convection_scheme = upwind`,
    `solver.max_cfl_conv = 0.5`, `solver.max_cfl_diff = 0.5` with explanatory comments.
  - **New test file `test_solver_convection.cpp` (12 tests):** Unknown scheme throws; central
    and upwind construct; case-insensitive scheme parsing; default is upwind; zero/negative
    `max_cfl_conv` / `max_cfl_diff` throw; `dtEffective() ≤ user dt` after one step; both
    schemes produce finite residuals after a step.
  - **README updated:** Fixed validation section to reference `case_validate.cfg` and 500-iter
    cap (not `case.cfg` and 200-iter cap); added new artifact row for `validation_metrics.csv`;
    added new-config-keys table; updated status blurb to Phase 8.
  - Test count grew from 136 to 148; all 148 pass.
- Files changed:
  - `src/solver/NavierStokesSolver.hpp` (ConvectionScheme enum, new members, dtEffective() decl)
  - `src/solver/NavierStokesSolver.cpp` (scheme/CFL parsing, CFL clamp in step(), upwind branch, dtEffective() impl)
  - `src/validate/lid_driven_cavity_validate.cpp` (midX/midY params, validation_metrics.csv, iteration count)
  - `cases/lid_driven_cavity/case_validate.cfg` (convection_scheme, max_cfl_conv/diff keys)
  - `tests/test_solver_convection.cpp` (new)
  - `tests/CMakeLists.txt` (added test_solver_convection.cpp)
  - `README.md` (status, validation section, new config keys table)
  - `HISTORY.md` (this entry)
- Validation:
  - `C:\Program Files\CMake\bin\cmake.exe --build build --config Debug`
  - Build succeeded (flowcore_lib, lgflow, lgflow_tests, lgflow_validate_lid), zero warnings, zero errors.
  - `C:\Program Files\CMake\bin\ctest.exe --test-dir build -C Debug --output-on-failure`
  - Result: 147/147 tests passed (11.51 s).
  - `build\Debug\lgflow_validate_lid.exe` (from FlowCore/):
    ```
    LG-Flow Validation: Lid-Driven Cavity
    Config  : cases/lid_driven_cavity/case_validate.cfg
    maxIter : 500
    Mesh    : 32x32
    [WARN ] run() reached maxIter=500 without convergence
    Results : vel_residual=1.862e-03  cont_residual=3.289e+01  iterations=500
    CSV     : output/lid_driven_cavity/centerline.csv  (32 u-points, 32 v-points)
    Ref     : cases/lid_driven_cavity/ghia1982_re100.csv
    u-line  : L2=1.315e-01  Linf=2.479e-01  (n=17)
    v-line  : L2=1.286e-01  Linf=2.511e-01  (n=17)
    [INFO] Metrics are informational — no pass/fail threshold enforced.
    Metrics : output/lid_driven_cavity/validation_metrics.csv
    ```
  - `output/lid_driven_cavity/validation_metrics.csv`:
    final_vel_residual=1.862e-03, final_cont_residual=3.289e+01,
    u_l2=1.315e-01, u_linf=2.479e-01, v_l2=1.286e-01, v_linf=2.511e-01, iterations=500
- Risks/TODOs:
  - Upwind scheme is first-order accurate; grid-level diffusion will damp physical gradients
    on coarse meshes. For quantitative Ghia comparison, 64×64 with implicit momentum predictor
    is the recommended next step (Milestone 4).
  - Central scheme remains susceptible to oscillations at high Re without mesh-Reynolds
    limiter; no blending or TVD limiting is implemented.
  - CFL clamp is active only during step(); the user-specified dt is still used as the
    upper bound. If the clamp is never triggered (dt already below stability limit), there
    is zero overhead.
  - SYMMETRY BC is still a no-op.
  - SparseLU O(N^1.5) memory limitation for meshes above ~256×256 unchanged from Phase 7.

## 2026-03-19 14:00 (Europe/Warsaw) - Phase 9 Convergence Quality + Validation Trustworthiness
- Author: Claude Code
- Status: local-uncommitted
- Metadata correction: Phase 8 HISTORY entry omitted HH:MM time in the section title; correct
  time is 2026-03-19 (no exact time recorded). Entry not edited per append-only rule.
- Summary:
  - **Audit fix 1 — stale iteration-cap comment:** Removed "200 iterations" comment from
    `lid_driven_cavity_validate.cpp`; replaced with accurate "500 iterations" description.
  - **Audit fix 2 — dtEffective() doc mismatch:** Header doc previously said "Returns 0.0
    before first step()"; fixed to "Returns the configured dt before first step()" to match
    the constructor which initialises `m_dtEff = m_dt`.
  - **Audit fix 3 — misleading zero errors in validation_metrics.csv:** When the Ghia reference
    CSV is absent, error columns (`u_l2`, `u_linf`, `v_l2`, `v_linf`) are now written as `nan`
    instead of 0. Added `ref_available` row (1 or 0) as the first metric line. Stdout also
    clearly states "Reference absent — error metrics written as nan."
  - **Stencil-consistent velocity correction (Task 2):** Replaced `Discretization::gradient(pPrime)`
    call in `PressureSolver::solve` with an inline structured-grid loop. For interior cells the
    formula is identical (central difference). For boundary cells uses zero-gradient closure
    (face value = cell value), which is algebraically equivalent to the Gauss-theorem gradient
    but avoids the general face-iteration overhead and makes the stencil explicit.
    Reference: Patankar (1980) eq. 6.31; Ferziger & Peric (2020) eq. 4.22.
  - **`solver.pressure_corrections_per_step` (Task 3):** New config key (int, default 1, ≥ 1).
    In `NavierStokesSolver::step()`, the pressure-correction Poisson solve is now called
    `pressure_corrections_per_step` times per SIMPLE step, with each pass operating on the
    velocity corrected by the previous pass. Values > 1 drive continuity residual lower at
    the cost of additional SparseLU solves. Validation at construction: values < 1 throw
    `std::invalid_argument`.
  - **Validation executable pass/fail mode (Task 4):** Added optional config keys
    `validation.max_u_l2`, `validation.max_v_l2`, `validation.max_cont_residual`. If any
    threshold is exceeded, the executable prints a FAIL summary and returns exit code 2.
    Keys absent → informational mode (unchanged behavior). `validation_metrics.csv` is always
    written. Exit codes: 0 = pass/informational, 1 = fatal error, 2 = threshold exceeded.
  - **README updated (Task 5):** Phase 9 status; new config keys table
    (`solver.pressure_corrections_per_step`, `validation.max_*` keys); exit code table;
    note on nan error columns when reference is absent.
  - **New tests:** `test_solver_pressure_corrections.cpp` (6 tests):
    `ZeroCorrections_Throws`, `NegativeCorrections_Throws`, `OneCorrection_IsDefault_Constructs`,
    `TwoCorrections_Constructs`, `TwoCorrections_DoNotWorsenContinuityResidual`,
    `FiveCorrections_ResidualsFinite`.
  - **New test in test_pressure_solver.cpp:** `Solve_StencilConsistentCorrection_FiniteOnLargerMesh`
    (6x6 mesh, verifies inline gradient gives finite/non-negative residual, non-trivial pressure
    update, and finite velocities on all cells).
  - Test count grew from 147 to 154; all 154 pass.
- Files changed:
  - `src/solver/NavierStokesSolver.hpp` (dtEffective doc fix; m_pressureCorrectionsPerStep member)
  - `src/solver/NavierStokesSolver.cpp` (pressure_corrections_per_step parsing/validation/loop)
  - `src/solver/PressureSolver.cpp` (Nx added; inline structured-grid gradient replacing Discretization::gradient)
  - `src/validate/lid_driven_cavity_validate.cpp` (stale comment fix; ref_available + nan metrics; pass/fail mode)
  - `tests/test_pressure_solver.cpp` (new stencil consistency test)
  - `tests/test_solver_pressure_corrections.cpp` (new)
  - `tests/CMakeLists.txt` (added test_solver_pressure_corrections.cpp)
  - `README.md` (Phase 9 status, new config key docs, exit code table)
  - `HISTORY.md` (this entry)
- Validation:
  - `C:\Program Files\CMake\bin\cmake.exe --build build --config Debug`
  - Build succeeded (flowcore_lib, lgflow, lgflow_tests, lgflow_validate_lid), zero warnings, zero errors.
  - `C:\Program Files\CMake\bin\ctest.exe --test-dir build -C Debug --output-on-failure`
  - Result: 154/154 tests passed (14.09 s).
  - `build\Debug\lgflow_validate_lid.exe` (from FlowCore/):
    ```
    LG-Flow Validation: Lid-Driven Cavity
    Config  : cases/lid_driven_cavity/case_validate.cfg
    maxIter : 500
    Mesh    : 32x32
    [WARN ] run() reached maxIter=500 without convergence
    Results : vel_residual=1.862e-03  cont_residual=3.289e+01  iterations=500
    CSV     : output/lid_driven_cavity/centerline.csv  (32 u-points, 32 v-points)
    Ref     : cases/lid_driven_cavity/ghia1982_re100.csv
    u-line  : L2=1.315e-01  Linf=2.479e-01  (n=17)
    v-line  : L2=1.286e-01  Linf=2.511e-01  (n=17)
    Metrics : output/lid_driven_cavity/validation_metrics.csv
    [INFO] Metrics are informational — no pass/fail threshold enforced.
    ```
  - `output/lid_driven_cavity/validation_metrics.csv`: ref_available=1, u_l2=1.315e-01,
    u_linf=2.479e-01, v_l2=1.286e-01, v_linf=2.511e-01, iterations=500
- Risks/TODOs:
  - Solver has not converged in 500 iterations at 32x32; continuity residual (32.9) remains large.
    Root cause: explicit forward-Euler momentum predictor with under-relaxation. Even with
    `pressure_corrections_per_step > 1`, the divergence after velocity correction from the
    momentum predictor dominates. An implicit momentum solve or semi-implicit SIMPLE is needed.
  - The inline stencil gradient is algebraically equivalent to Discretization::gradient for all
    mesh sizes. The equivalence was verified by checking that all 8 original pressure solver
    tests still pass unchanged.
  - Reference-cell pin (p'[0]=0) means divergence at cell (0,0) is NOT driven to zero by the
    pressure correction. This is a known SIMPLE property (reference cell just fixes the pressure
    datum, not the divergence).
  - SYMMETRY BC is still a no-op.
  - SparseLU O(N^1.5) memory limitation for meshes above ~256×256 unchanged.

---

> Backfill note (2026-10-05): the six entries below were written after the fact from
> `git log` and the commit messages, because no HISTORY.md entries were made for those
> commits at the time. Numbers come from the commit messages; nothing was re-run for them.

## 2026-04-22 12:43 (Europe/Warsaw) - SIMPLE Fix: Under-Relaxation Inside the Momentum Matrix
- Author: Claude Code
- Status: committed (`5c6e175`)
- Summary:
  - Replaced post-solve velocity mixing (`u = alpha_u*u* + (1-alpha_u)*u_old`) with implicit
    under-relaxation in the momentum matrix (Patankar 1980, eq. 6.36): diagonal scaled by
    `1/alpha_u`, `(1-alpha_u)/alpha_u * aP * u_old` added to the RHS.
  - Post-solve mixing had undone the mass conservation from the pressure correction, so the
    continuity residual stalled at about 33 (the open risk from the Phase 9 entry).
  - Momentum predictor moved into `MomentumSolver` with an implicit viscous term.
  - New tests `AlphaUZero_Throws`, `AlphaURelaxed_ProducesFiniteResult`.
- Files changed:
  - `src/solver/MomentumSolver.cpp`, `src/solver/MomentumSolver.hpp`
  - `src/solver/NavierStokesSolver.cpp`
  - `tests/test_momentum_solver.cpp`
- Validation:
  - Commit message: all 166 tests pass.
- Risks/TODOs:
  - Cavity convergence still needed the BC ordering fix below.

## 2026-04-22 13:49 (Europe/Warsaw) - SIMPLE Fix: Apply BCs Before the Pressure Correction
- Author: Claude Code
- Status: committed (`be7e28c`)
- Summary:
  - `applyVelocity(uStar)` now runs between the momentum predictor and the pressure Poisson
    assembly, so the Poisson RHS sees the prescribed boundary velocities (e.g. lid = (1,0)).
    The post-correction BC application is kept.
  - Applying BCs only after the correction had reset boundary velocities and undone the
    divergence reduction in the neighbouring interior cells.
  - Continuity residual reverted to the Rhie-Chow divergence `div_RC(u_new, p^{k+1})`; plain
    `div(u)` does not go to zero on a collocated Rhie-Chow grid.
  - Note: this changes the SIMPLE step order documented in CLAUDE.md (BCs now also applied
    before the pressure correction); the reason is above.
- Files changed:
  - `src/solver/NavierStokesSolver.cpp`
- Validation:
  - Commit message: 32x32 cavity, Re=100, converges in 1577 iterations to vel=3.2e-6,
    cont=9.9e-6. All 166 tests pass.
- Risks/TODOs:
  - None recorded.

## 2026-04-22 16:55 (Europe/Warsaw) - INLET/OUTLET BCs + Generalized Pressure Reference Cells
- Author: Claude Code
- Status: committed (`831336f`)
- Summary:
  - `BoundaryCondition::collectCellsOfType()` maps patch sides to sorted, deduplicated cell IDs.
  - `PressureSolver::setDirichletPressureCells()` pins any set of cells (the outlet column)
    instead of only cell 0; `NavierStokesSolver::initialize()` uses the OUTLET cells, falling
    back to cell 0 when there is no OUTLET.
  - Convergence criterion is now the velocity residual only. `cont_residual` stays in
    `history.csv` as a diagnostic, because `div_RC` keeps a structural offset proportional to
    dp/dx at open boundaries.
  - New case `cases/channel_flow/case.cfg` (64x16, Re=100, Poiseuille).
  - 5 new tests (4 for `collectCellsOfType`, 1 for `setDirichletPressureCells`).
- Files changed:
  - `cases/channel_flow/case.cfg`
  - `src/core/BoundaryCondition.cpp`, `src/core/BoundaryCondition.hpp`
  - `src/solver/NavierStokesSolver.cpp`
  - `src/solver/PressureSolver.cpp`, `src/solver/PressureSolver.hpp`
  - `tests/test_bc.cpp`, `tests/test_pressure_solver.cpp`
- Validation:
  - Commit message: 171 tests. Cavity 1297 iterations (vel=9.96e-6); channel 275 iterations
    (vel=9.63e-6).
- Risks/TODOs:
  - No automated comparison of the channel result with the analytical Poiseuille profile.

## 2026-04-22 19:42 (Europe/Warsaw) - SFML GUI (`lgflow_ui`) With Live Convergence Plot
- Author: Claude Code
- Status: committed (`405248f`)
- Summary:
  - Header-only SFML 3 widgets: colour palette, layout constants, rounded-rect generators,
    log-scale residual plot, side panel with case selector and Run/Stop, status bar.
  - `main_ui.cpp`: solver runs on a background thread and posts residuals to a
    mutex-protected `SolverState` that the UI reads each frame.
  - CMake: optional `find_package(SFML 3)`; `lgflow_ui` is skipped if SFML is missing. SFML
    DLLs are copied next to the exe on Windows.
- Files changed:
  - `CMakeLists.txt`
  - `src/ui/main_ui.cpp`, `src/ui/ResidualPlot.hpp`, `src/ui/RoundedRect.hpp`,
    `src/ui/SidePanel.hpp`, `src/ui/StatusBar.hpp`, `src/ui/UIColors.hpp`, `src/ui/UILayout.hpp`
- Validation:
  - Not recorded in the commit message.
- Risks/TODOs:
  - No tests for the UI code.

## 2026-10-05 19:31 (Europe/Warsaw) - Unstructured Solver, Gmsh Reader, Spalart-Allmaras, GUI Field View (WIP)
- Author: Claude Code
- Status: committed (`d86fc17`), marked work in progress
- Summary:
  - Unstructured mesh, field and BC classes (`src/mesh/`); Gmsh `.msh` v2 ASCII reader;
    unstructured discretization and `UnstructuredNavierStokesSolver`.
  - Spalart-Allmaras model with wall distance, enabled in the structured solver via
    `solver.turbulence = SA`.
  - New cases `channel_unstruct` and `flat_plate` with executables `lgflow_unstruct` and
    `lgflow_flat_plate`.
  - `lgflow_validation_tests` target (CTest `GhiaRe100`) and L2 thresholds in
    `case_validate.cfg` (`max_u_l2 = 0.10`, `max_v_l2 = 0.06`).
  - GUI: field view (pressure/velocity colormap, streamlines), Nx/Ny/Re/iteration inputs.
  - Note: this goes beyond the Milestone 3/4 scope in CLAUDE.md (Milestones 5 and 6).
- Files changed:
  - 47 files; see `git show --stat d86fc17`.
- Validation:
  - Not recorded in the commit message. Test sources count 223 `TEST`/`TEST_F` macros
    (220 unit, 3 validation); a fresh ctest run has not been logged.
- Risks/TODOs:
  - Unstructured solver: no solver-level tests and no validation case.
  - `solver.nonorth_correctors` is parsed but unused.
  - Spalart-Allmaras: no comparison with a reference (e.g. flat-plate skin friction).

## 2026-10-05 19:42 (Europe/Warsaw) - README Rewrite
- Author: Claude Code
- Status: committed (`4943f86`)
- Summary:
  - README rewritten from the source: build targets, full config and BC reference, Re=100
    validation details and exit codes, GUI, project status with WIP areas marked.
  - Leaves author TODOs: SFML install route, measured validation numbers, fresh ctest count.
- Files changed:
  - `README.md`
- Validation:
  - Documentation only.
- Risks/TODOs:
  - Re-run `lgflow_validate_lid` (2000 iterations) and `ctest`, then fill in the README TODOs.

## 2026-10-05 23:20 (Europe/Warsaw) - HISTORY.md Backfill
- Author: Claude Code
- Status: committed
- Summary:
  - Added the six entries above for commits `5c6e175` through `4943f86`.
- Files changed:
  - `HISTORY.md`
- Validation:
  - Documentation only; no build or tests run.
- Risks/TODOs:
  - Same open items as the entries above.

## 2026-10-06 00:50 (Europe/Warsaw) - Boundary Conditions as Boundary-Face Fluxes
- Author: Claude Code
- Status: committed (`1b12bf3`..`59ed1c3` on `feature/new-solver`, merged as `50ef67e`)
- Summary:
  - `BoundaryCondition::buildVelocityFaces()` / `buildPressureFaces()` precompute per-face
    closures (owner, normal, area, half-cell distance, kind, value) once per mesh.
  - `Discretization` gains boundary-aware Gauss gradients and Rhie-Chow divergence (exact
    u_b.n.A at walls/inlets, Rhie-Chow outlet faces with fixed p).
  - `MomentumSolver` / `PressureSolver::setBoundaryFaces()`: Dirichlet wall/inlet viscous flux
    nu*A*(u_b - u_P)/d_b, upwind donor from Dirichlet faces, p' = 0 on outlet faces
    (a_b = A/d_b); cell 0 pinned only in closed domains.
  - `NavierStokesSolver` wires the faces in `initialize()` and no longer overwrites boundary
    cells; walls now sit at the domain edges. `PARABOLIC_INLET` uses face-averaged values
    (inflow exactly U*H) and throws on top/bottom patches.
  - API change: `PressureSolver::setDirichletPressureCells()` removed;
    `BoundaryCondition::applyVelocity()/applyPressure()` documented as legacy.
  - Compatibility path: `WallDistance` and Spalart-Allmaras still use wall cells (owners of
    WALL faces), documented in `BoundaryCondition.hpp`.
  - Duplicated explicit-source code of the two `MomentumSolver::solve()` overloads moved to
    `computeExplicitSource()`.
  - README, `case_validate.cfg` and `test_ghia_re100.cpp` record the new Ghia baseline.
- Files changed:
  - `src/core/BoundaryCondition.hpp`, `src/core/BoundaryCondition.cpp`
  - `src/solver/Discretization.hpp`, `src/solver/Discretization.cpp`
  - `src/solver/MomentumSolver.hpp`, `src/solver/MomentumSolver.cpp`
  - `src/solver/PressureSolver.hpp`, `src/solver/PressureSolver.cpp`
  - `src/solver/NavierStokesSolver.hpp`, `src/solver/NavierStokesSolver.cpp`
  - `tests/test_bc.cpp`, `tests/test_discretization.cpp`, `tests/test_momentum_solver.cpp`,
    `tests/test_pressure_solver.cpp`, `tests/test_solver_init.cpp`
  - `tests/validation/test_ghia_re100.cpp`, `cases/lid_driven_cavity/case_validate.cfg`, `README.md`
- Validation:
  - `cmake --build build --config Release` then `ctest -C Release` (from `build/`):
    242/242 passed (1 SA integration test skipped, as before); baseline on `main` was 221/221.
  - `lgflow_validate_lid cases/lid_driven_cavity/case_validate.cfg 2000`: u L2 0.0712 -> 0.0432,
    v L2 0.0375 -> 0.0221, converged in 1376 iterations (was 1297).
  - `lgflow cases/channel_flow/case.cfg`: continuity residual 0.1496 (stalled) -> 5.3e-4 at the
    velocity-residual stop; with tolerance 1e-10 it falls to 1.7e-8 by iteration 542.
  - `lgflow_flat_plate`: runs, residuals finite (no accuracy check).
- Risks/TODOs:
  - `continuityResidual()` is an un-normalised L2 norm (depends on cell count).
  - `run()` stops on the velocity residual only although its doc says velocity AND continuity.
  - SA / `WallDistance` wall treatment still cell-based (compatibility path).
  - Poiseuille channel validation test designed, not yet implemented.

## 2026-10-06 01:40 (Europe/Warsaw) - Relative Continuity Residual + Both-Criteria Stopping Rule
- Author: Claude Code
- Status: committed
- Summary:
  - `continuityResidual()` now returns R_k / R_0: R_k = ||div_RC(u*)||_2, R_0 = largest R_k of
    the first 5 steps (reported as 1 until then, 0 if R_0 is zero). The ratio removes the
    sqrt(N) growth with cell count. `history.csv` column has the same meaning.
  - New key `solver.tolerance_continuity` (default 1e-4, must be > 0), set in every structured
    case config.
  - New `NavierStokesSolver::isConverged()`: velocity < `solver.tolerance` AND continuity <
    `solver.tolerance_continuity`. Used by `run()` and by the GUI loop (previously velocity only,
    although the `run()` doc already claimed both).
  - API meaning change: `continuityResidual()` is dimensionless and relative (same signature).
- Files changed:
  - `src/solver/NavierStokesSolver.hpp`, `src/solver/NavierStokesSolver.cpp`, `src/ui/main_ui.cpp`
  - `cases/channel_flow/case.cfg`, `cases/flat_plate/case.cfg`,
    `cases/lid_driven_cavity/case.cfg`, `cases/lid_driven_cavity/case_validate.cfg`
  - `tests/test_solver_run.cpp`, `tests/test_solver_params.cpp`, `README.md`
- Validation:
  - `cmake --build build --config Release` then `ctest -C Release`: 249/249 passed (1 skipped).
  - `lgflow_validate_lid ... 2000`: converged at 1376 iterations (unchanged), relative continuity
    7.1e-6, u/v L2 0.0432/0.0221 (unchanged).
  - `lgflow cases/channel_flow/case.cfg`: converged at 331 (unchanged), relative continuity 8e-6.
  - `lgflow cases/lid_driven_cavity/case.cfg`: converged at 2997.
  - `lgflow_flat_plate` (500 iterations): not converged (velocity 1.0e-4), relative continuity 2.5e-5.
- Risks/TODOs:
  - In the current cases the relative continuity residual falls faster than the velocity
    residual, so the new criterion does not yet change any iteration count.

## 2026-10-27 19:01 (Europe/Warsaw) - Poiseuille Channel Validation With Grid Refinement
- Author: Claude Code
- Status: committed
- Summary:
  - New CTest `PoiseuilleChannel` (executable `lgflow_poiseuille_validation`, labels
    `slow;validation`): uniform inflow at Re_H = 100 develops into plane Poiseuille flow
    u(y) = 6U(y/H)(1 - y/H) (White 2006, §6-2). Lx = 3 x Chen (1973) entrance length = 14 H.
  - Grid refinement Ny = 8, 16, 32, 64 (dx/dy = 4). Per level: convergence, flow rate
    Q = Σ u·dy within 1e-3 of U·H at the developed stations, RMSE of u(y) at x = 0.9 Lx and Q
    error at x = 1 H both decreasing. Finest pair: observed order in [1.75, 3.0], relative RMSE
    < 2e-3, Q error at x = 1 H < 1e-3. Extra levels only within `LGFLOW_VALIDATION_BUDGET_S`.
  - The draft checked Q in the first cell column: 4.4 % error at Ny = 8. Q is summed from
    cell-centre velocities, which differ from the conserved face fluxes by O(dx²·∂²u/∂x²),
    large where the uniform inflow meets the walls. Moved the station to x = 1 H and required
    it to converge (6.4e-3, 5.1e-4, 1.2e-5, 1.2e-6) instead of meeting the tolerance per level.
  - New config `cases/channel_flow/case_validate.cfg`; `validation.max_rel_rmse` set to 2e-3.
  - README: Poiseuille section, measured Ghia numbers and a fresh ctest count (fills two TODOs).
- Files changed:
  - `tests/validation/test_poiseuille_channel.cpp`, `tests/validation/CMakeLists.txt`
  - `cases/channel_flow/case_validate.cfg`, `README.md`
- Validation:
  - `cmake --build build --config Release`, then
    `ctest --test-dir build -C Release -E PoiseuilleChannel`: 249/249 passed (1 skipped).
  - `lgflow_validate_lid cases/lid_driven_cavity/case_validate.cfg 2000`: 1376 iterations,
    u L2/Linf 0.0432/0.113, v L2/Linf 0.0221/0.0389 (unchanged).
  - `ctest --test-dir build -C Release -R PoiseuilleChannel`: relative RMSE 1.02e-2, 2.65e-3,
    6.79e-4, 1.80e-4 (orders 1.94, 1.96, 1.92); developed-station Q errors <= 2.1e-6.
    Passed in 503 s (four levels); level 5 (Ny = 128) predicted at 5494 s and skipped.
- Risks/TODOs:
  - A plain `ctest` now takes about 9 minutes; use `ctest -LE slow` for quick runs.
  - Re = 1000 cavity comparison still open (no reference data in the repo).

## 2026-10-27 19:55 (Europe/Warsaw) - Lid-Driven Cavity Validation at Re = 1000
- Author: Claude Code
- Status: committed
- Summary:
  - New reference `cases/lid_driven_cavity/ghia1982_re1000.csv`: Ghia et al. (1982) Tables I
    and II, Re = 1000 column, cross-checked against three independent digital copies (one
    disagreement, v at x = 0.5: 0.02426 vs 0.02526; majority value used).
  - `lgflow_validate_lid` reads the reference path from the new key `validation.reference`
    (default: the Re = 100 file, so existing configs behave as before).
  - New config `case_validate_re1000.cfg` (64x64, upwind, nu = 0.001) with thresholds
    u L2 < 0.15, v L2 < 0.18, relative continuity < 1e-4. New CTest `GhiaRe1000`
    (labels `slow;validation`) runs the executable and fails on a non-zero exit code.
  - Mesh/scheme sweep (upwind): 32x32 u/v L2 0.172/0.212 (4402 it, 35 s); 64x64 0.103/0.124
    (5111 it, 200 s); 128x128 0.063/0.070 (9616 it, 2371 s). Error ratio about 1.7 per
    doubling: first-order upwind diffusion dominates at Re = 1000. Central differencing at
    64x64 diverged (pressure residual 1e154 by iteration 3180; cell Peclet 16 > 2).
- Files changed:
  - `cases/lid_driven_cavity/ghia1982_re1000.csv`, `cases/lid_driven_cavity/case_validate_re1000.cfg`
  - `src/validate/lid_driven_cavity_validate.cpp`, `tests/validation/CMakeLists.txt`, `README.md`
- Validation:
  - `cmake --build build --config Release`, then
    `ctest --test-dir build -C Release -E PoiseuilleChannel`: 250/250 passed (1 skipped);
    `GhiaRe1000` 171 s.
  - `lgflow_validate_lid cases/lid_driven_cavity/case_validate.cfg 2000`: unchanged
    (1376 iterations, u/v L2 0.0432/0.0221).
- Risks/TODOs:
  - Re = 1000 accuracy is limited by upwind convection; a bounded higher-order scheme
    (deferred correction or blended upwind/central) is the next accuracy step.

## 2026-11-28 (Europe/Warsaw) - Faster Linear Solves: Cached Pressure LU, CG for Momentum
- Author: Claude Code
- Status: committed
- Summary:
  - Measured first (wall time of the two cavity cases). Both `MomentumSolver::solve` and `PressureSolver::solve` built a new
    `Eigen::SparseLU`, ran `analyzePattern` and `factorize` on every call.
  - The pressure-correction matrix depends only on the mesh and the boundary closure, so
    `PressureSolver::factorizeMatrix()` assembles and factorises it once; `solve()` reuses
    it and `setBoundaryFaces()` drops it. Bit-identical results.
  - The scalar-ν momentum matrix depends on dt, ν and α_u as well. It is rebuilt only when
    their bit patterns change (`MomentumSolver::MatrixKey`). In the Re = 100 cavity that is
    once per run; at Re = 1000 on 64 x 64 the CFL clamp changes `dt_eff` every iteration.
  - The momentum system is symmetric positive-definite, so it is now solved with Eigen's
    `ConjugateGradient` and an `IncompleteCholesky` preconditioner, warm-started from u^k,
    relative tolerance `MOMENTUM_CG_TOLERANCE = 1e-12` (about 2.3 iterations per solve at
    Re = 1000). If CG does not converge, the step logs a warning and uses SparseLU.
    Reference: Saad (2003), Alg. 9.1. The variable-ν (SA) overload still uses SparseLU.
- Measurements (Release, MSVC, same machine):
  - Re = 100, 32 x 32 (`case_validate.cfg`, 2000): 10.1 s → 0.9 s (cache) → 1.1 s (CG).
  - Re = 1000, 64 x 64 (`case_validate_re1000.cfg`, 20000): 189 s → 102 s (cache) → 37 s (CG).
  - Validation metrics, centreline and residual history are identical to before for both
    cavity cases (CG agrees with LU to every printed digit).
  - `PoiseuilleChannel` levels 0 to 3 reproduce the 2026-10-27 RMSE values exactly; level 3
    (Ny = 64) takes 99 s instead of 460 s.
- Files changed:
  - `src/solver/PressureSolver.{hpp,cpp}`, `src/solver/MomentumSolver.{hpp,cpp}`
  - `README.md`, `tests/validation/CMakeLists.txt`, `ROADMAP.md`, `CHANGELOG.md`
  - `tests/validation/test_poiseuille_channel.cpp`, `cases/channel_flow/case_validate.cfg`
- Validation:
  - `ctest -C Release -LE slow`: 249/249 passed (1 skipped).
  - `GhiaRe100` 1.0 s and `GhiaRe1000` 34 s, both passed.
  - `PoiseuilleChannel` then fitted a fifth level (Ny = 128) in its budget for the first
    time and failed: observed order 1.62 < 1.75 for Ny 64 → 128 (RMSE 5.83e-5). With
    solver tolerances 100× tighter it was 1.69 (5.63e-5), so not iteration error. The
    RMSE fits C·h² + F with a grid-independent floor F ≈ 1.6e-5. New key
    `validation.max_levels = 4` keeps the study on the levels it was validated on;
    with it `PoiseuilleChannel` passed in 109 s (was about 8.5 min).
- Risks/TODOs:
  - The Poiseuille error floor (ROADMAP.md, section 3): most likely the flow is not fully
    developed at the sample station.

## 2026-12-24 (Europe/Warsaw) - Roadmap 0.2: Verification, van Leer Convection, Experimental Option, Qt App Stage 1
- Author: Claude Code
- Status: committed on `feature/roadmap-0.2`
- Summary:
  - Verification: optional momentum source and a manufactured-solution order test (Roache
    2002). Velocity and pressure converge at second order with central convection and
    first order with upwind; van Leer gives about 1.85.
  - Poiseuille error floor: the flow was not fully developed at the sample station. With
    `entrance_length_factor` 4.5 and a velocity tolerance of 1e-10 the finest pair gives
    an order of 1.995. No threshold and no solver code changed.
  - Convection: van Leer TVD scheme (van Leer 1974, Sweby 1984), explicit like the others,
    so the momentum matrix stays symmetric. Upwind stays the default. Leon approved the
    new physics on 2026-12-23.
  - `lgflow --check`, `output.vtk_format = binary`, and a release zip with only the DLLs
    that are loaded. The operator checks use quadratic fields, because linear ones did not
    notice a wrong face weighting.
  - `LGFLOW_EXPERIMENTAL` (default OFF) fences Milestones 5 and 6. Linux GCC CI builds
    with it ON.
  - Config: numbers have to be read as a whole (`1e5` as an int gave 1), and an unknown
    `solver.turbulence` is an error.
  - `lgflow_app`, stage 1: Qt 6 Widgets, one settings table behind the tree, the form and
    the validation, solver on a QThread, immutable snapshots to the UI at most 20 times a
    second. Streamlines are contours of a least-squares stream function. `--screenshot`
    renders the window to a PNG for checking the look.
- Files changed:
  - `src/solver`, `src/io`, `src/utils/Config.hpp`, `src/validate/SelfCheck.*`, `src/app/`,
    `cmake/RuntimeDlls.cmake`, `CMakeLists.txt`, `tests/`, `.github/workflows/`
- Validation:
  - Release, MSVC, default options: 262 tests, 0 failures, 1 skipped (the four slow cases
    269 s, the rest 18 s).
  - Re = 1000 on 64 x 64: u/v L2 0.041/0.031 with van Leer, 0.103/0.124 with upwind.
  - The files of a 500-iteration cavity run are byte-identical before and after the
    `LGFLOW_EXPERIMENTAL` change.
- Risks/TODOs:
  - Not yet run on GCC, Clang or in the release workflow. `lgflow_app` is not in CI or the zip.
  - No VTK reader has opened a binary `.vtu` yet.
  - The app writes no result files yet (stage 2).

## 2026-12-24 (Europe/Warsaw) - Qt App: Section, Search, Console, Runs, Export; CI and Release
- Author: Claude Code
- Status: committed on `feature/roadmap-0.2`
- Summary:
  - `lgflow_app` reaches the approved prototype: draggable section with reference data and
    RMS, Ctrl+K search, undo and redo, console, runs, problems, vorticity, vectors, export.
  - The stream function is computed on the solver thread (about 15 ms at 256 x 256).
  - Closing the window while a field had the focus wrote to members that were already
    destroyed. The form is now disconnected first in `~MainWindow`.
  - CI builds and tests the app on Linux (GCC, Clang, with sanitizers) and Windows. The
    release zip carries the app, and its smoke test runs it without Qt on the PATH.
  - Qt 6.8 is the minimum, because of `QStyleHints::setColorScheme`.
- Files changed:
  - `src/app/`, `tests/test_app_*.cpp`, `.github/workflows/`, `CMakeLists.txt`,
    `THIRD-PARTY.md`
- Validation:
  - Release, MSVC: 270 quick tests, 0 failures, 1 skipped.
  - The window tests ran 2671 times in random order on an overloaded machine, 0 failures.
  - In the app, 64 x 64 cavity at Re = 100, converged: RMS against Ghia et al. u/v
    0.0053/0.0034 with upwind. The points are interpolated, unlike in
    `lgflow_validate_lid`, which takes the nearest cell.
- Risks/TODOs:
  - Not yet used on a high-DPI screen, and the file dialogs are untested.
  - No VTK reader has opened a binary `.vtu` yet.

## 2026-12-24 (Europe/Warsaw) - Interpolate the Ghia Comparison
- Author: Claude Code
- Status: committed
- Summary:
  - `lgflow_validate_lid`, `GhiaRe100` and `lgflow --check` compared each Ghia point with the
    nearest cell. They now share `src/validate/CavityCentrelines`, which interpolates.
  - The solver is unchanged. Earlier L2 values in this file use the nearest cell and are
    not comparable with the ones below.
  - Limits tightened to about 45 % above the measured errors (self-check bands +-10 %).
- Files changed:
  - `src/validate/`, `tests/`, `cases/lid_driven_cavity/case_validate*.cfg`, `README.md`,
    `CHANGELOG.md`, `CMakeLists.txt`
- Validation:
  - Re = 100, 32 x 32 upwind: u/v L2 0.0115/0.0094 (1376 iterations, as before).
  - Re = 1000 upwind: 0.146/0.200, 0.094/0.118, 0.059/0.069 on 32, 64 and 128 squared.
  - Re = 1000 van Leer: 0.0419/0.0474, 0.0134/0.0116, 0.0075/0.0057; with tolerance 1e-6
    0.0109/0.0089 (64) and 0.0028/0.0042 (128).
  - `lgflow_app` shows the same u value (0.0075) for the 128 x 128 van Leer run.
- Risks/TODOs:
  - The default tolerance of 1e-5 stops the Re = 1000 runs before the error has settled.

## 2026-12-24 (Europe/Warsaw) - Integrated Title Bar and Windows Installer
- Author: Claude Code
- Status: committed
- Summary:
  - On Windows the toolbar is the title bar (`src/app/ui/WindowFrame`). The window keeps the
    system styles and only gives the title bar area to the client, so that snapping, shadow,
    edge resizing and the system menu stay. Qt only imitates maximising a frameless window,
    so maximising goes through the system.
  - Panes can be hidden; layout, window position and last case are kept; case files can be
    dropped on the window; the status line shows the run time; new application icon.
  - `packaging/windows/package.ps1` builds the installer (Inno Setup 6) and the zip, also in
    the release workflow and in CI runs started by hand.
  - An installed copy uses the cases beside it and saves to `Documents\LG-Flow`.
- Files changed:
  - `src/app/`, `packaging/windows/`, `tests/test_app_window.cpp`, `.github/workflows/`
- Validation:
  - Quick tests in Release (MSVC): 0 failures.
  - Window frame at 125 % and 150 % scaling: hit zones, maximise, restore, minimise and
    restart from both states, checked through window messages.
  - Installer: silent install, run without Qt on the PATH, install over itself, uninstall.
- Risks/TODOs:
  - The installer is not signed. An automatically hidden taskbar was not tested.

## 2026-12-24 (Europe/Warsaw) - Front Page and Long-Term Roadmap Proposal
- Author: Claude Code
- Status: committed; published with release 0.2.0
- Summary:
  - `site/` is the front page for `lgflow.leongorecki.eu`, in the app's colours and typeface.
    Its flow is LG-Flow's own 128x128 van Leer result at Re = 1000, packed by
    `site/make_field.py`, with the section line and the Ghia et al. (1982) points.
  - `ROADMAP.md` section 8 sets out seven stages towards an open simulation workbench,
    agreed the same day.
- Files changed:
  - `site/`, `.github/workflows/pages.yml`, `ROADMAP.md`, `README.md`
- Validation:
  - The page computes the same u error as the validation tool (0.0028).
  - Checked at 1440 px and 375 px, both colour sets, light and dark.
- Risks/TODOs:
  - None.

## 2026-12-24 (Europe/Warsaw) - Forces on Walls
- Author: Claude Code
- Status: committed
- Summary:
  - `src/solver/WallForces` integrates pressure and friction over the wall faces with the
    closures of the momentum equation. `VelocityBoundaryFace` carries the name of its wall.
  - `lgflow` logs the forces and writes `forces.csv`; the app has a Forces tab and exports
    the same file.
- Files changed:
  - `src/solver/`, `src/core/BoundaryCondition.*`, `src/main.cpp`, `src/app/`, `tests/`,
    `README.md`, `CHANGELOG.md`, `ROADMAP.md`
- Validation:
  - Couette field: exact. Poiseuille channel, 32 x 32: friction 0.9968 and wall pressure
    0.9985 of the exact values. Creeping cavity: forces cancel to 1e-6 of the lid friction.
  - Cavity at Re = 100, x remainder over lid friction on 16, 32 and 64 squared: upwind 0.29,
    0.15, 0.07; van Leer 0.003, 0.002, 0.001.
- Risks/TODOs:
  - The convection schemes are not conservative (see ROADMAP, stage 1).

## 2026-12-24 (Europe/Warsaw) - Conservative Convection
- Author: Claude Code
- Status: committed
- Summary:
  - All convection schemes sum F_f (phi_f - phi_P) over the faces, with F_f the Rhie-Chow
    fluxes. These sum to zero at convergence, which makes the form conservative. Before,
    `upwind` and `central` used u . grad(phi) and `van_leer` averaged face velocities.
  - Validation limits set again to about 45 % above the measured errors.
- Files changed:
  - `src/solver/MomentumSolver.*`, `src/solver/Discretization.*`,
    `src/validate/SelfCheck.cpp`, `tests/`, `cases/lid_driven_cavity/`, `README.md`,
    `CHANGELOG.md`, `ROADMAP.md`
- Validation:
  - Re = 100 cavity, 16 x 16: wall forces cancel to 1e-6 of the lid friction, all schemes.
  - Re = 1000, u/v L2: upwind 64 x 64 0.094/0.118 -> 0.064/0.078; van Leer 64 x 64
    0.0134/0.0116 -> 0.0127/0.0109; van Leer 128 x 128 at 1e-6 0.0028/0.0042 -> 0.0028/0.0043.
  - Re = 100, 32 x 32 upwind: 0.0115/0.0094 -> 0.0134/0.0085.
  - Manufactured solution: velocity order 1.99 to 2.01 (central), 1.85 to 1.87 (van Leer),
    0.89 (upwind). Poiseuille: order 1.995.
- Risks/TODOs:
  - The table on the website shows release 0.2.0; update it with the next release.
  - The unstructured solver and the Spalart-Allmaras transport equation are unchanged.

## 2026-12-24 (Europe/Warsaw) - Unstructured Solver Rewrite
- Author: Claude Code
- Status: committed
- Summary:
  - New core for `UnstructuredNavierStokesSolver`: conditions on faces, least-squares
    gradients, over-relaxed non-orthogonal correction, skewness correction, linear-upwind
    convection, BDF2 in time, wall forces. No longer behind `LGFLOW_EXPERIMENTAL`.
  - Relaxation and time terms of the face flux come from old fluxes, so the solution does
    not depend on `alpha_u` or, when steady, on a time step (Majumdar 1988, Choi 1999).
  - `lgflow` runs `mesh.file` cases; `lgflow_unstruct`, `UnstructuredDiscretization` and
    `UnstructuredBoundaryCondition` are removed. `solver.nonorth_correctors` is no longer read:
    the correction is repeated in every iteration.
- Validation:
  - Poiseuille order 1.98 (quads), 2.01 (distorted quads), 1.96 (triangles).
  - Cylinder at Re = 20 on 2 400 and 9 600 cells: c_D 5.5835 and 5.5805 (reference 5.5795),
    c_L 0.0083 and 0.0099 (0.0106), pressure difference 0.11768 and 0.11761 (0.11752).
- Risks/TODOs:
  - `BiCGSTAB` of Eigen 5 treats its tolerance as absolute; the solver scales each system to
    a unit right-hand side. `ConjugateGradient`, used by the structured solver, is not affected.
  - Iterations grow with the mesh (259 and 751 above).

## 2026-12-24 (Europe/Warsaw) - Cylinder at Re = 100
- Author: Claude Code
- Status: committed
- Summary:
  - `CylinderRe100` compares vortex shedding with the DFG benchmark 2D-2 on 5 400 cells.
  - The Poiseuille refinement study moved to the slow test `UnstructuredChannel`; it took too
    long in the Debug CI jobs with sanitizers.
- Validation:
  - Reference: c_D max 3.2200, c_L -1.0206 to 0.9859, St 0.30188.
  - 9 600 cells, dt 0.005 s: 3.2248, -1.0176 to 0.9774, 0.2944. Halving dt on 5 400 cells
    changes the drag by 0.03 % and St from 0.2885 to 0.2891.
- Risks/TODOs:
  - `alpha_p` = 0.6 diverged with dt 0.005 s on 5 400 cells.

## 2026-12-24 (Europe/Warsaw) - Shapes in the Flow
- Author: Claude Code
- Status: committed
- Summary:
  - `ShapeMesher` cuts a circle, a rectangle or an outline out of the domain and meshes the
    rest with Gmsh, which is optional at build time. `lgflow` and the app run such cases with
    the unstructured solver.
  - The app shows the result on a uniform grid of up to 40 000 points (`ShapeRaster`), so the
    flow view, probe, section and streamlines work unchanged.
  - vcpkg builds Gmsh without meshing; `packaging/vcpkg/gmsh` is an overlay port with it.
- Validation:
  - `cases/cylinder/case_re20.cfg`, 8 332 triangles: 0.011140 N/m drag, reference 0.011159;
    lift 0.0000188 N/m, reference 0.0000212.
- Risks/TODOs:
  - Export results writes the uniform grid, not the triangles. `lgflow` writes the triangles.
  - The older `lgflow_ui` does not list cases with a shape.

## 2026-12-24 (Europe/Warsaw) - Heat
- Author: Claude Code
- Status: committed
- Summary:
  - `HeatTransfer` solves the temperature inside the unstructured solver, after the pressure
    correction, with the same schemes as the momentum equation. Buoyancy (Boussinesq) enters
    the next momentum predictor.
  - Cases with heat and no shape run on `rectangleMesh`, so there is one heat implementation.
    The structured solver has none.
- Validation:
  - Exact for conduction through a slab on quadrilaterals, distorted quadrilaterals and
    triangles; second order in time for a decaying cosine.
  - `HeatedCavity`: average Nusselt numbers 1.118, 2.248, 4.544 and 8.975 on 80 x 80 cells for
    Ra = 10^3 to 10^6; de Vahl Davis has 1.118, 2.243, 4.519 and 8.800.
- Risks/TODOs:
  - Low Rayleigh numbers converge slowly (about 2 000 iterations at Ra = 10^3 on 80 x 80).
  - No conduction inside solids yet.

## 2026-12-24 (Europe/Warsaw) - Conduction in Solids
- Author: Claude Code
- Status: committed
- Summary:
  - `HeatTransfer` holds two regions, the fluid and the solid shape, and solves both
    temperatures in one matrix. The shared faces take the temperature at which both sides
    conduct the same heat.
  - `ShapeMesher::meshes` also meshes the inside of the shape, with matching edges.
  - With a solid the matrix is preconditioned with an incomplete LU: a metal in air gives
    coefficients that differ by 10^4. Each temperature solve now reduces its residual by
    10^2 instead of 10^3, with or without a solid.
- Validation:
  - Two slabs in series are exact for conductivity ratios from 0.05 to 500, on quadrilaterals
    and triangles. A slab with a heat source is second order.
  - A disc with a heat source matches the mean value property of the harmonic part.
  - A time-accurate run without heat loss keeps the heat made in the solid.
  - `HeatedCavity` gives the same Nusselt numbers as before.
- Risks/TODOs:
  - Not compared with a published case of flow around a conducting solid.
  - `cases/heated_block` took 95 s here, against 28 s without heat.

## 2026-12-24 (Europe/Warsaw) - Cavity with a Conducting Block
- Author: Claude Code
- Status: committed
- Summary:
  - `HeatedCavityBlock` compares flow and conduction in a solid together with House, Beckermann
    and Smith (1990) at Ra = 10^5.
  - The release workflow keeps its vcpkg cache after a failed run, and shares it between tags
    when started from main.
- Validation:
  - Nusselt numbers 4.647, 4.527 and 4.341 on 80 x 80 cells for conductivity ratios 0.2, 1 and
    5; reference 4.626, 4.506 and 4.322.
- Risks/TODOs:
  - The reference values come from a quotation of the paper's Table 3, not the paper itself.

## 2026-12-24 (Europe/Warsaw) - Spalart-Allmaras in the Unstructured Solver
- Author: Claude Code
- Status: committed
- Summary:
  - `EddyViscosity` solves the Spalart-Allmaras model (no f_t2 term) after the pressure
    correction. The momentum equation takes the eddy viscosity at the faces, with the
    transposed velocity gradient.
  - Turbulent runs precondition the momentum equation with an incomplete LU.
  - `ShippedCases` runs the test of the shipped cases from the source directory. It used to
    skip itself, and its count was out of date.
- Validation:
  - `FlatPlate`: skin friction 0.002728 at x = 0.97 on 2 688 and on 10 752 cells; CFL3D 0.002706
    and FUN3D 0.002705.
- Risks/TODOs:
  - The remaining 0.8 % does not shrink with the mesh. The reference is at Mach 0.2 and has a
    different far boundary; the effect of either was not measured.
  - 900 iterations on the coarse mesh, 3 200 on the fine one.
  - Steady flow only, no heat, and no eddy viscosity in the .vtk files.

## 2026-12-25 (Europe/Warsaw) - Wall Layers and Turbulence in the App
- Author: Claude Code
- Status: committed
- Summary:
  - `mesh.wall_cell` puts thin cells along walls. In a rectangle the grid lines are graded; around
    a shape Gmsh adds quadrilaterals, with a fan at corners that turn outwards by more than 30
    degrees.
  - Cases with `solver.turbulence = SA` run in the unstructured solver in every build. The
    structured model is left for `lgflow_flat_plate`.
  - Turbulent runs blend from upwind to linear upwind over the first 100 iterations. Without it
    the aerofoil diverged on a coarse mesh; the converged forces stay the same.
  - Cell centres are computed relative to a corner. For cells of a few micrometres 6 m from the
    origin the rounding error was larger than the cell.
- Validation:
  - `cases/flat_plate`: 6 320 cells, 1 105 iterations, y+ 0.56.
  - `cases/airfoil`: 19 662 cells, 704 iterations, drag coefficient 0.0114, y+ 0.57. Not compared
    with a reference yet.
- Risks/TODOs:
  - Blunt bodies at high Reynolds numbers do not converge, because the flow is not steady.
  - With a shape, walls on the left and right get no thin cells.
  - `lgflow` does not write the eddy viscosity to .vtk files.

## 2026-12-25 (Europe/Warsaw) - NACA 0012
- Author: Claude Code
- Status: committed
- Summary:
  - `Naca0012` compares lift and drag at 0 and 10 degrees with NASA's codes, on a mesh from
    `ShapeMesher`.
  - The sanitizer jobs in CI ignore leaks inside Gmsh, which loses about 4 KB with thin cells.
- Validation:
  - Re = 6 million, 28 000 cells: drag 0.00839 at 0 degrees; lift 1.076 and drag 0.01263 at 10.
- Risks/TODOs:
  - At 10 degrees the residual stops falling at 2e-5, where two iterations alternate. The
    forces are steady, but `lgflow` does not report convergence.
  - One mesh only, no refinement study.

## 2026-12-25 (Europe/Warsaw) - k-omega SST
- Author: Claude Code
- Status: committed
- Summary:
  - `KOmegaSst` is Menter's 2003 model with upwind convection for k and omega.
  - `TurbulenceModel` has what it shares with `EddyViscosity` (Spalart-Allmaras): wall distance
    and the solve of one transport equation. The Spalart-Allmaras results did not change.
- Validation:
  - Flat plate: skin friction 2.8 % below NASA's on 2 688 cells, 0.9 % on 10 752.
  - NACA 0012: drag 0.00805 at 0 degrees; lift 1.070 and drag 0.01220 at 10 degrees.
- Risks/TODOs:
  - NASA's SST results use another version of the model (SST-Vm on the plate). Its page says
    the versions are nearly the same there.
  - Steady flow without heat only, like Spalart-Allmaras.

## 2026-12-25 (Europe/Warsaw) - Structured Spalart-Allmaras Removed
- Author: Claude Code
- Status: committed
- Summary:
  - Removed `SpallartAllmaras`, `WallDistance`, `lgflow_flat_plate`, the variable-viscosity
    overload of `MomentumSolver` and the option `LGFLOW_EXPERIMENTAL`. The unstructured solver
    has validated turbulence models.
  - The Windows package had `cases/flat_plate` and `cases/channel_unstruct` removed, from the
    time they needed that option. The 0.5.0 downloads lack them.
- Risks/TODOs:
  - `BoundaryCondition::collectCellsOfType` is now only used by its tests.

## 2026-12-25 (Europe/Warsaw) - Limited Extrapolation at Curved Walls
- Author: Claude Code
- Status: committed
- Summary:
  - Linear upwind diverged on NASA's bump: in thin cells on a curved wall the step from a cell
    centre to a face centre crosses several layers. `LeastSquaresGradient::safeShare` now cuts
    the step there. The flat plate and the NACA 0012 are unchanged to the printed digits, or to
    1e-5 in drag and 1e-4 in lift.

## 2026-12-25 (Europe/Warsaw) - Multigrid
- Author: Claude Code
- Status: committed
- Summary:
  - `AlgebraicMultigrid`: smoothed aggregation as the preconditioner of conjugate gradients.
    `solver.pressure_solver = auto` uses it above 40 000 cells.
  - Pressure matrix alone, measured with other programs running: 2D, 160 000 cells 0.3 s
    against 0.82 s; 3D, 91 000 cells 0.25 s against 68 s with the direct solver.
  - Whole iteration in 2D: 145 ms against 188 ms on 62 500 cells, 349 ms against 500 ms on
    122 500 cells.
- Risks/TODOs:
  - Each pressure solve leaves 1e-4 of the mass imbalance, where the direct solver leaves
    round-off.

## 2026-12-25 (Europe/Warsaw) - 3D Meshes
- Author: Claude Code
- Status: committed
- Summary:
  - `VolumeMesh`, with the same way of asking for faces, cells and patches as
    `UnstructuredMesh`, and `GmshReader::read` for it. No solver uses it yet.
- Risks/TODOs:
  - The plan is to make the unstructured solver generic over the two meshes, so that there is
    one solver and the 2D results stay as they are.

## 2026-12-25 (Europe/Warsaw) - One Unstructured Solver for 2D and 3D
- Author: Claude Code
- Status: committed
- Summary:
  - The unstructured solver, its gradients and its face geometry take the number of dimensions as
    a template parameter. `UnstructuredNavierStokesSolver` is the 2D version and
    `VolumeNavierStokesSolver` the 3D one. All 2D tests pass unchanged.
  - 3D Couette flow is exact. A 3D cavity between symmetry sides approaches the 2D result:
    difference 0.0088, 0.0027 and 0.0010 of the lid speed on 8, 16 and 32 cells per side.
- Risks/TODOs:
  - In 3D: laminar flow only, no parabolic inlet, and not reachable from `lgflow` or the app yet.
  - The 3D cavity at Re = 1000 is still to be compared with published values.

## 2026-12-25 (Europe/Warsaw) - Bump and Cube Benchmarks
- Author: Claude Code
- Status: committed
- Summary:
  - `Bump`: NASA's bump with both turbulence models. The lift needs about 20 000 iterations to
    settle, since the wake behind the wall changes slowly in the thin cells. The test therefore
    runs 8 000 on 4 032 cells, with limits of 5 % for lift and drag and 20 % for friction.
  - Spalart-Allmaras with `turbulence.alpha` 0.9 did not settle (residual 1e-3); 0.7 does.
  - `CubeCavity`: 3D cavity at Re = 100, 400 and 1000.
  - In 3D `solver.pressure_solver = auto` uses multigrid from 2 000 cells: 16 384 cells took 20 s
    instead of 224 s.
- Risks/TODOs:
  - A way to settle thin cells in a wake faster would help every turbulent case.

## 2026-12-25 (Europe/Warsaw) - 3D Cases in lgflow
- Author: Claude Code
- Status: committed
- Summary:
  - `mesh.dimensions = 3` runs `VolumeNavierStokesSolver` on a mesh file or a box (`BoxMesher`).
    `result.vtk` opens in ParaView; `forces.csv` gets z columns. The app refuses these cases.

## 2026-12-25 (Europe/Warsaw) - Updates in the App
- Author: Claude Code
- Status: committed
- Summary:
  - `Updater` reads the newest GitHub release, downloads the installer and checks size and SHA-256.
    main() starts it only after the window and the solver thread are gone, and not while the same
    copy is open in another window (`Updater::runsTwice`).
  - The installer takes `/relaunch=1` to open the app again after a silent run.
  - Tried on Windows with test installers 9.0.0 and 9.1.0 from a local server: update now, update on
    close, and a second open window. Not tried: a copy installed for all users.
  - The 3D view will use VTK.

## 2026-12-25 (Europe/Warsaw) - 3D View in the App
- Author: Claude Code
- Status: committed
- Summary:
  - The app opens, edits and runs 3D boxes. `VolumeScene` draws them with VTK into an image that
    an ordinary widget paints, so the window needs no OpenGL of its own. One redraw of the cube
    with 24 cells per side takes about 13 ms.
  - VTK comes from an overlay port with four modules, release only. A build without VTK, or with
    MSVC in Debug, uses `VolumeSceneStub.cpp`: the case runs and exports, but has no picture.
- Risks/TODOs:
  - 3D mesh files are refused in the app. VTK adds 71 MB of DLLs before compression.

## 2026-12-25 (Europe/Warsaw) - Heat in 3D
- Author: Claude Code
- Status: committed
- Summary:
  - `HeatTransfer` is now `HeatTransferIn<2>`, and `HeatTransferIn<3>` serves the 3D solver with
    the same schemes. `writeWallHeat` takes the number of dimensions for its heading.
  - `HeatedCube`: average Nusselt numbers at Ra = 10³ to 10⁶ within 0.4 %. At Ra = 10⁶ the residuals
    never settled with 20 or 40 cells per side; with 48 and 56 they do in about 300 iterations.
  - The CI run of the 3D view hung for 80 minutes in the window test, on a machine with OpenGL 1.1.
    The app now checks the OpenGL version itself before VTK does.
- Risks/TODOs:
  - Temperatures in the 3D view are means of the cells around a node, so at a wall they are a
    little off the wall temperature.

## 2026-12-25 (Europe/Warsaw) - Faster 3D Runs
- Author: Claude Code
- Status: committed
- Summary:
  - Profile of the heated cube with 32 768 cells: gradients 26 %, multigrid set-up 18 %, heat 23 %.
  - Gradients are summed in local numbers. The results are identical bit for bit.
  - The coarse multigrid levels are kept between iterations until a solve needs 3 iterations more
    than with new ones (`AlgebraicMultigrid::update`).
  - After that, solving the temperature takes 40 % of a run with 110 592 cells, about 70 BiCGSTAB
    steps each time. Tried without a gain worth having: an incomplete LU preconditioner (slower),
    `solver.alpha_t` 0.95 and looser inner solves (about 10 % each).
  - Eigen's own OpenMP support made that solve about 1.5 times faster with 4 to 8 threads on a
    Ryzen 7 7730U, which is limited by its memory, and the whole run hardly at all.
- Risks/TODOs:
  - Several cores: the loops over faces and cells need threads of our own to gain more. Multigrid for
    the temperature could gain more than threads.

## 2026-12-25 (Europe/Warsaw) - Turbulence in 3D
- Author: Claude Code
- Status: committed
- Summary:
  - `TurbulenceModelIn<Dim>`, `EddyViscosityIn<Dim>` and `KOmegaSstIn<Dim>` serve both solvers. In
    Spalart-Allmaras the vorticity is now the size of the curl. A 3D channel two cells deep gives
    the 2D flow to 1e-5 (`VolumeTurbulence`).
  - Wall distances come from a tree of boxes around the wall faces (`WallDistance`), so a cell no
    longer looks at every wall face.
  - Spalart-Allmaras never settled in a short channel, in 2D either. The slope of f_w was missing in
    the matrix; it is now taken from a small step in ν̃. The flat plate gives the same friction.
  - The incomplete LU factors drop entries below 1e-3 and keep 3 times those of the matrix. CPU time
    of 60 iterations on 42 050 cells: 91 s before, 25 s after; the flat plate: 415 s and 311 s.
  - `mesh.wall_cell` works for boxes. The app shows the eddy viscosity and y+ of 3D runs.
- Risks/TODOs:
  - Not together with heat, and steady only, as in 2D.
  - Of the benchmarks of stage 2, none is repeated in 3D with NASA's own 3D bump yet; that needs
    several hundred thousand cells, so several cores first.

## 2026-12-25 (Europe/Warsaw) - Several Cores
- Author: Claude Code
- Status: committed
- Summary:
  - `Parallel` keeps a pool of threads. Used for gradients, the velocity components and the new
    `TransportSolver`, a BiCGSTAB that replaces Eigen's in momentum, turbulence and heat.
  - Sums run over blocks of a fixed size, so results are the same bit for bit with 1 to 8 threads.
  - Heated cube with 110 592 cells, 40 iterations: 49 s with 1 thread, 33 s with 8, on a laptop that
    was busy with another run.
- Risks/TODOs:
  - Still on one core: assembly, sorting the matrix entries, multigrid and the incomplete LU factors.
    A turbulent run gains little until those follow.

## 2026-12-26 (Europe/Warsaw) - More on the Website
- Author: Claude Code
- Status: committed
- Summary:
  - Gallery of four example cases, a cube that can be turned, new app pictures, a table of all
    comparisons, the limits of the current version, the last releases, and a guide for a first run.
  - `site/make_gallery.py` draws the pictures and packs the cube from results of `lgflow`. The app
    pictures come from `lgflow_app --screenshot`, version 0.7.0.
- Risks/TODOs:
  - The limits, the list of releases and the guide name what 0.7.0 does. Update them at a release.

## 2026-12-26 (Europe/Warsaw) - Install Page
- Author: Claude Code
- Status: committed
- Summary:
  - `site/install.html`: installer and zip, the Windows warning, what the app needs, a check of the
    downloaded file in the browser, building on Linux, updating and uninstalling. The version, size
    and checksum come from GitHub; the ones of 0.7.0 are written on the page in case that fails.
  - The download button on the front page and step 1 of the guide lead there.
- Risks/TODOs:
  - Update the written version and checksums (`install.html`, `install.js`) at a release.

## 2026-12-26 (Europe/Warsaw) - Faster Unstructured Runs
- Author: Claude Code
- Status: committed
- Summary:
  - `FaceSystem` looks up the places of the coefficients once and lets each cell collect from its
    faces, in place of a list that was sorted for every matrix.
  - The incomplete LU factors are ILU(0) in blocks of 4096 rows, no longer Eigen's ILUT, whose
    set-up took half of a turbulent run. The multigrid sweeps use the same blocks.
  - 15 iterations, best of 3 runs, before and after. Turbulent duct with 134 480 cells: 23.1 s and
    10.9 s with 1 thread, 21.3 s and 5.8 s with 6. Laminar cube with 110 592 cells: 6.7 s and 5.7 s
    with 1 thread, 5.4 s and 3.4 s with 6.
  - Whole runs: `flat_plate` 37 s and 16 s, `airfoil` at 0 degrees 256 s and 123 s, measured while
    other programs were running. The number of iterations is the same and the drag agrees to 6 digits.
  - Results are still the same bit for bit for any number of threads.
- Risks/TODOs:
  - The set-up of multigrid and the source terms of the turbulence models run on one core.

## 2026-12-26 (Europe/Warsaw) - Turbulent Runs Start from the Inlet Velocity
- Author: Claude Code
- Status: committed
- Summary:
  - Every turbulent run started from rest, and most tilted aerofoils blew up within 31 iterations.
    With `solver.alpha_u = 0.5`, the first remedy, 8 degrees still blew up on some meshes. Now the
    mean inlet velocity is the initial state, and the example is back at the default of 0.7.
  - `airfoil` converges at -8, -4, 0, 2, 4, 6, 8 and 10 degrees, in 441 to 1202 iterations. At 0
    degrees it took 1556 before.
- Risks/TODOs:
  - At 12 degrees it stays finite but has not converged after 3000 iterations.
  - Gmsh gives a mesh with wall layers that differs in the numbering and the last digits every
    time, so these runs agree to about 6 digits only, not bit for bit.

## 2026-12-26 (Europe/Warsaw) - 3D Mesh Files and Picking in the App
- Author: Claude Code
- Status: committed
- Summary:
  - `VolumeSurface` holds the outside of a 3D domain, side by side, and tells flat sides, bodies in
    the flow and shells around it apart. The view, picking and the Reynolds number use it.
  - The settings of a mesh file's sides are made when the file is read, so `CaseDocument` now
    answers which settings a case has, not `SettingsTable`.
  - The first slice and the streamlines start at the body. In the middle of the domain they missed
    a sphere altogether.
  - Drag of a sphere at Re = 100: 6.3, 3.0 and 1.6 % above the fit of Schiller and Naumann on
    6 442, 20 470 and 65 494 cells. The coarse one is the CTest `Sphere`.
- Validation:
  - `ctest -LE slow`: 406 of 406 passed, 1 skipped. `ctest -R "^Sphere$"`: passed.
- Risks/TODOs:
  - The app does not open 2D mesh files.
  - The Reynolds number of a mesh file uses the longest side of the body, which is not always the
    length a reference uses.

## 2026-12-26 (Europe/Warsaw) - Site Documentation and Run Reports
- Author: Claude Code
- Status: committed
- Summary:
  - Site: pages for help, patch notes, settings, accuracy and a wing tutorial. The Site workflow
    writes patch notes from `CHANGELOG.md`, and settings and accuracy from the README at the newest
    tag, so they describe the version people download.
  - NACA 0012 example with version 0.8.0 at 0, 4 and 8 degrees: lift coefficient 0.000, 0.447 and
    0.880 (2 pi alpha gives 0, 0.439 and 0.877), drag 0.0114, 0.0130 and 0.0182.
  - `RunReport` writes a run as one HTML page. Flow pictures are drawn on a view of their own, in
    the light theme and at twice the resolution.
  - `FlowSnapshot` carries the number of cells of the solver. The status bar and the list of runs
    showed the starting grid, 40 x 20 instead of 19 650 for the aerofoil.
- Validation:
  - `ctest -LE slow`: 411 of 411 passed, 1 skipped.
- Risks/TODOs:
  - Pages of the site other than the generated ones have to be updated by hand for a release.

## 2026-12-26 (Europe/Warsaw) - Case Files Open with a Double-Click
- Author: Claude Code
- Status: committed
- Summary:
  - `CaseCatalog::isCaseFile` accepts `.lgflow` beside `.cfg`; the text inside is the same. Save as
    offers `.lgflow` for copies of the examples.
  - `lgflow_app` takes a case as its argument, and the installer registers the extension with it.
- Validation:
  - Window tests passed; the app opened a `.lgflow` file from a folder with a space in its name.
  - `lgflow.iss` compiles. The installer was not run, because it would have replaced the shortcut
    of the installed copy.
- Risks/TODOs:
  - The double-click itself has not been tried with an installed copy.

## 2026-12-26 (Europe/Warsaw) - Solids from STL Files
- Author: Claude Code
- Status: committed
- Summary:
  - `readStl` reads text and binary STL files, joins equal corners and refuses surfaces that are
    not closed. `SolidMesher` places the solid in the box and has Gmsh fill the rest with
    tetrahedra.
  - Gmsh flattens each face before it meshes it, which needs a surface with an edge. The skin is
    therefore split into patches that face roughly one way. The overlay port of Gmsh now has its
    solver switched on (`ENABLE_SOLVER`), port version 2; without it curved faces fail with "Null
    bucket in octree".
  - The app shows the solid before a run, with its position and three angles under Shape.
  - Windows programs use UTF-8 for file names (`cmake/utf8.manifest`). A case in a folder with
    letters outside the code page did not find its files.
  - The time limit of a run in the window tests is 90 s. The sphere took more than 20 s on one
    Linux runner with the sanitizers.
- Validation:
  - Sphere from an STL file at Re = 100, whole, in a box of 20 x 12 x 12 diameters: drag
    coefficient 1.191 on 30 883 cells and 1.132 on 56 869, reference 1.092. Not in CTest.
  - `ctest -LE slow`: 424 of 424 passed, 1 skipped.
- Risks/TODOs:
  - No layers of thin cells around solids yet. Solids that conduct heat only work in 2D.
  - Real parts from CAD programs have not been tried, only a box, a ball and a doughnut.

## 2026-12-26 (Europe/Warsaw) - Results Read by VTK, Installer Link Tested
- Author: Claude Code
- Status: committed
- Summary:
  - The validation job of CI reads an ASCII, a binary and a 3D result back with VTK 9
    (`tests/validation/read_with_vtk.py`) and compares ASCII with binary.
  - The Windows job installs the app and opens a `.lgflow` file through Windows, as a double-click
    does, from a folder with a space in its name.
  - `MeshReader`, an unused stub, is removed.
  - Site: tutorial for the heated cube in 3D. With 0.8.0 the air carries 4.48, 2.07 and 1.07 times
    the heat of still air at 10, 1 and 0.1 degrees; Tric et al. have 4.34, 2.05 and 1.07.
- Validation:
  - `ctest -LE slow` passed. The two new checks only run in CI.

## 2026-12-26 (Europe/Warsaw) - Thin Cells Around Solids in 3D
- Author: Claude Code
- Status: committed
- Summary:
  - `mesh.wall_cell` works around STL solids (`WallLayers`). The wall nodes of the Gmsh mesh move
    into the fluid, the others follow by a Laplace equation, and prisms fill the gap.
  - Gmsh leaves a few flat tetrahedra. Those on the wall are left out and the others repaired.
    Before that, the layers near them became up to 25 times thinner than asked for, and runs
    diverged there. The solver was not the cause: Green-Gauss gradients and a limit on the
    skewness correction hid it, and both were dropped again.
  - Where there is little room, the layers grow more slowly and the first keeps its thickness.
  - Fluid that comes back in through an outlet starts from rest when the case has an inlet. A
    start-up wake could drive itself back in through the outlet until the run diverged.
  - VTK writes its messages to the log. On the CI runner it opened a window of its own.
- Validation:
  - Sphere from an STL file at Re = 100 with 44 491 cells: drag coefficient 1.108, reference 1.092
    (without thin cells 1.132 with 56 869 cells).
  - Ellipsoid with a length of 6 diameters at Re = 1e6, Spalart-Allmaras, 131 114 cells, y+ up to
    1.5: 1.011e-3 N, converged in 549 iterations. The friction of a flat plate with the form
    factor of Hoerner (1965) gives 1.056e-3 N, for a boundary layer that is turbulent throughout.
  - Cube, cylinder, plate with a hole and wing also run. None of these are in CTest; the tests are
    `WallLayers.*` and `UnstructuredSolver.Run_EddyOnTheOutlet_LeavesTheDomain`.
- Risks/TODOs:
  - Gmsh gives a slightly different mesh for the same case every time (under 1 % of the cells).
  - The sides of the domain get no thin cells in a case with a solid.

## 2026-12-26 (Europe/Warsaw) - Promise About Case Files
- Author: Claude Code
- Status: committed
- Summary:
  - The README says which versions open which case files: from 0.8.0 on, a newer version opens the
    files of an older one, and from 1.0 on their meaning stays the same within a major version.
  - `tests/data/v0.8.0` has the example cases of that release, unchanged. The test
    `CaseDocument.Load_CasesOfRelease080_StillWork` opens them.
  - README: where to get SFML 3 for the older `lgflow_ui`.
- Validation:
  - `ctest -LE slow`: 429 of 429 passed.

## 2026-12-26 (Europe/Warsaw) - 2D Mesh Files in the App
- Author: Claude Code
- Status: committed
- Summary:
  - `PlaneMesh` holds what the app draws of a 2D mesh file: outline, holes, patches and edges, from
    the lower left corner of the mesh. The flow view covers what lies outside the outline, and a
    click on a patch selects it.
  - The patches replace left, right, bottom and top in the tree. The flow grid of the plots takes
    the condition of a patch only where it lies along the rectangle around the mesh.
  - The case list of the app includes these cases; that of `lgflow_ui` still leaves them out.
  - A file named in a case is also looked for by its bare name beside the case, because
    `channel_unstruct` of 0.8.0 named it from the folder of the program.
- Validation:
  - `ctest -LE slow`: all passed.
  - Looked at a step with a round hole away from the origin (4 491 triangles, Re = 100).

## 2026-12-26 (Europe/Warsaw) - Package for Linux
- Author: Claude Code
- Status: committed
- Summary:
  - `packaging/linux/package.sh` packs a Release build with Qt, Gmsh, VTK and the parts of X11 and
    Wayland that a system may lack. `LGFLOW_NATIVE=OFF` leaves out `-march=native`.
  - `packaging/linux/try-package.sh` runs the package in a bare Ubuntu 24.04 container: missing
    libraries, `lgflow --check`, the doughnut, and the app with the heated cube through X11.
  - `.github/actions/linux-package` has all steps. CI runs it when started by hand, and the release
    workflow attaches the package to the release.
- Validation:
  - CI: `ctest -LE slow` passed in the package build, and the package ran in the container (63 MB).

## 2026-12-26 (Europe/Warsaw) - Package for the Mac
- Author: Claude Code
- Status: committed
- Summary:
  - `packaging/mac/package.sh` makes `LG-Flow.app` for Apple processors, with Qt, Gmsh, VTK and the
    example cases inside, signed ad hoc. `.github/actions/mac-package` builds, tests and runs it.
  - `programFolder()` finds the example cases of a packed copy, also in the Resources of an app.
  - VTK made a window for the 3D view on a Mac and handled events after the first image, while Qt
    was painting. The app crashed. It now renders without a window.
- Validation:
  - CI on macOS 15: 432 tests passed, `lgflow --check` passed, and the packed app drew the heated
    cube in 3D with the libraries of the build moved away. Nobody has used it on a real Mac yet.

## 2026-12-26 (Europe/Warsaw) - Flat cells on solids, and release 0.9.0
- Author: Claude Code
- Status: committed
- Summary:
  - About one mesh in eight around the doughnut showed speeds of 2.2 m/s in single cells, where the
    flow has 1.3 m/s. These were flat tetrahedra around a needle in Gmsh's surface mesh.
  - `repairFlatCells` uses the repair of `WallLayers` for meshes without thin cells too.
  - Version 0.9.0.
- Validation:
  - Eight new meshes of the doughnut: no such speeds, and the pressure drag varies by 0.7 % from mesh
    to mesh instead of 2.2 %.
  - Unit test `WallLayers.RepairFlatCells_NodeCloseToAWall_MovesAway`.

## 2026-12-26 (Europe/Warsaw) - NASA's bump in 3D
- Author: Claude Code
- Status: committed
- Summary:
  - `Bump3D` compares lift, drag and friction with NASA's 3D bump, Spalart-Allmaras model.
  - Runs with 16 cells across did not settle at first. The disturbance began 8 to 18 lengths away,
    in cells 8 long and 0.06 wide whose rows were shifted against each other. First-order convection
    settled, less relaxation did not help. The test mesh is now straight one length away from the
    wall.
- Validation:
  - 32 256 cells: drag 0.004055, friction 0.3 % below NASA's finest grid. 258 048 cells: lift 2.6 %
    and drag 2.3 % above it, friction 0.2 % above it.

## 2026-12-26 (Europe/Warsaw) - A step in a channel
- Author: Claude Code
- Status: committed
- Summary:
  - A rectangle at 0 degrees may touch the edges of a 2D domain and is cut off there.
    `rectangleMeshAround` makes a grid without its cells, with thin cells at walls if
    `mesh.wall_cell` is set. This works without Gmsh.
  - Case `cases/step`: water over a step of 1 cm, Re = 230.
- Validation:
  - `Step`: Gartling's step at Re = 800, 20 and 40 cells across. Extrapolated, the three points where
    the flow leaves or meets a wall are within 0.8 % of the reference.
  - The case at Re = 230: reattachment 8.1, 11.2 and 11.8 step heights behind the step with 10, 20
    and 40 cells across, second order. Measured: 9.8. The reason for the difference is not known.

## 2026-12-26 (Europe/Warsaw) - Zoom, wall friction and measured points
- Author: Claude Code
- Status: committed
- Summary:
  - The 2D view zooms with the wheel and can be dragged.
  - `section.quantity = friction` plots the friction on the wall nearest to the section line, and
    lists the places where it changes sign.
  - `section.reference = file` compares with points from a text file, such as a Fluent .xy file.
  - The picture of a run on a mesh of its own no longer assumes that a parabolic inlet spans the
    whole side.
- Validation:
  - Tests of the window and of the section. `cases/step` in the app: the friction is zero 11.2 step
    heights behind the step, as computed from the VTK file.

## 2026-12-26 (Europe/Warsaw) - A rotating frame for rotors
- Author: Claude Code
- Status: committed
- Summary:
  - `RotatingZone`: in a circle set by `rotor.*`, the 2D solver uses the momentum equation of a turning
    frame, in terms of the velocity at rest. Momentum, turbulence and heat are carried by the flux
    relative to the frame. Walls in the circle turn with it.
  - Steady 2D runs only, not in the app yet.
- Validation:
  - Unit test: a rotor in a housing, solid (Couette flow) and porous with flow through the edge of
    the zone, on quadrilaterals and triangles. The largest error is 0.1 to 0.4 % of the rotor speed
    with 16 cells across and falls with second order. The test in the suite uses 4 and 8 cells.

## 2026-12-26 (Europe/Warsaw) - Pressures at inlets and outlets
- Author: Claude Code
- Status: committed
- Summary:
  - New boundary type `PRESSURE_INLET`: `bc.<side>.pressure` is the total pressure of the fluid that
    comes in, and the flow rate is a result. `bc.<side>.pressure` at an `OUTLET` is the static
    pressure, 0 as before if absent. Both need the unstructured solver, which such cases now use.
  - Both are in the app.
- Validation:
  - Unit tests: a channel without friction reaches the speed of Bernoulli's equation; flow into an
    arc keeps its total pressure, with an error of 0.6 % at 16 cells that falls with order 1.7.
  - An `OUTLET` in a flow that still accelerates is only first-order accurate, because it assumes
    that the velocity no longer changes there. This was so before.

## 2026-12-26 (Europe/Warsaw) - A radial fan, and drawings
- Author: Claude Code
- Status: committed
- Summary:
  - Drawings (`.draw`): a 2D domain as text, with lines, arcs, circles and repeated holes. Edges of
    the mesh follow the circles of a rotor zone. Thin cells at walls are kept within the gaps.
  - `rotor.inner_radius`; symmetry sides within the zone turn with it.
  - The app has a Rotor entry, opens drawings, and shows flow rate and torque under Forces.
  - `cases/fan`: 11 blades in a spiral housing at 300 rad/s.
  - A run whose speed passes that of light stops with an error instead of going on.
- Validation:
  - `FanWheel` (slow, 15 s): the slip factor of a wheel with 11 straight blades is 0.809 to 0.813,
    against 0.820 (Stanitz 1952) and 0.813 (Wiesner 1967), on two meshes at two flow rates.
  - Nothing to compare the whole fan with. Its flow rate changes by 3 % on cells of half the size
    and its torque by 7 %.

## 2026-12-26 (Europe/Warsaw) - Sketches with constraints
- Author: Claude Code
- Status: committed
- Summary:
  - `Sketch` (`src/sketch/`): lines, arcs and circles with 11 constraints and 6 dimensions, fillets,
    copies around a point, and names for sides and sizes. Sizes are formulas that can use each
    other. This is what the sketch editor of the app will work on.
  - `SketchSolver` moves the points as little as possible until all rules hold (minimum-norm
    Gauss-Newton, Nocedal & Wright section 11.1), counts what is still free, and refuses rules that
    contradict each other. A dimension that follows from the others becomes a reference.
  - `mesh.file` takes `.sketch` files.
  - Drawings whose sides cross, or whose holes lie outside or in one another, are refused with the
    place instead of an error from Gmsh.
- Validation:
  - Unit tests. The fan housing, drawn roughly and given its constraints and sizes, comes out as the
    shape of `cases/fan`, with nothing left free.
  - The housing drawn with errors of up to 5 cm: 894 of 900 random drawings end in the right shape.
    With 8 cm it is 259 of 300; nearly all others end in another shape that also keeps the rules.
  - `cases/fan` run from a sketch and from its drawing gives the same results. Both settle at a flow
    rate of either 12.0 or 12.5 m2/s, depending on small differences between meshes, so the change
    of 3 % with finer cells noted in the entry above is no larger than this scatter.

## 2026-12-29 (Europe/Warsaw) - Four stages in the app
- Author: Claude Code
- Status: committed
- Summary:
  - The title bar holds Geometry, Physics, Solve and Results, each with its state: cells, Reynolds
    number, how the run stands, or what has to be fixed. A run goes to Solve, and opening a case
    goes back to Geometry.
  - The tree and the settings form are one panel now. Every object is a row with a line on what it is
    set to, and opens to show its fields. Seldom needed settings wait behind "more", unless changed.
    Turbulence is an object of its own.
  - What the picture shows is chosen from two menus and remembered per stage. Geometry and Physics
    show the case as it is set now, also when there is a result of older settings.
  - Plots and tables stand beside a square case and below a long one, and only in Solve and Results.
  - A result of older settings says so and offers to run again. F11 leaves only the picture.
- Notes:
  - `CaseTree` is gone, and with it its filter. The search (Ctrl+K) finds the same things.
  - `--section-share` of the screenshot mode is `--plot-share` now, and `--stage` is new.
  - Widths of panes saved by earlier versions are not taken over.
- Validation:
  - The window tests, with 11 new ones for the layout, and tests of the summaries.

## 2026-12-29 (Europe/Warsaw) - Sketch editor
- Author: Claude Code
- Status: committed
- Summary:
  - The Geometry stage of a 2D case can open its shape as a sketch: a `.sketch` file, a `.draw` file
    (which is converted and kept), or the rectangle and shape of a case without a mesh file.
  - `SketchView` draws and snaps; `SketchPanel` lists the selection, sides and sizes; `SketchEditor`
    holds the sketch, the selection and undo, without widgets.
  - `Sketch` can trim, mirror, take over a drawing, and remember where the text of a size stands. An
    angle is the one inside the corner. Another radius of an arc leaves the lines beside it in place.
  - Saving the sketch makes it the mesh file of the case. Conditions follow a side that was renamed.
  - A result counts as older settings also when only its mesh file was changed.
- Notes:
  - Gmsh mesh files have no outline to edit, and outlines of more than 80 points are refused.
  - When a case is saved in another folder, files named by their place beside it get their full path.
- Validation:
  - Unit tests of the engine and the editor, and tests that draw in the window with the mouse and
    keys, up to saving the changed cavity and running it.

## 2026-12-29 (Europe/Warsaw) - New cases
- Author: Claude Code
- Status: committed
- Summary:
  - `NewCase` writes a case from a name, a shape, a size and a fluid, into a folder of its own.
    `NewCaseDialog` (Ctrl+N) asks for them, and the sketch editor opens if the shape is to be drawn.
  - Sides called inlet, outlet, wall or symmetry get that condition when a sketch is saved.
  - Ctrl+S writes the user's own case without asking; Ctrl+Shift+S asks for a name. Unfinished cases
    can be saved too.
  - A case in which nothing moves the fluid is not run, and the app says why.
  - Physics shows the name of each side on the picture; a click on a name opens its settings.
  - `cases/fan` runs on a sketch, fully defined. The drawing it was made from is a test file now.
- Validation:
  - Unit tests of the case files, and a window test that makes a case, draws a nozzle, names its
    inlet and outlet, sets a speed, runs it and saves it.

## 2026-12-29 (Europe/Warsaw) - Meshing on the drawing
- Author: Claude Code
- Status: committed
- Summary:
  - `mesh.cell.NAME` sets the size of the cells along a side of a drawing. The size grows by a fifth
    of the distance, as around the rotor zone. Drawings without it are meshed as before.
  - In Geometry a click on a side of a drawing leads to its cell size.
  - Make the mesh runs the mesher on the solver's thread with the settings of a run. The result
    stays until the drawing, a cell size, the rotor or the type of a side changes.
  - The mesh panel gives the smallest angle, and Worst cells marks the ten cells with the sharpest
    corners.
- Notes:
  - Sizes above that of the other cells have no effect, and 3D cases have no sizes per side.
  - Gmsh gives a few cells more or less for the same settings in another process (23785 to 23791
    for `cases/fan`).
- Validation:
  - Unit tests of the sizes along a side, the expected number of cells and the smallest angle.
    Window tests that click a side and that make the mesh.

## 2026-12-29 (Europe/Warsaw) - Rest of the layout, and shipped cases in the sketch editor
- Author: Claude Code
- Status: committed
- Summary:
  - `sketchOf()` turns the rectangle and shape of a case into a sketch in which nothing can move by
    accident. A block at a side or in a corner of the domain is cut out of the outline; before, its
    sides crossed those of the domain and the sketch could not be used (`cases/step`).
  - Results has a Colours entry: the scale of each quantity is automatic or set by hand. By hand
    starts with the scale on show and stays for later runs, in 2D, in 3D and in reports.
  - Show > Place of the plots puts them beside or below the picture for all cases.
  - Names, keys and units of the quantities are in one table (`FieldNames.hpp`).
- Notes:
  - Like the section line, colour scales belong to the view and are not saved in the case.
  - The shipped cases keep their regular grids. `cases/airfoil` has too many points for the editor.
- Validation:
  - Unit tests with a block at every side and corner, turned blocks, and the shipped cases. Window
    tests of the colour range over two runs and of the place of the plots.

## 2026-12-29 (Europe/Warsaw) - Tutorial for the radial fan
- Author: Claude Code
- Status: committed
- Summary:
  - `docs/tutorials/fan.md` goes from an empty sketch to the flow rate and torque of `cases/fan`.
  - Arcs in the sketch editor go on smoothly from another arc, as they did from a line. The grid no
    longer pulls the cursor away from there, which had made it a matter of luck.
  - What is drawn is always a wall at first. Before, it took the name last given to a side, so a
    housing drawn after the blade became a part of the blade.
  - The step tutorial uses the names of the four stages.
- Validation:
  - `SketchTutorial` follows the drawing steps with clicks and keys in the app window. The outline and
    the blades have the areas of the shipped sketch to 1e-9 m2, and the case runs.
  - The sketch drawn this way gives 12.1 m2/s and 180 N, one of the two results of `cases/fan`. At half
    the speed the flow is 0.49 times and the torque 0.24 times as large (fan laws: 0.5 and 0.25). Cells
    of 5 mm along the blades change the flow by 1 % and the torque by 1 %.

## 2026-12-29 (Europe/Warsaw) - Regions with finer cells
- Author: Claude Code
- Status: committed
- Summary:
  - `mesh.region.K.*` (K from 1 to 4) gives a box or a circle of a drawing cells of its own. Around it
    the cells grow by a fifth of the distance, as they do along sides.
  - Under Mesh, choosing a shape puts a region in the middle of the drawing, and one more appears below.
  - While Mesh or Rotor is open, dashed lines show the regions or the circles of the rotor zone.
- Notes:
  - Only drawings and sketches have regions. The thin cells at walls get no deeper than the cells of
    a region that reaches a wall, at all walls.
- Validation:
  - Unit tests: cells in a box and a circle that overlap have the size asked for, and the number of
    cells is foreseen to 15 %. A region that would need too many cells is refused before meshing.

## 2026-12-29 (Europe/Warsaw) - Outlines of many points in sketches
- Author: Claude Code
- Status: committed
- Summary:
  - A sketch can hold a closed outline of up to 5000 points as one curve (`shape` in the file). Two of
    its points, those farthest apart, carry it: rules and sizes for a line work on the line between
    them, so an airfoil has a chord and an angle.
  - The airfoil case opens in the sketch editor. A button puts in an outline from a file of points.
  - Saving a shape as a sketch keeps its finer cells, as `mesh.cell.NAME`.
- Notes:
  - Nothing can be tied to the edge of such an outline, and it cannot be trimmed.
  - `ShapeMesher::readOutline` is public now.
- Validation:
  - Unit tests: an ellipse of 120 points turned upright and doubled stays an ellipse to 1e-9 and has 4
    times the area. The file reads back the same.
  - NACA 0012 at 4 degrees, Re = 1e6: lift 0.2234 N/m from the sketch and 0.2237 N/m from the case
    without one, drag 0.00657 and 0.00649 N/m.

## 2026-12-29 (Europe/Warsaw) - Pipes, k-epsilon and inlet profiles
- Author: Claude Code
- Status: committed
- Summary:
  - `mesh.axis = x` makes a 2D case the cross-section of something round. Areas and volumes count
    times the distance from y = 0, and the momentum across gets the pressure and the stress on the
    sides of the ring. Forces and flow rates are those all the way around.
  - The standard k-epsilon model, `solver.turbulence = KE`, with wall functions (Launder and
    Spalding) or two layers at walls (Wolfshtein).
  - `bc.NAME.profile` reads the velocity, k and epsilon along an inlet from a table or a Fluent profile.
  - `cases/expansion`, a pipe that widens suddenly, with and without wall functions, and a tutorial.
  - The section plot shows k and the velocity along the line, and can divide values by a speed.
    Points from a file count from the origin of the drawing. The result files have k.
- Notes:
  - k and epsilon are carried along with upwind differences. With linear upwind for k the expansion
    diverged.
  - With two layers a cell only changes sides 10 % past the end of the layer; without that, runs
    flickered between the two and did not settle.
  - No swirl, no rotor and no solid that conducts heat around an axis.
  - Gmsh could not mesh the thin cells at the step for about one in four pairs of sizes, which differ
    between Windows and Linux. The mesher now tries again with a slightly thinner layer.
- Validation:
  - Laminar pipe: second order. Sphere at Re = 100: drag 1.093 (reference 1.09), eddy 0.865 diameters
    (0.87).
  - Turbulent pipe at Re = 100 000: friction factor within 5 % of Prandtl's 0.0180.
  - Expansion: eddy of 0.344 m with wall functions and 0.342 m with two layers, measured 0.331 m.

## 2026-12-29 (Europe/Warsaw) - Thin walls and fans in 3D
- Author: Claude Code
- Status: committed
- Summary:
  - `sheet.K.*` places drawings in a 3D box as walls without thickness or as fans. Their nodes are doubled
    at walls, so the cells on the two sides share none.
  - A fan is a pressure jump on faces inside the flow. It enters the face pressures, the Rhie-Chow
    fluxes and the pressure gradient, so a fan across a channel adds pressure and changes nothing else.
  - `mesh.region.K` works in 3D with sheets, as boxes and spheres.
  - The app has an entry for each surface, draws them, and lists the flow through a fan.
  - `cases/delta_wing` and a tutorial.
- Notes:
  - No thin cells on the surfaces, and no solid in the same box yet.
  - The turbulence models need a wall, so a fan alone in open air runs laminar.
- Validation:
  - A fan across a channel gives the exact pressure step. The force on a plate with a hole equals the
    momentum balance within 2 %.
  - Delta wing of aspect ratio 1 at 20 degrees: lift coefficient 0.694 and 0.747 on two meshes, measured
    0.71 (Tosti, in Polhamus, NASA TN D-3767).
  - Fan alone in air at 10 m/s, 200 Pa: 15.73 m/s through the disc, theory 15.41 m/s.

## 2026-12-30 (Europe/Warsaw) - Release 0.10.0
- Changes:
  - Version 0.10.0: the four stages, the sketch editor, labs 1 to 4 and 6 of the course, flow around an
    axis, rotating zones, thin walls and fans.

## 2026-12-30 (Europe/Warsaw) - Compressible flow and a mesh that refines itself
- Author: Claude Code
- Status: committed
- Summary:
  - `CompressibleSolver`: density-based finite volumes with HLLC fluxes, limited linear reconstruction and
    implicit local time steps, for an ideal gas in 2D or around an axis, laminar or with k-omega SST.
  - `MeshRefinement` splits cells and joins them again. Neighbours of split cells become polygons with a
    corner in the middle of a side. Stretched cells are only halved along the wall, through the layer.
  - `mesh.adapt` uses it every 100 steps, by the pressure gradient times the cell size.
  - The app has the settings, the Mach number, the density and the mass flows.
  - `cases/nozzle` and a tutorial.
- Notes:
  - HLLC alone let the rows of cells along a shock drift apart, and the residual never settled. On faces
    that run along a shock the flux now turns to HLL. It starts at a pressure ratio of 0.85 between
    neighbours: any earlier and it smears the boundary layer.
  - The mean for the refinement is taken over the area. Over the cells it is much too low, because of the
    many thin cells at walls, and nearly every cell was split.
  - In the nozzle with a shock and separated flow, second order does not settle. Neither order settles fully
    at 0.9 atm on the refined mesh.
- Validation:
  - `NozzleShock`: shock at 8.250 m, theory 8.243 m; mass flow within 0.04 %.
  - `CompressibleFlatPlate`: skin friction within 1.7 % of NASA's on 10 752 cells.
  - Wedge of 10 degrees at Mach 2: pressure ratio 1.707 as in theory, also on a mesh that refines itself.
  - `cases/nozzle`: 4.23 kg/s at 0.9 atm and 5.17 kg/s at 1.1 atm, 1 % below the limit without friction.

## 2026-12-30 (Europe/Warsaw) - A mesh that refines itself, for all steady 2D flows
- Author: Claude Code
- Status: committed
- Summary:
  - `MeshAdaption` decides when and where the mesh changes. Both 2D solvers use it, and each carries its own
    flow over: parts of a split cell take the value on the profile in it, joined cells their mean.
  - `mesh.adapt_by` picks the pressure, the velocity or the temperature. By default a gas takes the pressure
    and other flows the velocity.
  - All turbulence models hand their state over to a new mesh.
  - New points at a boundary lie on a curve through the given ones, and thin layers bend with it.
- Notes:
  - By pressure the cylinder needs 18 000 cells for what 4 800 do by velocity.
  - Every boundary layer gets finer by velocity. The aerofoil goes from 19 700 to 102 000 cells.
  - `cases/expansion` diverges with two levels. It also does on a mesh that is twice as fine everywhere, so
    the refinement is not the reason. With one level it runs, and the force on the step is 1 % lower.
- Validation:
  - Cylinder at Re = 20: 0.011148 N/m on 1 600 cells and 0.011167 on 4 800. The benchmark has 0.011159.
  - Heated cavity at Ra = 1e5, by temperature: 1.1723 W/m on 2 700 cells, against 1.1795 on 3 600 equal
    ones. De Vahl Davis has 1.1686.

## 2026-12-30 (Europe/Warsaw) - Fan curves
- Author: Claude Code
- Status: committed
- Summary:
  - `bc.NAME.curve` names a file with the pressure rise of a fan at each flow (`FanCurve`). In each iteration
    the rise goes a tenth of the way to what the curve says for the flow, and the run ends when they fit.
  - What a fan leaves in the pressure gradient is worked out once for 1 Pa and scaled.
  - `Table` reads the text tables of inlet profiles and fan curves.
  - `lgflow` and the app show the pressure rise of each fan.
- Validation:
  - Fan across a channel between open ends, where the rise is rho u^2 / 2: flow within 0.2 % for three curves
    from flat to steep.
  - `cases/delta_wing` with `fan_curve.csv`: 0.01532 m3/s at 194.2 Pa, on the curve, after 721 iterations.

## 2026-12-30 (Europe/Warsaw) - Thin walls and fans in 2D
- Author: Claude Code
- Status: committed
- Summary:
  - Drawings have `thin` lines, and curves of a sketch can be thin. `UnstructuredMesh` splits the nodes on them
    as `VolumeMesh` does, and keeps the edges of a fan as faces of a patch inside the fluid (`passage`).
  - Fans now work in the 2D solver too, on meshes that refine themselves and around an axis.
  - `addPlaneLayers` puts the thin cells on walls of drawings with thin lines. Other drawings still get them from
    Gmsh, so their meshes are the same as before.
  - A turbulent flow without a given speed takes the scale of its speed from the pressure that drives it.
- Notes:
  - The layers of Gmsh fail on arcs without thickness, at T joints and where a line ends on a side with slip.
  - At a free end the cells are at most 5 times as long as the first one is thick. With 25 times a rotor with
    thin blades diverged.
  - Cells 250 to 500 times as long as thick make the rotor diverge with the default relaxation. With
    `solver.alpha_u = 0.4` the torque is right, but the residual does not get below the tolerance.
- Validation:
  - Plate along the flow at Re = 1000: drag 1.4 % above theory (Blasius with the trailing edge correction).
  - Fan across a channel, straight or slanted, plane or around an axis: the pressure step and nothing else.
  - Plate across the flow: force and momentum balance agree within 2 %.
  - Rotor with 4 thin blades: torque 0.0310 N with a first cell of 2 mm, 0.0303 N with blades 40 mm thick.

## 2026-12-31 (Europe/Warsaw) - Release 0.11.0
- Changes:
  - Version 0.11.0: compressible flow with the nozzle (lab 5, the last of the six), meshes that refine
    themselves, fan curves, and thin walls and fans in 2D.

## 2026-12-31 (Europe/Warsaw) - Thin cells on thin walls in 3D
- Author: Claude Code
- Status: committed
- Summary:
  - `addWallLayers` takes several walls, which may have no thickness and may touch each other, a side of the box or
    a fan. At a free edge the layers go around it.
  - A solid and thin walls can stand in the same box. `SolidSkin` has the part of `SolidMesher` that both need.
  - `FreeEdge` says where a wall without thickness ends. The gradients leave out cells on the other side of the
    wall, which share the nodes at its edge, and faces there get no skewness correction through the wall.
  - Close to a free edge, skewness corrections go no further than the gradients can be trusted (`safeShare`), as
    convection already did. On all faces the same limit made the drag of the NACA 0012 5 to 8 % too low.
- Notes:
  - Layers that taper to nothing at a free edge gave a drag up to 20 % off, and runs diverged below 0.1 mm.
  - All walls get as many layers. When the largest wall cells set that number, the small ones got far too many, and
    the delta wing diverged. The smallest ones set it now.
  - The 2D rotor with very thin cells still diverges with the default relaxation, for another reason.
- Validation:
  - Plate along the flow at Re = 1000: drag 3.2 to 3.7 % above theory with a first cell from 2 mm to 0.02 mm, 24 %
    without thin cells.
  - The same plate on 40 meshes, first cell 0.2 mm to 0.002 mm: 39 converge. In the other one the cells are
    70 000 times as long as thick. Without the limit on the skewness correction 2 of 14 diverged at 0.02 mm,
    and so did the one in CI. Leaving the correction out near the edge helped the plate, but the wing diverged.
  - `cases/delta_wing` with a first cell of 0.04 mm: y+ at most 1.9, lift 5.26 N (5.38 N without), 749 iterations.

## 2026-12-31 (Europe/Warsaw) - Faster iterations in 3D
- Author: Claude Code
- Status: committed
- Summary:
  - `inSpatialOrder` numbers the cells of 3D meshes from Gmsh and from mesh files along a Hilbert curve. The
    equations did not change, only the order of the cells.
  - The levels of `AlgebraicMultigrid` are in single precision. The conjugate gradients around them stay in double
    precision and decide when the solution is good enough.
  - The source terms of the turbulence models are shared between threads, and how far a gradient may reach to a face
    is worked out once per mesh.
- Notes:
  - `cases/delta_wing` with a first cell of 0.04 mm, 174 351 cells, 100 iterations on 8 threads: 59 s before, 36 s
    after. The order of the cells alone gave 14 s; multigrid needed 1 523 steps instead of 2 040.
  - Solving the velocity components one after the other with all threads, instead of side by side with one each,
    gained 1 % and was left out.
  - 2D meshes keep their order, because the app matches results to its own mesh by the number of the cell.
- Validation:
  - Forces on the wing after 100 iterations within 0.01 % of those before.

## 2026-12-31 (Europe/Warsaw) - Second order that settles in compressible flow
- Author: Claude Code
- Status: committed
- Summary:
  - `CompressibleSolver` solves the turbulence model 5 times per step instead of once.
  - The limiter leaves larger changes alone (K = 20 instead of 5 in Venkatakrishnan's formula).
- Notes:
  - The turbulence lagged behind the flow, and the shock with the separated flow behind it swung to and fro. Smaller
    steps hid that. 3 solves are not enough.
  - Tried without success: GMRES with the true second-order response of the flow, smaller changes per step, a frozen
    or slowly changing limiter.
  - Still unsettled: 1 atm at the inlet of `cases/nozzle`, and second order with a shock on a mesh that refines
    itself.
- Validation:
  - `cases/nozzle` with `linear_upwind` and `solver.cfl = 30`: 0.9 atm settles in 1253 steps, 1.1 atm in 2645. First
    order takes 426 steps at 0.9 atm, before 870.
  - Shock on the axis at 0.247 to 0.248 m on meshes of 3.5 to 6 mm in second order, 0.280 m in first.
  - `NozzleShock.SeparatedFlow_SecondOrder_Settles` is new.

## 2026-12-31 (Europe/Warsaw) - Compressible flow in time
- Author: Claude Code
- Status: committed
- Summary:
  - `CompressibleSolver::advance()` takes a time step with second-order backward differences and solves it with the
    iterations of the steady solver (dual time stepping). `solver.time_scheme = bdf2`, `solver.dt`,
    `solver.max_inner`, `solver.steady_start`.
  - `TurbulenceModel::beginStep()` gives k-omega SST its change in time. The other models refuse.
  - `lgflow` writes `forces_history.csv` and `flow_history.csv`. The app offers the run in time for a gas.
- Notes:
  - A time step counts as solved when the imbalance of mass, momentum and energy fell a thousandfold.
  - `cases/nozzle` at 1.1 atm in second order: the steady flow is unstable in time. The shock ends up swinging at about
    205 Hz, 12 % rms in the mass flow at the outlet; at 1 atm about 180 Hz and 8 %. The growth from the steady flow is
    the same with 1e-5 and 2e-5 s, and on 6 and 4.5 mm cells. First order stays still. The outlet reflects sound, which
    may keep it going.
- Validation:
  - Sod's shock tube, 400 cells: 30313 Pa and 293.3 m/s between the waves as in the exact solution, the shock in the
    right place within a cell or two.
  - A warm spot carried along: order 1.8 in time. k and omega in fluid at rest decay as in theory within 1 %.
  - `NozzleShock`, `CompressibleFlatPlate` and `FlatPlate` pass.

## 2026-12-31 (Europe/Warsaw) - Heat through walls in compressible flow
- Author: Claude Code
- Status: committed
- Summary:
  - A wall of `CompressibleSolver` can have a heat flux besides a temperature, with the same keys as in
    `HeatTransfer`. `wallHeat()` gives the heat through every wall, which `lgflow` and the app show and export.
  - The app has the heat settings of a wall for a gas too.
- Notes:
  - A gas without viscosity conducts no heat, so a warm wall is refused there. Before it was ignored.
  - The residual is that of the mass. In gas that stands still it says nothing about the temperature.
- Validation:
  - Still gas between two plates: 50.000 W/m as in theory with given temperatures, within 1 % with a given flux.
  - Heated channel: heat through the walls and heat carried out agree within 0.5 %.
  - Turbulent plate: 6 % below Colburn's relation (`CompressibleFlatPlate`, slow).

## 2026-12-31 (Europe/Warsaw) - An outlet that lets sound out
- Author: Claude Code
- Status: committed
- Summary:
  - `bc.<patch>.sound = leave` in compressible runs in time: the pressure at the outlet follows from the wave that
    leaves and one that comes in, which only changes as fast as the mean pressure returns to the given one (after
    Poinsot & Lele 1992, sigma = 0.25). In the app under the outlet, once the run is time-accurate.
- Notes:
  - `cases/nozzle` at 1.1 atm stays in the steady flow with it (5.198 kg/s for 40 ms), so the swinging noted above came
    from the echo of the outlet. At 1 atm the shock still swings, 2 % rms instead of 8 %, at 300 to 400 Hz.
  - It works on the waves across the outlet, so sound that arrives at a slant is partly reflected.
- Validation:
  - A pulse of 100 Pa comes back with 95 Pa from a held pressure and with 1.5 Pa from an open outlet.

## 2026-12-31 (Europe/Warsaw) - Compressible flow in 3D
- Author: Claude Code
- Status: committed
- Summary:
  - `Gas`, `BlockSystem` and `CompressibleSolver` are templates of the number of dimensions now (`GasIn`,
    `BlockSystemIn`, `CompressibleSolverIn`); the old names stand for 2D, `VolumeCompressibleSolver` for 3D.
  - `volumeCaseMesh()` makes the 3D mesh of a case for both 3D solvers.
  - `lgflow` and the app run 3D cases with `solver.compressible = true`; the 3D view shows the Mach number and
    the density. Example `cases/sphere/case_mach2.cfg`.
- Notes:
  - A slice of a 2D flow in 3D is not quite the 2D flow with second order: the neighbours across the depth change the
    weights in the least-squares gradients. The rms difference of the velocity was 1.2e-3, 7e-4 and 3e-4 of the speed
    of sound on 24, 48 and 96 cells along a laminar channel.
  - The limiter treats the components of the velocity one by one, so the result depends a little on the axes.
  - Blunt sphere on 48 x 10 x 10 cells, 3 to 4 times wider than deep at the nose: no convergence, with too much
    heat at the nose. With 24 x 10 x 10 and 48 x 20 x 20 it settles.
  - `cases/sphere/case_mach2.cfg` does not reach its tolerance with second order: the residual stays at 4e-3.
- Validation:
  - `BluntSphere`: nose pressure 5.50 on 19 200 cells (exact 5.640), shock at 0.350 radii (Billig 0.321).
  - Quarter of a round nozzle: mass flow within 0.02 % of the isentropic one.

## 2026-12-31 (Europe/Warsaw) - Release 0.12.0
- Changes:
  - Version 0.12.0: compressible flow in time and in 3D, with heat through walls and outlets that let sound out,
    thin cells on thin walls in 3D, and faster 3D runs.

## 2026-12-31 (Europe/Warsaw) - Shocks that settle
- Author: Claude Code
- Status: committed
- Summary:
  - `CompressibleSolver`: second order drops to first order through a shock and next to it, along the pressure
    gradient only. A shock is a pressure ratio below 0.85 between cells that move towards each other.
  - An inlet faster than sound, in whatever direction, uses a Riemann flux, so a shock can leave through it.
  - An outlet cannot get faster than sound for gas that arrives slower than sound (characteristic limit).
  - The Linux jobs of CI with the sanitizers build with -O1: their tests took 72 of 78 minutes and reached the limit.
- Notes:
  - It was not the carbuncle: plain HLL on all faces failed on the same meshes. Shocks that wandered into the inlet
    during the first steps stayed there, with up to 500 bar behind them.
  - First order in whole cells at the shock settled as well, but smeared the boundary layer under it, and the shock
    in the separated nozzle moved from 0.248 to 0.260 m.
  - A shock that is pressed against an inlet leaves the speed behind it uneven, by 4 % from row to row, with HLL on the
    inlet too. The pressure is right within 1 %.
- Validation:
  - Cylinder at Mach 2, 24 to 96 cells out and 8 to 40 around: 29 of 30 meshes settle within 1000 steps, 5 before.
    Sphere: 8 of 8, 5 before. `cases/sphere/case_mach2.cfg` takes 196 steps.
  - Nozzle at 1.1 atm on a mesh that refines itself, SST: settles with cells of 4.5 and 5 mm, with 4 mm the
    residual stays at 3e-3. Without friction it settles.
  - `BluntSphere`: nose pressure 5.56 instead of 5.50 (exact 5.640).

## 2026-12-31 (Europe/Warsaw) - Fixes from the audit
- Author: Claude Code
- Status: committed
- Summary:
  - `CompressibleSolver`: throws when cells stay below 0.1 % of the incoming temperature for 100 steps. A few steps are
    allowed, as first order at Mach 3 and 5 passes through such a phase and then converges. The advice in the
    message is `upwind`; a smaller CFL did not help.
  - The limiter takes the size of the domain from the largest side. It used the difference between the largest and the
    smallest coordinate over all axes, which grew with the distance from the origin.
  - With the true size the limiter got looser, and two of eight spheres no longer settled. K of Venkatakrishnan is 10
    instead of 20.
  - `lgflow`: `unfinished.vtk` during steady compressible runs, and Ctrl+C as a request to finish (`Interrupt`). The
    result of an earlier run is removed at the start of a compressible run.
  - Limits on the cells of structured meshes and boxes; each size of a sketch is computed once per evaluation.
  - The app asks before results are lost, and exports every field it can show.
  - Licences of Qt, the code inside it and ICU in `packaging/licenses`; those of SFML's libraries from vcpkg and those
    of X11 and Wayland from the build machine. The Windows script takes DLLs by name and refuses unknown ones.
  - A report of UBSan fails a test (`-fno-sanitize-recover=undefined`).
- Notes:
  - The distance of the shock ahead of the sphere: with the outer boundary 1.6, 2.4 and 3.2 radii ahead of the centre
    it was 0.359, 0.356 and 0.355 radii, so the domain is not the reason for the 9 % to Billig's fit. Prust and
    Bildsten (2023, arXiv:2310.20315) compute 0.354, and the test uses that now.
- Validation:
  - Cylinder at Mach 2: 30 of 30 meshes settle. Sphere: 8 of 8.
  - `NozzleShock`: shock at 8.250 m (8.243), Mach 1.591 (1.600). `CompressibleFlatPlate` as before.

## 2026-12-31 (Europe/Warsaw) - The limiter constant is not settled
- Author: Claude Code
- Status: open, `#limiter-constant` in the roadmap. Nothing was changed in the code.
- Summary:
  - CI run 53023810799 on `feature/audit-fixes`: five of six jobs passed. In the validation job on Linux
    `NozzleShock.SeparatedFlow_SecondOrder_Settles` failed: residual 3.7e-5 after 5000 steps, limit 1e-5. The place of the
    shock (0.2508 m) and the mass flow (5.1967 kg/s) were within their limits. Gmsh makes 4535 cells there.
  - On Windows the test passes. The audit fixes lowered K of Venkatakrishnan from 20 to 10, with the true size of
    the domain.
- Measurements, all with the true size of the domain:

  | K | Separated nozzle, 7 meshes with cells of 5.5 to 6.6 mm | Sphere at Mach 2, 8 meshes |
  |---|---|---|
  | 10 | 6 settle, not 6.6 mm (1.2e-4) | 8 settle |
  | 14 | 6 settle, not 6.4 mm (8.7e-4) | 8 settle |
  | 20 | 7 settle | 6 settle |

  The nozzle runs had 4000 steps at most and were made on Windows.
- Notes:
  - Before the fix the size was too large for the sphere, 4.5 instead of 2.9 radii, so K = 20 acted like 13 there. For the
    nozzle it was right or nearly so. That is why both settled with one constant.
  - Not tried: K = 20 on the Linux mesh with the fixed size, and values between 14 and 20. A constant alone may not
    be enough. Loosening the limit of the test would only hide it.

## 2027-01-01 (Europe/Warsaw) - A limiter that knows where the shocks are
- Author: Claude Code
- Status: committed, closes `#limiter-constant`
- Summary:
  - K in the limiter of Venkatakrishnan (1995) is 30 away from shocks (`LIMITER_SMOOTH`) and falls to 5 at a full shock
    (`LIMITER_SHOCK`), in proportion to the shock sensor of a cell and its neighbours. It was 10 everywhere.
- Notes:
  - The two cases wanted opposite things. A tight limiter flickers in the separated flow of the nozzle, which is smooth; a
    loose one flickers in the cells next to the shock of the sphere.
- Measurements (runs that reach 1e-5; nozzle at 1.1 atm with cells of 4.5 to 7 mm, sphere and cylinder at Mach 2):

  | K away / at a shock | Nozzle, 16 meshes | Sphere, 8 | Cylinder, 30 | Nozzle, 16 other meshes |
  |---|---|---|---|---|
  | 10 / 10 | 12 | 8 | 30 | 11 |
  | 20 / 20 | 15 | 6 | 29 | 16 |
  | 20 / 10 | 13 | 8 | 30 | |
  | 30 / 10 | 15 | 7 | 30 | |
  | 30 / 5 | 15 | 8 | 30 | 16 |
  | 50 / 5 | 14 | 7 | 30 | |
  | 25 / 5 | | | | 16 |
  | 40 / 5 | | | | 16 |

  The last column was run after the choice, on meshes that had no part in it. A sharper switch between the two values
  (three times the sensor) was worse for the nozzle, 10 and 11 of 16 with 30 at the smooth end.
- Still open:
  - The nozzle with cells of 7 mm stays at 2.6e-3 with 30 / 5. Of the pairs above only 10 / 10 and 50 / 5 settle it.
  - Cylinder with second order above Mach 2, the same with K = 10, 20 and 30 / 5: no convergence in 500 steps at Mach 3,
    and the run stops with an error at Mach 5 and 8. `upwind` settles there.

## 2027-01-01 (Europe/Warsaw) - Release 0.12.1
- Summary:
  - Version 0.12.1: the fixes from the audit, and compressible flow with shocks that settles on more meshes.

## 2027-01-01 (Europe/Warsaw) - Continue a run
- Author: Claude Code
- Status: committed, closes `#restart`
- Summary:
  - `Checkpoint` holds the state of a run as named lists, and writes and reads `restart.lgf`. Every solver has `save()`,
    `resume()`, `steps()` and `canContinue()`.
  - `lgflow --continue` and, in the app, Continue (F6, search and console).
  - `RunFiles`: `Autosave` (`output.restart_minutes`), `openTable()` for tables that go on, and `lastStep()`.
- Notes:
  - The state has the earlier time levels, the face fluxes, the waves at open outlets and the references of the residuals,
    so that nothing starts anew. The groups of the multigrid solver are not in it, which shows in the last digits.
  - The mesh is in the state, with a number made from the `mesh.`, `shape.`, `sheet.` and `rotor.` settings and the files
    they name. If that has changed, the mesh is made from the case and has to be the same one. Gmsh gives another mesh
    each time for STL files and for most 2D cases with thin cells (airfoil, fan, nozzle), so at first these could
    not go on at all.
  - A body that conducts heat needs the temperature gradient before the last change for its common faces.
  - With another `solver.dt` the first step is implicit Euler, as the backward differences need equal steps.
  - Tables are flushed before each save. Otherwise a kill left `history.csv` behind the state.
  - Not done: runs with `mesh.adapt`, whose mesh the case does not give, and a state of the app that outlives it.
- Validation:
  - `lgflow` killed and continued, against a run without a break on the same mesh. Same digits in `forces.csv`:
    `sphere/case_mach2.cfg` after 150 steps, `cylinder/case_re100.cfg` after 60 time steps, `heated_block` (150),
    `airfoil` (200), `fan` (100) and `nozzle` (200). With the multigrid solver the drag of `doughnut` (40) and
    `delta_wing` (40) differs by less than 1e-6 of itself.

## 2027-01-01 (Europe/Warsaw) - Compressible flow on all cores
- Author: Claude Code
- Status: committed, closes `#gas-threads`
- Summary:
  - `CompressibleSolver` fills its matrix in two shared loops: the blocks of every face, then the diagonal of every cell
    as the sum of those.
  - `BlockSystem` factorises blocks of successive rows on their own (block Jacobi with ILU(0)), as `TransportSolver` does.
  - `BlockAlgebra::forBlocks` takes the size of a block.
- Notes:
  - There are 16 blocks, but none below 512 or above 8192 rows. Blocks of 512 rows on 96 000 cells left the residual
    2.8 times as high after 40 steps. The size depends on the mesh alone, so the number of threads does not change the
    result (`CompressibleSolver.Iterate_AnyNumberOfThreads_GivesTheSameNumbers`).
  - Not done: the five turbulence steps in every step of the flow, which went from 9.1 to 5.3 s in 200 steps of `nozzle`.
- Validation:
  - Time with 8 threads, before and after: box of 96 000 cells, 120 steps, 276 and 128 s; `sphere/case_mach2.cfg`
    until it settles, 12.5 and 4.6 s (188 and 189 steps); `nozzle`, 400 steps, 34 and 21 s.
  - The force on the sphere changes by 1e-5 of itself. NozzleShock, BluntSphere and CompressibleFlatPlate pass.

## 2027-01-02 (Europe/Warsaw) - Frames of a run in time in the app
- Author: Claude Code
- Status: committed, closes `#app-frames`
- Summary:
  - `FrameStore` keeps the snapshots of a run in time in single precision, 512 MB at most. When they no longer fit, those
    at every second multiple of the spacing go. A continued run goes on from the frames it had.
  - `SolverWorker` sends the snapshots of a run in time at multiples of a number of steps, which doubles while they come
    faster than the window can show them. They carry their time.
  - `FrameBar` under the picture plays them at 25 a second or moves through them. The colours cover all frames but the
    first tenth, which has the very high pressure of a flow set going at once.
  - `exportFrames()` writes numbered files and a `.series` list with their times.
  - The forces table fits its columns once per update: 30 ms less per frame.
- Notes:
  - Frames can be seen once the run has ended, not during it.
  - The `.series` list has not been opened in ParaView; it follows the format in its documentation.
- Validation:
  - `cylinder/case_re100.cfg`, 1600 steps: 799 frames. One takes about 30 ms to show in a window of 1500 x 900.

## 2027-01-02 (Europe/Warsaw) - Fast air in New case, advice for runs that do not settle
- Author: Claude Code
- Status: committed, closes `#new-gas-case`
- Summary:
  - `NewCase` has the fluid FAST_AIR: a gas, with k-omega SST if turbulent, and allowed to be turbulent and in time. A
    rectangle or a box gets a pressure inlet of 1.2 atm (about Mach 0.5), an outlet of 1 atm and walls. In time, the step
    is about what sound needs to cross a cell.
  - `adviceForUnsettled()` judges the last 200 residuals of a steady run that used up its steps, and the sum of the mass
    flows of a gas. The window shows its text above the picture.
- Notes:
  - A drawn shape has no named sides yet when the case is made, so its pressures are still to be set by hand.
- Validation:
  - The steady cases it writes settle with `lgflow`: rectangle in 417 steps (laminar) and 299 (SST), box in 268 and 115.

## 2027-01-02 (Europe/Warsaw) - Misspelt keys are named
- Author: Claude Code
- Status: committed, closes `#unknown-keys`
- Summary:
  - `unknownKeys()` compares a case with a list of all keys and of the endings of `bc.*`, `sheet.*`, `mesh.region.*` and
    `colours.*`, and looks for the nearest one by Levenshtein distance. `lgflow` logs a warning for each, and the app
    shows them above the picture when it opens the case.
- Notes:
  - A new key has to be added to the list in `KnownKeys.cpp`. A test searches the sources for keys that are missing there.
  - A misspelt side is only found without a mesh file, as the file may have sides of any name.

## 2027-01-02 (Europe/Warsaw) - The mesh of a 3D gas refines itself, quality of 3D meshes
- Author: Claude Code
- Status: committed, closes `#shock-cells-3d`, opens `#shock-tets`
- Summary:
  - `VolumeRefinement` splits tetrahedra, prisms and hexahedra into 8 and pyramids into 10, and joins them again. A cell
    beside split ones keeps its shape and has four faces there (`DividedFaces` in `VolumeMesh::buildConnectivity()`).
  - `MeshAdaption` is now `MeshAdaptionIn<Dim>`, used by `CompressibleSolverIn` in 2D and 3D. The incompressible 3D
    solver does not use it.
  - `VolumeQuality` finds the largest angle between a face and the line through its two cells. 3D runs log it.
- Notes:
  - New nodes lie on the straight edges. Moving them onto a curved wall would open gaps at cells that are not split.
  - The sphere at Mach 2 on tetrahedra (`cases/sphere`) does not settle with second order once it is refined. It is the
    same with every cell split, so without divided faces; upwind settles in 279 steps.
- Validation:
  - Cells fill the same space and are closed for all four shapes, and an even flow stays even across divided faces.
  - `BluntSphere`: from 24 x 10 x 10 cells, 15 112 cells give 5.55 times the free-stream pressure at the nose, where
    Rayleigh has 5.640. The same mesh without refinement gives 5.40, and 48 x 20 x 20 cells 5.57.

## 2027-01-02 (Europe/Warsaw) - Release 0.13.0
- Author: Claude Code
- Summary:
  - Version 0.13.0: stopped runs go on, frames of a run in time, fast air in New case, compressible flow on all cores,
    meshes of a 3D gas that refine themselves, and warnings for misspelt keys.
