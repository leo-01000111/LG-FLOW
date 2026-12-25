#pragma once

#include "solver/TurbulenceModel.hpp"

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
class EddyViscosity : public TurbulenceModel
{
public:
    /** @throws std::invalid_argument for a bad `turbulence.*` value. */
    EddyViscosity(const Config& config, bool linearUpwind);

    void initialize(const UnstructuredMesh& mesh, std::span<const FaceGeometry> geometry,
                    std::span<const BoundaryType> faceTypes, double speed) override;
    void solve(std::span<const double>                   flux,
               const UnstructuredField<Eigen::Matrix2d>& gradient) override;
    [[nodiscard]] double inCell(CellId cell) const override;

private:
    double m_inlet{0.03};  ///< ν̃ at inlets [m²/s].
    bool   m_linearUpwind;

    std::vector<double>                      m_faceValue;  ///< ν̃ on walls and at inlets.
    std::optional<UnstructuredField<double>> m_nuTilde;
};
