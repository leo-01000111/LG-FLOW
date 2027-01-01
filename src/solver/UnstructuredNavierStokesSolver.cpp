#include "solver/UnstructuredNavierStokesSolver.hpp"

#include "io/GmshReader.hpp"
#include "io/RunFiles.hpp"
#include "mesh/CaseMesh.hpp"
#include "mesh/CellOrder.hpp"
#include "mesh/Sheet.hpp"
#include "mesh/RectangleMesher.hpp"
#include "mesh/ShapeMesher.hpp"
#include "sketch/Sketch.hpp"
#include "solver/FreeEdge.hpp"
#include "solver/InletProfile.hpp"
#include "solver/TransportSolver.hpp"
#include "solver/Turbulence.hpp"
#include "utils/Parallel.hpp"
#include "utils/Interrupt.hpp"
#include "utils/Logger.hpp"


#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <map>
#include <numbers>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace
{
/// The continuity residual is relative to its largest value in these iterations.
constexpr int CONTINUITY_REFERENCE_ITERATIONS = 5;
/// Each momentum solve reduces its residual by this factor; the outer loop does the rest.
constexpr double MOMENTUM_REDUCTION = 1e-3;
constexpr int    MOMENTUM_MAX_STEPS = 200;
/// A turbulent run goes from upwind to linear upwind over these iterations. Starting from rest
/// with linear upwind can diverge in the thin cells at a leading edge.
constexpr int TURBULENT_START = 100;
/// Keeps divisions by a norm finite for a flow at rest.
constexpr double TINY = 1e-300;
/// A run with a speed above that of light [m/s] has diverged, long before it gives NaN.
constexpr double DIVERGED = 3e8;
/// How far the rise of a fan goes to its curve in one iteration. The flow follows with a delay.
constexpr double FAN_RELAXATION = 0.1;
/// How far it may be from the curve in the end, over the largest rise.
constexpr double FAN_TOLERANCE = 1e-4;
constexpr double TURN     = 2.0 * std::numbers::pi;

/// An inlet whose velocity is given.
bool isInlet(BoundaryType type)
{
    return type == BoundaryType::INLET || type == BoundaryType::PARABOLIC_INLET;
}

/// The pressure is given and the flow rate is a result.
bool isOpen(BoundaryType type)
{
    return type == BoundaryType::OUTLET || type == BoundaryType::PRESSURE_INLET;
}

std::string toUpper(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return s;
}

BoundaryType parseBCType(const std::string& text)
{
    const std::string s = toUpper(text);
    if (s == "INLET")           return BoundaryType::INLET;
    if (s == "PARABOLIC_INLET") return BoundaryType::PARABOLIC_INLET;
    if (s == "PRESSURE_INLET")  return BoundaryType::PRESSURE_INLET;
    if (s == "OUTLET")          return BoundaryType::OUTLET;
    if (s == "WALL")            return BoundaryType::WALL;
    if (s == "SYMMETRY")        return BoundaryType::SYMMETRY;
    throw std::invalid_argument("UnstructuredNavierStokesSolver: unknown BC type '" + text + "'");
}

void require(bool ok, const char* message)
{
    if (!ok)
        throw std::invalid_argument(std::string("UnstructuredNavierStokesSolver: ") + message);
}

/// Up to this size `auto` factorises the pressure matrix, which is faster there. In 3D the
/// factors fill up much sooner.
template <int Dim>
constexpr Eigen::Index DIRECT_MAX_CELLS = Dim == 2 ? 40000 : 2000;

/// Multigrid leaves this share of the mass imbalance; the next iteration sees the rest.
constexpr double PRESSURE_REDUCTION = 1e-4;
constexpr int    PRESSURE_MAX_STEPS = 60;
/// The coarse levels are kept until a solve takes this many iterations more than with new ones.
/// Setting them up costs about as much as ten iterations.
constexpr int    PRESSURE_EXTRA_STEPS = 3;

std::size_t at(int index) { return static_cast<std::size_t>(index); }
}  // namespace

template <int Dim>
SimpleSolver<Dim>::SimpleSolver(const Config& config)
    : m_config(config)
{
    m_meshFile            = config.get<std::string>("mesh.file", std::string("mesh.msh"));
    m_rho                 = config.get<double>("solver.rho", 1.0);
    m_nu                  = config.get<double>("solver.nu", 0.01);
    m_alphaU              = config.get<double>("solver.alpha_u", 0.7);
    m_alphaP              = config.get<double>("solver.alpha_p", 0.3);
    m_tolerance           = config.get<double>("solver.tolerance", 1e-6);
    m_toleranceContinuity = config.get<double>("solver.tolerance_continuity", 1e-4);
    m_dt                  = config.get<double>("solver.dt", 0.01);
    m_maxInner            = config.get<int>("solver.max_inner", 50);
    m_vtkInterval         = config.get<int>("output.vtk_interval", 100);
    m_outputDir           = config.get<std::string>("output.dir", std::string("output"));

    require(m_rho > 0.0, "solver.rho must be > 0");
    require(m_nu > 0.0, "solver.nu must be > 0");
    require(m_alphaU > 0.0 && m_alphaU <= 1.0, "solver.alpha_u must be in (0, 1]");
    require(m_alphaP > 0.0 && m_alphaP <= 1.0, "solver.alpha_p must be in (0, 1]");
    require(m_tolerance > 0.0, "solver.tolerance must be > 0");
    require(m_toleranceContinuity > 0.0, "solver.tolerance_continuity must be > 0");
    require(m_dt > 0.0, "solver.dt must be > 0");
    require(m_maxInner > 0, "solver.max_inner must be > 0");
    require(m_vtkInterval > 0, "output.vtk_interval must be > 0");

    const std::string scheme = toUpper(
        config.get<std::string>("solver.convection_scheme", std::string("linear_upwind")));
    require(scheme == "UPWIND" || scheme == "LINEAR_UPWIND",
            "solver.convection_scheme must be upwind or linear_upwind");
    m_convection = scheme == "UPWIND" ? Convection::UPWIND : Convection::LINEAR_UPWIND;

    const std::string time =
        toUpper(config.get<std::string>("solver.time_scheme", std::string("steady")));
    require(time == "STEADY" || time == "BDF2", "solver.time_scheme must be steady or bdf2");
    m_timeScheme = time == "BDF2" ? TimeScheme::BDF2 : TimeScheme::STEADY;

    const std::string pressure =
        toUpper(config.get<std::string>("solver.pressure_solver", std::string("auto")));
    require(pressure == "AUTO" || pressure == "DIRECT" || pressure == "MULTIGRID",
            "solver.pressure_solver must be auto, direct or multigrid");
    m_pressureMethod = pressure == "DIRECT"      ? PressureMethod::DIRECT
                       : pressure == "MULTIGRID" ? PressureMethod::MULTIGRID
                                                 : PressureMethod::AUTO;

    Parallel::setThreads(config.get<int>("solver.threads", 0));

    m_rotor = RotatingZone::read(config);
    require(Dim == 2 || !m_rotor, "a rotor only works in 2D yet");
    require(m_timeScheme == TimeScheme::STEADY || !m_rotor, "a rotor only works in a steady run");

    m_axisymmetric = isAxisymmetric(config);
    require(Dim == 2 || !m_axisymmetric, "mesh.axis only works in 2D");
    require(!m_axisymmetric || !m_rotor, "mesh.axis does not work with a rotor");
    require(!m_axisymmetric || !HeatTransfer::hasSolid(config),
            "mesh.axis does not work with a solid body that conducts heat");

    if (HeatTransfer::isEnabled(config))
        m_heat.emplace(config, m_convection == Convection::LINEAR_UPWIND);
    if (MeshAdaption::isEnabled(config))
    {
        require(Dim == 2, "mesh.adapt only works in 2D yet");
        require(m_timeScheme == TimeScheme::STEADY, "mesh.adapt only works in a steady run");
        require(!HeatTransfer::hasSolid(config),
                "mesh.adapt does not work with a solid body that conducts heat");
        require(!m_rotor, "mesh.adapt does not work with a rotor");
        m_adaption.emplace(config, MeshAdaption::Quantity::VELOCITY);
        require(m_heat || m_adaption->quantity() != MeshAdaption::Quantity::TEMPERATURE,
                "mesh.adapt_by = temperature needs heat");
    }
    m_turbulence = TurbulenceModelIn<Dim>::create(config, m_convection == Convection::LINEAR_UPWIND);
    if (m_turbulence)
    {
        require(m_timeScheme == TimeScheme::STEADY,
                "solver.turbulence only works in a steady run");
        require(!m_heat, "solver.turbulence does not work with heat yet");
    }
}

template <int Dim>
bool SimpleSolver<Dim>::isAxisymmetric(const Config& config)
{
    const std::string axis = toUpper(config.get<std::string>("mesh.axis", std::string("none")));
    require(axis == "NONE" || axis == "X", "mesh.axis must be none or x");
    return axis == "X";
}

template <int Dim>
bool SimpleSolver<Dim>::isNeeded(const Config& config)
{
    const bool is3D = config.get<int>("mesh.dimensions", 2) == 3;
    if constexpr (Dim == 3)
        return is3D;
    else
    {
        bool profile       = false;
        bool pressureGiven = false;
        for (const char* side : {"left", "right", "bottom", "top"})
        {
            const std::string key = std::string("bc.") + side;
            profile = profile || !config.get<std::string>(key + ".profile", std::string()).empty();
            pressureGiven = pressureGiven || std::abs(config.get<double>(key + ".pressure", 0.0)) > 0.0
                            || toUpper(config.get<std::string>(key + ".type", std::string()))
                                   == "PRESSURE_INLET";
        }
        return !is3D
               && (pressureGiven || profile || isAxisymmetric(config) || config.has("mesh.file")
                   || ShapeMesher::hasShape(config)
                   || HeatTransfer::isEnabled(config) || MeshAdaption::isEnabled(config)
                   || RotatingZone::read(config).has_value()
                   || turbulenceKind(config) != TurbulenceKind::LAMINAR);
    }
}

template <int Dim>
void SimpleSolver<Dim>::initialize()
{
    if constexpr (Dim == 2)
    {
        if (ShapeMesher::hasShape(m_config))
        {
            const bool                solid  = HeatTransfer::hasSolid(m_config);
            const ShapeMesher::Meshes meshes = ShapeMesher::meshes(m_config, solid);
            initialize(meshes.fluid, solid ? &meshes.solid : nullptr);
            return;
        }
        if (!m_config.has("mesh.file") && m_config.has("mesh.Nx"))
        {
            initialize(rectangleMesh(m_config));
            return;
        }
    }
    else if (!m_config.has("mesh.file"))
    {
        if (HeatTransfer::hasSolid(m_config) && ShapeMesher::hasShape(m_config))
            throw std::invalid_argument("UnstructuredNavierStokesSolver: a shape that conducts "
                                        "heat only works in 2D");
        initialize(volumeCaseMesh(m_config));
        return;
    }
    if constexpr (Dim == 2)
        if (isShape(m_meshFile))
        {
            initialize(drawingMesh(readShape(m_meshFile), m_config));
            return;
        }
    Mesh       mesh;
    GmshReader       reader;
    reader.read(m_meshFile, mesh);
    if constexpr (Dim == 3)
        mesh = inSpatialOrder(mesh);
    initialize(mesh);
}

template <int Dim>
void SimpleSolver<Dim>::initialize(const Mesh& mesh,
                                                const Mesh* solid)
{
    if constexpr (Dim == 2)
        if (m_adaption)
            m_adaption->start(mesh);
    m_iteration     = 0;
    m_timeStep      = 0;
    m_startTime     = 0.0;
    m_resumed       = false;
    m_velResidual   = 1.0;
    m_contResidual  = 1.0;
    m_contReference = 0.0;
    setUp(mesh, solid);
    Logger::get().info("UnstructuredNavierStokesSolver::initialize() - "
                       + std::to_string(m_mesh.numCells()) + " cells, "
                       + std::to_string(m_mesh.numFaces()) + " faces");
}

template <int Dim>
void SimpleSolver<Dim>::setUp(const Mesh& mesh, const Mesh* solid)
{
    m_mesh = mesh;
    m_geometry = faceGeometry(m_mesh);
    m_system   = FaceSystem(m_mesh.numCells(), faceLinks<Dim>(m_mesh));
    if constexpr (Dim == 2)
        if (m_axisymmetric)
        {
            // Everything that flows through a face or is kept in a cell counts per radian.
            m_mesh = mesh.revolved();
            for (int f = 0; f < m_mesh.numFaces(); ++f)
            {
                const Face&   face = m_mesh.face(FaceId{f});
                const double  r    = face.area > 0.0 ? face.centre.y() : 0.0;
                FaceGeometry& g    = m_geometry[at(f)];
                g.area *= r;
                g.diffusion *= r;
                g.oblique *= r;
            }
        }
    readBoundaries();
    initializeRotor();

    std::vector<bool> velocityKnown(at(m_mesh.numFaces()), false);
    std::vector<bool> pressureKnown(at(m_mesh.numFaces()), false);
    m_hasOutlet = false;
    m_hasInlet  = false;
    for (int f = m_mesh.numInteriorFaces(); f < m_mesh.numFaces(); ++f)
    {
        const BoundaryType type = m_faceType[at(f)];
        pressureKnown[at(f)]    = isOpen(type);
        velocityKnown[at(f)]    = !isOpen(type) && type != BoundaryType::SYMMETRY;
        m_hasOutlet             = m_hasOutlet || pressureKnown[at(f)];
        m_hasInlet = m_hasInlet || isInlet(type) || type == BoundaryType::PRESSURE_INLET;
    }
    m_velocityGradient.emplace(m_mesh, velocityKnown);
    m_pressureGradient.emplace(m_mesh, pressureKnown);
    // Around the free edge of a wall without thickness the layers of thin cells lean over, and the way to the
    // face centre can lead through several of them. A gradient is no guide that far. Elsewhere the whole
    // correction is needed: with this limit the drag of an aerofoil is 5 to 8 % too low.
    const std::vector<FreeEdge<Dim>> freeEdge = freeEdges(m_mesh);
    Parallel::forRange(m_mesh.numInteriorFaces(), [&](int first, int last) {
        for (int f = first; f < last; ++f)
        {
            const Face& face = m_mesh.face(FaceId{f});
            if (std::ranges::none_of(face.nodes, [&](NodeId n) {
                    return freeEdge[at(toInt(n))].normal.squaredNorm() > 0.0;
                }))
                continue;
            Vector& skew  = m_geometry[at(f)].skew;
            double  share = 1.0;
            for (const CellId c : {face.owner, face.neighbour})
                share = std::min({share, m_velocityGradient->safeShare(c, skew),
                                  m_pressureGradient->safeShare(c, skew)});
            skew *= share;
        }
    });
    initializeFans();
    m_reach.clear();
    for (int f = 0; f < m_mesh.numInteriorFaces(); ++f)
    {
        const Face& face = m_mesh.face(FaceId{f});
        const auto      from = [&](CellId cell) -> Vector {
            const Vector offset = face.centre - m_mesh.cell(cell).centre;
            return m_velocityGradient->safeShare(cell, offset) * offset;
        };
        m_reach.push_back({from(face.owner), from(face.neighbour)});
    }
    require(Dim == 2 || !solid, "a solid body only works in 2D");
    if (m_heat)
        m_heat->initialize(m_mesh, m_geometry, m_faceType, m_timeScheme == TimeScheme::STEADY,
                           solid);
    if (m_turbulence)
    {
        double speed = 0.0;
        for (const Vector& u : m_faceVelocity)
            speed = std::max(speed, u.norm());
        if (!(speed > 0.0))
        {
            // Pressure alone drives the flow. Bernoulli tells how fast it can get.
            double rise = 0.0, low = std::numeric_limits<double>::max(), high = -low;
            for (int f = m_mesh.numInteriorFaces(); f < m_mesh.numFaces(); ++f)
                if (isOpen(m_faceType[at(f)]))
                {
                    low  = std::min(low, m_givenPressure[at(f)]);
                    high = std::max(high, m_givenPressure[at(f)]);
                    rise = high - low;
                }
            for (const Fan& fan : m_fans)
                rise = std::max(rise, fan.curve ? fan.curve->largest() : std::abs(fan.jump));
            speed = std::sqrt(2.0 * rise / m_rho);
        }
        if (!m_inletK.empty())
            m_turbulence->setInlet(m_inletK, m_inletEpsilon);
        m_turbulence->initialize(m_mesh, m_geometry, m_faceType, speed);
    }

    m_pressure.emplace(m_mesh, 0.0);
    // From rest, the flow around a tilted aerofoil often blows up while it gets going.
    m_velocity.emplace(m_mesh, m_turbulence ? meanInletVelocity() : Vector::Zero());
    m_gradP.emplace(m_mesh, Vector::Zero());
    m_gradU.emplace(m_mesh, Tensor::Zero());
    m_response.assign(at(m_mesh.numCells()), 0.0);
    m_oldVelocity.clear();
    m_oldFluxExcess.clear();
    m_patternKnown  = false;
    m_multigrid.regroup();
    m_levelsAreOld  = true;
    m_initialized   = true;
    setVelocity(*m_velocity);
}

template <int Dim>
void SimpleSolver<Dim>::adapt()
{
    if constexpr (Dim == 2)
    {
        *m_gradU = m_velocityGradient->compute(*m_velocity, m_faceVelocity);
        updateBoundaryValues();
        updatePressureGradient();
        const std::size_t   old = at(m_mesh.numCells());
        std::vector<double> size(old), gradient(old);
        for (std::size_t c = 0; c < old; ++c)
        {
            const CellId cell{static_cast<int>(c)};
            size[c]     = m_mesh.cell(cell).volume;
            gradient[c] = m_adaption->quantity() == MeshAdaption::Quantity::PRESSURE
                              ? (*m_gradP)[cell].norm()
                          : m_adaption->quantity() == MeshAdaption::Quantity::VELOCITY
                              ? (*m_gradU)[cell].norm()
                              : m_heat->gradient(cell).norm();
        }
        const auto sources = m_adaption->change(m_iteration, gradient);
        if (!sources)
            return;
        // A part of a cell takes its place on the profile in it, joined cells their mean.
        const std::vector<std::vector<double>> before =
            m_turbulence ? m_turbulence->unknowns() : std::vector<std::vector<double>>{};
        std::vector<std::vector<double>> after(before.size());
        std::vector<double>              pressure, temperature;
        std::vector<Vector>              velocity;
        for (const MeshAdaption::Source& source : *sources)
        {
            const CellId first = source.cells.front();
            for (std::size_t q = 0; q < before.size(); ++q)
                after[q].push_back(
                    meanOf(source, size, 0.0, [&](CellId k) { return before[q][at(toInt(k))]; }));
            pressure.push_back(source.split ? pressureAt(first, source.centre)
                                            : meanOf(source, size, 0.0,
                                                     [&](CellId k) { return (*m_pressure)[k]; }));
            velocity.push_back(source.split ? velocityAt(first, source.centre)
                                            : meanOf(source, size, Vector(Vector::Zero()),
                                                     [&](CellId k) { return (*m_velocity)[k]; }));
            if (m_heat)
                temperature.push_back(source.split
                                          ? m_heat->temperatureAt(first, source.centre)
                                          : meanOf(source, size, 0.0, [&](CellId k) {
                                                return m_heat->temperature()[k];
                                            }));
        }
        std::vector<double> rise;
        for (const Fan& fan : m_fans)
            rise.push_back(fan.jump);
        setUp(m_adaption->mesh(), nullptr);
        for (std::size_t k = 0; k < m_fans.size(); ++k)
            m_fans[k].jump = rise[k];
        if (!m_fans.empty())
            setJumps();
        CellField<Vector> start(m_mesh, Vector::Zero());
        CellField<double> warmth(m_mesh, 0.0);
        for (int c = 0; c < m_mesh.numCells(); ++c)
        {
            (*m_pressure)[CellId{c}] = pressure[at(c)];
            start[CellId{c}]         = velocity[at(c)];
            if (m_heat)
                warmth[CellId{c}] = temperature[at(c)];
        }
        setVelocity(start);
        if (m_heat)
            m_heat->setTemperature(warmth);
        if (m_turbulence)
            m_turbulence->setUnknowns(after);
    }
}

template <int Dim>
auto SimpleSolver<Dim>::meanInletVelocity() const -> Vector
{
    Vector sum  = Vector::Zero();
    double area = 0.0;
    for (int f = m_mesh.numInteriorFaces(); f < m_mesh.numFaces(); ++f)
        if (isInlet(m_faceType[at(f)]))
        {
            const double part = m_mesh.face(FaceId{f}).area;
            sum += part * m_faceVelocity[at(f)];
            area += part;
        }
    return area > 0.0 ? Vector(sum / area) : sum;
}

template <int Dim>
void SimpleSolver<Dim>::setVelocity(
    const CellField<Vector>& velocity)
{
    checkInitialized("setVelocity");
    require(velocity.size() == m_mesh.numCells(), "setVelocity: wrong number of cells");
    for (int c = 0; c < m_mesh.numCells(); ++c)
        (*m_velocity)[CellId{c}] = velocity[CellId{c}];
    m_flux.assign(at(m_mesh.numFaces()), 0.0);
    for (int f = m_mesh.numInteriorFaces(); f < m_mesh.numFaces(); ++f)
        if (m_faceType[at(f)] == BoundaryType::PRESSURE_INLET)  // its velocity follows the flux
            m_flux[at(f)] =
                (*m_velocity)[m_mesh.face(FaceId{f}).owner].dot(m_geometry[at(f)].area);
    updateBoundaryValues();
    for (int f = 0; f < m_mesh.numFaces(); ++f)
        m_flux[at(f)] = (f < m_mesh.numInteriorFaces() ? interpolate(*m_velocity, f)
                                                       : m_faceVelocity[at(f)])
                            .dot(m_geometry[at(f)].area);
}

template <int Dim>
void SimpleSolver<Dim>::setTemperature(const CellField<double>& temperature)
{
    checkInitialized("setTemperature");
    if (!m_heat)
        throw std::logic_error("UnstructuredNavierStokesSolver::setTemperature: no heat");
    m_heat->setTemperature(temperature);
}

template <int Dim>
Checkpoint SimpleSolver<Dim>::save() const
{
    checkInitialized("save");
    if (!canContinue())
        throw std::logic_error("UnstructuredNavierStokesSolver::save: the mesh refines itself");
    Checkpoint    c(Dim == 2 ? "flow 2D" : "flow 3D");
    const int     cells = m_mesh.numCells();
    const auto    add   = [&](const std::string& name, const CellField<Vector>& field) {
        c.set(name, flattened<Dim>(cells, [&](int k) { return field[CellId{k}]; }));
    };
    saveMesh<Dim>(c, m_mesh, m_config);
    if (m_heat && m_heat->solidMesh())
        saveMesh<Dim>(c, *m_heat->solidMesh(), m_config, "solid.mesh");
    std::vector<double> pressure(at(cells));
    for (int k = 0; k < cells; ++k)
        pressure[at(k)] = (*m_pressure)[CellId{k}];
    c.set("pressure", std::move(pressure));
    add("velocity", *m_velocity);
    c.set("flux", m_flux);
    c.set("transient", isTransient() ? 1.0 : 0.0);
    c.set("iteration", m_iteration);
    c.set("residual.velocity", m_velResidual);
    c.set("residual.mass", m_contResidual);
    c.set("residual.mass.reference", m_contReference);
    c.set("residual.fans", m_fanResidual);
    if (isTransient())
    {
        c.set("step", m_timeStep);
        c.set("step.length", m_dt);
        c.set("time", time());
        c.set("time.start", m_startTime);
        for (std::size_t k = 0; k < m_oldVelocity.size(); ++k)
        {
            add("velocity.before." + std::to_string(k), m_oldVelocity[k]);
            c.set("flux.before." + std::to_string(k), m_oldFluxExcess[k]);
        }
    }
    if (!m_fans.empty())
    {
        std::vector<double> jumps;
        for (const Fan& fan : m_fans)
            jumps.push_back(fan.jump);
        c.set("fans", std::move(jumps));
    }
    if (m_heat)
        m_heat->save(c);
    saveTurbulence<Dim>(c, m_config, m_turbulence.get());
    return c;
}

template <int Dim>
void SimpleSolver<Dim>::resume(const Checkpoint& c)
{
    if (!canContinue())
        throw std::runtime_error("a run on a mesh that refines itself (mesh.adapt) cannot be continued");
    if (c.kind() != (Dim == 2 ? "flow 2D" : "flow 3D"))
        throw std::runtime_error("the stopped run was of another kind, so it cannot go on. Start it again");
    if (!m_initialized)
    {
        // Without making the mesh again: it takes its time, and Gmsh may not give the same one.
        const auto mesh = savedMesh<Dim>(c, m_config);
        const auto body = HeatTransfer::hasSolid(m_config) ? savedMesh<Dim>(c, m_config, "solid.mesh") : std::nullopt;
        if (mesh && (body || !HeatTransfer::hasSolid(m_config)))
            initialize(*mesh, body ? &*body : nullptr);
        else
            initialize();
    }
    requireSameMesh<Dim>(c, m_mesh);
    if (m_heat && m_heat->solidMesh() && c.has("solid"))
        requireSameMesh<Dim>(c, *m_heat->solidMesh(), "solid.mesh");
    const int  cells = m_mesh.numCells();
    const auto take  = [&](const std::string& name, CellField<Vector>& field) {
        const std::vector<double>& values = c.list(name, at(cells * Dim));
        for (int k = 0; k < cells; ++k)
            field[CellId{k}] = unflattened<Vector>(values, k);
    };
    const std::vector<double>& pressure = c.list("pressure", at(cells));
    for (int k = 0; k < cells; ++k)
        (*m_pressure)[CellId{k}] = pressure[at(k)];
    take("velocity", *m_velocity);
    m_flux = c.list("flux", at(m_mesh.numFaces()));
    // The case may give another velocity at an inlet by now.
    for (int f = m_mesh.numInteriorFaces(); f < m_mesh.numFaces(); ++f)
        if (isInlet(m_faceType[at(f)]) || m_faceType[at(f)] == BoundaryType::WALL)
            m_flux[at(f)] = m_faceVelocity[at(f)].dot(m_geometry[at(f)].area);

    const bool sameScheme = (c.number("transient") > 0.5) == isTransient();
    const bool sameStep   = sameScheme && isTransient()
                          && std::abs(c.number("step.length") - m_dt) <= 1e-12 * m_dt;
    m_iteration    = sameScheme ? c.count("iteration") : 0;
    m_timeStep     = 0;
    m_startTime    = 0.0;
    m_velResidual  = sameScheme ? c.number("residual.velocity") : 1.0;
    m_contResidual = sameScheme ? c.number("residual.mass") : 1.0;
    m_contReference = c.number("residual.mass.reference");
    m_fanResidual  = c.number("residual.fans");
    m_oldVelocity.clear();
    m_oldFluxExcess.clear();
    if (sameScheme && isTransient())
    {
        m_timeStep  = c.count("step");
        m_startTime = sameStep ? c.number("time.start") : c.number("time") - m_timeStep * m_dt;
    }
    for (int k = 0; sameStep && c.has("velocity.before." + std::to_string(k)); ++k)
    {
        m_oldVelocity.emplace_back(m_mesh, Vector::Zero());
        take("velocity.before." + std::to_string(k), m_oldVelocity.back());
        m_oldFluxExcess.push_back(c.list("flux.before." + std::to_string(k), at(m_mesh.numInteriorFaces())));
    }
    if (!m_fans.empty() && c.has("fans"))
    {
        const std::vector<double>& jumps = c.list("fans", m_fans.size());
        for (std::size_t k = 0; k < m_fans.size(); ++k)
            if (m_fans[k].curve)  // the case gives the others
                m_fans[k].jump = jumps[k];
        setJumps();
    }
    if (m_heat && c.has("temperature"))
        m_heat->resume(c, sameStep);
    else if (m_heat)
        Logger::get().warn("The stopped run had no heat, so the temperature starts anew");
    resumeTurbulence<Dim>(c, m_config, m_turbulence.get(), sameStep);

    *m_gradU = m_velocityGradient->compute(*m_velocity, m_faceVelocity);
    updateBoundaryValues();
    updatePressureGradient();
    m_resumed = true;
    Logger::get().info("The run goes on from " + (isTransient() ? "time step " : std::string("iteration "))
                       + std::to_string(steps()));
}

template <int Dim>
void SimpleSolver<Dim>::checkInitialized(const char* caller) const
{
    if (!m_initialized)
        throw std::logic_error(std::string("UnstructuredNavierStokesSolver::") + caller
                               + "() called before initialize()");
}

template <int Dim>
void SimpleSolver<Dim>::readBoundaries()
{
    m_faceType.assign(at(m_mesh.numFaces()), BoundaryType::WALL);
    m_faceVelocity.assign(at(m_mesh.numFaces()), Vector::Zero());
    m_facePressure.assign(at(m_mesh.numFaces()), 0.0);
    m_givenPressure.assign(at(m_mesh.numFaces()), 0.0);
    m_inletK.clear();
    m_inletEpsilon.clear();

    for (int f = m_mesh.numInteriorFaces(); f < m_mesh.numFaces(); ++f)
        require(m_mesh.face(FaceId{f}).patchId >= 0, "a boundary edge belongs to no patch");

    const auto onAxis = [this](FaceId id) { return !(m_mesh.face(id).area > 0.0); };
    for (int p = 0; p < m_mesh.numPatches(); ++p)
    {
        const std::string key = "bc." + m_mesh.patchName(p);
        if (m_mesh.patchFaces(p).empty())
            continue;
        const bool isShape =
            m_mesh.patchName(p) == "shape" || Sheet::isNamed(m_config, m_mesh.patchName(p));
        if (!m_config.has(key + ".type") && !isShape)
            throw std::invalid_argument("UnstructuredNavierStokesSolver: the mesh has a patch '"
                                        + m_mesh.patchName(p) + "' but the case has no " + key
                                        + ".type");
        const BoundaryType    type = parseBCType(
            m_config.get<std::string>(key + ".type", std::string("WALL")));
        if (type != BoundaryType::SYMMETRY && std::ranges::any_of(m_mesh.patchFaces(p), onAxis))
            throw std::invalid_argument("UnstructuredNavierStokesSolver: the side '"
                                        + m_mesh.patchName(p) + "' lies on the axis, so " + key
                                        + ".type must be SYMMETRY");
        Vector value;
        value[0] = m_config.get<double>(key + ".value_x",
                                        m_config.get<double>(key + ".value", 0.0));
        value[1] = m_config.get<double>(key + ".value_y", 0.0);
        if constexpr (Dim == 3)
            value[2] = m_config.get<double>(key + ".value_z", 0.0);

        const double pressure = m_config.get<double>(key + ".pressure", 0.0);
        require(std::isfinite(pressure), "the pressure of a boundary must be finite");
        for (FaceId id : m_mesh.patchFaces(p))
        {
            m_faceType[at(toInt(id))] = type;
            if (isOpen(type))
                m_givenPressure[at(toInt(id))] = m_facePressure[at(toInt(id))] = pressure;
            if (type == BoundaryType::WALL || type == BoundaryType::INLET)
                m_faceVelocity[at(toInt(id))] = value;
        }
        if (type == BoundaryType::PARABOLIC_INLET)
            setParabola(p, value);
        const std::string profile = m_config.get<std::string>(key + ".profile", std::string());
        if (type == BoundaryType::INLET && !profile.empty())
            setProfile(p, profile);
    }
}

template <int Dim>
void SimpleSolver<Dim>::initializeRotor()
{
    m_turns.clear();
    m_frameFlux.clear();
    if constexpr (Dim == 2)
    {
        if (!m_rotor)
            return;
        m_turns.assign(at(m_mesh.numCells()), 0);
        m_frameFlux.assign(at(m_mesh.numFaces()), 0.0);
        for (int c = 0; c < m_mesh.numCells(); ++c)
            m_turns[at(c)] = m_rotor->contains(m_mesh.cell(CellId{c}).centre) ? 1 : 0;
        double through = 0.0, along = 0.0;  // of the frame, at the edge of the zone
        for (int f = 0; f < m_mesh.numFaces(); ++f)
        {
            const Face&  face  = m_mesh.face(FaceId{f});
            const Vector frame = m_rotor->velocityAt(face.centre);
            const bool   owner = m_turns[at(toInt(face.owner))] != 0;
            if (f >= m_mesh.numInteriorFaces())
            {
                if (!owner)
                    continue;
                m_frameFlux[at(f)] = frame.dot(m_geometry[at(f)].area);
                if (m_faceType[at(f)] == BoundaryType::WALL)
                    m_faceVelocity[at(f)] += frame;
            }
            else if (owner && m_turns[at(toInt(face.neighbour))] != 0)
                m_frameFlux[at(f)] = frame.dot(m_geometry[at(f)].area);
            else if (owner || m_turns[at(toInt(face.neighbour))] != 0)
            {
                through += std::abs(frame.dot(m_geometry[at(f)].area));
                along += frame.norm() * m_geometry[at(f)].area.norm();
            }
        }
        // Along a circle around the axis the frame carries nothing through the edge.
        constexpr double RAGGED = 0.05;
        if (through > RAGGED * along)
            Logger::get().warn("The mesh does not follow the circle of the rotor, so the flow there "
                               "is inaccurate");
    }
}

/// A fan is a step in the pressure between two cells. The cells next to it have to know which of
/// their neighbours lie behind it, or its step would look like a steep gradient to them.
template <int Dim>
void SimpleSolver<Dim>::initializeFans()
{
    m_fans.clear();
    m_jump.clear();
    for (int p = 0; p < m_mesh.numPatches(); ++p)
        if (const auto across = m_mesh.passage(p))
        {
            const std::string key  = "bc." + m_mesh.patchName(p) + ".pressure_jump";
            const double      jump = m_config.get<double>(key, 0.0);
            if (!std::isfinite(jump))
                throw std::invalid_argument("UnstructuredNavierStokesSolver: " + key
                                            + " must be finite");
            Fan fan{p, jump, *across, {}, {}};
            if (const std::string file = m_config.get<std::string>(
                    "bc." + m_mesh.patchName(p) + ".curve", std::string());
                !file.empty())
            {
                fan.curve = FanCurve::read(std::filesystem::path(file));
                fan.jump  = fan.curve->at(0.0);
            }
            m_fans.push_back(std::move(fan));
        }
    if (m_fans.empty())
        return;
    m_jump.assign(at(m_mesh.numFaces()), 0.0);
    std::map<int, std::set<int>> cellsAround;  // of the nodes of fans
    for (int f = 0; f < m_mesh.numInteriorFaces(); ++f)
    {
        const Face& face = m_mesh.face(FaceId{f});
        const auto  fan  = std::ranges::find(m_fans, face.patchId, &Fan::patch);
        if (fan == m_fans.end())
            continue;
        for (const NodeId n : face.nodes)
            cellsAround[toInt(n)];
    }
    for (int c = 0; c < m_mesh.numCells(); ++c)
        for (const NodeId n : m_mesh.cell(CellId{c}).nodes)
            if (const auto found = cellsAround.find(toInt(n)); found != cellsAround.end())
                found->second.insert(c);

    // The steps are proportional to the rise, so once for a rise of 1 Pa is enough.
    for (Fan& unit : m_fans)
    {
        const auto rise = [&](FaceId id) {
            const Face& face = m_mesh.face(id);
            return face.patchId != unit.patch                  ? 0.0
                   : unit.across.dot(face.normal) > 0.0 ? 1.0
                                                               : -1.0;
        };
        std::map<int, std::map<int, double>> steps;  // from a cell to others: what the fan adds
        for (const auto& [n, around] : cellsAround)
        {
            // Around the rim one gets behind the fan without going through it. There is no telling
            // the step then, and it is left out.
            const NodeId                               node{n};
            std::map<int, std::pair<int, double>>      side;  // group of cells and the step to it
            std::vector<std::tuple<int, int, double>>  links;
            const auto spread = [&](std::vector<int> open) {
                while (!open.empty())
                {
                    const int c = open.back();
                    open.pop_back();
                    for (const FaceId id : m_mesh.cell(CellId{c}).faces)
                    {
                        const Face& face = m_mesh.face(id);
                        if (m_mesh.isBoundaryFace(id)
                            || std::ranges::find(face.nodes, node) == face.nodes.end())
                            continue;
                        const bool isOwner = toInt(face.owner) == c;
                        const int  other   = toInt(isOwner ? face.neighbour : face.owner);
                        const bool isFan   = m_mesh.passage(face.patchId).has_value();
                        if (isFan)
                        {
                            links.emplace_back(c, other,
                                               (isOwner ? 1.0 : -1.0) * rise(id));
                            continue;
                        }
                        if (side.try_emplace(other, side.at(c)).second)
                            open.push_back(other);
                    }
                }
            };
            int groups = 0;
            for (const int c : around)
                if (side.try_emplace(c, groups, 0.0).second)
                {
                    ++groups;
                    spread({c});
                }
            // The step to each group, starting from the first.
            std::map<int, double> level{{0, 0.0}};
            for (bool more = true; more;)
            {
                more = false;
                for (const auto& [from, to, step] : links)
                    if (const int a = side.at(from).first, b = side.at(to).first;
                        level.contains(a) && !level.contains(b))
                    {
                        level[b] = level.at(a) + step;
                        more     = true;
                    }
            }
            for (const int a : around)
                for (const int b : around)
                    if (const int from = side.at(a).first, to = side.at(b).first;
                        from != to && level.contains(from) && level.contains(to))
                        steps[a][b] = level.at(to) - level.at(from);
        }
        for (const auto& [c, others] : steps)
            unit.gradient.emplace_back(
                CellId{c}, m_pressureGradient->fromChanges(CellId{c}, [&](CellId other) {
                    const auto found = others.find(toInt(other));
                    return found == others.end() ? 0.0 : -found->second;
                }));
    }
    setJumps();
}

template <int Dim>
void SimpleSolver<Dim>::setJumps()
{
    for (int f = 0; f < m_mesh.numInteriorFaces(); ++f)
    {
        const Face& face = m_mesh.face(FaceId{f});
        if (const auto fan = std::ranges::find(m_fans, face.patchId, &Fan::patch); fan != m_fans.end())
            m_jump[at(f)] = fan->across.dot(face.normal) > 0.0 ? fan->jump : -fan->jump;
    }
}

template <int Dim>
void SimpleSolver<Dim>::followFanCurves()
{
    m_fanResidual = 0.0;
    if (std::ranges::none_of(m_fans, [](const Fan& fan) { return fan.curve.has_value(); }))
        return;
    const std::vector<FanResult> now = fans();
    for (std::size_t k = 0; k < m_fans.size(); ++k)
        if (Fan& fan = m_fans[k]; fan.curve)
        {
            const double miss = fan.curve->at(now[k].flow) - fan.jump;
            fan.jump += FAN_RELAXATION * miss;
            m_fanResidual = std::max(m_fanResidual, std::abs(miss) / std::max(fan.curve->largest(), TINY));
        }
    setJumps();
}

template <int Dim>
double SimpleSolver<Dim>::jump(int face) const
{
    return m_jump.empty() ? 0.0 : m_jump[at(face)];
}

template <int Dim>
void SimpleSolver<Dim>::updatePressureGradient()
{
    *m_gradP = m_pressureGradient->compute(*m_pressure, m_facePressure);
    for (const Fan& fan : m_fans)
        for (const auto& [cell, extra] : fan.gradient)
            (*m_gradP)[cell] += fan.jump * extra;
}

template <int Dim>
std::vector<double> SimpleSolver<Dim>::relativeFlux() const
{
    std::vector<double> flux = m_flux;
    for (std::size_t f = 0; f < m_frameFlux.size(); ++f)
        flux[f] -= m_frameFlux[f];
    return flux;
}

template <int Dim>
void SimpleSolver<Dim>::setProfile(int patch, const std::string& file)
{
    if constexpr (Dim == 3)
        throw std::invalid_argument(
            "UnstructuredNavierStokesSolver: an inlet profile only works in 2D");
    else
    {
        const InletProfile profile = InletProfile::read(std::filesystem::path(file));
        for (FaceId id : m_mesh.patchFaces(patch))
        {
            const Face&                face   = m_mesh.face(id);
            const InletProfile::Values values = profile.at(face.centre, -face.normal);
            m_faceVelocity[at(toInt(id))]     = values.velocity;
            if (!values.k)
                continue;
            if (m_inletK.empty())
            {
                m_inletK.assign(at(m_mesh.numFaces()), std::numeric_limits<double>::quiet_NaN());
                m_inletEpsilon = m_inletK;
            }
            m_inletK[at(toInt(id))]       = *values.k;
            m_inletEpsilon[at(toInt(id))] = *values.epsilon;
        }
    }
}

template <int Dim>
void SimpleSolver<Dim>::setParabola(int patch, const Vector& mean)
{
    if constexpr (Dim == 3)
        throw std::invalid_argument(
            "UnstructuredNavierStokesSolver: a parabolic inlet only works in 2D");
    else
    {
        // Ends of the patch, which must be straight.
        const Face&  first = m_mesh.face(m_mesh.patchFaces(patch).front());
        const Vector along(-first.normal.y(), first.normal.x());
        double       low  = std::numeric_limits<double>::max();
        double       high = std::numeric_limits<double>::lowest();
        for (FaceId id : m_mesh.patchFaces(patch))
            for (NodeId n : m_mesh.face(id).nodes)
            {
                low  = std::min(low, m_mesh.position(n).dot(along));
                high = std::max(high, m_mesh.position(n).dot(along));
            }
        if (m_axisymmetric)
        {
            require(std::abs(first.normal.y()) < 1e-6 && std::min(std::abs(low), std::abs(high))
                                                             < 1e-6 * std::abs(high - low),
                    "a parabolic inlet around an axis must be a full circle across it");
            const double radius = std::abs(high - low);
            for (FaceId id : m_mesh.patchFaces(patch))
            {
                // Average of 2 (1 − s²) over the ring of the face.
                const Face&  face = m_mesh.face(id);
                const double a    = m_mesh.position(face.nodes[0]).y() / radius;
                const double b    = m_mesh.position(face.nodes[1]).y() / radius;
                m_faceVelocity[at(toInt(id))] = (2.0 - a * a - b * b) * mean;
            }
            return;
        }
        for (FaceId id : m_mesh.patchFaces(patch))
        {
            // Average of 6 s (1 − s) over the face.
            const Face&  face = m_mesh.face(id);
            const double a = (m_mesh.position(face.nodes[0]).dot(along) - low) / (high - low);
            const double b = (m_mesh.position(face.nodes[1]).dot(along) - low) / (high - low);
            m_faceVelocity[at(toInt(id))] =
                6.0 * (0.5 * (a + b) - (a * a + a * b + b * b) / 3.0) * mean;
        }
    }
}

template <int Dim>
void SimpleSolver<Dim>::updateBoundaryValues()
{
    for (int f = m_mesh.numInteriorFaces(); f < m_mesh.numFaces(); ++f)
    {
        const Face&       face = m_mesh.face(FaceId{f});
        const Vector uP   = (*m_velocity)[face.owner];
        if (m_faceType[at(f)] == BoundaryType::OUTLET)
        {
            // No change along the normal, but the face centre may lie beside the cell centre.
            const Vector d = m_geometry[at(f)].d;
            m_faceVelocity[at(f)] =
                uP + (*m_gradU)[face.owner] * (d - d.dot(face.normal) * face.normal);
        }
        else if (m_faceType[at(f)] == BoundaryType::PRESSURE_INLET)
        {
            // Bernoulli: the fluid was at rest at the total pressure. What leaves meets that
            // pressure as the static one.
            const double speed    = m_flux[at(f)] / face.area;
            m_faceVelocity[at(f)] = speed * face.normal;
            m_facePressure[at(f)] =
                m_givenPressure[at(f)] - (speed < 0.0 ? 0.5 * m_rho * speed * speed : 0.0);
        }
        else if (m_faceType[at(f)] == BoundaryType::SYMMETRY)
        {
            const double frame    = m_frameFlux.empty() ? 0.0 : m_frameFlux[at(f)] / face.area;
            m_faceVelocity[at(f)] = uP + (frame - uP.dot(face.normal)) * face.normal;
        }
    }
}

template <int Dim>
auto SimpleSolver<Dim>::interpolate(
    const CellField<Vector>& field, int face) const -> Vector
{
    const Face& f = m_mesh.face(FaceId{face});
    const double    w = m_geometry[at(face)].weight;
    return (1.0 - w) * field[f.owner] + w * field[f.neighbour];
}

template <int Dim>
double SimpleSolver<Dim>::interpolatedFlux(
    const CellField<Vector>& velocity, int face) const
{
    const Face&       f = m_mesh.face(FaceId{face});
    const FaceGeometryIn<Dim>&   g = m_geometry[at(face)];
    const Tensor gradient =
        (1.0 - g.weight) * (*m_gradU)[f.owner] + g.weight * (*m_gradU)[f.neighbour];
    return (interpolate(velocity, face) + gradient * g.skew).dot(g.area);
}

template <int Dim>
std::vector<double> SimpleSolver<Dim>::facePressures() const
{
    const CellField<double>& p = *m_pressure;
    std::vector<double>              result(at(m_mesh.numFaces()), 0.0);
    Parallel::forRange(m_mesh.numFaces(), [&](int first, int last) {
        for (int f = first; f < last; ++f)
        {
            const Face&                face = m_mesh.face(FaceId{f});
            const FaceGeometryIn<Dim>& g    = m_geometry[at(f)];
            if (f < m_mesh.numInteriorFaces())
                result[at(f)] = (1.0 - g.weight) * p[face.owner] + g.weight * (p[face.neighbour] - jump(f))
                                + interpolate(*m_gradP, f).dot(g.skew);
            else if (isOpen(m_faceType[at(f)]))
                result[at(f)] = m_facePressure[at(f)];
            else
                result[at(f)] = p[face.owner] + (*m_gradP)[face.owner].dot(g.d);
        }
    });
    return result;
}

template <int Dim>
double SimpleSolver<Dim>::viscosity(int face) const
{
    return m_nu + (m_turbulence ? m_turbulence->atFace(face) : 0.0);
}

/// ν ∇u·S through a face: the part along d from the cell values, the rest from gradients.
template <int Dim>
auto SimpleSolver<Dim>::viscousFlux(int face) const -> Vector
{
    const Face&     f = m_mesh.face(FaceId{face});
    const FaceGeometryIn<Dim>& g = m_geometry[at(face)];
    const auto&         u = *m_velocity;
    if (face < m_mesh.numInteriorFaces())
    {
        const Tensor gradient =
            (1.0 - g.weight) * (*m_gradU)[f.owner] + g.weight * (*m_gradU)[f.neighbour];
        Vector result =
            viscosity(face) * (g.diffusion * (u[f.neighbour] - u[f.owner]) + gradient * g.oblique);
        if (m_turbulence)  // ν_t (∇u)ᵀ·S does not cancel, because ν_t varies
            result += m_turbulence->atFace(face) * gradient.transpose() * g.area;
        return result;
    }
    if (isOpen(m_faceType[at(face)]))
        return Vector::Zero();
    const Vector direct = g.diffusion * (m_faceVelocity[at(face)] - u[f.owner]);
    if (m_faceType[at(face)] == BoundaryType::SYMMETRY)
        return viscosity(face) * direct;  // normal component only: no shear stress
    return viscosity(face) * (direct + (*m_gradU)[f.owner] * g.oblique);
}

template <int Dim>
void SimpleSolver<Dim>::solveMomentum()
{
    const int   N = m_mesh.numCells();
    const auto& u = *m_velocity;

    const double secondOrder =
        m_turbulence ? std::min(1.0, static_cast<double>(m_iteration) / TURBULENT_START) : 1.0;
    const std::vector<double> pressures = facePressures();
    const std::vector<double> fluxes    = relativeFlux();
    // Residual of the full scheme at the current state: what flows in minus what flows out.
    auto& shares = m_momentumShares;
    shares.resize(at(m_mesh.numFaces()));
    Parallel::forRange(m_mesh.numFaces(), [&](int first, int last) {
        for (int f = first; f < last; ++f)
        {
            const Face&                face     = m_mesh.face(FaceId{f});
            const FaceGeometryIn<Dim>& g        = m_geometry[at(f)];
            const double               flux     = fluxes[at(f)];
            const bool                 interior = f < m_mesh.numInteriorFaces();
            FaceSystem::Share<Dim>&    share    = shares[at(f)];
            share                               = {};

            Vector carried = m_faceVelocity[at(f)];
            if (interior)
            {
                const CellId up = flux >= 0.0 ? face.owner : face.neighbour;
                carried         = u[up];
                if (m_convection == Convection::LINEAR_UPWIND)
                    carried += secondOrder * (*m_gradU)[up] * m_reach[at(f)][flux >= 0.0 ? 0 : 1];
            }
            // Fluid that comes back in through an outlet starts from rest. If it brought the
            // velocity of the cell along, a wake that reaches the outlet could drive itself.
            // Without an inlet the outlets are open ends that the flow may enter by.
            const bool open = isOpen(m_faceType[at(f)]);
            const bool returns =
                m_hasInlet && m_faceType[at(f)] == BoundaryType::OUTLET && flux < 0.0;
            if (returns)
                carried = Vector::Zero();
            else if (m_faceType[at(f)] == BoundaryType::PRESSURE_INLET && flux > 0.0)
                carried = u[face.owner];
            // Subtracting u_P Σ F leaves a uniform flow unchanged before mass is conserved.
            const Vector common = viscousFlux(f) - pressures[at(f)] / m_rho * g.area;
            share.owner         = common - flux * (carried - u[face.owner]);

            const double diffusion = viscosity(f) * g.diffusion;
            if (interior)
            {
                // Behind a fan the pressure on the face is higher.
                share.neighbour   = -(common - flux * (carried - u[face.neighbour]))
                                  + jump(f) / m_rho * g.area;
                share.ofOwner     = diffusion + std::max(-flux, 0.0);
                share.ofNeighbour = diffusion + std::max(flux, 0.0);
            }
            else if (!open)
                share.ofOwner = diffusion + std::max(-flux, 0.0);
            else if (returns || m_faceType[at(f)] == BoundaryType::PRESSURE_INLET)
                share.ofOwner = std::max(-flux, 0.0);
        }
    });
    Eigen::Matrix<double, Eigen::Dynamic, Dim> rhs;
    m_system.assemble<Dim>(shares, rhs);

    const bool second = m_oldVelocity.size() > 1;
    Parallel::forRange(N, [&](int first, int last) {
        for (int c = first; c < last; ++c)
        {
            const CellId id{c};
            const double volume   = m_mesh.cell(id).volume;
            double&      diagonal = m_system.diagonal(c);
            if (m_heat)
                rhs.row(c) += volume * m_heat->buoyancy(id).transpose();
            if constexpr (Dim == 2)
                if (m_rotor && m_turns[at(c)] != 0)
                {
                    rhs.row(c) -= volume * m_rotor->turning(u[id]).transpose();
                    diagonal += volume * std::abs(m_rotor->speed());  // only slows the change
                }
            if constexpr (Dim == 2)
                if (m_axisymmetric)
                {
                    // What the ring needs in r beyond the sums over its faces: the pressure on its
                    // sides, and the stress around the axis, 2 (ν + ν_t) v/r, less the part of the
                    // transposed gradient that cancels when ν is constant (Ferziger & Peric, sec.
                    // 9.12.2).
                    const double r     = m_mesh.cell(id).centre.y();
                    const double sides = volume / r;
                    const double eddy  = m_turbulence ? m_turbulence->inCell(id) : 0.0;
                    const double drag  = (m_nu + 2.0 * eddy) * sides / r;
                    rhs(c, 1) += sides * (*m_pressure)[id] / m_rho - drag * u[id].y();
                    diagonal += drag;
                }
            if (m_timeScheme == TimeScheme::BDF2)
            {
                // (3 u − 4 u¹ + u²)/(2 dt); implicit Euler while there is only one old state.
                const double inertia = volume / m_dt;
                const Vector change  = second ? Vector(1.5 * u[id] - 2.0 * m_oldVelocity[0][id]
                                                       + 0.5 * m_oldVelocity[1][id])
                                              : Vector(u[id] - m_oldVelocity[0][id]);
                rhs.row(c) -= inertia * change.transpose();
                diagonal += (second ? 1.5 : 1.0) * inertia;
            }
            diagonal /= m_alphaU;  // implicit relaxation, Patankar (1980) eq. 6.36
            m_response[at(c)] = volume / diagonal;
        }
    });

    // Solved for the change of u, so that a loose tolerance still converges fully.
    Eigen::Matrix<double, Eigen::Dynamic, Dim> change(N, Dim);
    const TransportSolver solver(m_system.matrix(), m_turbulence
                                             ? TransportSolver::Preconditioner::INCOMPLETE_LU
                                             : TransportSolver::Preconditioner::DIAGONAL);
    Parallel::run(Dim, [&](int i) {
        change.col(i) = solver.solve(rhs.col(i), MOMENTUM_REDUCTION, MOMENTUM_MAX_STEPS);
    });
    if (!change.allFinite())
        throw std::runtime_error(
            "UnstructuredNavierStokesSolver: non-finite velocity in the momentum equation");
    for (int c = 0; c < N; ++c)
        (*m_velocity)[CellId{c}] += change.row(c).transpose();
}

template <int Dim>
Eigen::VectorXd
SimpleSolver<Dim>::solvePressure(const AlgebraicMultigrid::Matrix& matrix,
                                              const Eigen::VectorXd&            imbalance)
{
    if (m_pressureMethod == PressureMethod::MULTIGRID
        || (m_pressureMethod == PressureMethod::AUTO && matrix.rows() > DIRECT_MAX_CELLS<Dim>))
    {
        const bool fresh = m_levelsAreOld;
        if (fresh)
            m_multigrid.compute(matrix);
        else
            m_multigrid.update(matrix);
        if (auto found = m_multigrid.solve(imbalance, PRESSURE_REDUCTION, PRESSURE_MAX_STEPS))
        {
            if (fresh)
                m_freshSteps = found->iterations;
            m_levelsAreOld = found->iterations > m_freshSteps + PRESSURE_EXTRA_STEPS;
            return std::move(found->x);
        }
        m_levelsAreOld = true;
        // The coefficients may have moved too far from those the groups were chosen for.
        m_multigrid.regroup();
        m_multigrid.compute(matrix);
        if (auto found = m_multigrid.solve(imbalance, PRESSURE_REDUCTION, PRESSURE_MAX_STEPS))
            return std::move(found->x);
        Logger::get().warn("Multigrid did not converge, solving the pressure directly");
    }
    const Eigen::SparseMatrix<double> byColumn = matrix;
    if (!m_patternKnown)
        m_pressureSolver.analyzePattern(byColumn);
    m_patternKnown = true;
    m_pressureSolver.factorize(byColumn);
    if (m_pressureSolver.info() != Eigen::Success)
        throw std::runtime_error("UnstructuredNavierStokesSolver: pressure matrix is singular");
    return m_pressureSolver.solve(imbalance);
}

template <int Dim>
void SimpleSolver<Dim>::correctPressure()
{
    const int N = m_mesh.numCells();
    auto&     u = *m_velocity;
    auto&     p = *m_pressure;

    // Rhie-Chow fluxes of the predicted velocity. m_flux still holds the last iteration.
    std::vector<double> give(at(m_mesh.numFaces()), 0.0);  // dp/dF at a pressure inlet
    std::vector<double>    conductance(at(m_mesh.numFaces()), 0.0);
    auto& shares = m_massShares;
    shares.resize(at(m_mesh.numFaces()));
    Parallel::forRange(m_mesh.numFaces(), [&](int first, int last) {
        for (int f = first; f < last; ++f)
        {
            const Face&                face  = m_mesh.face(FaceId{f});
            const FaceGeometryIn<Dim>& g     = m_geometry[at(f)];
            FaceSystem::Share<1>&      share = shares[at(f)];
            share                            = {};
            if (f < m_mesh.numInteriorFaces())
            {
                const double response = (1.0 - g.weight) * m_response[at(toInt(face.owner))]
                                        + g.weight * m_response[at(toInt(face.neighbour))];
                const double k = response * g.diffusion / m_rho;
                // interpolated − compact pressure gradient, both along d
                m_flux[at(f)] += k * (interpolate(*m_gradP, f).dot(g.d)
                                      - (p[face.neighbour] - jump(f) - p[face.owner]));
                conductance[at(f)] = share.ofOwner = share.ofNeighbour = k;
                share.neighbour[0]                                     = m_flux[at(f)];
            }
            else if (m_faceType[at(f)] == BoundaryType::OUTLET)
            {
                const double k = m_response[at(toInt(face.owner))] * g.diffusion / m_rho;
                m_flux[at(f)]  = m_faceVelocity[at(f)].dot(g.area)
                                + k * ((*m_gradP)[face.owner].dot(g.d)
                                       - (m_facePressure[at(f)] - p[face.owner]));
                conductance[at(f)] = share.ofOwner = k;
            }
            else if (m_faceType[at(f)] == BoundaryType::PRESSURE_INLET)
            {
                // More inflow lowers the static pressure behind it, which holds the flow back.
                // Taken along here (Newton), because lagging it can oscillate.
                const double k   = m_response[at(toInt(face.owner))] * g.diffusion / m_rho;
                const double old = m_flux[at(f)];
                give[at(f)]      = m_rho * std::max(-old, 0.0) / (face.area * face.area);
                const double free = u[face.owner].dot(g.area)
                                    + k * ((*m_gradP)[face.owner].dot(g.d)
                                           - (m_facePressure[at(f)] - p[face.owner]));
                m_flux[at(f)]      = (free + k * give[at(f)] * old) / (1.0 + k * give[at(f)]);
                conductance[at(f)] = share.ofOwner = k / (1.0 + k * give[at(f)]);
            }
            share.owner[0] = -m_flux[at(f)];
        }
    });
    Eigen::VectorXd imbalance;
    m_system.assemble<1>(shares, imbalance);

    // Mass imbalance before the correction, relative to its early maximum.
    const double raw = imbalance.norm();
    if (!std::isfinite(raw))
        throw std::runtime_error("UnstructuredNavierStokesSolver: non-finite mass imbalance");
    if (m_iteration < CONTINUITY_REFERENCE_ITERATIONS && m_timeStep == 0)
        m_contReference = std::max(m_contReference, raw);
    m_contResidual = raw / std::max(m_contReference, TINY);

    // Without an outlet p' is only known up to a constant; this fixes it. The equations of
    // the other cells still hold because the imbalances sum to zero.
    if (!m_hasOutlet)
        m_system.diagonal(0) *= 2.0;
    const Eigen::VectorXd correction = solvePressure(m_system.matrix(), imbalance);
    if (!correction.allFinite())
        throw std::runtime_error("UnstructuredNavierStokesSolver: non-finite pressure correction");

    CellField<double> pPrime(m_mesh, 0.0);
    for (int c = 0; c < N; ++c)
        pPrime[CellId{c}] = correction[c];
    Parallel::forRange(m_mesh.numFaces(), [&](int first, int last) {
        for (int f = first; f < last; ++f)
        {
            const Face&  face  = m_mesh.face(FaceId{f});
            const double other = f < m_mesh.numInteriorFaces() ? pPrime[face.neighbour] : 0.0;
            m_flux[at(f)] -= conductance[at(f)] * (other - pPrime[face.owner]);
        }
    });
    // p' on the faces: zero at an outlet, where p is fixed.
    std::vector<double> faceCorrection(at(m_mesh.numFaces()), 0.0);
    for (int f = m_mesh.numInteriorFaces(); f < m_mesh.numFaces(); ++f)
        if (give[at(f)] > 0.0)
            faceCorrection[at(f)] =
                give[at(f)] * conductance[at(f)] * pPrime[m_mesh.face(FaceId{f}).owner];
    const auto gradient = m_pressureGradient->compute(pPrime, faceCorrection);
    for (int c = 0; c < N; ++c)
    {
        const CellId id{c};
        u[id] -= m_response[at(c)] / m_rho * gradient[id];
        p[id] += m_alphaP * pPrime[id];
    }
}

template <int Dim>
void SimpleSolver<Dim>::iterate()
{
    checkInitialized("iterate");
    if (m_adaption && m_adaption->isTime(m_iteration, isSettled()))
        adapt();
    if (m_timeScheme == TimeScheme::BDF2 && m_oldVelocity.empty())
        storeOldState();
    const CellField<Vector> before = *m_velocity;

    // The gradient uses walls and inlets only, whose values are fixed.
    *m_gradU = m_velocityGradient->compute(*m_velocity, m_faceVelocity);
    updateBoundaryValues();
    updatePressureGradient();
    solveMomentum();
    updateBoundaryValues();

    // The relaxation and time terms of the face velocity must come from old fluxes, not
    // from interpolated old velocities; otherwise the solution depends on alpha_u and dt
    // (Majumdar 1988; Choi 1999, both Numer. Heat Transfer). m_flux becomes the
    // interpolated flux plus these terms; correctPressure() adds the pressure part.
    const bool second = m_oldVelocity.size() > 1;
    Parallel::forRange(m_mesh.numInteriorFaces(), [&](int first, int last) {
        for (int f = first; f < last; ++f)
        {
            const Face& face = m_mesh.face(FaceId{f});
            double      flux = interpolatedFlux(*m_velocity, f)
                          + (1.0 - m_alphaU) * (m_flux[at(f)] - interpolatedFlux(before, f));
            if (m_timeScheme == TimeScheme::BDF2)
            {
                const double w     = m_geometry[at(f)].weight;
                const double ratio = ((1.0 - w) * m_response[at(toInt(face.owner))]
                                      + w * m_response[at(toInt(face.neighbour))])
                                     / m_dt;
                flux += ratio
                        * (second
                               ? 2.0 * m_oldFluxExcess[0][at(f)] - 0.5 * m_oldFluxExcess[1][at(f)]
                               : m_oldFluxExcess[0][at(f)]);
            }
            m_flux[at(f)] = flux;
        }
    });
    correctPressure();
    followFanCurves();
    if (m_heat)  // last, because it needs fluxes that conserve mass
        m_heat->solve(relativeFlux(),
                      m_timeScheme == TimeScheme::BDF2 ? std::optional(m_dt) : std::nullopt);
    if (m_turbulence && m_axisymmetric)
    {
        std::vector<double> hoop(at(m_mesh.numCells()));
        for (int c = 0; c < m_mesh.numCells(); ++c)
            hoop[at(c)] = (*m_velocity)[CellId{c}][1] / m_mesh.cell(CellId{c}).centre[1];
        m_turbulence->setHoopRate(std::move(hoop));
    }
    if (m_turbulence && m_turbulence->hasWallFunctions())
    {
        std::vector<double> stress(at(m_mesh.numFaces()), 0.0);
        for (int f = m_mesh.numInteriorFaces(); f < m_mesh.numFaces(); ++f)
            if (m_faceType[at(f)] == BoundaryType::WALL)
                stress[at(f)] = wallFriction(FaceId{f}).norm() / m_rho;
        m_turbulence->setWallStress(std::move(stress));
    }
    if (m_turbulence)
        m_turbulence->solve(relativeFlux(), m_velocityGradient->compute(*m_velocity, m_faceVelocity));
    ++m_iteration;

    const CellField<Vector> change = *m_velocity + before * (-1.0);
    m_velResidual = change.norm() / std::max(m_velocity->norm(), TINY);
    if (!std::isfinite(m_velResidual))
        throw std::runtime_error("UnstructuredNavierStokesSolver: velocity residual is non-finite");
    for (int c = 0; c < m_mesh.numCells(); ++c)
        if ((*m_velocity)[CellId{c}].cwiseAbs().maxCoeff() > DIVERGED)
            throw std::runtime_error("UnstructuredNavierStokesSolver: the run diverged. Smaller "
                                     "relaxation factors or a better mesh may help");
}

template <int Dim>
void SimpleSolver<Dim>::storeOldState()
{
    *m_gradU = m_velocityGradient->compute(*m_velocity, m_faceVelocity);
    std::vector<double> excess(at(m_mesh.numInteriorFaces()));
    for (int f = 0; f < m_mesh.numInteriorFaces(); ++f)
        excess[at(f)] = m_flux[at(f)] - interpolatedFlux(*m_velocity, f);
    m_oldVelocity.insert(m_oldVelocity.begin(), *m_velocity);
    m_oldFluxExcess.insert(m_oldFluxExcess.begin(), std::move(excess));
    if (m_heat)
        m_heat->storeOldState();
    if (m_oldVelocity.size() > 2)
    {
        m_oldVelocity.pop_back();
        m_oldFluxExcess.pop_back();
    }
}

template <int Dim>
int SimpleSolver<Dim>::advance()
{
    checkInitialized("advance");
    if (m_timeScheme != TimeScheme::BDF2)
        throw std::logic_error("UnstructuredNavierStokesSolver::advance: the run is steady");

    storeOldState();
    m_iteration = 0;
    do
        iterate();
    while (!isConverged() && m_iteration < m_maxInner);
    ++m_timeStep;
    return m_iteration;
}

template <int Dim>
void SimpleSolver<Dim>::run(int maxIter)
{
    checkInitialized("run");
    require(maxIter >= 0, "run: maxIter must be >= 0");

    std::filesystem::create_directories(m_outputDir);
    Autosave autosave(m_config);
    if (!m_resumed)
        autosave.clear();
    const int     done = m_resumed ? steps() : 0;
    const int     last = m_resumed ? lastStep(done, maxIter) : maxIter;
    std::ofstream history =
        openTable(m_outputDir + "/history.csv",
                  std::string("iter,vel_residual,cont_residual") + (m_heat ? ",temp_residual" : ""),
                  m_resumed ? std::optional(done + 0.5) : std::nullopt);
    history << std::scientific << std::setprecision(8);

    const bool    steady = m_timeScheme == TimeScheme::STEADY;
    std::ofstream forces;
    if (!steady)
    {
        forces = openTable(m_outputDir + "/forces_history.csv",
                           Dim == 2 ? "time_s,wall,fx_n_per_m,fy_n_per_m" : "time_s,wall,fx_n,fy_n,fz_n",
                           m_resumed ? std::optional(time() + 0.5 * m_dt) : std::nullopt);
        forces << std::scientific << std::setprecision(8);
    }
    for (int k = done + 1; k <= last; ++k)
    {
        if (steady)
            iterate();
        else if (advance() == m_maxInner && !isConverged())
            Logger::get().warn("time step " + std::to_string(k)
                               + " stopped at solver.max_inner before converging");
        if (!steady)
            for (const WallForceIn<Dim>& f : wallForces())
            {
                forces << time() << ',' << f.wall;
                for (const double component : f.total())
                    forces << ',' << component;
                forces << '\n';
            }
        history << k << ',' << m_velResidual << ',' << m_contResidual;
        if (m_heat)
            history << ',' << m_heat->residual();
        history << '\n';
        if (k % m_vtkInterval == 0)
        {
            const std::string file = m_outputDir + "/iter_" + std::to_string(k) + ".vtk";
            m_vtkWriter.write(file, m_mesh, *m_pressure, *m_velocity,
                              m_heat ? &m_heat->temperature() : nullptr,
                              m_turbulence ? m_turbulence->energy() : nullptr);
        }
        autosave.step(*this, history, forces);
        if (steady && isConverged())
        {
            Logger::get().info("Converged at iteration " + std::to_string(k));
            autosave.finish(*this);
            return;
        }
        if (Interrupt::requested())
        {
            Logger::get().warn("Stopped with Ctrl+C after step " + std::to_string(k));
            autosave.finish(*this);
            return;
        }
    }
    autosave.finish(*this);
    if (steady && maxIter > 0)
        Logger::get().warn("run() reached maxIter=" + std::to_string(last)
                           + " without convergence");
}

template <int Dim>
double SimpleSolver<Dim>::velocityResidual() const { return m_velResidual; }

template <int Dim>
double SimpleSolver<Dim>::continuityResidual() const { return m_contResidual; }

template <int Dim>
int SimpleSolver<Dim>::adaptions() const
{
    return m_adaption ? m_adaption->count() : 0;
}

template <int Dim>
bool SimpleSolver<Dim>::isConverged() const
{
    return isSettled() && !(m_adaption && m_adaption->isActive());
}

template <int Dim>
bool SimpleSolver<Dim>::isSettled() const
{
    return m_velResidual < m_tolerance && m_contResidual < m_toleranceContinuity
           && temperatureResidual() < m_tolerance && m_fanResidual < FAN_TOLERANCE
           && (!m_turbulence
               || (m_iteration > TURBULENT_START && m_turbulence->residual() < m_tolerance));
}

template <int Dim>
double SimpleSolver<Dim>::temperatureResidual() const
{
    return m_heat ? m_heat->residual() : 0.0;
}

template <int Dim>
const HeatTransferIn<Dim>* SimpleSolver<Dim>::heat() const
{
    checkInitialized("heat");
    return m_heat ? &*m_heat : nullptr;
}

template <int Dim>
const TurbulenceModelIn<Dim>* SimpleSolver<Dim>::turbulence() const
{
    checkInitialized("turbulence");
    return m_turbulence.get();
}

template <int Dim>
bool SimpleSolver<Dim>::isTransient() const
{
    return m_timeScheme == TimeScheme::BDF2;
}

template <int Dim>
double SimpleSolver<Dim>::time() const { return m_startTime + m_timeStep * m_dt; }

template <int Dim>
auto SimpleSolver<Dim>::pressure() const -> const CellField<double>&
{
    checkInitialized("pressure");
    return *m_pressure;
}

template <int Dim>
auto SimpleSolver<Dim>::velocity() const -> const CellField<Vector>&
{
    checkInitialized("velocity");
    return *m_velocity;
}

template <int Dim>
auto SimpleSolver<Dim>::velocityAt(CellId                 cell,
                                                           const Vector& point) const -> Vector
{
    checkInitialized("velocityAt");
    return (*m_velocity)[cell] + (*m_gradU)[cell] * (point - m_mesh.cell(cell).centre);
}

template <int Dim>
double SimpleSolver<Dim>::pressureAt(CellId cell, const Vector& point) const
{
    checkInitialized("pressureAt");
    return (*m_pressure)[cell] + (*m_gradP)[cell].dot(point - m_mesh.cell(cell).centre);
}

template <int Dim>
auto SimpleSolver<Dim>::mesh() const -> const Mesh&
{
    checkInitialized("mesh");
    return m_mesh;
}

template <int Dim>
const std::vector<double>& SimpleSolver<Dim>::faceFluxes() const
{
    checkInitialized("faceFluxes");
    return m_flux;
}

template <int Dim>
double SimpleSolver<Dim>::boundaryPressure(FaceId face) const
{
    checkInitialized("boundaryPressure");
    require(m_mesh.isBoundaryFace(face), "boundaryPressure: not a boundary face");
    if (m_faceType[at(toInt(face))] == BoundaryType::OUTLET)
        return m_facePressure[at(toInt(face))];
    const CellId owner = m_mesh.face(face).owner;
    return (*m_pressure)[owner] + (*m_gradP)[owner].dot(m_geometry[at(toInt(face))].d);
}

template <int Dim>
typename SimpleSolver<Dim>::Vector SimpleSolver<Dim>::wallFriction(FaceId id) const
{
    checkInitialized("wallFriction");
    require(m_mesh.isBoundaryFace(id) && m_faceType[at(toInt(id))] == BoundaryType::WALL,
            "wallFriction: not a wall face");
    const Face&  face = m_mesh.face(id);
    const Vector flux = viscousFlux(toInt(id));
    return -m_rho / face.area * (flux - flux.dot(face.normal) * face.normal);
}

template <int Dim>
double SimpleSolver<Dim>::largestYPlus() const
{
    checkInitialized("largestYPlus");
    double largest = 0.0;
    for (int f = m_mesh.numInteriorFaces(); f < m_mesh.numFaces(); ++f)
    {
        if (m_faceType[at(f)] != BoundaryType::WALL)
            continue;
        const Face&  face   = m_mesh.face(FaceId{f});
        const double stress = wallFriction(FaceId{f}).norm() / m_rho;
        largest = std::max(largest, m_geometry[at(f)].d.dot(face.normal) * std::sqrt(stress) / m_nu);
    }
    return largest;
}

template <int Dim>
std::vector<WallForceIn<Dim>> SimpleSolver<Dim>::wallForces() const
{
    checkInitialized("wallForces");
    std::vector<WallForceIn<Dim>> forces;
    for (int p = 0; p < m_mesh.numPatches(); ++p)
    {
        const std::vector<FaceId>& faces = m_mesh.patchFaces(p);
        if (faces.empty() || m_faceType[at(toInt(faces.front()))] != BoundaryType::WALL)
            continue;
        WallForceIn<Dim> force;
        force.wall = m_mesh.patchName(p);
        for (FaceId f : faces)
        {
            force.pressure += boundaryPressure(f) * m_geometry[at(toInt(f))].area;
            force.viscous -= m_rho * viscousFlux(toInt(f));
        }
        if (m_axisymmetric)
            for (Vector* part : {&force.pressure, &force.viscous})
                *part = Vector::Unit(0) * TURN * (*part)[0];  // across the axis it cancels
        forces.push_back(force);
    }
    return forces;
}

template <int Dim>
std::optional<double> SimpleSolver<Dim>::rotorTorque() const
{
    checkInitialized("rotorTorque");
    if constexpr (Dim == 2)
        if (m_rotor)
        {
            double torque = 0.0;
            for (int f = m_mesh.numInteriorFaces(); f < m_mesh.numFaces(); ++f)
            {
                const Face& face = m_mesh.face(FaceId{f});
                if (m_faceType[at(f)] != BoundaryType::WALL || m_turns[at(toInt(face.owner))] == 0)
                    continue;
                const Vector force = boundaryPressure(FaceId{f}) * m_geometry[at(f)].area
                                     - m_rho * viscousFlux(f);
                const Vector arm = face.centre - m_rotor->axis();
                torque += arm.x() * force.y() - arm.y() * force.x();
            }
            return torque;
        }
    return std::nullopt;
}

template <int Dim>
std::vector<FanResult> SimpleSolver<Dim>::fans() const
{
    checkInitialized("fans");
    std::vector<FanResult> results;
    for (const Fan& fan : m_fans)
    {
        FanResult result{m_mesh.patchName(fan.patch), fan.jump, 0.0, 0.0};
        for (int f = 0; f < m_mesh.numInteriorFaces(); ++f)
            if (const Face& face = m_mesh.face(FaceId{f}); face.patchId == fan.patch)
            {
                result.area += face.area;
                result.flow += fan.across.dot(face.normal) > 0.0 ? m_flux[at(f)] : -m_flux[at(f)];
            }
        if (m_axisymmetric)
        {
            result.area *= TURN;
            result.flow *= TURN;
        }
        results.push_back(std::move(result));
    }
    return results;
}

template <int Dim>
std::vector<std::string> SimpleSolver<Dim>::pressureSides() const
{
    checkInitialized("pressureSides");
    bool                     driven = m_rotor.has_value();
    std::vector<std::string> sides;
    for (int p = 0; p < m_mesh.numPatches(); ++p)
    {
        if (m_mesh.patchFaces(p).empty())
            continue;
        const BoundaryType type = m_faceType[at(toInt(m_mesh.patchFaces(p).front()))];
        driven                  = driven || type == BoundaryType::PRESSURE_INLET;
        if (isOpen(type))
            sides.push_back(m_mesh.patchName(p));
    }
    return driven ? sides : std::vector<std::string>{};
}

template <int Dim>
double SimpleSolver<Dim>::flowOut(const std::string& patch) const
{
    checkInitialized("flowOut");
    double sum = 0.0;
    for (int p = 0; p < m_mesh.numPatches(); ++p)
        if (m_mesh.patchName(p) == patch)
            for (const FaceId f : m_mesh.patchFaces(p))
                sum += m_flux[at(toInt(f))];
    return m_axisymmetric ? TURN * sum : sum;
}

template class SimpleSolver<2>;
template class SimpleSolver<3>;
