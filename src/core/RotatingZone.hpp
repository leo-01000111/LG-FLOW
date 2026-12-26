#pragma once

#include "utils/Config.hpp"

#include <Eigen/Dense>
#include <optional>

/**
 * @brief A disc or a ring of the domain whose flow is computed in a frame that turns with a rotor.
 *
 * The rotor stands still in the mesh and the result is one position of it ("frozen rotor").
 * The velocity stays that of the frame at rest, u. In the zone, a steady flow in the turning frame
 * obeys
 *
 *     div((u - w x r) u) + w x u = -grad(p) / rho + div(nu grad(u))
 *
 * and div(u) = 0 (Ferziger, Perić & Street 2020, sec. on moving frames). Walls in the zone turn
 * with it. Outside it nothing changes, so u needs no conversion at the edge of the zone.
 *
 * Config keys: `rotor.speed` [rad/s], counter-clockwise, 0 for no zone; `rotor.x`, `rotor.y`, the
 * axis [m]; `rotor.radius` [m], 1 by default; `rotor.inner_radius` [m], 0 by default. A cell belongs to the zone if its centre does, so edges of the mesh
 * should follow the circles.
 */
class RotatingZone
{
public:
    /**
     * @brief The zone of the config, or nothing if `rotor.speed` is 0 or absent.
     * @throws std::invalid_argument for radii that make no ring, or values that are not finite.
     */
    [[nodiscard]] static std::optional<RotatingZone> read(const Config& config);

    /**
     * @brief A zone.
     * @param speed       [rad/s] @param axis Its centre [m].
     * @param radius      [m] @param innerRadius Of the part in the middle that does not turn [m].
     */
    RotatingZone(double speed, const Eigen::Vector2d& axis, double radius,
                 double innerRadius = 0.0);

    /** @brief True for a point in the zone. */
    [[nodiscard]] bool contains(const Eigen::Vector2d& point) const;

    /** @brief Velocity w x r of the rotor at a point. */
    [[nodiscard]] Eigen::Vector2d velocityAt(const Eigen::Vector2d& point) const;

    /** @brief w x u, the acceleration from the turning of the frame. */
    [[nodiscard]] Eigen::Vector2d turning(const Eigen::Vector2d& velocity) const;

    /** @brief Speed of rotation [rad/s]. */
    [[nodiscard]] double speed() const { return m_speed; }
    /** @brief Centre of the zone [m]. */
    [[nodiscard]] const Eigen::Vector2d& axis() const { return m_axis; }
    /** @brief Radius of the zone [m]. */
    [[nodiscard]] double radius() const { return m_radius; }
    /** @brief Radius of the part in the middle that does not turn [m], or 0. */
    [[nodiscard]] double innerRadius() const { return m_innerRadius; }

private:
    double          m_speed;
    Eigen::Vector2d m_axis;
    double          m_radius;
    double          m_innerRadius;
};
