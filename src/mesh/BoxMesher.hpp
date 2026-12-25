#pragma once

#include "mesh/VolumeMesh.hpp"
#include "utils/Config.hpp"

#include <span>

/**
 * @brief Hexahedra between grid planes, numbered along x first, then y, then z.
 *
 * Patches: left and right (x), bottom and top (y), back and front (z).
 * @param x, y, z Increasing positions, at least two each [m].
 * @throws std::invalid_argument if there are fewer.
 */
[[nodiscard]] VolumeMesh boxMesh(std::span<const double> x, std::span<const double> y,
                                 std::span<const double> z);

/**
 * @brief The box of `mesh.Nx`, `mesh.Ny`, `mesh.Nz`, `mesh.Lx`, `mesh.Ly` and `mesh.Lz` in
 *        cells of equal size; 16 cells and 1 m where a value is missing.
 *
 * With `mesh.wall_cell` > 0 there are thin cells at every WALL side, as in rectangleMesh().
 * @throws std::invalid_argument for bad values, or if the layers do not fit.
 */
[[nodiscard]] VolumeMesh boxMesh(const Config& config);
