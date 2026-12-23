#pragma once

#include "core/BoundaryCondition.hpp"
#include "core/Field.hpp"
#include "core/Mesh.hpp"

#include <Eigen/Dense>
#include <Eigen/IterativeLinearSolvers>
#include <Eigen/SparseCore>

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

/**
 * @brief Convection discretization options.
 *
 * Defined here so both MomentumSolver and NavierStokesSolver share the same enum.
 * UPWIND:  First-order donor-cell (upwind) — unconditionally stable.
 * CENTRAL: Second-order Gauss face-average — more accurate, less dissipative.
 */
enum class ConvectionScheme { CENTRAL, UPWIND };

/**
 * @brief Solves the semi-implicit momentum predictor step of SIMPLE.
 *
 * For each velocity component φ ∈ {ux, uy}, assembles and solves:
 *
 *   (V_P/dt + ν Σ_f a_f) φ*_P − ν Σ_f a_f φ*_nb = b_P
 *
 * where:
 *   a_f   = A_f / |x_N − x_P|  (face diffusion coefficient)
 *   b_P   = (V_P/dt) φ^k_P  −  V_P (u·∇)φ|^k_P  −  V_P (1/ρ) ∂p^k/∂φ_P
 *
 * - Viscous diffusion: implicit (central, 2nd order) — removes explicit CFL constraint.
 * - Convection: explicit (upwind or central, selected per call).
 * - Boundary faces: once setBoundaryFaces() has been called, Dirichlet faces
 *   (walls, inlets) contribute the wall-normal viscous flux ν·A·(u_b − u_P)/d_b
 *   with d_b the half-cell distance to the face, upwind convection uses the face
 *   value as donor, and the pressure gradient uses the face pressure closure.
 *   Without boundary faces, all boundaries are zero-gradient (legacy behaviour).
 * - Linear solver: conjugate gradient with an incomplete-Cholesky preconditioner
 *   (SPD system), SparseLU as a fallback; the variable-ν overload uses SparseLU.
 *
 * Reference: Ferziger, Perić & Street, 4th ed. (2020), Section 7.4 (eq. 7.17).
 */
class MomentumSolver
{
public:
    /**
     * @brief Constructs bound to a mesh.
     * @param mesh Mesh (must outlive this object).
     */
    explicit MomentumSolver(const Mesh& mesh);

    /**
     * @brief Supplies the boundary closure used by every subsequent solve().
     *
     * Call once after construction (NavierStokesSolver::initialize()). The lists
     * must come from BoundaryCondition::buildVelocityFaces() / buildPressureFaces()
     * for the same mesh.
     *
     * @param velocityFaces Velocity closure for every boundary face.
     * @param pressureFaces Pressure closure, same face order as velocityFaces.
     * @throws std::invalid_argument if the lists differ in size.
     */
    void setBoundaryFaces(std::vector<VelocityBoundaryFace> velocityFaces,
                          std::vector<PressureBoundaryFace> pressureFaces);

    /**
     * @brief Sets or clears an explicit volumetric momentum source.
     *
     * The source is an acceleration per cell [m/s^2], added to the explicit
     * right-hand side of every subsequent solve() (both overloads, both
     * convection schemes), evaluated at cell centres (midpoint rule). It does
     * not enter the matrix, so the cached factorisation stays valid.
     * Passing std::nullopt removes the source.
     *
     * @param source Field on this solver's mesh, or std::nullopt.
     * @throws std::invalid_argument if the field is on a different mesh.
     */
    void setMomentumSource(std::optional<Field<Eigen::Vector2d>> source);

    /**
     * @brief Solves the momentum predictor; writes result to uStar.
     *
     * Under-relaxation is embedded into the matrix (Patankar 1980, eq. 6.36):
     *   a_P_mod = a_P / α_u
     *   b_mod   = b + (1 − α_u)/α_u · a_P · u^k_P
     * This preserves mass conservation in u* so the pressure-corrected velocity
     * can be committed directly without a post-solve mixing step.
     *
     * @param uStar     Output: intermediate velocity u* (written in place).
     * @param uOld      Velocity field u^k from the previous SIMPLE iteration.
     * @param pressure  Pressure field p^k from the previous SIMPLE iteration.
     * @param dt        Effective time step [s]. Must be > 0.
     * @param rho       Fluid density [kg/m³]. Must be > 0.
     * @param nu        Kinematic viscosity [m²/s]. Must be >= 0.
     * @param scheme    Convection scheme (UPWIND or CENTRAL).
     * @param alphaU    Velocity under-relaxation factor in (0, 1]. Default 1.0 (no relaxation).
     * @throws std::invalid_argument on bad parameter values.
     * @throws std::runtime_error if the linear solve fails or produces non-finite values.
     */
    void solve(Field<Eigen::Vector2d>&       uStar,
               const Field<Eigen::Vector2d>& uOld,
               const Field<double>&          pressure,
               double                        dt,
               double                        rho,
               double                        nu,
               ConvectionScheme              scheme,
               double                        alphaU = 1.0);

    /** @brief Solves the momentum predictor with spatially varying effective viscosity.
     *
     *  Same as the scalar-nu overload but the face diffusion coefficient uses
     *  cell-averaged nu_eff = (nuEff[owner] + nuEff[neighbour]) / 2 per face.
     *  Used when the SA turbulence model provides a non-uniform ν_t field.
     *
     *  Reference: Ferziger, Perić & Street (2020) §7.4 with variable ν_eff.
     *
     *  @param nuEffField  Effective kinematic viscosity ν + ν_t per cell [m²/s].
     *  @param uStar       Output: intermediate velocity u* (written in place).
     *  @param uOld        Velocity field u^k from the previous SIMPLE iteration.
     *  @param pressure    Pressure field p^k from the previous SIMPLE iteration.
     *  @param dt          Effective time step [s]. Must be > 0.
     *  @param rho         Fluid density [kg/m³]. Must be > 0.
     *  @param scheme      Convection scheme (UPWIND or CENTRAL).
     *  @param alphaU      Velocity under-relaxation factor in (0, 1]. Default 1.0.
     *  @throws std::invalid_argument on bad parameter values.
     *  @throws std::runtime_error if the linear solve fails or produces non-finite values.
     */
    void solve(Field<Eigen::Vector2d>&       uStar,
               const Field<Eigen::Vector2d>& uOld,
               const Field<double>&          pressure,
               const Field<double>&          nuEffField,
               double                        dt,
               double                        rho,
               ConvectionScheme              scheme,
               double                        alphaU = 1.0);

private:
    /**
     * @brief Explicit momentum source −(u·∇)u − (1/ρ)∇p per cell, shared by both solve() overloads.
     * @param uOld   Velocity u^k [m/s].
     * @param pressure Pressure p^k [Pa].
     * @param rho    Density [kg/m³].
     * @param scheme Convection scheme.
     * @param bSrcX  Output: x-component source [m/s²].
     * @param bSrcY  Output: y-component source [m/s²].
     */
    void computeExplicitSource(const Field<Eigen::Vector2d>& uOld,
                               const Field<double>&          pressure,
                               double                        rho,
                               ConvectionScheme              scheme,
                               Field<double>&                bSrcX,
                               Field<double>&                bSrcY) const;

    /**
     * @brief Adds the user momentum source, if any, to the explicit source.
     * @param bSrcX In/out: x-component source [m/s^2].
     * @param bSrcY In/out: y-component source [m/s^2].
     */
    void addMomentumSource(Field<double>& bSrcX, Field<double>& bSrcY) const;

    const Mesh* m_mesh;

    /// User momentum source [m/s^2]; empty means none.
    std::optional<Field<Eigen::Vector2d>> m_momentumSource;

    std::vector<VelocityBoundaryFace> m_velocityFaces;  ///< Empty → legacy zero-gradient
    std::vector<PressureBoundaryFace> m_pressureFaces;  ///< Same order as m_velocityFaces

    /// Dirichlet face velocity on each side, for upwind donor values at the
    /// boundary; std::nullopt where the face is zero-gradient.
    /// West/east indexed by j (size Ny), south/north by i (size Nx).
    std::vector<std::optional<Eigen::Vector2d>> m_westValue, m_eastValue;
    std::vector<std::optional<Eigen::Vector2d>> m_southValue, m_northValue;

    /**
     * @brief Inputs the scalar-ν momentum matrix depends on, besides the mesh
     *        and the boundary closure.
     *
     * Stored as the bit patterns of dt, ν and α_u: this is a cache identity
     * check ("is this exactly the matrix already factorised?"), not a numerical
     * comparison, so no tolerance applies.
     */
    struct MatrixKey
    {
        std::uint64_t dt{0};
        std::uint64_t nu{0};
        std::uint64_t alphaU{0};
        bool operator==(const MatrixKey&) const = default;
    };

    /// Preconditioned CG solver for the scalar-ν momentum matrix.
    using CgSolver = Eigen::ConjugateGradient<Eigen::SparseMatrix<double>,
                                              Eigen::Lower | Eigen::Upper,
                                              Eigen::IncompleteCholesky<double>>;

    /// The assembled matrix and the solver set up on it. Kept together on the
    /// heap because the solver refers to the matrix it was computed on, so the
    /// matrix must not move while the solver is in use.
    struct LinearSystem
    {
        Eigen::SparseMatrix<double> matrix;
        CgSolver                    cg;
    };

    /// Relative residual ||b − A x|| / ||b|| at which the momentum CG stops.
    /// Tight enough that the validation metrics match SparseLU to every
    /// printed digit (Ghia Re = 100 and Re = 1000, 2026-11-28).
    static constexpr double MOMENTUM_CG_TOLERANCE = 1e-12;

    /// Scalar-ν momentum system, reused while m_factorizationKey matches;
    /// empty until the first solve() and after setBoundaryFaces(). The
    /// variable-ν overload does not use it.
    std::unique_ptr<LinearSystem> m_system;
    MatrixKey m_factorizationKey;
};
