#include "solver/Gas.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

Gas Gas::read(const Config& config)
{
    Gas gas;
    gas.gamma     = config.get<double>("gas.gamma", gas.gamma);
    gas.constant  = config.get<double>("gas.constant", gas.constant);
    gas.viscosity = config.get<double>("gas.viscosity", gas.viscosity);
    gas.prandtl   = config.get<double>("gas.prandtl", gas.prandtl);
    const auto require = [](bool ok, const char* message) {
        if (!ok)
            throw std::invalid_argument(std::string("Gas: ") + message);
    };
    require(gas.gamma > 1.0, "gas.gamma must be > 1");
    require(gas.constant > 0.0, "gas.constant must be > 0");
    require(gas.viscosity >= 0.0, "gas.viscosity must be >= 0");
    require(gas.prandtl > 0.0, "gas.prandtl must be > 0");
    return gas;
}

double Gas::soundSpeed(const State& s) const
{
    return std::sqrt(gamma * constant * s.temperature);
}

double Gas::totalTemperature(const State& s) const
{
    return s.temperature + 0.5 * s.velocity.squaredNorm() / heatCapacity();
}

double Gas::totalPressure(const State& s) const
{
    return s.pressure
           * std::pow(totalTemperature(s) / s.temperature, gamma / (gamma - 1.0));
}

Gas::Conserved Gas::conserved(const State& s) const
{
    const double rho = density(s);
    return {rho, rho * s.velocity.x(), rho * s.velocity.y(),
            s.pressure / (gamma - 1.0) + 0.5 * rho * s.velocity.squaredNorm()};
}

Gas::State Gas::state(const Conserved& u) const
{
    State s;
    s.velocity    = u.segment<2>(1) / u[0];
    s.pressure    = (gamma - 1.0) * (u[3] - 0.5 * u[0] * s.velocity.squaredNorm());
    s.temperature = s.pressure / (constant * u[0]);
    return s;
}

Gas::Conserved Gas::flux(const State& s, const Eigen::Vector2d& normal) const
{
    const Conserved u       = conserved(s);
    const double    through = s.velocity.dot(normal);
    Conserved       f       = through * u;
    f.segment<2>(1) += s.pressure * normal;
    f[3] += s.pressure * through;
    return f;
}

Eigen::Matrix4d Gas::fluxJacobian(const State& s, const Eigen::Vector2d& n) const
{
    // Blazek, Computational Fluid Dynamics (2015), eq. A.40.
    const Eigen::Vector2d& v       = s.velocity;
    const double           through = v.dot(n);
    const double           kinetic = 0.5 * (gamma - 1.0) * v.squaredNorm();
    const double enthalpy = heatCapacity() * s.temperature + 0.5 * v.squaredNorm();
    const double g        = gamma - 1.0;
    Eigen::Matrix4d a;
    a << 0.0, n.x(), n.y(), 0.0,
        kinetic * n.x() - v.x() * through, through + (1.0 - g) * v.x() * n.x(),
        v.x() * n.y() - g * v.y() * n.x(), g * n.x(),
        kinetic * n.y() - v.y() * through, v.y() * n.x() - g * v.x() * n.y(),
        through + (1.0 - g) * v.y() * n.y(), g * n.y(),
        through * (kinetic - enthalpy), enthalpy * n.x() - g * v.x() * through,
        enthalpy * n.y() - g * v.y() * through, gamma * through;
    return a;
}

Gas::Conserved Gas::flux(const State& left, const State& right, const Eigen::Vector2d& n,
                         double contact) const
{
    const double rhoL = density(left), rhoR = density(right);
    const double uL = left.velocity.dot(n), uR = right.velocity.dot(n);
    const double cL = soundSpeed(left), cR = soundSpeed(right);

    // Averages of Roe for the speeds of the outer waves.
    const double wL = std::sqrt(rhoL) / (std::sqrt(rhoL) + std::sqrt(rhoR)), wR = 1.0 - wL;
    const Eigen::Vector2d v = wL * left.velocity + wR * right.velocity;
    const double          u = v.dot(n);
    const double temperature =
        wL * totalTemperature(left) + wR * totalTemperature(right) - 0.5 * v.squaredNorm() / heatCapacity();
    const double c     = std::sqrt(gamma * constant * temperature);
    const double first = std::min(uL - cL, u - c), last = std::max(uR + cR, u + c);
    if (first >= 0.0)
        return flux(left, n);
    if (last <= 0.0)
        return flux(right, n);

    const double massL = rhoL * (first - uL), massR = rhoR * (last - uR);
    const double middle =
        (right.pressure - left.pressure + massL * uL - massR * uR) / (massL - massR);
    const bool      isLeft = middle >= 0.0;
    const State&    side   = isLeft ? left : right;
    const double    wave   = isLeft ? first : last;
    const double    normal = isLeft ? uL : uR;
    const double    mass   = isLeft ? massL : massR;  // rho (S - u)
    const Conserved outer  = conserved(side);
    Conserved       inner;
    const Eigen::Vector2d along = side.velocity + (middle - normal) * n;
    inner << 1.0, along, outer[3] / outer[0]
                             + (middle - normal) * (middle + side.pressure / mass);
    inner *= mass / (wave - middle);
    const Conserved exact = flux(side, n) + wave * (inner - outer);
    if (contact >= 1.0)
        return exact;
    const Conserved mixed = (last * flux(left, n) - first * flux(right, n)
                             + first * last * (conserved(right) - conserved(left)))
                            / (last - first);
    return contact * exact + (1.0 - contact) * mixed;
}
