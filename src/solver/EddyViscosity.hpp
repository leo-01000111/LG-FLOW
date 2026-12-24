#pragma once

#include "core/BoundaryCondition.hpp"
#include "mesh/UnstructuredField.hpp"
#include "mesh/UnstructuredMesh.hpp"
#include "solver/FaceGeometry.hpp"
#include "solver/LeastSquaresGradient.hpp"
#include "utils/Config.hpp"

#include <Eigen/Dense>
#include <optional>
#include <span>
#include <vector>

/**
 * @brief Spalart-Allmaras turbulence model on an unstructured mesh, for steady flow.
 *
 * Solves for ν̃, from which the eddy viscosity ν_t = ν̃ f_v1 follows:
 *
 *   ∇·(u ν̃) = c_b1 S̃ ν̃ − c_w1 f_w (ν̃/d)² + 1/σ [∇·((ν + ν̃) ∇ν̃) + c_b2 |∇ν̃|²]
 *
 * This is the standard model without the trip term f_t2 ("SA-noft2"), with S̃ limited as in
 * Allmaras, Johnson and Spalart (2012), ICCFD7-1902, eq. 12. Finite volumes with central
 * diffusion; convection is upwind or linear upwind. ν̃ is 0 on walls and
 * `turbulence.inlet_ratio` times ν at inlets.
 *
 * Reference: Spalart and Allmaras (1994), La Recherche Aérospatiale 1, 5-21;
 * https://tmbwg.github.io/turbmodels/spalart.html
 */
class EddyViscosity
{
public:
    /** @throws std::invalid_argument for a bad `turbulence.*` value. */
    EddyViscosity(const Config& config, bool linearUpwind);

    /**
     * @brief Starts from the inlet value everywhere.
     * @param mesh      Must outlive this object, like @p geometry.
     * @param faceTypes Boundary type per face.
     * @throws std::invalid_argument if the mesh has no wall.
     */
    void initialize(const UnstructuredMesh& mesh, std::span<const FaceGeometry> geometry,
                    std::span<const BoundaryType> faceTypes);

    /**
     * @brief One relaxed solve of the ν̃ equation.
     * @param flux     Volume flux of every face [m²/s].
     * @param gradient Velocity gradient per cell, G(i, j) = ∂u_i/∂x_j.
     * @throws std::runtime_error if ν̃ is not finite.
     */
    void solve(std::span<const double>                   flux,
               const UnstructuredField<Eigen::Matrix2d>& gradient);

    /** @brief Eddy viscosity at a face, 0 on walls [m²/s]. */
    [[nodiscard]] double atFace(int face) const;
    /** @brief Eddy viscosity of a cell [m²/s]. */
    [[nodiscard]] double inCell(CellId cell) const;
    /** @brief Molecular viscosity of the fluid [m²/s]. */
    [[nodiscard]] double molecular() const { return m_nu; }
    /** @brief Distance from the cell centre to the nearest wall [m]. */
    [[nodiscard]] double wallDistance(CellId cell) const;
    /** @brief Relative change of ν̃ in the last solve. */
    [[nodiscard]] double residual() const;

private:
    void computeWallDistance();

    double m_nu{0.01};
    double m_alpha{0.7};
    double m_inlet{0.03};  ///< ν̃ at inlets [m²/s].
    bool   m_linearUpwind;
    double m_residual{1.0};

    const UnstructuredMesh*       m_mesh{nullptr};
    std::span<const FaceGeometry> m_geometry;
    std::vector<BoundaryType>     m_faceType;
    std::vector<double>           m_distance;
    std::vector<double>           m_faceValue;  ///< ν̃ on walls and at inlets.

    std::optional<LeastSquaresGradient>      m_gradientOf;
    std::optional<UnstructuredField<double>> m_nuTilde;
};
