#pragma once

#include "mesh/UnstructuredMesh.hpp"
#include "utils/Config.hpp"

#include <Eigen/Dense>

#include <span>
#include <string>
#include <vector>

/**
 * @brief Uniform quadrilaterals on [0, lx] x [0, ly], for the unstructured solver.
 *
 * The patches are left, right, bottom and top.
 * @param nx Cells in x. @param ny Cells in y.
 * @param lx Width [m]. @param ly Height [m].
 * @throws std::invalid_argument if a value is not positive.
 */
[[nodiscard]] UnstructuredMesh rectangleMesh(int nx, int ny, double lx, double ly);

/** @brief The same with grid lines at the given increasing positions, at least two each [m]. */
[[nodiscard]] UnstructuredMesh rectangleMesh(std::span<const double> x, std::span<const double> y);

/**
 * @brief The rectangle of `mesh.Nx`, `mesh.Ny`, `mesh.Lx` and `mesh.Ly`.
 *
 * With `mesh.wall_cell` > 0 the first cell at every WALL side has this thickness. The cells
 * grow by WALL_GROWTH from there to the uniform size of the rest.
 * @throws std::invalid_argument for bad values, or if the layers do not fit.
 */
[[nodiscard]] UnstructuredMesh rectangleMesh(const Config& config);

/**
 * @brief The rectangle of the config without a block of its cells, such as a step in a channel.
 *
 * Grid lines run along the sides of the block, with cells about as large as without it between
 * them. With `mesh.wall_cell` > 0 the cells are also thin at the block. Its sides that face the
 * fluid are the patch `shape`; what it covers of the sides of the domain is no longer in the mesh.
 * @param low  Lower left corner of the block. @param high Its upper right corner. Both inside the
 *             domain or on its edge.
 * @throws std::invalid_argument for bad values, or if the layers do not fit.
 */
[[nodiscard]] UnstructuredMesh rectangleMeshAround(const Config& config, const Eigen::Vector2d& low,
                                                   const Eigen::Vector2d& high);

/** @brief `mesh.wall_cell`: thickness of the first cell at walls [m], 0 for uniform cells. */
[[nodiscard]] double wallCell(const Config& config);

/** @brief True if the side (left, right, bottom, top, back or front) is a WALL. */
[[nodiscard]] bool isWallSide(const Config& config, const std::string& side);

/**
 * @brief Grid lines from 0 to `mesh.L<axis>`: `mesh.N<axis>` uniform cells, or with
 *        `mesh.wall_cell` > 0 thin ones at the ends that are walls.
 * @param axis x, y or z. @param low Side at 0. @param high Side at the other end.
 * @throws std::invalid_argument for bad values, or if the layers do not fit.
 */
[[nodiscard]] std::vector<double> gridLines(const Config& config, const std::string& axis,
                                            const std::string& low, const std::string& high);

/// Thickness of each cell in a wall layer over that of the one below.
inline constexpr double WALL_GROWTH = 1.2;
