#pragma once

#include "core/BoundaryCondition.hpp"
#include "core/Field.hpp"

#include <Eigen/Dense>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

/**
 * @brief Force of the fluid on one wall: [N] in 3D, [N/m] per metre of depth in 2D.
 *
 * The pressure part is measured from the pressure level of the solution: p = 0
 * at an outlet. Without an outlet the level is arbitrary, so the pressure force
 * on a single side is too; the sum over a closed box does not depend on it.
 */
template <int Dim>
struct WallForceIn
{
    using Vector = Eigen::Matrix<double, Dim, 1>;
    std::string wall;                      ///< Patch name, e.g. "bottom".
    Vector      pressure{Vector::Zero()};  ///< Pressure part.
    Vector      viscous{Vector::Zero()};   ///< Friction part.

    /** @brief Sum of both parts. */
    [[nodiscard]] Vector total() const { return pressure + viscous; }
};

using WallForce = WallForceIn<2>;

/**
 * @brief Integrates pressure and friction over the wall faces.
 *
 * With n the unit normal out of the fluid, u_b the wall velocity and d the
 * distance from the cell centre to the face:
 *
 *   F_pressure = Σ p_f n A,   F_viscous = Σ ρ ν (u_P − u_b) A / d
 *
 * These are the boundary fluxes of the momentum predictor with opposite sign
 * (p_f is the owner value, one-sided first-order gradient at the wall), so at
 * convergence they balance the momentum fluxes of the other boundaries.
 * Reference: Ferziger, Perić & Street (2020) Ch. 8 (wall boundary conditions).
 *
 * @param velocityFaces Velocity closure of every boundary face.
 * @param pressureFaces Pressure closure, same face order.
 * @param velocity      Cell-centred velocity [m/s].
 * @param pressure      Cell-centred pressure [Pa].
 * @param rho           Density [kg/m³].
 * @param nu            Kinematic viscosity at the wall [m²/s].
 * @return One entry per wall patch, in face order; empty without walls.
 * @throws std::invalid_argument if the two face lists do not match.
 */
[[nodiscard]] std::vector<WallForce>
computeWallForces(std::span<const VelocityBoundaryFace> velocityFaces,
                  std::span<const PressureBoundaryFace> pressureFaces,
                  const Field<Eigen::Vector2d>&         velocity,
                  const Field<double>&                  pressure,
                  double                                rho,
                  double                                nu);

/**
 * @brief Writes the forces as CSV, one row per wall and a last row "all".
 *
 * Columns: wall,pressure_x,pressure_y,viscous_x,viscous_y,total_x,total_y [N/m].
 *
 * @param path   File to create or replace.
 * @param forces Result of computeWallForces().
 * @throws std::runtime_error if the file cannot be written.
 */
void writeWallForces(const std::filesystem::path& path, std::span<const WallForce> forces);
/** @brief The same in 3D, with z columns, in N. */
void writeWallForces(const std::filesystem::path& path, std::span<const WallForceIn<3>> forces);

/** @brief Sum over the walls, named "all". */
[[nodiscard]] WallForce sumWallForces(std::span<const WallForce> forces);
