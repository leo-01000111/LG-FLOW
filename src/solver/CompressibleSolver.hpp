#pragma once

#include "core/BoundaryCondition.hpp"
#include "io/Checkpoint.hpp"
#include "mesh/MeshAdaption.hpp"
#include "mesh/MeshTraits.hpp"
#include "solver/BlockSystem.hpp"
#include "solver/FaceGeometry.hpp"
#include "solver/Gas.hpp"
#include "solver/HeatTransfer.hpp"
#include "solver/LeastSquaresGradient.hpp"
#include "solver/TurbulenceModel.hpp"
#include "solver/WallForces.hpp"
#include "utils/Config.hpp"

#include <Eigen/Dense>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

/**
 * @brief Flow of an ideal gas at any speed above about Mach 0.1, steady or in time, in 2D, around an axis
 *        or in 3D.
 *
 * Cell-centred finite volumes for mass, momentum and energy together (a density-based solver). Each
 * iteration is an implicit step in time with a time step of its own in every cell, and with the
 * CFL number `solver.cfl`, which starts low and grows.
 *
 * - Convection: HLLC fluxes (see Gas) between the values at the two sides of a face. With
 *   `solver.convection_scheme` = upwind those are the cell values (first order), with
 *   linear_upwind (default) they are extrapolated with gradients limited after Venkatakrishnan (1995).
 *   On faces that run along a shock the flux turns to HLL, after Quirk (1994), and the values are
 *   first order through the shock. Otherwise the limiter keeps switching there.
 * - Friction and heat conduction: central, with the over-relaxed non-orthogonal correction. Without
 *   viscosity walls let the gas slip.
 * - Turbulence: `solver.turbulence` = SST, solved a few times after every step. Its energy k is left out of the
 *   pressure and the total energy, and the turbulent Prandtl number is 0.9.
 * - The implicit side has the first-order fluxes of Rusanov, and is solved by a BlockSystem.
 *
 * With `mesh.adapt` = true a 2D mesh refines itself (see MeshAdaption).
 *
 * `solver.time_scheme` = bdf2 follows the flow in time, in steps of `solver.dt` [s], with second-order
 * backward differences (the first step is implicit Euler). Each of these steps is solved with the
 * iterations above, `solver.max_inner` (50) at most (dual time stepping, Blazek sec. 6.3). With
 * `solver.steady_start` = N it starts from the steady flow, for which it takes N steps at most.
 *
 * Boundary conditions, all pressures absolute [Pa] and temperatures in [K]:
 * - PRESSURE_INLET: `.pressure` and `.temperature` (293.15) are those of the gas at rest; it comes in
 *   at right angles.
 * - INLET: `.value_x`, `.value_y`, in 3D `.value_z`, `.temperature`, and `.pressure`, which only counts where the gas
 *   comes in faster than sound, in whatever direction. Then a shock can still leave through this side.
 * - OUTLET: `.pressure`, which only counts where the gas leaves slower than sound. If it is too low for that,
 *   the gas leaves at the speed of sound. The pressure is held on the face, so
 *   sound is reflected there. With `.sound` = leave a run in time lets it out, and only the mean pressure
 *   returns to the given one (Poinsot & Lele 1992, J. Comput. Phys. 101).
 * - WALL: insulated, at `.temperature`, or with `.heat_flux` [W/m2] into the gas. `.thermal` (insulated,
 *   temperature or heat_flux) chooses if there is more than one. SYMMETRY.
 *
 * Reference: Blazek, Computational Fluid Dynamics (2015), Ch. 4, 5, 6 and 8.
 */
template <int Dim>
class CompressibleSolverIn
{
public:
    using Mesh   = typename MeshTraits<Dim>::Mesh;
    using Face   = typename MeshTraits<Dim>::Face;
    using Cell   = typename MeshTraits<Dim>::Cell;
    using Vector = typename MeshTraits<Dim>::Vector;
    using Tensor = typename MeshTraits<Dim>::Tensor;
    template <typename T>
    using CellField = typename MeshTraits<Dim>::template Field<T>;
    using State     = typename GasIn<Dim>::State;
    using Conserved = typename GasIn<Dim>::Conserved;

    /// Relative change of the turbulence in a step of a converged run.
    static constexpr double TURBULENCE_TOLERANCE = 1e-4;
    /// In time, a step is solved once its imbalance fell by this factor.
    static constexpr double STEP_REDUCTION = 1e-3;

    /** @brief True for `solver.compressible` = true in a case of this many dimensions.
     *  @throws std::invalid_argument if it is neither true nor false. */
    [[nodiscard]] static bool isNeeded(const Config& config);

    /**
     * @brief Reads the settings; those of the sides in initialize().
     * @throws std::invalid_argument for invalid values.
     */
    explicit CompressibleSolverIn(const Config& config);

    /** @brief Makes or reads the mesh of the case and starts on it. */
    void initialize();
    /**
     * @brief Starts on a mesh from a uniform flow.
     * @throws std::invalid_argument if a side has no condition, or none gives a pressure.
     */
    void initialize(const Mesh& mesh);

    /** @brief Sets the flow at the centre of every cell, to start from. After initialize(). */
    void setState(const std::function<State(const Vector&)>& at);

    /** @brief The run can be stopped and continued: not on a mesh that refines itself. */
    [[nodiscard]] bool canContinue() const { return !m_adaption; }
    /** @brief The state of the run, for resume(). @throws std::logic_error if canContinue() is false. */
    [[nodiscard]] Checkpoint save() const;
    /**
     * @brief Goes on from a saved state, as SimpleSolver::resume() does. After initialize(), on the same mesh.
     *        With another order of the scheme the CFL number grows from its start again.
     * @throws std::runtime_error if the state is not one of this solver and mesh.
     */
    void resume(const Checkpoint& checkpoint);
    /** @brief Completed iterations of a steady run, or time steps. */
    [[nodiscard]] int steps() const { return isTransient() ? m_steps : m_iteration; }

    /** @brief One iteration: a step of a steady run, or a part of a time step.
     *  @throws std::runtime_error if the solution is no longer finite. */
    void iterate();
    /**
     * @brief One time step of a time-accurate run.
     * @return Iterations it took. isConverged() is false if they were not enough.
     * @throws std::logic_error if the run is steady.
     */
    int advance();
    /** @brief True for `solver.time_scheme` = bdf2. */
    [[nodiscard]] bool isTransient() const { return m_timeStep > 0.0; }
    /** @brief Time since the start [s]. */
    [[nodiscard]] double time() const { return m_startTime + m_steps * m_timeStep; }

    /** @brief Imbalance of the mass in the cells before the last step over that in the first ones. In
     *         time: of mass, momentum and energy, over that at the start of the time step. */
    [[nodiscard]] double residual() const { return m_residual; }
    /** @brief The residual is below `solver.tolerance` (1e-6); in time, the present step is solved. */
    [[nodiscard]] bool isConverged() const
    {
        return isSettled() && !(m_adaption && m_adaption->isActive());
    }
    /** @brief How often the mesh was changed. mesh() is another one after each time. */
    [[nodiscard]] int adaptions() const { return m_adaption ? m_adaption->count() : 0; }
    [[nodiscard]] int  iteration() const { return m_iteration; }

    [[nodiscard]] const Mesh& mesh() const { return m_mesh; }
    [[nodiscard]] const GasIn<Dim>&       gas() const { return m_gas; }
    [[nodiscard]] const State&       state(CellId cell) const;
    /** @brief State at a point in a cell, on the profile that the scheme uses there. */
    [[nodiscard]] State stateAt(CellId cell, const Vector& position) const;
    /** @brief State at a boundary face. */
    [[nodiscard]] const State& boundaryState(FaceId face) const;

    /** @brief The turbulence model; null in laminar flow. */
    [[nodiscard]] const TurbulenceModelIn<Dim>* turbulence() const { return m_turbulence.get(); }
    /** @brief Friction of the gas on a WALL face, along the wall [Pa]. */
    [[nodiscard]] Vector wallFriction(FaceId face) const;
    /** @brief Largest y+ of the cells at walls. With turbulence it should be about 1 or less. */
    [[nodiscard]] double largestYPlus() const;

    /** @brief The gas can pass this side: an inlet or an outlet. */
    [[nodiscard]] bool isOpen(const std::string& patch) const;
    /** @brief Mass that leaves through a side [kg/s], in 2D per metre of depth without an axis. */
    [[nodiscard]] double massFlowOut(const std::string& patch) const;
    /** @brief Force of the gas on every wall, as in SimpleSolver. The pressure counts from `.pressure`
     *         of the first outlet, or from 0 without one. */
    [[nodiscard]] std::vector<WallForceIn<Dim>> wallForces() const;
    /** @brief Heat into the gas through every wall, in the order of wallForces(): [W/m], or [W] in 3D and
     *         around an axis. Empty if all of them are insulated. */
    [[nodiscard]] std::vector<WallHeat> wallHeat() const;

private:
    /// Condition of a boundary face.
    struct Side
    {
        BoundaryType          type{BoundaryType::WALL};
        State            given;
        bool                  hasTemperature{false};
        bool                  letsSoundOut{false};
        double                heatFlux{0.0};  ///< Of a wall without a temperature, into the gas [W/m2].
    };
    /// One value per variable: pressure, velocity, temperature.
    using Values = Eigen::Matrix<double, Dim + 2, 1>;
    /// The gradients of the Values, one per row.
    using Slopes = Eigen::Matrix<double, Dim + 2, Dim>;

    /// Prepares everything that belongs to a mesh, with the gas at rest or as it comes in.
    void setUp(const Mesh& mesh);
    /// Refines the mesh where the pressure changes much, and carries the flow over.
    void adapt()
        requires(Dim == 2);
    /// Looks for the steady flow, for a run in time to start from.
    void settle();
    /// Notes the waves that come in through the outlets which let sound out, after a time step.
    void storeWaves();
    /// The present flow becomes that of the time step before.
    void beginStep();
    /// The residuals are below their limits.
    [[nodiscard]] bool isSettled() const;
    void readBoundaries();
    /** @brief Faster than sound, in whatever direction. */
    [[nodiscard]] bool isFast(const State& s) const;
    [[nodiscard]] State startState() const;
    /// State on a boundary face for a state of the gas next to it.
    [[nodiscard]] State onBoundary(int face, const State& inside) const;
    /// What passes a boundary face, without friction, per area.
    [[nodiscard]] Conserved boundaryFlux(int face, const State& inside) const;
    /// The gas sticks to this face.
    [[nodiscard]] bool isStickyWall(int face) const;
    void               findShocks();
    /// What to try after a run has diverged, for the message.
    [[nodiscard]] std::string advice() const;
    void               computeGradients();
    /// State at the centre of a face, from the cell on one side.
    [[nodiscard]] State atFace(CellId cell, int face) const;
    /// Stress on a face times its area, and with it the power and the heat conducted (last).
    [[nodiscard]] Conserved viscousFlux(int face) const;
    /// One step of the turbulence model with the present flow.
    void solveTurbulence(const std::vector<Conserved>& flux);
    /// Eddy viscosity at a face times the density [Pa s].
    [[nodiscard]] double eddyViscosity(int face) const;
    /// Unit normal of a face, away from its owner.
    [[nodiscard]] Vector normal(int face) const;

    Config m_config;
    GasIn<Dim> m_gas;
    bool   m_axisymmetric{false};
    bool   m_secondOrder{true};
    double m_cfl{100.0};
    int    m_collapsedFor{0};  ///< Steps in a row with cells close to 0 K.
    double m_tolerance{1e-6};
    double m_reference{0.0};  ///< Pressure level for forces [Pa].

    Mesh          m_mesh;
    std::vector<FaceGeometryIn<Dim>> m_geometry;
    std::vector<Side>         m_side;  ///< Per face; read at boundaries only.
    std::vector<State>   m_state;
    std::vector<State>   m_onBoundary;  ///< Per face.

    std::optional<LeastSquaresGradientIn<Dim>> m_velocityGradient;
    std::optional<LeastSquaresGradientIn<Dim>> m_scalarGradient;
    std::vector<Slopes> m_gradient;  ///< Per cell, of the Values.
    std::vector<Values>                      m_limiter;   ///< Per cell, 0 to 1.
    std::vector<double>                      m_shock;     ///< Per cell: 0 in smooth flow, 1 at a shock.
    std::vector<double>                      m_nearShock; ///< The highest m_shock of a cell and its neighbours.

    std::unique_ptr<TurbulenceModelIn<Dim>> m_turbulence;
    double                           m_referenceDensity{1.0};  ///< For the turbulence model.

    std::optional<MeshAdaption> m_adaption;

    double m_timeStep{0.0};  ///< 0 in a steady run [s].
    int    m_maxInner{50};
    int    m_steadyStart{0};  ///< Most steady steps before the first time step.
    int    m_steps{0};       ///< Completed time steps.
    double m_startTime{0.0};  ///< Time at step 0 [s]. Not 0 if `solver.dt` changed in a resumed run.
    /// The wave p - rho c u that comes in through an outlet, and rho c, both of the time step before.
    struct Wave
    {
        double incoming{0.0}, impedance{0.0}, sound{0.0};
    };
    std::vector<Wave> m_wave;  ///< Per face. Empty if no outlet lets sound out, or before the first step.
    double            m_size{1.0};  ///< Of the domain [m].
    std::vector<std::vector<Conserved>> m_before;  ///< Of the last one or two time steps, last first.

    BlockSystemIn<Dim + 2> m_system;
    double      m_residual{1.0};
    double      m_turbulenceResidual{0.0};
    double      m_firstChange{0.0};
    double      m_stepChange{0.0};  ///< Imbalance at the start of the time step.
    double      m_imbalance{0.0};
    double      m_currentCfl{0.0};
    int         m_iteration{0};
};

using CompressibleSolver       = CompressibleSolverIn<2>;
using VolumeCompressibleSolver = CompressibleSolverIn<3>;
