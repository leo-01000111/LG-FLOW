#pragma once

#include "mesh/UnstructuredMesh.hpp"
#include "mesh/VolumeMesh.hpp"
#include "utils/Config.hpp"

/**
 * @brief The 2D mesh of the fluid in a case: around `shape.type`, from the mesh or drawing
 *        `mesh.file`, or the rectangle of `mesh.Nx` and the like.
 * @throws std::runtime_error or std::invalid_argument if it cannot be read or made.
 */
[[nodiscard]] UnstructuredMesh caseMesh(const Config& config);

/**
 * @brief The 3D mesh of the fluid in a case: around `shape.type` or thin walls, from `mesh.file`, or the
 *        box of `mesh.Nx` and the like. The cells are in an order that keeps neighbours close in memory.
 * @throws std::runtime_error or std::invalid_argument if it cannot be read or made.
 */
[[nodiscard]] VolumeMesh volumeCaseMesh(const Config& config);
