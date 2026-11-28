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
  session. Questions waiting for Leon are in the last section.
- **New physics needs Leon's go-ahead first** (CLAUDE.md, "What Claude Code must NOT
  do"). Items that add physics say so.

Sizes: **S** under a day, **M** a few days, **L** a week or more.

## At a glance (2026-11-28)

| Section | Open | Next |
|---|---|---|
| 1. Project basics | 4 | push the branch, first green CI run, tag 0.1.0 |
| 2. Speed | 2 | profile again (the main solver change is done) |
| 3. Verification | 3 | manufactured-solution order test |
| 4. Accuracy | 1 | bounded higher-order convection (new physics, ask first) |
| 5. Work in progress (Milestones 5 and 6) | 5 | decide: validate or fence off |
| 6. Usability | 4 | GUI on the Holding Point design system |
| 7. Site | 1 | after 2 to 4 |

---

## Decided

- **Licence: GPL-3.0-or-later** (*Decided 2026-11-28*), the same as Evans. It replaces
  "Proprietary / Research Use Only".
- **One version source:** `project(LG-Flow VERSION …)` in `CMakeLists.txt`. Do not copy
  the number anywhere else by hand.
- **Dependencies:** Eigen and GoogleTest are approved, SFML 3 is optional for the GUI.
  Anything else is asked for first.
- **The structured solver is the main code path.** Milestones 5 (unstructured) and 6
  (Spalart-Allmaras) were started early and are not extended without being asked.

## 1. Project basics

- [ ] Push `chore/project-basics`, watch the first CI run and fix what it finds.
      GCC and Clang build with `-DLGFLOW_WERROR=ON` there for the first time, so warnings
      MSVC never showed may appear. **S**
- [ ] Merge to `main` and tag `v0.1.0`; set the date in `CHANGELOG.md`. **S**
- [ ] A GitHub release for each tag with a Windows zip of `lgflow`, `lgflow_ui` (with the
      SFML DLLs) and `cases/`. Built in CI on MSVC, which does not use `-march=native`,
      so the binary runs on any x64 machine. **S–M**
- [ ] The README's two `TODO` notes: the SFML 3 install route (vcpkg port, Linux and
      macOS packages) and measured results for `channel_unstruct` and `flat_plate` (the
      second waits on section 5). **S**

## 2. Speed

Done 2026-11-28: the pressure matrix is factorised once per run and the momentum
system is solved with preconditioned CG (see `HISTORY.md`). Re = 1000 at 64 x 64
went from 189 s to 37 s with unchanged results. What is left:

- [ ] **The variable-ν momentum path** (Spalart-Allmaras) still assembles and
      LU-factorises every step. Give it the same CG solver once Milestone 6 is picked up
      again. **S**
- [ ] **Profile again before more solver work.** With the pressure solve down to one
      back-substitution per step, the explicit source, the Rhie-Chow divergence and the
      gradient loops may now dominate. Only then consider CG for the pressure equation
      (the cell-0 identity row would need a symmetric pin first). **S–M**

## 3. Verification

Validation compares with experiments and reference solutions; verification checks that
the code solves its own equations to the order it claims.

- [ ] **Method of manufactured solutions.** Pick smooth analytic u, v and p on the unit
      square, derive the momentum and continuity source terms, add them as an optional
      source field, and check the observed order of the discretisation error under grid
      refinement, the way `PoiseuilleChannel` does. Roache (2002), *Code verification by
      the method of manufactured solutions*, J. Fluids Eng. 124(1). Labelled `slow` if it
      takes more than a minute. **M**
- [ ] **The Poiseuille error floor.** Since the 2026-11-28 speed-up a fifth level
      (Ny = 128) fits the time budget. Its RMSE (5.8e-5) fits C·h² + F with a
      grid-independent floor F ≈ 1.6e-5, which pulls the observed order of the finest
      pair to 1.62. A 100× tighter stopping tolerance changed it only to 5.6e-5, so it is
      not iteration error. Most likely the flow is not fully developed at x = 0.9 Lx.
      Check by lengthening the domain (or sampling against the outlet profile), then
      lift `validation.max_levels = 4` in `cases/channel_flow/case_validate.cfg`. **S–M**
- [ ] **`lgflow --check`:** a short self-test in the shipped binary (a coarse cavity with
      a known L2 error band and a few exact operator checks) whose exit code is the
      number of failures, so a packaged build can show its numbers are right without the
      test suite. **S**

## 4. Accuracy

- [ ] **Bounded higher-order convection** (*new physics: ask Leon first*). Re = 1000 is
      limited by first-order upwind (README: errors fall by only about 1.7 per mesh
      doubling), and central differencing diverges at cell Péclet 16. The standard step
      is deferred correction: keep upwind in the matrix, add the difference to a limited
      higher-order face value (van Leer, MUSCL or QUICK with a TVD limiter) on the
      right-hand side. References: Ferziger, Perić & Street, *Computational Methods for
      Fluid Dynamics* (deferred correction), and Versteeg & Malalasekera (2007), ch. 5
      (TVD schemes); cite the exact equation in the code. Re-run `GhiaRe1000` and record the new
      thresholds. **M–L**

## 5. Work in progress: Milestones 5 and 6

Either validate each piece or put it behind a CMake option (`LGFLOW_EXPERIMENTAL`,
default OFF) until it is. Decide which first (see the questions below).

- [ ] **Unstructured solver tests.** The mesh and field containers have unit tests; the
      solver and the Gmsh reader have none on a full case. **M**
- [ ] **Unstructured validation case:** the `channel_unstruct` channel against the
      analytical Poiseuille profile, like `PoiseuilleChannel`. **M**
- [ ] **`solver.nonorth_correctors`** is read into a member and never used. Either
      implement the non-orthogonal correction loop (Jasak 1996, PhD thesis) or
      stop reading the key. **S–M**
- [ ] **`io/MeshReader`** is a stub that returns `false`. It breaks the project rule
      against sentinel failure values; return `std::optional` or throw, or remove the
      class if structured meshes only ever come from `mesh.*` keys. **S**
- [ ] **Spalart-Allmaras flat plate** against a turbulent skin-friction correlation (for
      example c_f ≈ 0.027 Re_x^(-1/7), White) and the skipped integration test
      `SpallartAllmaras.NavierStokesSolver_Integration_OneStep`. **M–L**

## 6. Usability

- [ ] **GUI on the Holding Point design system** (`design/holding-point/` in the site
      repo: tokens, Archivo and Martian Mono, Day and Night themes). **L**
- [ ] **Validation shown in the GUI:** the Ghia centreline points over the computed
      profile, and the Poiseuille profile for the channel, so ParaView is not needed to
      see whether a run is right. **M**
- [ ] **A case browser** that lists every `case.cfg` under `cases/` instead of the two
      hard-coded cases. **S–M**
- [ ] **Binary (appended, base64 or raw) `.vtu` output** as an option; ASCII files get
      large on fine meshes. **S**

## 7. Site

- [ ] A small documentation site for LG-Flow, like Evans's: install, cases, the config
      reference, and a validation page with the Ghia and Poiseuille plots, the
      convergence-order table and the manufactured-solution result. After sections 2 to
      4. **M**

---

## Questions for Leon

1. **Milestones 5 and 6: validate now, or fence them off behind `LGFLOW_EXPERIMENTAL`
   for 0.1.0?** Fencing keeps 0.1.0 honest without new work.
2. **Is the bounded higher-order convection scheme (section 4) approved** as the last
   item of Milestone 4?
3. **Does the GUI overhaul (section 6) come before or after the speed work?** The speed
   work makes the GUI's live runs far more pleasant.
