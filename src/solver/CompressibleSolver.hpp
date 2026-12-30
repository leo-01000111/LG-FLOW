#pragma once

#include "core/BoundaryCondition.hpp"
#include "mesh/MeshRefinement.hpp"
#include "mesh/UnstructuredField.hpp"
#include "mesh/UnstructuredMesh.hpp"
#include "solver/BlockSystem.hpp"
#include "solver/FaceGeometry.hpp"
#include "solver/Gas.hpp"
#include "solver/LeastSquaresGradient.hpp"
#include "solver/TurbulenceModel.hpp"
#include "solver/WallForces.hpp"
#include "utils/Config.hpp"

#include <Eigen/Dense>
#include <memory>
#include <optional>
#include <string>
#include <vector>

/**
 * @brief Steady flow of an ideal gas at any speed above about Mach 0.1, in 2D or around an axis.
 *
 * Cell-centred finite volumes for mass, momentum and energy together (a density-based solver). Each
 * iteration is an implicit step in time with a time step of its own in every cell, and with the
 * CFL number `solver.cfl`, which starts low and grows.
 *
 * - Convection: HLLC fluxes (see Gas) between the values at the two sides of a face. With
 *   `solver.convection_scheme` = upwind those are the cell values (first order), with
 *   linear_upwind (default) they are extrapolated with gradients limited after Venkatakrishnan (1995).
 *   Between cells next to a shock the flux turns to HLL with the cube of the pressure ratio, as in
 *   Kim et al., J. Comput. Phys. 185 (2003).
 * - Friction and heat conduction: central, with the over-relaxed non-orthogonal correction. Without
 *   viscosity walls let the gas slip.
 * - Turbulence: `solver.turbulence` = SST, solved after every step. Its energy k is left out of the
 *   pressure and the total energy, and the turbulent Prandtl number is 0.9.
 * - The implicit side has the first-order fluxes of Rusanov, and is solved by a BlockSystem.
 *
 * With `mesh.adapt` = true the mesh refines itself: every `mesh.adapt_every` (100) steps, cells in
 * which the pressure changes much are split, up to `mesh.adapt_levels` (2) times, and cells in which it
 * changes little are joined again. The measure is the pressure gradient times the size of the cell, over
 * its mean over the area; above `mesh.adapt_refine` (2) a cell is split, below `mesh.adapt_coarsen`
 * (0.5) joined. It ends when next to nothing changes, or after MOST_ADAPTIONS.
 *
 * Boundary conditions, all pressures absolute [Pa] and temperatures in [K]:
 * - PRESSURE_INLET: `.pressure` and `.temperature` (293.15) are those of the gas at rest; it comes in
 *   at right angles.
 * - INLET: `.value_x`, `.value_y`, `.temperature`, and `.pressure`, which only counts where the gas
 *   comes in faster than sound.
 * - OUTLET: `.pressure`, which only counts where the gas leaves slower than sound.
 * - WALL: insulated, or at `.temperature` if given. SYMMETRY.
 *
 * Reference: Blazek, Computational Fluid Dynamics (2015), Ch. 4, 5, 6 and 8.
 */
class CompressibleSolver
{
public:
    /// Relative change of the turbulence in a step of a converged run.
    static constexpr double TURBULENCE_TOLERANCE = 1e-4;

    /// The mesh stays as it is after this many changes.
    static constexpr int MOST_ADAPTIONS = 10;

    /** @brief True for `solver.compressible` = true.
     *  @throws std::invalid_argument if it is neither true nor false. */
    [[nodiscard]] static bool isNeeded(const Config& config);

    /**
     * @brief Reads the settings; those of the sides in initialize().
     * @throws std::invalid_argument for invalid values.
     */
    explicit CompressibleSolver(const Config& config);

    /** @brief Makes or reads the mesh of the case and starts on it. */
    void initialize();
    /**
     * @brief Starts on a mesh from a uniform flow.
     * @throws std::invalid_argument if a side has no condition, or none gives a pressure.
     */
    void initialize(const UnstructuredMesh& mesh);

    /** @brief One step. @throws std::runtime_error if the solution is no longer finite. */
    void iterate();

    /** @brief Imbalance of the mass in the cells before the last step over that in the first ones. */
    [[nodiscard]] double residual() const { return m_residual; }
    /** @brief The residual is below `solver.tolerance` (1e-6). */
    [[nodiscard]] bool isConverged() const
    {
        return m_iteration > 0 && m_residual < m_tolerance
               && m_turbulenceResidual < TURBULENCE_TOLERANCE && !m_refinement;
    }
    /** @brief How often the mesh was changed. mesh() is another one after each time. */
    [[nodiscard]] int adaptions() const { return m_adaptions; }
    [[nodiscard]] int  iteration() const { return m_iteration; }

    [[nodiscard]] const UnstructuredMesh& mesh() const { return m_mesh; }
    [[nodiscard]] const Gas&              gas() const { return m_gas; }
    [[nodiscard]] const Gas::State&       state(CellId cell) const;
    /** @brief State at a point in a cell, on the profile that the scheme uses there. */
    [[nodiscard]] Gas::State stateAt(CellId cell, const Eigen::Vector2d& position) const;
    /** @brief State at a boundary face. */
    [[nodiscard]] const Gas::State& boundaryState(FaceId face) const;

    /** @brief The turbulence model; null in laminar flow. */
    [[nodiscard]] const TurbulenceModel* turbulence() const { return m_turbulence.get(); }
    /** @brief Friction of the gas on a WALL face, along the wall [Pa]. */
    [[nodiscard]] Eigen::Vector2d wallFriction(FaceId face) const;
    /** @brief Largest y+ of the cells at walls. With turbulence it should be about 1 or less. */
    [[nodiscard]] double largestYPlus() const;

    /** @brief Mass that leaves through a side [kg/s], per metre of depth without an axis. */
    [[nodiscard]] double massFlowOut(const std::string& patch) const;
    /** @brief Force of the gas on every wall, as in SimpleSolver. The pressure counts from `.pressure`
     *         of the first outlet, or from 0 without one. */
    [[nodiscard]] std::vector<WallForce> wallForces() const;

private:
    /// Condition of a boundary face.
    struct Side
    {
        BoundaryType          type{BoundaryType::WALL};
        Gas::State            given;
        bool                  hasTemperature{false};
    };
    /// One value per variable: pressure, velocity in x and y, temperature.
    using Values = Eigen::Vector4d;

    /// Prepares everything that belongs to a mesh, with the gas at rest or as it comes in.
    void setUp(const UnstructuredMesh& mesh);
    /// Refines the mesh where the pressure changes much, and carries the flow over.
    void adapt();
    [[nodiscard]] bool isTimeToAdapt() const;
    void readBoundaries();
    [[nodiscard]] Gas::State startState() const;
    /// State on a boundary face for a state of the gas next to it.
    [[nodiscard]] Gas::State onBoundary(int face, const Gas::State& inside) const;
    /// What passes a boundary face, without friction, per area.
    [[nodiscard]] Gas::Conserved boundaryFlux(int face, const Gas::State& inside) const;
    /// The gas sticks to this face.
    [[nodiscard]] bool isStickyWall(int face) const;
    void               computeGradients();
    /// State at the centre of a face, from the cell on one side.
    [[nodiscard]] Gas::State atFace(CellId cell, int face) const;
    /// Stress on a face times its area, and with it the power and the heat conducted (last).
    [[nodiscard]] Gas::Conserved viscousFlux(int face) const;
    /// One step of the turbulence model with the present flow.
    void solveTurbulence(const std::vector<Gas::Conserved>& flux);
    /// Eddy viscosity at a face times the density [Pa s].
    [[nodiscard]] double eddyViscosity(int face) const;
    /// Unit normal of a face, away from its owner.
    [[nodiscard]] Eigen::Vector2d normal(int face) const;

    Config m_config;
    Gas    m_gas;
    bool   m_axisymmetric{false};
    bool   m_secondOrder{true};
    double m_cfl{100.0};
    double m_tolerance{1e-6};
    double m_reference{0.0};  ///< Pressure level for forces [Pa].

    UnstructuredMesh          m_mesh;
    std::vector<FaceGeometry> m_geometry;
    std::vector<Side>         m_side;  ///< Per face; read at boundaries only.
    std::vector<Gas::State>   m_state;
    std::vector<Gas::State>   m_onBoundary;  ///< Per face.

    std::optional<LeastSquaresGradient> m_velocityGradient;
    std::optional<LeastSquaresGradient> m_scalarGradient;
    std::vector<Eigen::Matrix<double, 4, 2>> m_gradient;  ///< Per cell, of the Values.
    std::vector<Values>                      m_limiter;   ///< Per cell, 0 to 1.

    std::unique_ptr<TurbulenceModel> m_turbulence;
    double                           m_referenceDensity{1.0};  ///< For the turbulence model.

    std::unique_ptr<MeshRefinement> m_refinement;  ///< Null when the mesh is to stay.
    int                             m_adaptions{0};
    int                             m_lastAdaption{0};  ///< Step.
    int                             m_adaptEvery{100};
    int                             m_adaptLevels{2};
    double                          m_adaptRefine{2.0};
    double                          m_adaptCoarsen{0.5};
    bool                            m_adapts{false};

    BlockSystem m_system;
    double      m_residual{1.0};
    double      m_turbulenceResidual{0.0};
    double      m_firstChange{0.0};
    double      m_currentCfl{0.0};
    int         m_iteration{0};
};
