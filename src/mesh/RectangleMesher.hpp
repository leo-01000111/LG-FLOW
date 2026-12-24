#pragma once

#include "mesh/UnstructuredMesh.hpp"

/**
 * @brief Uniform quadrilaterals on [0, lx] x [0, ly], for the unstructured solver.
 *
 * The patches are left, right, bottom and top.
 * @param nx Cells in x. @param ny Cells in y.
 * @param lx Width [m]. @param ly Height [m].
 * @throws std::invalid_argument if a value is not positive.
 */
[[nodiscard]] UnstructuredMesh rectangleMesh(int nx, int ny, double lx, double ly);
