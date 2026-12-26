#pragma once

#include "utils/Config.hpp"

#include <Eigen/Dense>
#include <optional>

/**
 * @brief A disc of the domain whose flow is computed in a frame that turns with a rotor.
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
 * axis [m]; `rotor.radius` [m]. A cell belongs to the zone if its centre does, so edges of the mesh
 * should follow the circle.
 */
class RotatingZone
{
public:
    /**
     * @brief The zone of the config, or nothing if `rotor.speed` is 0 or absent.
     * @throws std::invalid_argument for a radius that is not positive, or values that are not finite.
     */
    [[nodiscard]] static std::optional<RotatingZone> read(const Config& config);

    /** @brief A zone. @param speed [rad/s] @param axis Its centre [m]. @param radius [m] */
    RotatingZone(double speed, const Eigen::Vector2d& axis, double radius);

    /** @brief True for a point in the zone. */
    [[nodiscard]] bool contains(const Eigen::Vector2d& point) const;

    /** @brief Velocity w x r of the rotor at a point. */
    [[nodiscard]] Eigen::Vector2d velocityAt(const Eigen::Vector2d& point) const;

    /** @brief w x u, the acceleration from the turning of the frame. */
    [[nodiscard]] Eigen::Vector2d turning(const Eigen::Vector2d& velocity) const;

    /** @brief Speed of rotation [rad/s]. */
    [[nodiscard]] double speed() const;

private:
    double          m_speed;
    Eigen::Vector2d m_axis;
    double          m_radius;
};
