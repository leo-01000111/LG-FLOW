#pragma once

#include "mesh/UnstructuredMesh.hpp"
#include "mesh/WallLayers.hpp"

#include <functional>
#include <set>
#include <string>

/**
 * @brief Puts layers of thin cells between walls and the cells of a mesh of triangles.
 *
 * The same idea as addWallLayers() in the plane: the nodes on the walls move into the fluid, the
 * displacement is smoothed over the mesh by a discrete Laplace equation with stiff short edges
 * (Löhner & Yang 1996, Comm. Numer. Meth. Eng. 12, 599-608), and quadrilaterals fill the gap. Walls
 * may have no thickness, may end in the fluid, where the layers go around the end, and may touch
 * other sides and fans, along which the nodes then slide. Where cells would turn over, the layers
 * are thinner.
 *
 * @param mesh  Triangles.
 * @param walls Names of the walls.
 * @param sizes All > 0.
 * @param stays True for places whose nodes must not move, such as the edge of a rotor zone.
 * @return The new mesh with the same patches and passages.
 * @throws std::invalid_argument for other cells or where two other sides start at one point of a wall.
 * @throws std::runtime_error when no thickness gives valid cells.
 */
[[nodiscard]] UnstructuredMesh addPlaneLayers(const UnstructuredMesh& mesh,
                                              const std::set<std::string>& walls,
                                              const LayerSizes&            sizes,
                                              const std::function<bool(const Eigen::Vector2d&)>& stays);
