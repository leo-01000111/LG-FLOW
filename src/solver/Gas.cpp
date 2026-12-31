#include "solver/Gas.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

template <int Dim>
GasIn<Dim> GasIn<Dim>::read(const Config& config)
{
    GasIn gas;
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

template <int Dim>
double GasIn<Dim>::soundSpeed(const State& s) const
{
    return std::sqrt(gamma * constant * s.temperature);
}

template <int Dim>
double GasIn<Dim>::totalTemperature(const State& s) const
{
    return s.temperature + 0.5 * s.velocity.squaredNorm() / heatCapacity();
}

template <int Dim>
double GasIn<Dim>::totalPressure(const State& s) const
{
    return s.pressure
           * std::pow(totalTemperature(s) / s.temperature, gamma / (gamma - 1.0));
}

template <int Dim>
auto GasIn<Dim>::conserved(const State& s) const -> Conserved
{
    const double rho = density(s);
    Conserved    u;
    u << rho, rho * s.velocity, s.pressure / (gamma - 1.0) + 0.5 * rho * s.velocity.squaredNorm();
    return u;
}

template <int Dim>
auto GasIn<Dim>::state(const Conserved& u) const -> State
{
    State s;
    s.velocity    = u.template segment<Dim>(1) / u[0];
    s.pressure    = (gamma - 1.0) * (u[Dim + 1] - 0.5 * u[0] * s.velocity.squaredNorm());
    s.temperature = s.pressure / (constant * u[0]);
    return s;
}

template <int Dim>
auto GasIn<Dim>::flux(const State& s, const Vector& normal) const -> Conserved
{
    const Conserved u       = conserved(s);
    const double    through = s.velocity.dot(normal);
    Conserved       f       = through * u;
    f.template segment<Dim>(1) += s.pressure * normal;
    f[Dim + 1] += s.pressure * through;
    return f;
}

template <int Dim>
auto GasIn<Dim>::fluxJacobian(const State& s, const Vector& n) const -> Jacobian
{
    // Blazek, Computational Fluid Dynamics (2015), eq. A.40.
    const Vector& v       = s.velocity;
    const double           through = v.dot(n);
    const double           kinetic = 0.5 * (gamma - 1.0) * v.squaredNorm();
    const double enthalpy = heatCapacity() * s.temperature + 0.5 * v.squaredNorm();
    const double g        = gamma - 1.0;
    Jacobian     a;
    a << 0.0, n.transpose(), 0.0,
        kinetic * n - v * through,
        v * n.transpose() - g * n * v.transpose()
            + through * Eigen::Matrix<double, Dim, Dim>::Identity(),
        g * n,
        through * (kinetic - enthalpy), enthalpy * n.transpose() - g * through * v.transpose(),
        gamma * through;
    return a;
}

template <int Dim>
auto GasIn<Dim>::flux(const State& left, const State& right, const Vector& n,
                         double contact) const -> Conserved
{
    const double rhoL = density(left), rhoR = density(right);
    const double uL = left.velocity.dot(n), uR = right.velocity.dot(n);
    const double cL = soundSpeed(left), cR = soundSpeed(right);

    // Averages of Roe for the speeds of the outer waves.
    const double wL = std::sqrt(rhoL) / (std::sqrt(rhoL) + std::sqrt(rhoR)), wR = 1.0 - wL;
    const Vector v = wL * left.velocity + wR * right.velocity;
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
    const Vector along = side.velocity + (middle - normal) * n;
    inner << 1.0, along, outer[Dim + 1] / outer[0]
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

template struct GasIn<2>;
template struct GasIn<3>;
