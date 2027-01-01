#pragma once

#include "core/BoundaryCondition.hpp"
#include "io/Checkpoint.hpp"
#include "io/VTKWriter.hpp"
#include "mesh/MeshAdaption.hpp"
#include "mesh/MeshTraits.hpp"
#include "solver/FanCurve.hpp"
#include "solver/AlgebraicMultigrid.hpp"
#include "solver/TurbulenceModel.hpp"
#include "solver/FaceGeometry.hpp"
#include "solver/FaceSystem.hpp"
#include "solver/HeatTransfer.hpp"
#include "solver/LeastSquaresGradient.hpp"
#include "core/RotatingZone.hpp"
#include "solver/WallForces.hpp"
#include "utils/Config.hpp"

#include <Eigen/Dense>
#include <array>
#include <Eigen/SparseCholesky>
#include <Eigen/SparseCore>
#include <optional>
#include <string>
#include <utility>
#include <vector>

/** @brief What flows through a fan, a sheet that raises the pressure. */
struct FanResult
{
    std::string name;
    double      jump;  ///< Pressure behind it less that in front [Pa].
    double      area;  ///< [m²]
    double      flow;  ///< Volume flux in its direction [m³/s].

    /** @brief Force on the fluid in its direction [N]; that on the fan is the opposite. */
    [[nodiscard]] double thrust() const { return jump * area; }
    /** @brief Power that the fluid gets [W]. */
    [[nodiscard]] double power() const { return jump * flow; }
};

/**
 * @brief SIMPLE solver for incompressible flow on unstructured meshes in 2 or 3 dimensions.
 *
 * Collocated finite volumes. Shapes, solid bodies and parabolic inlets only work
 * in 2D. One iteration:
 *   1. momentum predictor: implicit upwind convection and diffusion, with the rest of the
 *      second-order scheme on the right-hand side (deferred correction);
 *   2. pressure correction from the Rhie-Chow face fluxes;
 *   3. correction of fluxes, velocity and pressure.
 *
 * The face fluxes are stored. After step 3 they conserve mass to round-off with the direct
 * pressure solver, and to 1e-4 of the imbalance before it with multigrid. The converged
 * solution does not depend on the relaxation factors or, in a steady run, on any time step.
 *
 * - Diffusion: over-relaxed non-orthogonal correction (Jasak 1996, PhD thesis, sec. 3.3.1.3).
 * - Convection: `upwind`, or `linear_upwind` with least-squares gradients (second order).
 * - Pressure on faces: linear interpolation corrected for skewness; extrapolated to walls.
 * - Pressure inlets: `.pressure` is the total pressure of fluid that comes in at right angles.
 * - Outlets of a flow with an inlet: fluid that comes back in starts from rest.
 * - Time: steady, or second-order backward differences (BDF2, first step implicit Euler).
 * - Heat: with `heat.enabled`, step 4 solves the temperature, which drives the flow through
 *   buoyancy in the next iteration (see HeatTransfer).
 * - Rotor: with `rotor.speed`, part of a steady 2D flow is solved in a turning frame (see
 *   RotatingZone).
 * - Fans: thin lines of a Drawing, and in 3D sheets (see Sheet), with `bc.NAME.type` = FAN raise the pressure by
 *   `bc.NAME.pressure_jump` [Pa] where the flow goes through them, in the direction of the sheet, or by
 *   what the file `bc.NAME.curve` says for the flow through them (see FanCurve).
 * - With `mesh.adapt` = true the mesh of a steady 2D run refines itself (see MeshAdaption).
 * - Boundaries: conditions act on the faces; cells are never overwritten.
 *
 * Config keys: `mesh.file` (Gmsh 2.x ASCII, or a Drawing), or a shape (see ShapeMesher), or `mesh.Nx`,
 * `mesh.Ny`, `mesh.Lx` and `mesh.Ly` for a plain rectangle, in 3D with `mesh.Nz` and
 * `mesh.Lz` for a box; `solver.{rho,nu,alpha_u,alpha_p}`,
 * `solver.convection_scheme` (`linear_upwind` by default), `solver.tolerance`,
 * `solver.tolerance_continuity`, `solver.pressure_solver` (`direct`, `multigrid`, or `auto`:
 * multigrid above 40 000 cells, 2 000 in 3D), `solver.time_scheme` (`steady` or `bdf2`), `solver.dt` and
 * `solver.max_inner` (bdf2 only), `output.dir`, `output.vtk_interval`, and for every patch
 * of the mesh `bc.<patch>.type` (a wall if absent for the patch `shape`) with `.value_x` (or `.value`),
 * `.value_y` and `.value_z`; `bc.<patch>.pressure` [Pa] of an outlet (static) or a pressure inlet.
 *
 * References: Patankar (1980); Rhie & Chow (1983); Ferziger, Perić & Street (2020) Ch. 7-9.
 */
template <int Dim>
class SimpleSolver
{
public:
    using Mesh   = typename MeshTraits<Dim>::Mesh;
    using Face   = typename MeshTraits<Dim>::Face;
    using Vector = typename MeshTraits<Dim>::Vector;
    using Tensor = typename MeshTraits<Dim>::Tensor;
    template <typename T>
    using CellField = typename MeshTraits<Dim>::template Field<T>;

    /**
     * @brief True for a case only this solver runs. In 2D: a mesh file, a shape, heat,
     *        turbulence or an axis. In 3D: `mesh.dimensions` = 3.
     */
    [[nodiscard]] static bool isNeeded(const Config& config);

    /**
     * @brief True for `mesh.axis` = x: the flow is the same all around the line y = 0, as in a
     *        pipe, and y is the distance from it. There is no swirl. Forces and flow rates are
     *        those of the whole pipe.
     */
    [[nodiscard]] static bool isAxisymmetric(const Config& config);

    /**
     * @brief Reads the settings; the patches are read in initialize().
     * @throws std::invalid_argument on invalid parameter values.
     */
    explicit SimpleSolver(const Config& config);

    /**
     * @brief Meshes the domain around `shape.type`, loads `mesh.file` or divides the rectangle
     * into `mesh.Nx` x `mesh.Ny` cells, then does the same as initialize(mesh).
     */
    void initialize();

    /**
     * @brief Starts on a mesh built elsewhere: from rest, or with a turbulence model from the
     *        mean velocity of the inlets.
     * @param mesh  Mesh with connectivity; copied.
     * @param solid Mesh of a solid body that conducts heat (see HeatTransfer); copied.
     * @throws std::invalid_argument if a patch of the mesh has no boundary condition, or a
     *         boundary face has no patch.
     */
    void initialize(const Mesh& mesh, const Mesh* solid = nullptr);

    /** @brief Sets the velocity, for example as the initial state of a transient run. */
    void setVelocity(const CellField<Vector>& velocity);

    /**
     * @brief Sets the temperature, for example as the initial state of a transient run.
     * @throws std::logic_error without heat.
     */
    void setTemperature(const CellField<double>& temperature);

    /** @brief The run can be stopped and continued: not on a mesh that refines itself. */
    [[nodiscard]] bool canContinue() const { return !m_adaption; }
    /**
     * @brief The state of the run, for resume().
     * @throws std::logic_error before initialize(), or if canContinue() is false.
     */
    [[nodiscard]] Checkpoint save() const;
    /**
     * @brief Goes on from a saved state.
     *
     * Takes the place of initialize(), with the mesh of the state unless the case asks for another one. After
     * initialize() the mesh has to be the same.
     *
     * Settings may have changed in between. A steady run can go on in time, and the other way round; the steps
     * count from 0 then. With another `solver.dt` the first time step is of first order, as in a new run.
     * @throws std::runtime_error if the state is not one of this solver and mesh.
     */
    void resume(const Checkpoint& checkpoint);
    /** @brief Completed iterations of a steady run, or time steps. */
    [[nodiscard]] int steps() const { return isTransient() ? m_timeStep : m_iteration; }

    /** @brief One SIMPLE iteration; within a time step when the scheme is bdf2. */
    void iterate();

    /**
     * @brief One time step: iterates until converged or `solver.max_inner` is reached.
     * @return Iterations used.
     * @throws std::logic_error in a steady run.
     */
    int advance();

    /**
     * @brief Steady: iterates to convergence. bdf2: takes time steps.
     *
     * Writes history.csv and .vtk snapshots to `output.dir`; a bdf2 run also writes the wall
     * forces of every time step to forces_history.csv. Saves the state now and then, see Autosave. After
     * resume() the files go on where they ended.
     * @param maxIter Largest number of iterations, or number of time steps. See lastStep() for a resumed run.
     */
    void run(int maxIter);

    /** @brief Relative velocity change of the last iteration. */
    [[nodiscard]] double velocityResidual() const;
    /** @brief Mass imbalance of the predicted fluxes over its largest early value. */
    [[nodiscard]] double continuityResidual() const;
    /** @brief Relative temperature change of the last iteration; 0 without heat. */
    [[nodiscard]] double temperatureResidual() const;
    /** @brief All residuals are below their tolerances. */
    [[nodiscard]] bool isConverged() const;
    /** @brief How often `mesh.adapt` changed the mesh. mesh() and the fields are others after that. */
    [[nodiscard]] int adaptions() const;
    /** @brief True for a time-accurate (bdf2) run. */
    [[nodiscard]] bool isTransient() const;
    /** @brief Physical time reached by a bdf2 run [s]. */
    [[nodiscard]] double time() const;

    /** @brief Pressure [Pa], 0 at outlets. */
    [[nodiscard]] const CellField<double>& pressure() const;
    /** @brief Velocity [m/s]. */
    [[nodiscard]] const CellField<Vector>& velocity() const;
    /** @brief Velocity at a point of a cell, from the cell value and its gradient. */
    [[nodiscard]] Vector velocityAt(CellId cell, const Vector& point) const;
    /** @brief Pressure at a point of a cell, from the cell value and its gradient. */
    [[nodiscard]] double pressureAt(CellId cell, const Vector& point) const;
    /** @brief The temperature equation; null without `heat.enabled`. */
    [[nodiscard]] const HeatTransferIn<Dim>* heat() const;
    /** @brief The turbulence model; null in laminar flow. */
    [[nodiscard]] const TurbulenceModelIn<Dim>* turbulence() const;
    /** @brief The mesh in use. */
    [[nodiscard]] const Mesh& mesh() const;
    /** @brief Volume flux of every face, from owner to neighbour or outwards [m²/s]. */
    [[nodiscard]] const std::vector<double>& faceFluxes() const;

    /** @brief Pressure at a boundary face [Pa], extrapolated on walls. */
    [[nodiscard]] double boundaryPressure(FaceId face) const;

    /** @brief Friction of the fluid on a WALL face, along the wall [Pa]. */
    [[nodiscard]] Vector wallFriction(FaceId face) const;

    /** @brief Largest y+ of the cell centres next to walls. Turbulent runs need about 1 or less. */
    [[nodiscard]] double largestYPlus() const;

    /** @brief Force of the fluid on every WALL patch, [N], or per metre of depth [N/m] in 2D. Around an
     *         axis [N], along the axis only. */
    [[nodiscard]] std::vector<WallForceIn<Dim>> wallForces() const;

    /**
     * @brief Torque of the fluid on the walls in the zone of `rotor.*` around its axis, per metre
     *        of depth [N], counter-clockwise; nothing without a rotor.
     *
     * Times the speed of rotation, its negative is the power the rotor gives to the fluid.
     */
    [[nodiscard]] std::optional<double> rotorTorque() const;

    /**
     * @brief The outlets and pressure inlets of a flow whose rate is a result, because a pressure
     *        inlet or a rotor drives it. Empty for other flows.
     */
    [[nodiscard]] std::vector<std::string> pressureSides() const;

    /** @brief The fans of the case. */
    [[nodiscard]] std::vector<FanResult> fans() const;

    /** @brief Volume flux out of the domain through a patch [m³/s], per metre of depth in 2D without an
     *         axis. */
    [[nodiscard]] double flowOut(const std::string& patch) const;

private:
    enum class Convection { UPWIND, LINEAR_UPWIND };
    enum class TimeScheme { STEADY, BDF2 };

    void checkInitialized(const char* caller) const;
    /// Prepares everything that belongs to a mesh, with the flow of a new run.
    void setUp(const Mesh& mesh, const Mesh* solid);
    /// Changes the mesh to suit the flow, and carries the flow over.
    void adapt();
    /// The residuals are below their limits.
    [[nodiscard]] bool isSettled() const;
    void readBoundaries();
    /// Fluxes of the turning frame and the cells in it, for the mesh in use.
    void initializeRotor();
    void initializeFans();
    /// Puts the rises of the fans on their faces.
    void setJumps();
    /// Moves the rise of every fan with a curve towards what the curve says for the flow.
    void followFanCurves();
    /// By how much the pressure rises over an interior face, from the owner to the neighbour [Pa].
    [[nodiscard]] double jump(int face) const;
    /// m_gradP of the present pressure, without the steps of fans.
    void updatePressureGradient();
    /// What carries momentum and turbulence through the faces: m_flux less that of the frame.
    [[nodiscard]] std::vector<double> relativeFlux() const;
    /** @brief The velocity, and k and ε, of an inlet from `bc.NAME.profile`. */
    void setProfile(int patch, const std::string& file);
    void setParabola(int patch, const Vector& mean);
    void updateBoundaryValues();
    void solveMomentum();
    void correctPressure();
    void storeOldState();
    [[nodiscard]] std::vector<double> facePressures() const;
    [[nodiscard]] Vector interpolate(const CellField<Vector>& field,
                                              int face) const;
    /// Flux of the interpolated velocity, corrected for skewness with the current gradient.
    [[nodiscard]] double interpolatedFlux(const CellField<Vector>& velocity,
                                          int face) const;
    /// Averaged over the area of all inlets; zero without any.
    [[nodiscard]] Vector meanInletVelocity() const;
    /// Molecular plus eddy viscosity at a face [m²/s].
    [[nodiscard]] double viscosity(int face) const;
    [[nodiscard]] Vector viscousFlux(int face) const;

    Config      m_config;
    std::string m_meshFile;
    double      m_rho{1.0};
    double      m_nu{0.01};
    double      m_alphaU{0.7};
    double      m_alphaP{0.3};
    double      m_tolerance{1e-6};
    double      m_toleranceContinuity{1e-4};
    double      m_dt{0.01};
    int         m_maxInner{50};
    int         m_vtkInterval{100};
    std::string m_outputDir{"output"};
    Convection  m_convection{Convection::LINEAR_UPWIND};
    TimeScheme  m_timeScheme{TimeScheme::STEADY};

    bool   m_initialized{false};
    int    m_iteration{0};     ///< Since initialize() or the start of the time step.
    int    m_timeStep{0};      ///< Completed time steps.
    double m_startTime{0.0};   ///< Time at step 0 [s]. Not 0 if `solver.dt` changed in a resumed run.
    bool   m_resumed{false};
    double m_velResidual{1.0};
    double m_contResidual{1.0};
    double m_contReference{0.0};

    Mesh                                m_mesh;
    std::vector<FaceGeometryIn<Dim>>    m_geometry;
    std::vector<BoundaryType>           m_faceType;       ///< Read for boundary faces only.
    std::vector<Vector>        m_faceVelocity;   ///< At boundary faces.
    std::vector<double>                 m_facePressure;   ///< Static, at outlets and pressure inlets.
    std::vector<double>                 m_givenPressure;  ///< As in the case: static or total.
    std::vector<double> m_inletK, m_inletEpsilon;  ///< Per face from profiles, NaN elsewhere.
    std::vector<double>                 m_flux;
    std::optional<RotatingZone>         m_rotor;
    std::optional<MeshAdaption>         m_adaption;
    bool                                m_axisymmetric{false};  ///< Around y = 0; areas per radian.
    std::vector<char>                   m_turns;      ///< Per cell; empty without a rotor.
    std::vector<double>                 m_frameFlux;  ///< (w x r)·S; empty without a rotor.
    struct Fan
    {
        int    patch;
        double jump;    ///< [Pa]
        Vector across;  ///< Unit vector in its direction.
        std::optional<FanCurve>                curve;
        std::vector<std::pair<CellId, Vector>> gradient;  ///< What a step of 1 Pa leaves in m_gradP.
    };
    std::vector<Fan>                       m_fans;
    std::vector<double>                    m_jump;          ///< Per face; empty without fans.
    double m_fanResidual{0.0};  ///< Largest distance from a curve, over its largest rise.
    std::optional<LeastSquaresGradientIn<Dim>> m_velocityGradient;
    std::optional<LeastSquaresGradientIn<Dim>> m_pressureGradient;
    std::optional<HeatTransferIn<Dim>>  m_heat;
    /// From the owner and the neighbour of an interior face to its centre, cut to what is safe
    /// to extrapolate over.
    std::vector<std::array<Vector, 2>> m_reach;
    std::unique_ptr<TurbulenceModelIn<Dim>> m_turbulence;

    std::optional<CellField<double>>          m_pressure;
    std::optional<CellField<Vector>> m_velocity;
    std::optional<CellField<Vector>> m_gradP;
    std::optional<CellField<Tensor>> m_gradU;
    std::vector<double>                               m_response;  ///< V/a_P per cell [s].

    /// Velocity of the last two time steps, newest first, and by how much the face fluxes
    /// differed from the interpolated velocity.
    std::vector<CellField<Vector>> m_oldVelocity;
    std::vector<std::vector<double>>                m_oldFluxExcess;

    bool      m_hasOutlet{false};  ///< Or a pressure inlet: the pressure level is known.
    bool m_hasInlet{false};  ///< Then what enters through an outlet is backflow.
    VTKWriter m_vtkWriter;

    enum class PressureMethod
    {
        AUTO,
        DIRECT,
        MULTIGRID
    };

    /// Solution of the pressure correction equation with the chosen method.
    [[nodiscard]] Eigen::VectorXd solvePressure(const AlgebraicMultigrid::Matrix& matrix,
                                                const Eigen::VectorXd&            imbalance);

    PressureMethod     m_pressureMethod{PressureMethod::AUTO};
    FaceSystem         m_system;  ///< Of momentum, then of the pressure correction.
    /// What the faces give in solveMomentum() and correctPressure(), kept to not allocate it each time.
    std::vector<FaceSystem::Share<Dim>> m_momentumShares;
    std::vector<FaceSystem::Share<1>>   m_massShares;
    AlgebraicMultigrid m_multigrid;
    int                m_freshSteps{0};       ///< Multigrid iterations right after a set-up.
    bool               m_levelsAreOld{true};  ///< The next solve sets the levels up again.

    /// The pattern of the pressure matrix never changes, so it is analysed once.
    Eigen::SimplicialLDLT<Eigen::SparseMatrix<double>> m_pressureSolver;
    bool                                               m_patternKnown{false};
};

using UnstructuredNavierStokesSolver = SimpleSolver<2>;
using VolumeNavierStokesSolver       = SimpleSolver<3>;
