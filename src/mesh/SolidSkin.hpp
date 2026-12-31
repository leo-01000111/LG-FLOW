#pragma once

#include "mesh/SolidSurface.hpp"
#include "utils/Config.hpp"

#include <vector>

/// Thickness of all thin cells around a solid over its smallest side.
constexpr double SOLID_LAYER_SHARE = 0.25;

/** @brief `shape.refinement`, 4 by default. @throws std::invalid_argument below 1. */
[[nodiscard]] double solidRefinement(const Config& config);

#ifdef LGFLOW_HAS_GMSH
/**
 * @brief Hands the triangles to Gmsh, which can then mesh them anew with cells of any size.
 * @pre A GmshSession is open and the model is empty. @return The tags of the surfaces.
 */
[[nodiscard]] std::vector<int> addSolid(const SolidSurface& solid);

/**
 * @brief A field of cell sizes from the distance to the solid: small on it, `coarse` far away.
 * @param skin The surfaces from addSolid(). @return The tag of the field.
 */
[[nodiscard]] int solidCells(const SolidSurface& solid, const std::vector<int>& skin, double coarse,
                             double refinement);
#endif
