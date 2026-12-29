#pragma once

#include "utils/Config.hpp"

#include <Eigen/Geometry>
#include <vector>

/**
 * @brief A box or a circle, in 3D a sphere, within which the mesh gets smaller cells.
 *
 * Config keys, with K from 1 to MAX_COUNT: `mesh.region.K.shape`, `box` or `circle`, in 3D `sphere`, or `none`
 * for no region; `mesh.region.K.x`, `.y` and in 3D `.z`, its centre [m]; `.width`, `.height` and in 3D
 * `.depth` of a box or `.radius` of a circle [m]; `.cell`, the size of the cells [m]. By default it is in the middle of the domain and
 * half as wide and high, a circle half as wide as the smaller of the two, and its cells have half the
 * normal size. It may reach out of the domain.
 */
template <int Dim>
struct FineRegionIn
{
    using Vector = Eigen::Matrix<double, Dim, 1>;

    static constexpr int MAX_COUNT = 4;

    bool            round{false};
    Vector          centre{Vector::Zero()};
    Vector          half{Vector::Zero()};  ///< Half the sizes; the radius each time if round.
    double          cell{0.0};       ///< [m]

    /** @brief How far a point is from the region [m]; 0 within it. */
    [[nodiscard]] double distance(const Vector& point) const;

    /**
     * @brief The regions of the config.
     * @param domain Box around the domain [m]. @param coarse Normal size of the cells [m].
     * @throws std::invalid_argument for an unknown shape, or a size that is not above 0.
     */
    [[nodiscard]] static std::vector<FineRegionIn>
    read(const Config& config, const Eigen::AlignedBox<double, Dim>& domain, double coarse);
};

using FineRegion = FineRegionIn<2>;
