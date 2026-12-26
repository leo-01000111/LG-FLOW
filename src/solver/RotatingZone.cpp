#include "solver/RotatingZone.hpp"

#include <cmath>
#include <stdexcept>

std::optional<RotatingZone> RotatingZone::read(const Config& config)
{
    const double speed = config.get<double>("rotor.speed", 0.0);
    if (std::abs(speed) <= 0.0)
        return std::nullopt;
    return RotatingZone(speed,
                        {config.get<double>("rotor.x", 0.0), config.get<double>("rotor.y", 0.0)},
                        config.get<double>("rotor.radius", 0.0));
}

RotatingZone::RotatingZone(double speed, const Eigen::Vector2d& axis, double radius)
    : m_speed(speed), m_axis(axis), m_radius(radius)
{
    if (!std::isfinite(speed) || !axis.allFinite())
        throw std::invalid_argument("RotatingZone: rotor.speed, rotor.x and rotor.y must be "
                                    "finite");
    if (!(radius > 0.0) || !std::isfinite(radius))
        throw std::invalid_argument("RotatingZone: rotor.radius must be > 0");
}

bool RotatingZone::contains(const Eigen::Vector2d& point) const
{
    return (point - m_axis).norm() < m_radius;
}

Eigen::Vector2d RotatingZone::velocityAt(const Eigen::Vector2d& point) const
{
    return turning(point - m_axis);
}

Eigen::Vector2d RotatingZone::turning(const Eigen::Vector2d& velocity) const
{
    return m_speed * Eigen::Vector2d(-velocity.y(), velocity.x());
}

double RotatingZone::speed() const { return m_speed; }
