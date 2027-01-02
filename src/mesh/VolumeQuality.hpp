#pragma once

#include "mesh/VolumeMesh.hpp"

#include <Eigen/Dense>

/**
 * @brief How well a 3D mesh suits the solvers.
 *
 * The flow between two cells is computed along the line through their centres, so this should go straight through the
 * face between them (Ferziger, Peric & Street 2020, sec. 9.7). The angle between the line and the normal of the face
 * tells how far it is from that.
 */
struct VolumeQuality
{
    /// Above this angle [degrees] a run becomes inaccurate, and may fail.
    static constexpr double STEEP = 75.0;

    double          angle{0.0};                       ///< The largest one [degrees]; 0 is the best, 90 the worst.
    Eigen::Vector3d worst{Eigen::Vector3d::Zero()};   ///< Where it is [m].
    int             steep{0};                         ///< Faces above STEEP.

    /** @brief Looks at all faces between two cells. */
    [[nodiscard]] static VolumeQuality of(const VolumeMesh& mesh);
};
