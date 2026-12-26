#include "core/RotatingZone.hpp"

#include <cmath>
#include <stdexcept>

std::optional<RotatingZone> RotatingZone::read(const Config& config)
{
    const double speed = config.get<double>("rotor.speed", 0.0);
    if (std::abs(speed) <= 0.0)
        return std::nullopt;
    return RotatingZone(speed,
                        {config.get<double>("rotor.x", 0.0), config.get<double>("rotor.y", 0.0)},
                        config.get<double>("rotor.radius", 1.0),
                        config.get<double>("rotor.inner_radius", 0.0));
}

RotatingZone::RotatingZone(double speed, const Eigen::Vector2d& axis, double radius,
                           double innerRadius)
    : m_speed(speed), m_axis(axis), m_radius(radius), m_innerRadius(innerRadius)
{
    if (!std::isfinite(speed) || !axis.allFinite())
        throw std::invalid_argument("RotatingZone: rotor.speed, rotor.x and rotor.y must be "
                                    "finite");
    if (!(radius > 0.0) || !std::isfinite(radius))
        throw std::invalid_argument("RotatingZone: rotor.radius must be > 0");
    if (!(innerRadius >= 0.0) || !(innerRadius < radius))
        throw std::invalid_argument("RotatingZone: rotor.inner_radius must be 0 or more, and smaller "
                                    "than rotor.radius");
}

bool RotatingZone::contains(const Eigen::Vector2d& point) const
{
    const double r = (point - m_axis).norm();
    return r < m_radius && r >= m_innerRadius;
}

Eigen::Vector2d RotatingZone::velocityAt(const Eigen::Vector2d& point) const
{
    return turning(point - m_axis);
}

Eigen::Vector2d RotatingZone::turning(const Eigen::Vector2d& velocity) const
{
    return m_speed * Eigen::Vector2d(-velocity.y(), velocity.x());
}
