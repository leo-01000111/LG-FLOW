#pragma once

#include "mesh/VolumeMesh.hpp"

/**
 * @brief The same mesh with its cells numbered along a Hilbert curve through the domain.
 *
 * Cells that are close to each other then have numbers, and places in memory, that are close too.
 * Mesh generators number cells in the order in which they were made. The preconditioners work on
 * blocks of successive rows, so they get better as well (Skilling 2004, AIP Conf. Proc. 707, 381-387).
 *
 * @param mesh With connectivity. @return Nodes and patches keep their numbers.
 */
[[nodiscard]] VolumeMesh inSpatialOrder(const VolumeMesh& mesh);
