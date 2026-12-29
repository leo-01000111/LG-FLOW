#pragma once

#include "mesh/UnstructuredMesh.hpp"
#include "utils/Config.hpp"

/**
 * @brief The 2D mesh of the fluid in a case: around `shape.type`, from the mesh or drawing
 *        `mesh.file`, or the rectangle of `mesh.Nx` and the like.
 * @throws std::runtime_error or std::invalid_argument if it cannot be read or made.
 */
[[nodiscard]] UnstructuredMesh caseMesh(const Config& config);
