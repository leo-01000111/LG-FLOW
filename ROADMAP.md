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
- **New physics needs Leon's go-ahead first** (CLAUDE.md, "What Claude Code must NOT
  do"). Items that add physics say so.

Sizes: **S** under a day, **M** a few days, **L** a week or more.

## At a glance (2026-12-24)

| Section | Open | Next |
|---|---|---|
| 1. Project basics | 2 | release `lgflow_app` |
| 2. Speed | 2 | profile again (the main solver change is done) |
| 3. Verification | 1 | open a binary `.vtu` in ParaView |
| 4. Accuracy | 0 | |
| 5. Experimental code (Milestones 5 and 6) | 5 | not extended without being asked |
| 6. Desktop app | 5 | stage 2 |
| 7. Site | 1 | later |

---

## Decided

- **Licence: GPL-3.0-or-later** (*Decided 2026-11-28*), the same as Evans. It replaces
  "Proprietary / Research Use Only".
- **One version source:** `project(LG-Flow VERSION …)` in `CMakeLists.txt`. Do not copy
  the number anywhere else by hand.
- **Dependencies:** Eigen and GoogleTest are approved, Qt 6 (*Decided 2026-12-23*) and
  SFML 3 are optional for the GUIs. Anything else is asked for first.
- **The structured solver is the main code path.** Milestones 5 (unstructured) and 6
  (Spalart-Allmaras) were started early and are not extended without being asked. Until
  they are validated they are only built with `LGFLOW_EXPERIMENTAL` (*Decided 2026-12-23*).
- **The Qt app replaces the SFML GUI,** with its own look and two colour sets, Cool and
  Warm (*Decided 2026-12-24*). `lgflow_ui` stays until the app covers what it does.

## 1. Project basics

Done 2026-11-28: GPL licence, CI (green on GCC, Clang and MSVC on its first run),
this roadmap, the changelog, tag `v0.1.0`, and the release workflow
(`.github/workflows/release.yml`) that attaches a Windows x64 zip to each tag's release.

- [ ] **Release `lgflow_app`:** install Qt in the release and CI workflows, build and test
      the app there, and add it with its DLLs, plugins and font licences to the zip. **S–M**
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

Done 2026-12-23: the manufactured-solution order test, the Poiseuille error floor and
`lgflow --check` (see `HISTORY.md`).

- [ ] **Open a binary `.vtu` in ParaView.** The encoding is unit tested, but no VTK reader
      has read a file yet. **S**

## 4. Accuracy

Done 2026-12-23: van Leer TVD convection, `solver.convection_scheme = van_leer`. Nothing
is open.

## 5. Experimental code: Milestones 5 and 6

Behind the CMake option `LGFLOW_EXPERIMENTAL` (default OFF) since 2026-12-24. Each piece
leaves the option once it is validated.

- [ ] **Unstructured solver tests.** The mesh and field containers have unit tests; the
      solver and the Gmsh reader have none on a full case. **M**
- [ ] **Unstructured validation case:** the `channel_unstruct` channel against the
      analytical Poiseuille profile, like `PoiseuilleChannel`. **M**
- [ ] **`solver.nonorth_correctors`** is read into a member and never used. Either
      implement the non-orthogonal correction loop (Jasak 1996, PhD thesis) or
      stop reading the key. **S–M**
- [ ] **`io/MeshReader`** is a stub that returns `false` and that nothing uses. It breaks the project rule
      against sentinel failure values; return `std::optional` or throw, or remove the
      class if structured meshes only ever come from `mesh.*` keys. **S**
- [ ] **Spalart-Allmaras flat plate** against a turbulent skin-friction correlation (for
      example c_f ≈ 0.027 Re_x^(-1/7), White) and the skipped integration test
      `SpallartAllmaras.NavierStokesSolver_Integration_OneStep`. **M–L**

## 6. Desktop app

Done 2026-12-24: stage 1 of `lgflow_app` (open, edit, run and view a case, preferences).
The design reference is the prototype in `design/lgflow-ui/`, outside this repository.

- [ ] **Stage 2, results:** write `.vtu` and `history.csv` from the app, and show the Ghia
      points and the Poiseuille profile over a section of the flow, so ParaView is not
      needed to see whether a run is right. **M**
- [ ] **Stage 3, large cases:** search over settings and commands, a console with the same
      keys as the `.cfg` file, undo. **M**
- [ ] **Stage 4, comparison:** keep past runs and compare them. **M**
- [ ] **Speed on large meshes.** The stream function is computed on the UI thread and has
      not been timed on fine meshes. **S**
- [ ] **Remove `lgflow_ui` and SFML** once the app covers it. **S**

## 7. Site

- [ ] A small documentation site for LG-Flow, like Evans's: install, cases, the config
      reference, and a validation page with the Ghia and Poiseuille plots, the
      convergence-order table and the manufactured-solution result. After sections 2 to
      4. **M**
