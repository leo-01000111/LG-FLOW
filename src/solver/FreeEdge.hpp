#pragma once

#include "mesh/MeshTraits.hpp"

#include <vector>

/**
 * @brief The free edge of a wall without thickness close to a node of the mesh. Its two sides meet there.
 *
 * Thin cells on the two sides are close to each other and share the nodes at the edge, but values must
 * not be interpolated or differentiated from one to the other through the wall.
 */
template <int Dim>
struct FreeEdge
{
    using Vector = typename MeshTraits<Dim>::Vector;
    Vector place{Vector::Zero()};
    Vector normal{Vector::Zero()};   ///< Of one side; zero at nodes far from any free edge.
    /// From the edge onto the wall, at right angles to the edge. Two at a corner of the wall.
    std::vector<Vector> inwards;
    bool                isConvex{true};  ///< Whether the wall lies on the inner side of both.

    /** @brief Whether the wall lies between two points close to the edge. */
    [[nodiscard]] bool isBetween(const Vector& a, const Vector& b) const;
};

/** @brief The free edges of a mesh with connectivity, one entry per node. */
[[nodiscard]] std::vector<FreeEdge<2>> freeEdges(const UnstructuredMesh& mesh);
/** @brief The same for a 3D mesh. */
[[nodiscard]] std::vector<FreeEdge<3>> freeEdges(const VolumeMesh& mesh);
