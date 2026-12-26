#pragma once

#include "mesh/UnstructuredMesh.hpp"

#include <string>
#include <utility>
#include <vector>

#ifdef LGFLOW_HAS_GMSH
/**
 * @brief Copies the mesh that Gmsh has just made of plane surfaces; needs a GmshSession.
 * @param surfaces     Their tags. Surfaces that share a curve share its nodes.
 * @param curvePatches Tags of the curves on the boundary and the patch each belongs to.
 * @throws std::runtime_error for elements other than triangles and quadrilaterals.
 */
[[nodiscard]] UnstructuredMesh
copyPlaneMesh(const std::vector<int>&                         surfaces,
              const std::vector<std::pair<int, std::string>>& curvePatches);
#endif
