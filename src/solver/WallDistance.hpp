#pragma once

#include "mesh/MeshTraits.hpp"

#include <span>
#include <vector>

/**
 * @brief Distance from every cell centre to the nearest of some faces [m].
 *
 * Exact for the edges of a 2D mesh and for flat faces in 3D. A face with four corners is taken
 * as triangles around the mean of its corners, like in VolumeMesh. The faces are kept in a tree
 * of boxes, so that a cell only looks at those nearby.
 * @param faces At least one.
 */
template <int Dim>
[[nodiscard]] std::vector<double> distanceToFaces(const typename MeshTraits<Dim>::Mesh& mesh,
                                                  std::span<const FaceId>               faces);
