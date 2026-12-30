#pragma once

#include "mesh/UnstructuredMesh.hpp"

#include <string>
#include <Eigen/Dense>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#ifdef LGFLOW_HAS_GMSH
/**
 * @brief Copies the mesh that Gmsh has just made of plane surfaces; needs a GmshSession.
 * @param surfaces     Their tags. Surfaces that share a curve share its nodes.
 * @param curvePatches Tags of the curves on the boundary and the patch each belongs to.
 * @param sheets       Patches inside the fluid that are walls without thickness.
 * @param passages     Patches inside the fluid that let it through, and their direction.
 * @throws std::runtime_error for elements other than triangles and quadrilaterals.
 */
[[nodiscard]] UnstructuredMesh
copyPlaneMesh(const std::vector<int>&                         surfaces,
              const std::vector<std::pair<int, std::string>>& curvePatches,
              const std::set<std::string>&                    sheets   = {},
              const std::map<std::string, Eigen::Vector2d>&   passages = {});
#endif
