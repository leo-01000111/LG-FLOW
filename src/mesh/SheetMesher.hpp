#pragma once

#include "mesh/VolumeMesh.hpp"
#include "utils/Config.hpp"

/**
 * @brief Meshes a box with thin walls and fans in it, for 3D cases with a `sheet.K.file`.
 *
 * Tetrahedra from Gmsh fill the box `mesh.Lx` x `mesh.Ly` x `mesh.Lz` and have the size of the grid
 * `mesh.Nx`, `mesh.Ny`, `mesh.Nz`. They are smaller at the sheets (`sheet.K.cell`, see Sheet) and within
 * boxes and spheres (`mesh.region.K.*`, see FineRegion), and grow by a fifth of the distance from there.
 * Sheets may cross each other and touch the sides of the box, such as half a wing on a plane of
 * symmetry.
 *
 * With a `shape.type` there is a solid too, which the sheets must not touch, see SolidMesher. With
 * `mesh.wall_cell` > 0 there are thin cells at it, at both sides of the thin walls and at sides of
 * the box that are walls.
 *
 * The patches are those of a box, `shape` for a solid, and one per sheet: both sides of a thin wall, or the faces of a
 * fan, which stay inside the fluid.
 *
 * @throws std::invalid_argument for bad settings, a sheet that leaves the box or lies on a side of
 *         it, sheets that overlap, or more than 3 million cells. @throws std::runtime_error when
 *         Gmsh fails or is not part of this build.
 */
[[nodiscard]] VolumeMesh sheetMesh(const Config& config);

/** @brief About how many cells sheetMesh() makes. @throws std::invalid_argument as sheetMesh(). */
[[nodiscard]] double expectedSheetCells(const Config& config);
