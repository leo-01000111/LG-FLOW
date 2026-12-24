#pragma once

#include "core/BoundaryCondition.hpp"
#include "core/Field.hpp"
#include "core/Mesh.hpp"
#include "io/VTKWriter.hpp"
#include "solver/MomentumSolver.hpp"
#include "solver/PressureSolver.hpp"
#include "solver/WallForces.hpp"
#include "utils/Config.hpp"

#ifdef LGFLOW_EXPERIMENTAL
#include "solver/SpallartAllmaras.hpp"
#include "solver/WallDistance.hpp"
#endif

#include <Eigen/Dense>
#include <optional>
#include <string>
#include <vector>

/**
 * @brief Top-level orchestrator for the incompressible Navier-Stokes solver.
 *
 * Implements the SIMPLE (Semi-Implicit Method for Pressure-Linked Equations)
 * algorithm for steady-state incompressible viscous flow:
 *
 *   Loop until convergence:
 *     1. Momentum predictor  -- solve for u* using explicit pressure gradient
 *     2. Pressure correction -- solve Poisson equation for p'
 *     3. Velocity correction -- u = u* - (dt/rho) * grad(p')
 *     4. Check residuals
 *
 * Boundary conditions enter through boundary-face fluxes during assembly
 * (walls and inlets at the domain edge, outlet pressure on the outlet face);
 * no cell values are overwritten after a step. The face data is built once
 * in initialize() and handed to each sub-solver.
 *
 * Reference: Patankar (1980), Ferziger & Peric (2020) Ch. 7.
 *
 * ### Initialization contract
 *
 * The object has two distinct lifecycle phases:
 *
 *   1. **Constructed** (after constructor): config parameters are loaded;
 *      no Mesh, Field, or PressureSolver storage is allocated.
 *
 *   2. **Initialized** (after initialize()): Mesh is built, Fields and
 *      PressureSolver are allocated and zeroed. All methods are safe to call.
 *
 * Calling pressure(), velocity(), step(), or run() before initialize() throws
 * std::logic_error with an actionable message.
 */
class NavierStokesSolver
{
public:
    /**
     * @brief Constructs the solver, reading all parameters from config.
     *
     * Only config parameters are read here; no mesh or field storage is
     * allocated. Call initialize() before using the solver.
     *
     * Required config keys (all have safe defaults):
     *   mesh.Nx (default 16), mesh.Ny (default 16)
     *   mesh.Lx (default 1.0), mesh.Ly (default 1.0)
     *   solver.dt (default 0.01), solver.rho (default 1.0)
     *   solver.nu (default 0.01), solver.tolerance (default 1e-6)
     *   solver.tolerance_continuity (default 1e-4)
     *
     * @param config Parsed configuration object.
     * @throws std::invalid_argument on an invalid parameter, or when
     *         solver.turbulence asks for a model in a build without
     *         LGFLOW_EXPERIMENTAL.
     */
    explicit NavierStokesSolver(const Config& config);

    /**
     * @brief Allocates the mesh, fields, and pressure solver; sets initial
     *        conditions to zero.
     *
     * Must be called before step(), run(), pressure(), or velocity().
     * Calling it more than once re-initializes everything (mesh rebuild,
     * fields zeroed).
     *
     * @throws std::invalid_argument (propagated from Mesh::load()) if config
     *         mesh parameters are invalid.
     */
    void initialize();

    /**
     * @brief Sets a volumetric momentum source used by every subsequent step().
     *
     * Acceleration per cell [m/s^2], added to the explicit right-hand side of
     * the momentum predictor (e.g. a body force, or a manufactured-solution
     * source). The field is copied. A later call replaces it; a zero field
     * removes its effect. initialize() clears it, so set it again after
     * re-initializing.
     *
     * @param source Field on velocity().mesh().
     * @throws std::logic_error       if called before initialize().
     * @throws std::invalid_argument  if the field is on a different mesh.
     */
    void setMomentumSource(const Field<Eigen::Vector2d>& source);

    /**
     * @brief Advances the solution by one SIMPLE iteration.
     *
     * SIMPLE loop order (must not be reordered without explanation):
     *   1. Momentum predictor
     *   2. Pressure correction (via PressureSolver)
     *   3. Velocity correction
     *   4. Apply boundary conditions
     *
     * @param dt Time step [s].
     * @throws std::logic_error if called before initialize().
     */
    void step(double dt);

    /**
     * @brief Runs the solver until convergence or maxIter is reached.
     *
     * Calls step() in a loop, logging progress every 50 iterations.
     * Stops when isConverged(): velocityResidual() < solver.tolerance AND
     * continuityResidual() < solver.tolerance_continuity.
     * Writes history.csv in output.dir with one row per iteration.
     * Writes VTK snapshots every output.vtk_interval iterations.
     *
     * @param maxIter Maximum number of SIMPLE iterations.
     * @throws std::logic_error   if called before initialize().
     * @throws std::runtime_error if history.csv cannot be created.
     */
    void run(int maxIter);

    /**
     * @brief Returns the current normalised velocity residual.
     *
     * Equivalent to velocityResidual(). Retained for API compatibility.
     *
     * @return ||u_new - u_old|| / max(||u_old||, 1e-12)
     */
    [[nodiscard]] double residual() const;

    /**
     * @brief Returns the current velocity residual.
     * @return ||u^{k+1} - u^k|| / max(||u^k||, 1e-12)
     */
    [[nodiscard]] double velocityResidual() const;

    /**
     * @brief Returns the current relative continuity residual.
     *
     * R_k / R_0 with R_k = ||∇·u*||_2 (boundary-aware Rhie-Chow divergence of
     * the momentum-predicted velocity) and R_0 the largest R_k of the first
     * CONTINUITY_REFERENCE_STEPS steps. Reported as 1 until R_0 is known and as
     * 0 if R_0 is zero (flow already divergence-free). The ratio cancels the
     * √N growth of the norm with cell count, so the value is comparable across
     * mesh refinements.
     *
     * @return Dimensionless relative continuity residual.
     */
    [[nodiscard]] double continuityResidual() const;

    /**
     * @brief True when every convergence criterion is met.
     * @return velocityResidual() < solver.tolerance AND
     *         continuityResidual() < solver.tolerance_continuity.
     */
    [[nodiscard]] bool isConverged() const;

    /**
     * @brief Returns the pressure-solver residual from the last step.
     * @return ||A p' - b||_2 from the last pressure-correction solve.
     */
    [[nodiscard]] double pressureResidual() const;

    /**
     * @brief Returns the effective time step used in the last step() call.
     *
     * May be smaller than the user-supplied dt when the CFL safety clamp
     * reduces the step to satisfy the convective or diffusive stability limit.
     * Returns the configured dt before the first call to step() or run()
     * (initialised to solver.dt in the constructor).
     *
     * @return dt_eff = min(dt, max_cfl_conv*h/||u||, max_cfl_diff*h²/ν)
     */
    [[nodiscard]] double dtEffective() const;

    /**
     * @brief Read-only access to the pressure field.
     * @throws std::logic_error if called before initialize().
     */
    [[nodiscard]] const Field<double>& pressure() const;

    /**
     * @brief Read-only access to the velocity field.
     * @throws std::logic_error if called before initialize().
     */
    [[nodiscard]] const Field<Eigen::Vector2d>& velocity() const;

    /**
     * @brief Force of the fluid on every WALL side for the current fields.
     * @return One entry per wall, see computeWallForces().
     * @throws std::logic_error if called before initialize().
     */
    [[nodiscard]] std::vector<WallForce> wallForces() const;

private:
    // ── Config parameters (set in constructor, immutable after) ──────────────
    // ConvectionScheme enum is defined in MomentumSolver.hpp (included above).
    int              m_cfgNx{16};
    int              m_cfgNy{16};
    double           m_cfgLx{1.0};
    double           m_cfgLy{1.0};
    double           m_dt{0.01};
    double           m_rho{1.0};
    double           m_nu{0.01};
    double           m_tolerance{1e-6};             ///< Velocity residual tolerance
    double           m_toleranceContinuity{1e-4};   ///< Relative continuity residual tolerance
    double           m_alphaU{0.7};         ///< Velocity under-relaxation factor
    double           m_alphaP{0.3};         ///< Pressure under-relaxation factor
    int              m_vtkInterval{100};    ///< Write VTK every N iterations
    std::string      m_outputDir{"output"};
    ConvectionScheme m_convScheme{ConvectionScheme::UPWIND}; ///< Convection scheme
    double           m_maxCflConv{0.5};     ///< Max convective CFL for dt clamp
    double           m_maxCflDiff{0.5};     ///< Max diffusive CFL for dt clamp
    int              m_pressureCorrectionsPerStep{1}; ///< Pressure-correction passes per SIMPLE step

    // ── Runtime state (valid only after initialize()) ─────────────────────────
    bool   m_initialized{false};
    double m_velResidual{1.0};      ///< ||u^{k+1} - u^k|| / max(||u^k||, 1e-12)
    double m_contResidual{1.0};     ///< Relative continuity residual R_k / R_0
    double m_contReference{0.0};    ///< R_0: max ||∇·u*||_2 over the first reference steps
    int    m_stepCount{0};          ///< SIMPLE steps since initialize()

    /// Steps over which R_0 is taken as the maximum raw continuity residual.
    /// The first step from rest is often unrepresentative (ANSYS Fluent uses
    /// the largest of the first five iterations for the same reason).
    static constexpr int CONTINUITY_REFERENCE_STEPS = 5;
    double m_pressureResidual{0.0}; ///< ||A p' - b||_2 from PressureSolver
    double m_dtEff{0.0};            ///< Effective dt after CFL clamp (set by step())

    Mesh m_mesh;  ///< Mesh is a value member; address is stable, safe to hold refs to it.

    /// Pressure field; empty until initialize().
    std::optional<Field<double>> m_pressure;

    /// Velocity field; empty until initialize().
    std::optional<Field<Eigen::Vector2d>> m_velocity;

    BoundaryCondition m_bc;

    /// Boundary-face closures built in initialize(); used for the continuity
    /// residual. Copies are handed to the momentum and pressure solvers.
    std::vector<VelocityBoundaryFace> m_velocityFaces;
    std::vector<PressureBoundaryFace> m_pressureFaces;

    /// Pressure solver; empty until initialize() (requires loaded mesh).
    std::optional<PressureSolver> m_pressureSolver;

    /// Momentum solver; empty until initialize() (requires loaded mesh).
    std::optional<MomentumSolver> m_momentumSolver;

    VTKWriter m_vtkWriter;  ///< VTK output writer; format from output.vtk_format.

#ifdef LGFLOW_EXPERIMENTAL
    // ── SA turbulence model (only active when solver.turbulence = SA) ─────────
    bool                            m_useSA{false};
    double                          m_nuTildeFreestream{0.0}; ///< ν̃ at inflow, default 3·ν
    double                          m_alphaNu{0.7};           ///< ν̃ under-relaxation
    std::optional<Field<double>>    m_wallDist;               ///< Wall distance [m]
    std::optional<Field<double>>    m_nuTilde;                ///< SA transported variable [m²/s]
    std::optional<Field<double>>    m_nuT;                    ///< Turbulent viscosity ν_t [m²/s]
    std::optional<SpallartAllmaras> m_saModel;
#endif

    // ── Turbulence hooks (no-ops / laminar without LGFLOW_EXPERIMENTAL) ──────

    /** @brief Reads the turbulence keys; throws if the model is not built. */
    void readTurbulenceConfig(const Config& config);

    /** @brief Allocates the turbulence fields; called by initialize(). */
    void initializeTurbulence();

    /**
     * @brief Momentum predictor with the viscosity of the active model.
     * @param uStar Predicted velocity (output).
     * @param uOld  Velocity of the previous step.
     */
    void solveMomentum(Field<Eigen::Vector2d>& uStar, const Field<Eigen::Vector2d>& uOld);

    /** @brief Advances the turbulence transport equation after the velocity commit. */
    void advanceTurbulence();

    /**
     * @brief Guards all methods that require prior initialization.
     *
     * @param callerName Name of the calling method for the error message.
     * @throws std::logic_error if m_initialized is false.
     */
    void checkInitialized(const char* callerName) const;
};
