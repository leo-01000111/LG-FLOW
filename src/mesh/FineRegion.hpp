#pragma once

#include "utils/Config.hpp"

#include <Eigen/Geometry>
#include <vector>

/**
 * @brief A box or a circle within which a drawing gets smaller cells.
 *
 * Config keys, with K from 1 to MAX_COUNT: `mesh.region.K.shape`, `box` or `circle`, or `none` for no
 * region; `mesh.region.K.x` and `.y`, its centre [m]; `.width` and `.height` of a box or `.radius` of a
 * circle [m]; `.cell`, the size of the cells [m]. By default it is in the middle of the domain and
 * half as wide and high, a circle half as wide as the smaller of the two, and its cells have half the
 * normal size. It may reach out of the domain.
 */
struct FineRegion
{
    static constexpr int MAX_COUNT = 4;

    bool            round{false};
    Eigen::Vector2d centre{0.0, 0.0};
    Eigen::Vector2d half{0.0, 0.0};  ///< Half the width and height; the radius twice if round.
    double          cell{0.0};       ///< [m]

    /** @brief How far a point is from the region [m]; 0 within it. */
    [[nodiscard]] double distance(const Eigen::Vector2d& point) const;

    /**
     * @brief The regions of the config.
     * @param domain Rectangle around the domain [m]. @param coarse Normal size of the cells [m].
     * @throws std::invalid_argument for an unknown shape, or a size that is not above 0.
     */
    [[nodiscard]] static std::vector<FineRegion> read(const Config&               config,
                                                      const Eigen::AlignedBox2d& domain,
                                                      double                     coarse);
};
