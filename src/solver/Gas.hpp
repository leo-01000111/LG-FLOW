#pragma once

#include "utils/Config.hpp"

#include <Eigen/Dense>

/**
 * @brief An ideal gas with constant heat capacities, and the relations of its states, in 2 or 3
 *        dimensions.
 *
 * Config keys: `gas.gamma` (1.4), `gas.constant` [J/(kg K)] (287.05), `gas.viscosity` [Pa s]
 * (1.789e-5, 0 for a gas without friction), `gas.prandtl` (0.72).
 * Reference: Anderson, Modern Compressible Flow (2003), Ch. 3.
 */
template <int Dim>
struct GasIn
{
    using Vector = Eigen::Matrix<double, Dim, 1>;

    /** @brief State of the gas at a point. */
    struct State
    {
        double          pressure{0.0};     ///< Absolute [Pa].
        Vector          velocity{Vector::Zero()};  ///< [m/s]
        double          temperature{0.0};  ///< [K]
    };
    /// Mass, momentum in every direction and total energy per volume.
    using Conserved = Eigen::Matrix<double, Dim + 2, 1>;
    using Jacobian  = Eigen::Matrix<double, Dim + 2, Dim + 2>;

    double gamma{1.4};
    double constant{287.05};    ///< R [J/(kg K)].
    double viscosity{1.789e-5};  ///< Dynamic [Pa s].
    double prandtl{0.72};

    /**
     * @brief Reads the keys.
     * @throws std::invalid_argument for values without physical sense.
     */
    [[nodiscard]] static GasIn read(const Config& config);

    /** @brief Heat capacity at constant pressure [J/(kg K)]. */
    [[nodiscard]] double heatCapacity() const { return gamma * constant / (gamma - 1.0); }
    /** @brief Density [kg/m³]. */
    [[nodiscard]] double density(const State& s) const
    {
        return s.pressure / (constant * s.temperature);
    }
    /** @brief Speed of sound [m/s]. */
    [[nodiscard]] double soundSpeed(const State& s) const;
    /** @brief Speed over the speed of sound. */
    [[nodiscard]] double mach(const State& s) const { return s.velocity.norm() / soundSpeed(s); }
    /** @brief Pressure after the gas comes to rest without loss [Pa]. */
    [[nodiscard]] double totalPressure(const State& s) const;
    /** @brief Temperature after the gas comes to rest [K]. */
    [[nodiscard]] double totalTemperature(const State& s) const;

    /** @brief What a volume of the gas holds. */
    [[nodiscard]] Conserved conserved(const State& s) const;
    /** @brief The state of what conserved() gives. */
    [[nodiscard]] State state(const Conserved& u) const;
    /** @brief What the gas carries through a face, per area. @param normal Unit vector. */
    [[nodiscard]] Conserved flux(const State& s, const Vector& normal) const;
    /** @brief Derivative of flux() by conserved(). */
    [[nodiscard]] Jacobian fluxJacobian(const State& s, const Vector& normal) const;

    /**
     * @brief Flux between two states, HLLC with the wave speeds of Einfeldt.
     *
     * Reference: Toro, Riemann Solvers and Numerical Methods for Fluid Dynamics (2009), sec. 10.4-10.6.
     * @param contact Share of HLLC, the rest is HLL. HLL smears layers in which the gas slides past
     *        other gas, but HLLC alone lets the cells along a shock drift apart (Quirk 1994).
     */
    [[nodiscard]] Conserved flux(const State& left, const State& right,
                                 const Vector& normal,
                                 double contact = 1.0) const;
};

using Gas = GasIn<2>;
