#include "solver/CompressibleSolver.hpp"

#include "mesh/CaseMesh.hpp"
#include "solver/FaceSystem.hpp"
#include "solver/Turbulence.hpp"
#include "utils/Logger.hpp"
#include "utils/Parallel.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace
{
constexpr double FIRST_CFL = 5.0, CFL_GROWTH = 1.2;
constexpr int    REFERENCE_STEPS = 5;    ///< The residual counts from its largest value in these.
constexpr double LINEAR_REDUCTION = 0.05;
constexpr int    LINEAR_STEPS     = 40;
constexpr double LARGEST_CHANGE   = 0.2;  ///< Of density and energy of a cell in one step.
constexpr double LIMITER_SMOOTH   = 30.0;  ///< K of Venkatakrishnan away from shocks. With 10 separated flow flickers.
constexpr double LIMITER_SHOCK    = 5.0;   ///< The same at a full shock. With 20 the cells next to it flicker.
/// Solves of the turbulence model per step. With fewer than 5 it lags behind the flow, and a shock with
/// separated flow behind it swings to and fro.
constexpr int    TURBULENCE_STEPS = 5;
constexpr double ROOM_TEMPERATURE = 293.15;
constexpr double TURBULENT_PRANDTL = 0.9;
/// Pressure ratio of neighbours in flow without a shock, and at one. Nothing may happen above SMOOTH, or
/// the boundary layers get smeared.
constexpr double SMOOTH = 0.85, SHOCK = 0.6;
/// Colder than this share of the gas at the start, a cell has collapsed. No real flow gets that cold.
constexpr double COLLAPSED = 1e-3;
constexpr double LEAST_MACH = 0.1;  ///< Slower gas gets a warning.
constexpr int    COLLAPSED_STEPS = 100;  ///< In a row, before the run counts as diverged.
constexpr double CLOSING = 0.05;  ///< Difference of their speeds over that of sound from which it is a shock.
constexpr double TURN             = 2.0 * std::numbers::pi;
/// How fast an outlet that lets sound out returns to its pressure, over sound speed per domain size. More
/// reflects long waves, less lets the mean pressure drift (Poinsot & Lele 1992).
constexpr double OUTLET_PULL = 0.25;

std::size_t at(int i) { return static_cast<std::size_t>(i); }

std::string toUpper(std::string s)
{
    std::ranges::transform(s, s.begin(),
                           [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return s;
}

void require(bool ok, const std::string& message)
{
    if (!ok)
        throw std::invalid_argument("CompressibleSolver: " + message);
}

/// Pressure, velocity and temperature in one vector.
template <int Dim>
Eigen::Matrix<double, Dim + 2, 1> join(double pressure, const Eigen::Matrix<double, Dim, 1>& velocity,
                                       double temperature)
{
    Eigen::Matrix<double, Dim + 2, 1> v;
    v << pressure, velocity, temperature;
    return v;
}

template <typename State>
auto valuesOf(const State& s)
{
    return join<decltype(s.velocity)::RowsAtCompileTime>(s.pressure, s.velocity, s.temperature);
}

bool isOpen(BoundaryType type)
{
    return type == BoundaryType::INLET || type == BoundaryType::PRESSURE_INLET
           || type == BoundaryType::OUTLET;
}
}  // namespace

template <int Dim>
bool CompressibleSolverIn<Dim>::isNeeded(const Config& config)
{
    const std::string value = toUpper(config.get<std::string>("solver.compressible", "false"));
    require(value == "TRUE" || value == "FALSE", "solver.compressible must be true or false");
    return value == "TRUE" && (config.get<int>("mesh.dimensions", 2) == 3) == (Dim == 3);
}

template <int Dim>
CompressibleSolverIn<Dim>::CompressibleSolverIn(const Config& config)
    : m_config(config)
    , m_gas(GasIn<Dim>::read(config))
{
    const std::string axis = toUpper(config.get<std::string>("mesh.axis", std::string("none")));
    require(axis == "NONE" || axis == "X", "mesh.axis must be none or x");
    m_axisymmetric = axis == "X";
    require(Dim == 2 || !m_axisymmetric, "mesh.axis only works in 2D");

    const std::string scheme = toUpper(
        config.get<std::string>("solver.convection_scheme", std::string("linear_upwind")));
    require(scheme == "UPWIND" || scheme == "LINEAR_UPWIND",
            "solver.convection_scheme must be upwind or linear_upwind");
    m_secondOrder = scheme == "LINEAR_UPWIND";
    m_cfl         = config.get<double>("solver.cfl", m_cfl);
    m_tolerance   = config.get<double>("solver.tolerance", m_tolerance);
    require(m_cfl > 0.0, "solver.cfl must be > 0");
    require(m_tolerance > 0.0, "solver.tolerance must be > 0");
    require(Dim == 2 || !MeshAdaption::isEnabled(config), "mesh.adapt only works in 2D");
    if (MeshAdaption::isEnabled(config))
        m_adaption.emplace(config, MeshAdaption::Quantity::PRESSURE);
    const TurbulenceKind model = turbulenceKind(config);
    require(model == TurbulenceKind::LAMINAR || model == TurbulenceKind::SST,
            "solver.turbulence must be none or SST in compressible flow");
    require(model == TurbulenceKind::LAMINAR || m_gas.viscosity > 0.0,
            "turbulence needs gas.viscosity > 0");
    const std::string time = toUpper(config.get<std::string>("solver.time_scheme", std::string("steady")));
    require(time == "STEADY" || time == "BDF2", "solver.time_scheme must be steady or bdf2");
    if (time == "BDF2")
    {
        m_timeStep = config.get<double>("solver.dt", 0.01);
        m_maxInner = config.get<int>("solver.max_inner", m_maxInner);
        m_steadyStart = config.get<int>("solver.steady_start", 0);
        require(m_timeStep > 0.0, "solver.dt must be > 0");
        require(m_maxInner > 0, "solver.max_inner must be > 0");
        require(m_steadyStart >= 0, "solver.steady_start must be >= 0");
        require(!m_adaption, "mesh.adapt only works in a steady run");
    }
    Parallel::setThreads(config.get<int>("solver.threads", 0));
}

template <int Dim>
void CompressibleSolverIn<Dim>::initialize()
{
    if constexpr (Dim == 2)
        initialize(caseMesh(m_config));
    else
        initialize(volumeCaseMesh(m_config));
}

template <int Dim>
void CompressibleSolverIn<Dim>::initialize(const Mesh& mesh)
{
    if constexpr (Dim == 2)
        if (m_adaption)
            m_adaption->start(mesh);
    m_turbulenceResidual = 0.0;
    m_collapsedFor = 0;
    m_iteration   = 0;
    m_steps       = 0;
    m_startTime   = 0.0;
    m_before.clear();
    m_wave.clear();
    Vector low = Vector::Constant(1e300), high = -low;
    for (int n = 0; n < mesh.numNodes(); ++n)
    {
        low  = low.cwiseMin(mesh.position(NodeId{n}));
        high = high.cwiseMax(mesh.position(NodeId{n}));
    }
    m_size = (high - low).maxCoeff();
    setUp(mesh);
    m_residual    = 1.0;
    m_firstChange = 0.0;
    m_currentCfl  = std::min(FIRST_CFL, m_cfl);
    Logger::get().info("CompressibleSolver::initialize() - " + std::to_string(m_mesh.numCells())
                       + " cells, " + std::to_string(m_mesh.numFaces()) + " faces");
    if (const double mach = m_gas.mach(startState()); mach > 0.0 && mach < LEAST_MACH)
        Logger::get().warn("The gas comes in at less than Mach 0.1. Such a run may not settle; a constant density suits it "
                           "better (solver.compressible = false)");
}

template <int Dim>
void CompressibleSolverIn<Dim>::setUp(const Mesh& mesh)
{
    if constexpr (Dim == 2)
        m_mesh = m_axisymmetric ? mesh.revolved() : mesh;
    else
        m_mesh = mesh;
    m_geometry = faceGeometry(mesh);
    if (m_axisymmetric)
        for (int f = 0; f < m_mesh.numFaces(); ++f)
        {
            // Everything that flows through a face or is kept in a cell counts per radian.
            const Face& face = m_mesh.face(FaceId{f});
            const double    r    = face.area > 0.0 ? face.centre.y() : 0.0;
            FaceGeometryIn<Dim>&   g    = m_geometry[at(f)];
            g.area *= r;
            g.diffusion *= r;
            g.oblique *= r;
        }
    readBoundaries();
    m_system = BlockSystemIn<Dim + 2>(m_mesh.numCells(), faceLinks<Dim>(m_mesh));

    std::vector<bool> velocityKnown(at(m_mesh.numFaces()), false), scalarKnown = velocityKnown;
    for (int f = m_mesh.numInteriorFaces(); f < m_mesh.numFaces(); ++f)
    {
        scalarKnown[at(f)]   = ::isOpen(m_side[at(f)].type);
        velocityKnown[at(f)] = scalarKnown[at(f)] || isStickyWall(f);
    }
    m_velocityGradient.emplace(m_mesh, velocityKnown);
    m_scalarGradient.emplace(m_mesh, scalarKnown);

    m_state.assign(at(m_mesh.numCells()), startState());
    m_onBoundary.assign(at(m_mesh.numFaces()), State{});
    m_gradient.assign(m_state.size(), Slopes::Zero());
    m_limiter.assign(m_state.size(), Values::Zero());
    m_nearShock.assign(m_state.size(), 0.0);
    m_turbulence.reset();
    if (turbulenceKind(m_config) != TurbulenceKind::LAMINAR)
    {
        const State start = m_state.front();
        m_referenceDensity     = m_gas.density(start);
        Config config = m_config;
        config.set("solver.nu", m_gas.viscosity / m_referenceDensity);
        m_turbulence = TurbulenceModelIn<Dim>::create(config, m_secondOrder);
        std::vector<BoundaryType> types(at(m_mesh.numFaces()), BoundaryType::WALL);
        std::ranges::transform(m_side, types.begin(), &Side::type);
        m_turbulence->initialize(m_mesh, m_geometry, types, start.velocity.norm());
    }
}

template <int Dim>
void CompressibleSolverIn<Dim>::readBoundaries()
{
    m_side.assign(at(m_mesh.numFaces()), Side{});
    bool found = false;
    m_reference = 0.0;
    for (int p = 0; p < m_mesh.numPatches(); ++p)
    {
        require(!m_mesh.passage(p), "the fast solver has no fans; leave out '" + m_mesh.patchName(p) + "'");
        if (m_mesh.patchFaces(p).empty())
            continue;
        const std::string name = m_mesh.patchName(p), key = "bc." + name;
        const std::string fallback = name == "shape" ? "WALL" : "";
        const std::string type     = toUpper(m_config.get<std::string>(key + ".type", fallback));
        Side              side;
        if (type == "INLET")
            side.type = BoundaryType::INLET;
        else if (type == "PRESSURE_INLET")
            side.type = BoundaryType::PRESSURE_INLET;
        else if (type == "OUTLET")
            side.type = BoundaryType::OUTLET;
        else if (type == "WALL")
            side.type = BoundaryType::WALL;
        else if (type == "SYMMETRY")
            side.type = BoundaryType::SYMMETRY;
        else
            throw std::invalid_argument("CompressibleSolver: " + key + ".type is '" + type
                                        + "', but must be INLET, PRESSURE_INLET, OUTLET, WALL or "
                                          "SYMMETRY");
        side.hasTemperature    = m_config.has(key + ".temperature");
        if (side.type == BoundaryType::WALL)
        {
            bool hasFlux = m_config.has(key + ".heat_flux");
            if (m_config.has(key + ".thermal"))
            {
                const std::string thermal = toUpper(m_config.get<std::string>(key + ".thermal"));
                require(thermal == "INSULATED" || thermal == "TEMPERATURE" || thermal == "HEAT_FLUX",
                        key + ".thermal must be insulated, temperature or heat_flux");
                side.hasTemperature = thermal == "TEMPERATURE";
                hasFlux             = thermal == "HEAT_FLUX";
            }
            require(!(side.hasTemperature && hasFlux),
                    key + " has both a temperature and a heat_flux; keep one, or add " + key + ".thermal");
            require(m_gas.viscosity > 0.0 || !(side.hasTemperature || hasFlux),
                    key + ": a gas without viscosity conducts no heat");
            side.heatFlux = hasFlux ? m_config.get<double>(key + ".heat_flux", 0.0) : 0.0;
        }
        side.given.temperature = m_config.get<double>(key + ".temperature", ROOM_TEMPERATURE);
        require(side.given.temperature > 0.0, key + ".temperature must be > 0");
        if (::isOpen(side.type))
        {
            const std::string sound = toUpper(m_config.get<std::string>(key + ".sound", std::string("reflect")));
            require(sound == "REFLECT" || sound == "LEAVE", key + ".sound must be reflect or leave");
            side.letsSoundOut   = sound == "LEAVE" && side.type == BoundaryType::OUTLET;
            side.given.pressure = m_config.get<double>(key + ".pressure", 0.0);
            require(side.given.pressure > 0.0,
                    key + ".pressure must be > 0: pressures are absolute in compressible flow");
            if (side.type == BoundaryType::OUTLET && !found)
            {
                m_reference = side.given.pressure;
                found       = true;
            }
        }
        if (side.type == BoundaryType::INLET)
        {
            Vector& v = side.given.velocity;
            v.x()     = m_config.get<double>(key + ".value_x", m_config.get<double>(key + ".value", 0.0));
            v.y()     = m_config.get<double>(key + ".value_y", 0.0);
            if constexpr (Dim == 3)
                v.z() = m_config.get<double>(key + ".value_z", 0.0);
        }
        for (FaceId f : m_mesh.patchFaces(p))
            m_side[at(toInt(f))] = side;
    }
    bool open = false;
    for (int f = m_mesh.numInteriorFaces(); f < m_mesh.numFaces(); ++f)
    {
        require(m_mesh.face(FaceId{f}).patchId >= 0, "a side of the mesh has no name");
        open = open || ::isOpen(m_side[at(f)].type);
    }
    require(open, "the case needs an inlet or an outlet");
}

template <int Dim>
auto CompressibleSolverIn<Dim>::startState() const -> State
{
    // An inlet with its velocity gives the state; one with its pressure needs that of the outlet.
    State inlet, rest;
    double     outside = 0.0;
    bool       hasInlet = false, hasRest = false;
    Vector inwards = Vector::Zero();
    for (int f = m_mesh.numInteriorFaces(); f < m_mesh.numFaces(); ++f)
    {
        const Side& side = m_side[at(f)];
        if (side.type == BoundaryType::INLET)
            inlet = side.given, hasInlet = true;
        else if (side.type == BoundaryType::OUTLET)
            outside = side.given.pressure;
        else if (side.type == BoundaryType::PRESSURE_INLET)
        {
            rest    = side.given;
            hasRest = true;
            inwards -= m_geometry[at(f)].area;
        }
    }
    if (hasInlet)
        return inlet;
    if (!hasRest)
        return {outside, Vector::Zero(), ROOM_TEMPERATURE};
    if (outside <= 0.0 || outside >= rest.pressure)
        return rest;
    State s = rest;
    s.pressure   = outside;
    s.temperature *= std::pow(outside / rest.pressure, (m_gas.gamma - 1.0) / m_gas.gamma);
    const double speed = std::sqrt(2.0 * m_gas.heatCapacity() * (rest.temperature - s.temperature));
    if (inwards.norm() > 0.0)
        s.velocity = std::min(speed, 0.5 * m_gas.soundSpeed(s)) * inwards.normalized();
    return s;
}

template <int Dim>
auto CompressibleSolverIn<Dim>::state(CellId cell) const -> const State& { return m_state[at(toInt(cell))]; }

template <int Dim>
auto CompressibleSolverIn<Dim>::boundaryState(FaceId face) const -> const State&
{
    return m_onBoundary[at(toInt(face))];
}

template <int Dim>
auto CompressibleSolverIn<Dim>::normal(int face) const -> Vector { return m_mesh.face(FaceId{face}).normal; }

template <int Dim>
bool CompressibleSolverIn<Dim>::isFast(const State& s) const
{
    return s.velocity.norm() >= m_gas.soundSpeed(s);
}

template <int Dim>
bool CompressibleSolverIn<Dim>::isStickyWall(int face) const
{
    return m_side[at(face)].type == BoundaryType::WALL && m_gas.viscosity > 0.0;
}

template <int Dim>
auto CompressibleSolverIn<Dim>::onBoundary(int face, const State& inside) const -> State
{
    const Side&           side = m_side[at(face)];
    const Vector n    = normal(face);
    const double          g    = m_gas.gamma - 1.0;
    const double          out  = inside.velocity.dot(n);
    const double          c    = m_gas.soundSpeed(inside);
    State            s    = inside;
    switch (side.type)
    {
    case BoundaryType::INLET:
        s = side.given;
        if (!isFast(side.given))
            s.pressure = inside.pressure;
        return s;
    case BoundaryType::PRESSURE_INLET:
    {
        // The wave that runs outwards keeps v + 2 c / (gamma - 1), and the energy is that at rest.
        const double carried = out + 2.0 * c / g;
        const double energy  = m_gas.heatCapacity() * side.given.temperature;
        const double a = 2.0 / (g * g) + 1.0 / g, b = -2.0 * carried / g;
        const double root = b * b - 4.0 * a * (0.5 * carried * carried - energy);
        const double sound = (-b + std::sqrt(std::max(root, 0.0))) / (2.0 * a);
        const double most  = std::sqrt(2.0 * energy * g / (g + 2.0));  // at the speed of sound
        const double speed = std::clamp(2.0 * sound / g - carried, 0.0, most);
        s.velocity         = -speed * n;
        s.temperature = side.given.temperature - 0.5 * speed * speed / m_gas.heatCapacity();
        s.pressure    = side.given.pressure
                     * std::pow(s.temperature / side.given.temperature, m_gas.gamma / g);
        return s;
    }
    case BoundaryType::OUTLET:
    {
        if (out >= c)
            return s;
        s.pressure = side.given.pressure;
        if (side.letsSoundOut && !m_wave.empty() && m_timeStep > 0.0)
        {
            // The wave from inside is p + rho c u. The one from outside changes only as the pull asks:
            // incoming = before - pull dt (p - given), and p is the mean of the two.
            const Wave&  wave = m_wave[at(face)];
            const double mach = std::min(std::abs(out) / wave.sound, 1.0);
            const double pull = OUTLET_PULL * (1.0 - mach * mach) * wave.sound / m_size * m_timeStep;
            const double leaving = inside.pressure + wave.impedance * out;
            s.pressure = std::max((leaving + wave.incoming + pull * side.given.pressure) / (2.0 + pull),
                                  0.1 * inside.pressure);
        }
        // Gas that arrives slower than sound leaves at the speed of sound at most, however low the pressure
        // outside. A lower one here would hold the flow back: less mass passes a face faster than sound.
        const double sonic = std::max((g * out + 2.0 * c) / (g + 2.0), 0.0);
        s.pressure = std::max(s.pressure, inside.pressure * std::pow(sonic / c, 2.0 * m_gas.gamma / g));
        s.temperature *= std::pow(s.pressure / inside.pressure, g / m_gas.gamma);
        s.velocity += 2.0 / g * (c - m_gas.soundSpeed(s)) * n;
        return s;
    }
    case BoundaryType::WALL:
        if (isStickyWall(face))
        {
            s.velocity.setZero();
            if (side.hasTemperature)
                s.temperature = side.given.temperature;
            else if (std::abs(side.heatFlux) > 0.0)
            {
                // What the flux needs over the distance to the wall. A gas cannot be cooled below 0 K.
                const FaceGeometryIn<Dim>& metric = m_geometry[at(face)];
                const double conductivity  = m_gas.heatCapacity() * m_gas.viscosity / m_gas.prandtl;
                s.temperature += side.heatFlux * metric.area.norm()
                                 / (conductivity * std::max(metric.diffusion, 1e-300));
                s.temperature = std::max(s.temperature, 0.1 * inside.temperature);
            }
            return s;
        }
        [[fallthrough]];
    default:
        s.velocity -= out * n;
        return s;
    }
}

template <int Dim>
auto CompressibleSolverIn<Dim>::boundaryFlux(int face, const State& inside) const -> Conserved
{
    const State s    = onBoundary(face, inside);
    const Side& side = m_side[at(face)];
    // The given gas comes in, but a shock that has moved upstream as far as this can leave.
    if (side.type == BoundaryType::INLET && isFast(side.given))
        return m_gas.flux(inside, s, normal(face));
    if (::isOpen(side.type))
        return m_gas.flux(s, normal(face));
    Conserved f = Conserved::Zero();
    f.template segment<Dim>(1)  = s.pressure * normal(face);
    return f;
}

template <int Dim>
void CompressibleSolverIn<Dim>::findShocks()
{
    // From the ratio of the pressures of neighbours. That is far below 1 at a fast expansion too, so it only
    // counts where the gas on the two sides closes in on the face.
    m_shock.assign(m_state.size(), 0.0);
    for (int f = 0; f < m_mesh.numInteriorFaces(); ++f)
    {
        const Face&       face = m_mesh.face(FaceId{f});
        const std::size_t p = at(toInt(face.owner)), q = at(toInt(face.neighbour));
        const State &     here = m_state[p], &there = m_state[q];
        const double      ratio = std::min(here.pressure, there.pressure) / std::max(here.pressure, there.pressure);
        if (ratio >= SMOOTH)
            continue;
        const double closing = (here.velocity - there.velocity).dot(face.normal) / m_gas.soundSpeed(here);
        const double shock   = std::min((SMOOTH - ratio) / (SMOOTH - SHOCK), 1.0)
                             * std::clamp(closing / CLOSING, 0.0, 1.0);
        m_shock[p] = std::max(m_shock[p], shock);
        m_shock[q] = std::max(m_shock[q], shock);
    }
}

template <int Dim>
void CompressibleSolverIn<Dim>::computeGradients()
{
    findShocks();
    const std::size_t cells = m_state.size(), faces = at(m_mesh.numFaces());
    for (int f = m_mesh.numInteriorFaces(); f < m_mesh.numFaces(); ++f)
        m_onBoundary[at(f)] =
            onBoundary(f, m_state[at(toInt(m_mesh.face(FaceId{f}).owner))]);
    if (!m_secondOrder && !(m_gas.viscosity > 0.0) && !m_adaption)
        return;

    CellField<double>          pressure(m_mesh, 0.0), temperature(m_mesh, 0.0);
    CellField<Vector> velocity(m_mesh, Vector::Zero());
    for (std::size_t c = 0; c < cells; ++c)
    {
        const CellId id{static_cast<int>(c)};
        pressure[id]    = m_state[c].pressure;
        temperature[id] = m_state[c].temperature;
        velocity[id]    = m_state[c].velocity;
    }
    std::vector<double>          p(faces, 0.0), t(faces, 0.0);
    std::vector<Vector> u(faces, Vector::Zero());
    for (std::size_t f = 0; f < faces; ++f)
    {
        p[f] = m_onBoundary[f].pressure;
        t[f] = m_onBoundary[f].temperature;
        u[f] = m_onBoundary[f].velocity;
    }
    const auto gradP = m_scalarGradient->compute(pressure, p);
    const auto gradT = m_scalarGradient->compute(temperature, t);
    const auto gradU = m_velocityGradient->compute(velocity, u);
    for (std::size_t c = 0; c < cells; ++c)
    {
        const CellId id{static_cast<int>(c)};
        m_gradient[c].row(0)            = gradP[id].transpose();
        m_gradient[c].template middleRows<Dim>(1) = gradU[id];
        m_gradient[c].row(Dim + 1)            = gradT[id].transpose();
    }
    if (!m_secondOrder)
        return;

    // What counts as a small change, for the limiter to leave smooth flow alone.
    Values      scale = Values::Zero();
    double      area  = 0.0;
    for (std::size_t c = 0; c < cells; ++c)
    {
        const double volume = m_mesh.cell(CellId{static_cast<int>(c)}).volume;
        const double sound  = m_gas.soundSpeed(m_state[c]);
        scale += volume * join<Dim>(m_state[c].pressure, Vector::Constant(sound), m_state[c].temperature);
        area += volume;
    }
    scale /= area;
    Parallel::forRange(static_cast<int>(cells), [&](int first, int last) {
        for (int c = first; c < last; ++c)
        {
            const Cell& cell = m_mesh.cell(CellId{c});
            const Values    here = valuesOf(m_state[at(c)]);
            Values          most = here, least = here;
            double          reach = 0.0, shock = m_shock[at(c)];
            for (FaceId f : cell.faces)
            {
                const Face& face = m_mesh.face(f);
                const bool      edge = toInt(f) >= m_mesh.numInteriorFaces();
                const CellId    other = face.owner == CellId{c} ? face.neighbour : face.owner;
                const Values    there =
                    valuesOf(edge ? m_onBoundary[at(toInt(f))] : m_state[at(toInt(other))]);
                most  = most.cwiseMax(there);
                least = least.cwiseMin(there);
                reach = std::max(reach, 2.0 * (face.centre - cell.centre).norm());
                if (!edge)
                    shock = std::max(shock, m_shock[at(toInt(other))]);
            }
            const double start  = LIMITER_SMOOTH + (LIMITER_SHOCK - LIMITER_SMOOTH) * shock;
            const double small  = std::pow(start * reach / m_size, 3);
            Values       limit  = Values::Ones();
            for (FaceId f : cell.faces)
            {
                const Values step = m_gradient[at(c)] * (m_mesh.face(f).centre - cell.centre);
                for (int k = 0; k < Dim + 2; ++k)
                {
                    if (std::abs(step[k]) < 1e-12 * scale[k])
                        continue;
                    const double room = (step[k] > 0.0 ? most[k] : least[k]) - here[k];
                    const double e    = small * scale[k] * scale[k];
                    const double top  = (room * room + e) + 2.0 * step[k] * room;
                    limit[k] = std::min(limit[k], top / (room * room + 2.0 * step[k] * step[k]
                                                         + room * step[k] + e));
                }
            }
            m_limiter[at(c)]   = limit.cwiseMax(0.0).cwiseMin(1.0);
            m_nearShock[at(c)] = shock;
        }
    });
}

template <int Dim>
auto CompressibleSolverIn<Dim>::atFace(CellId cell, int face) const -> State
{
    return stateAt(cell, m_mesh.face(FaceId{face}).centre);
}

template <int Dim>
auto CompressibleSolverIn<Dim>::stateAt(CellId cell, const Vector& position) const -> State
{
    const std::size_t c = at(toInt(cell));
    if (!m_secondOrder)
        return m_state[c];
    const Vector offset = position - m_mesh.cell(cell).centre;
    // First order through a shock and next to it, where the limiter alone keeps switching and the run never
    // settles. Second order along it, or the boundary layer it stands on would be smeared.
    const Vector rise    = m_gradient[c].row(0).transpose();
    const double lengths = rise.squaredNorm() * offset.squaredNorm();
    const double through = lengths > 0.0 ? std::pow(rise.dot(offset), 2) / lengths : 0.0;
    const Values     v = valuesOf(m_state[c])
                     + (1.0 - m_nearShock[c] * through) * m_limiter[c].cwiseProduct(m_gradient[c] * offset);
    const State s{v[0], v.template segment<Dim>(1), v[Dim + 1]};
    return s.pressure > 0.0 && s.temperature > 0.0 ? s : m_state[c];
}

template <int Dim>
double CompressibleSolverIn<Dim>::eddyViscosity(int f) const
{
    if (!m_turbulence)
        return 0.0;
    const Face& face  = m_mesh.face(FaceId{f});
    const double    owner = m_gas.density(m_state[at(toInt(face.owner))]);
    if (f >= m_mesh.numInteriorFaces())
        return owner * m_turbulence->atFace(f);
    const double w = m_geometry[at(f)].weight;
    return ((1.0 - w) * owner + w * m_gas.density(m_state[at(toInt(face.neighbour))]))
           * m_turbulence->atFace(f);
}

template <int Dim>
void CompressibleSolverIn<Dim>::solveTurbulence(const std::vector<Conserved>& flux)
{
    std::vector<double>                volume(flux.size()), density(m_state.size());
    CellField<Tensor> gradient(m_mesh, Tensor::Zero());
    std::vector<double>                hoop(m_axisymmetric ? m_state.size() : 0);
    for (std::size_t f = 0; f < flux.size(); ++f)
        volume[f] = flux[f][0] / m_referenceDensity;
    for (std::size_t c = 0; c < m_state.size(); ++c)
    {
        const CellId id{static_cast<int>(c)};
        density[c]   = m_gas.density(m_state[c]) / m_referenceDensity;
        gradient[id] = m_gradient[c].template middleRows<Dim>(1);
        if (m_axisymmetric)
            hoop[c] = m_state[c].velocity.y() / m_mesh.cell(id).centre.y();
    }
    m_turbulence->setHoopRate(std::move(hoop));
    m_turbulence->setDensity(std::move(density));
    m_turbulence->solve(volume, gradient);
    m_turbulenceResidual = m_turbulence->residual();
}

template <int Dim>
auto CompressibleSolverIn<Dim>::viscousFlux(int f) const -> Conserved
{
    if (!(m_gas.viscosity > 0.0))
        return Conserved::Zero();
    const Face&     face  = m_mesh.face(FaceId{f});
    const FaceGeometryIn<Dim>& g     = m_geometry[at(f)];
    const std::size_t   owner = at(toInt(face.owner));
    const bool          edge  = f >= m_mesh.numInteriorFaces();
    if (edge && !isStickyWall(f))
        return Conserved::Zero();
    const std::size_t other = edge ? owner : at(toInt(face.neighbour));
    const State& there = edge ? m_onBoundary[at(f)] : m_state[other];
    const double      w     = edge ? 0.0 : g.weight;
    const Slopes gradient =
        (1.0 - w) * m_gradient[owner] + w * m_gradient[other];

    const Values  step    = valuesOf(there) - valuesOf(m_state[owner]);
    const Values  through = g.diffusion * step + gradient * g.oblique;
    // The gradient itself, with the part along d taken from the two values.
    const Tensor gradU =
        gradient.template middleRows<Dim>(1)
        + (step.template segment<Dim>(1) - gradient.template middleRows<Dim>(1) * g.d) * g.d.transpose()
              / g.d.squaredNorm();
    double divergence = gradU.trace();
    if (m_axisymmetric)
    {
        const double r = std::max(face.centre.y(), 1e-12);
        const Vector u = (1.0 - w) * m_state[owner].velocity + w * there.velocity;
        divergence += edge ? 0.0 : u.y() / r;
    }
    const double eddy      = eddyViscosity(f);
    const double viscosity = m_gas.viscosity + eddy;
    const double conductivity =
        m_gas.heatCapacity() * (m_gas.viscosity / m_gas.prandtl + eddy / TURBULENT_PRANDTL);
    Conserved f4 = Conserved::Zero();
    f4.template segment<Dim>(1)  = viscosity
                       * (through.template segment<Dim>(1) + gradU.transpose() * g.area
                          - 2.0 / 3.0 * divergence * g.area);
    const bool insulated = edge && !m_side[at(f)].hasTemperature;
    const Vector velocity =
        edge ? there.velocity : Vector((1.0 - w) * m_state[owner].velocity + w * there.velocity);
    const double heat = insulated ? m_side[at(f)].heatFlux * g.area.norm() : conductivity * through[Dim + 1];
    f4[Dim + 1]             = f4.template segment<Dim>(1).dot(velocity) + heat;
    return f4;
}

template <int Dim>
bool CompressibleSolverIn<Dim>::isSettled() const
{
    // Once hardly anything changes in time, the imbalance cannot fall much further within a step.
    const bool solved = isTransient()
                            ? m_residual < STEP_REDUCTION || m_imbalance <= m_tolerance * m_firstChange
                            : m_residual < m_tolerance;
    return m_iteration > 0 && solved && m_turbulenceResidual < TURBULENCE_TOLERANCE;
}

template <int Dim>
void CompressibleSolverIn<Dim>::adapt()
    requires(Dim == 2)
{
    const std::size_t   old = m_state.size();
    std::vector<double> size(old), gradient(old);
    computeGradients();
    for (std::size_t c = 0; c < old; ++c)
    {
        const auto& g = m_gradient[c];
        gradient[c]   = m_adaption->quantity() == MeshAdaption::Quantity::PRESSURE ? g.row(0).norm()
                        : m_adaption->quantity() == MeshAdaption::Quantity::VELOCITY
                            ? g.template middleRows<Dim>(1).norm()
                            : g.row(Dim + 1).norm();
        size[c]       = m_mesh.cell(CellId{static_cast<int>(c)}).volume;
    }
    const auto sources = m_adaption->change(m_iteration, gradient);
    if (!sources)
        return;
    const std::vector<std::vector<double>> before =
        m_turbulence ? m_turbulence->unknowns() : std::vector<std::vector<double>>{};
    std::vector<std::vector<double>> after(before.size());
    std::vector<State>          state;
    for (const MeshAdaption::Source& source : *sources)
    {
        for (std::size_t q = 0; q < before.size(); ++q)
            after[q].push_back(meanOf(source, size, 0.0, [&](CellId k) { return before[q][at(toInt(k))]; }));
        // A part of a cell takes its place on the profile in it, joined cells their mean.
        state.push_back(source.split
                            ? stateAt(source.cells.front(), source.centre)
                            : m_gas.state(meanOf(source, size, Conserved(Conserved::Zero()),
                                                 [&](CellId k) -> Conserved {
                                                     return m_gas.conserved(m_state[at(toInt(k))]);
                                                 })));
    }
    setUp(m_adaption->mesh());
    m_state = std::move(state);
    if (m_turbulence)
        m_turbulence->setUnknowns(after);
    m_currentCfl = std::min(FIRST_CFL, m_cfl);
}

template <int Dim>
void CompressibleSolverIn<Dim>::setState(const std::function<State(const Vector&)>& start)
{
    require(!m_state.empty(), "initialize() must be called before setState()");
    for (std::size_t c = 0; c < m_state.size(); ++c)
        m_state[c] = start(m_mesh.cell(CellId{static_cast<int>(c)}).centre);
    m_before.clear();
    m_wave.clear();
}

template <int Dim>
Checkpoint CompressibleSolverIn<Dim>::save() const
{
    if (m_state.empty() || !canContinue())
        throw std::logic_error("CompressibleSolver::save: not initialized, or the mesh refines itself");
    Checkpoint c(Dim == 2 ? "gas 2D" : "gas 3D");
    const int  cells = m_mesh.numCells();
    saveMesh<Dim>(c, m_mesh, m_config);
    c.set("state", flattened<Dim + 2>(cells, [&](int k) { return valuesOf(m_state[at(k)]); }));
    c.set("transient", isTransient() ? 1.0 : 0.0);
    c.set("order", m_secondOrder ? 2.0 : 1.0);
    c.set("iteration", m_iteration);
    c.set("cfl", m_currentCfl);
    c.set("residual", m_residual);
    c.set("residual.turbulence", m_turbulenceResidual);
    c.set("residual.reference", m_firstChange);
    if (isTransient())
    {
        c.set("step", m_steps);
        c.set("step.length", m_timeStep);
        c.set("time", time());
        c.set("time.start", m_startTime);
        for (std::size_t k = 0; k < m_before.size(); ++k)
            c.set("before." + std::to_string(k),
                  flattened<Dim + 2>(cells, [&](int n) { return m_before[k][at(n)]; }));
        if (!m_wave.empty())
            c.set("waves", flattened<3>(static_cast<int>(m_wave.size()), [&](int f) {
                      const Wave& w = m_wave[at(f)];
                      return std::array{w.incoming, w.impedance, w.sound};
                  }));
    }
    saveTurbulence<Dim>(c, m_config, m_turbulence.get());
    return c;
}

template <int Dim>
void CompressibleSolverIn<Dim>::resume(const Checkpoint& c)
{
    if (!canContinue())
        throw std::runtime_error("a run on a mesh that refines itself (mesh.adapt) cannot be continued");
    if (c.kind() != (Dim == 2 ? "gas 2D" : "gas 3D"))
        throw std::runtime_error("the stopped run was of another kind, so it cannot go on. Start it again");
    if (m_state.empty())
    {
        // Without making the mesh again: it takes its time, and Gmsh may not give the same one.
        const auto mesh = savedMesh<Dim>(c, m_config);
        if (mesh)
            initialize(*mesh);
        else
            initialize();
    }
    requireSameMesh<Dim>(c, m_mesh);
    const int                  cells  = m_mesh.numCells();
    const std::vector<double>& values = c.list("state", at(cells * (Dim + 2)));
    for (int k = 0; k < cells; ++k)
    {
        const Values v = unflattened<Values>(values, k);
        m_state[at(k)] = State{v[0], v.template segment<Dim>(1), v[Dim + 1]};
    }
    const bool sameScheme = (c.number("transient") > 0.5) == isTransient();
    const bool sameStep   = sameScheme && isTransient()
                          && std::abs(c.number("step.length") - m_timeStep) <= 1e-12 * m_timeStep;
    m_iteration          = sameScheme ? c.count("iteration") : 0;
    m_residual           = sameScheme ? c.number("residual") : 1.0;
    m_turbulenceResidual = c.number("residual.turbulence");
    m_firstChange        = sameScheme ? c.number("residual.reference") : 0.0;
    if (sameScheme && (c.number("order") > 1.5) == m_secondOrder)
        m_currentCfl = std::min(c.number("cfl"), m_cfl);
    m_steps     = 0;
    m_startTime = 0.0;
    m_before.clear();
    m_wave.clear();
    if (sameScheme && isTransient())
    {
        m_steps     = c.count("step");
        m_startTime = sameStep ? c.number("time.start") : c.number("time") - m_steps * m_timeStep;
    }
    for (int k = 0; sameStep && c.has("before." + std::to_string(k)); ++k)
    {
        const std::vector<double>& before = c.list("before." + std::to_string(k), at(cells * (Dim + 2)));
        m_before.emplace_back(at(cells));
        for (int n = 0; n < cells; ++n)
            m_before.back()[at(n)] = unflattened<Conserved>(before, n);
    }
    resumeTurbulence<Dim>(c, m_config, m_turbulence.get(), sameStep);
    computeGradients();
    if (isTransient() && m_steps > 0)
    {
        bool complete = c.has("waves");
        if (complete)
        {
            const std::vector<double>& waves = c.list("waves", 3 * m_side.size());
            m_wave.resize(m_side.size());
            for (std::size_t f = 0; f < m_wave.size(); ++f)
            {
                m_wave[f] = {waves[3 * f], waves[3 * f + 1], waves[3 * f + 2]};
                complete  = complete && (!m_side[f].letsSoundOut || m_wave[f].sound > 0.0);
            }
        }
        // The case may let sound out at other sides by now.
        if (!complete)
        {
            m_wave.clear();
            storeWaves();
        }
    }
    Logger::get().info("The run goes on from " + (isTransient() ? "time step " : std::string("step "))
                       + std::to_string(steps()));
}

template <int Dim>
void CompressibleSolverIn<Dim>::beginStep()
{
    std::vector<Conserved> now(m_state.size());
    std::ranges::transform(m_state, now.begin(), [this](const State& s) { return m_gas.conserved(s); });
    m_before.insert(m_before.begin(), std::move(now));
    if (m_before.size() > 2)
        m_before.pop_back();
    if (m_turbulence)
        m_turbulence->beginStep(m_timeStep);
    m_stepChange = 0.0;
    m_iteration  = 0;
}

template <int Dim>
void CompressibleSolverIn<Dim>::settle()
{
    const double step = std::exchange(m_timeStep, 0.0);
    while (m_iteration < m_steadyStart && !isSettled())
        iterate();
    const std::string steps = std::to_string(m_iteration) + " steady steps";
    if (isSettled())
        Logger::get().info("The run in time starts from the steady flow, found in " + steps);
    else
        Logger::get().warn("The flow had not settled after " + steps + "; the run in time starts from there");
    m_timeStep    = step;
    m_firstChange = 0.0;  // counts from the first time step now
}

template <int Dim>
void CompressibleSolverIn<Dim>::storeWaves()
{
    if (std::ranges::none_of(m_side, &Side::letsSoundOut))
        return;
    computeGradients();
    std::vector<Wave> now(m_side.size());
    for (int f = m_mesh.numInteriorFaces(); f < m_mesh.numFaces(); ++f)
    {
        if (!m_side[at(f)].letsSoundOut)
            continue;
        const State s = onBoundary(f, atFace(m_mesh.face(FaceId{f}).owner, f));
        Wave&            w = now[at(f)];
        w.sound            = m_gas.soundSpeed(s);
        w.impedance        = m_gas.density(s) * w.sound;
        w.incoming         = s.pressure - w.impedance * s.velocity.dot(normal(f));
    }
    m_wave = std::move(now);
}

template <int Dim>
int CompressibleSolverIn<Dim>::advance()
{
    require(!m_state.empty(), "initialize() must be called before advance()");
    if (!isTransient())
        throw std::logic_error("CompressibleSolver::advance: the run is steady");
    if (m_steps == 0 && m_steadyStart > 0)
        settle();
    if (m_steps == 0)
        storeWaves();
    beginStep();
    do
        iterate();
    while (!isConverged() && m_iteration < m_maxInner);
    ++m_steps;
    storeWaves();
    return m_iteration;
}

template <int Dim>
std::string CompressibleSolverIn<Dim>::advice() const
{
    return m_secondOrder ? "; try solver.convection_scheme = upwind" : "; try a smaller solver.cfl or a finer mesh";
}

template <int Dim>
void CompressibleSolverIn<Dim>::iterate()
{
    require(!m_state.empty(), "initialize() must be called before iterate()");
    if (isTransient() && m_before.empty())
        beginStep();
    if constexpr (Dim == 2)
        if (m_adaption && m_adaption->isTime(m_iteration, isSettled()))
            adapt();
    computeGradients();

    const std::size_t           cells = m_state.size();
    const int                   faces = m_mesh.numFaces(), inner = m_mesh.numInteriorFaces();
    std::vector<Conserved> flux(at(faces));
    const auto contact = [&](const Face& face) {
        const std::size_t p = at(toInt(face.owner)), q = at(toInt(face.neighbour));
        const double      a = m_state[p].pressure, b = m_state[q].pressure;
        const double      across = std::min(a, b) / std::max(a, b);
        return 1.0 - std::pow(across, 3) * std::max(m_shock[p], m_shock[q]);
    };
    std::vector<double>         wave(at(faces)), diffusion(at(faces), 0.0);
    Parallel::forRange(faces, [&](int first, int last) {
        for (int f = first; f < last; ++f)
        {
            const Face&     face  = m_mesh.face(FaceId{f});
            const FaceGeometryIn<Dim>& g     = m_geometry[at(f)];
            const double        area  = g.area.norm();
            const State&   owner = m_state[at(toInt(face.owner))];
            const State&   other = f < inner ? m_state[at(toInt(face.neighbour))] : owner;
            wave[at(f)] = area
                          * (std::max(std::abs(owner.velocity.dot(face.normal)),
                                      std::abs(other.velocity.dot(face.normal)))
                             + std::max(m_gas.soundSpeed(owner), m_gas.soundSpeed(other)));
            if (f < inner || isStickyWall(f))
                diffusion[at(f)] = (m_gas.viscosity + eddyViscosity(f))
                                   * std::max(4.0 / 3.0, m_gas.gamma / m_gas.prandtl)
                                   / std::min(m_gas.density(owner), m_gas.density(other)) * g.diffusion;
            flux[at(f)] = area
                              * (f < inner ? m_gas.flux(atFace(face.owner, f),
                                                        atFace(face.neighbour, f), face.normal,
                                                        contact(face))
                                           : boundaryFlux(f, atFace(face.owner, f)))
                          - viscousFlux(f);
        }
    });

    std::vector<Conserved> change(cells, Conserved::Zero());  // minus what flows out
    std::vector<double>         inverseStep(cells, 0.0);                // volume over time step
    using Block     = typename GasIn<Dim>::Jacobian;
    const Block one = Block::Identity();
    // Each face has blocks of its own in the matrix. What leaves a cell enters the other one, so the blocks on the
    // diagonal are sums of these, gathered cell by cell.
    std::vector<Block> atSide(at(faces - inner));
    const auto         assembleFace = [&](int f) {
        const Face&  face  = m_mesh.face(FaceId{f});
        const double area  = m_geometry[at(f)].area.norm();
        const double speed = 0.5 * wave[at(f)] + diffusion[at(f)];
        const State& here  = m_state[at(toInt(face.owner))];
        if (f < inner)
        {
            m_system.ofOwner(f) = -(0.5 * area * m_gas.fluxJacobian(here, face.normal) + speed * one);
            m_system.ofNeighbour(f) =
                0.5 * area * m_gas.fluxJacobian(m_state[at(toInt(face.neighbour))], face.normal) - speed * one;
            return;
        }
        Block& block = atSide[at(f - inner)];
        // The condition has many forms, so its derivative comes from small changes of each value.
        const Conserved u    = m_gas.conserved(here);
        const Conserved base = boundaryFlux(f, here);
        const Conserved size = join<Dim>(u[0], Vector::Constant(u[0] * m_gas.soundSpeed(here)), u[Dim + 1]);
        for (int k = 0; k < Dim + 2; ++k)
        {
            constexpr double SMALL = 1e-7;
            Conserved   moved = u;
            moved[k] += SMALL * size[k];
            block.col(k) =
                area * (boundaryFlux(f, m_gas.state(moved)) - base) / (SMALL * size[k]);
        }
        block += diffusion[at(f)] * one;
    };
    Parallel::forRange(faces, [&](int first, int last) {
        for (int f = first; f < last; ++f)
            assembleFace(f);
    });
    Parallel::forRange(static_cast<int>(cells), [&](int first, int last) {
        for (int c = first; c < last; ++c)
        {
            Block& diagonal = m_system.diagonal(c);
            diagonal.setZero();
            for (const FaceId id : m_mesh.cell(CellId{c}).faces)
            {
                const int  f    = toInt(id);
                const bool mine = toInt(m_mesh.face(id).owner) == c;
                change[at(c)] += mine ? Conserved(-flux[at(f)]) : flux[at(f)];
                inverseStep[at(c)] += 0.5 * wave[at(f)] + diffusion[at(f)];
                if (f >= inner)
                    diagonal += atSide[at(f - inner)];
                else if (mine)
                    diagonal -= m_system.ofOwner(f);
                else
                    diagonal -= m_system.ofNeighbour(f);
            }
        }
    });
    double imbalance = 0.0, inTime = 0.0;
    for (std::size_t c = 0; c < cells; ++c)
    {
        const int id = static_cast<int>(c);
        if (m_axisymmetric)
        {
            // Pressure and stress on the two sides of the ring, which face each other.
            const Cell&   cell = m_mesh.cell(CellId{id});
            const State& s    = m_state[c];
            const double      flat = cell.volume / cell.centre.y();
            const double      hoop = s.velocity.y() / cell.centre.y();
            const double divergence = m_gradient[c].template middleRows<Dim>(1).trace() + hoop;
            const double viscosity =
                m_gas.viscosity
                + (m_turbulence ? m_gas.density(s) * m_turbulence->inCell(CellId{id}) : 0.0);
            Conserved    slope;
            slope << 0.5 * s.velocity.squaredNorm(), -s.velocity, 1.0;
            change[c][2] += flat * (s.pressure - viscosity * (2.0 * hoop - 2.0 / 3.0 * divergence));
            m_system.diagonal(id).row(2) -=
                flat * (m_gas.gamma - 1.0) * slope.transpose();
        }
        m_system.diagonal(id) += inverseStep[c] / m_currentCfl * one;
        imbalance += change[c][0] * change[c][0];
        if (!isTransient())
            continue;
        // Three time levels (Ferziger & Peric, ch. 6), or implicit Euler in the first step.
        const bool           second  = m_before.size() > 1;
        const double         inertia = (second ? 1.5 : 1.0) * m_mesh.cell(CellId{id}).volume / m_timeStep;
        const Conserved earlier =
            second ? Conserved((2.0 * m_before[0][c] - 0.5 * m_before[1][c]) / 1.5) : m_before[0][c];
        change[c] -= inertia * (m_gas.conserved(m_state[c]) - earlier);
        m_system.diagonal(id) += inertia * one;
        const double sound = m_gas.soundSpeed(m_state[c]);
        inTime += change[c][0] * change[c][0] + change[c].template segment<Dim>(1).squaredNorm() / (sound * sound)
                  + std::pow(change[c][Dim + 1] / (sound * sound), 2);
    }

    const std::vector<Conserved> step = m_system.solve(change, LINEAR_REDUCTION, LINEAR_STEPS);
    double                            least = 1.0;
    const double                      coldest = COLLAPSED * startState().temperature;
    bool                              collapsed = false;
    for (std::size_t c = 0; c < cells; ++c)
    {
        const Conserved u = m_gas.conserved(m_state[c]);
        const double inside    = m_state[c].pressure / (m_gas.gamma - 1.0);
        const double heat      = std::abs((m_gas.gamma - 1.0)
                                          * (step[c][Dim + 1] - m_state[c].velocity.dot(step[c].template segment<Dim>(1))
                                             + 0.5 * m_state[c].velocity.squaredNorm() * step[c][0]))
                            / (m_gas.gamma - 1.0);
        double share = std::min({1.0, LARGEST_CHANGE * u[0] / std::max(std::abs(step[c][0]), 1e-300),
                                 LARGEST_CHANGE * inside / std::max(heat, 1e-300)});
        State next = m_gas.state(u + share * step[c]);
        for (int k = 0; k < 20 && !(next.pressure > 0.1 * m_state[c].pressure && next.temperature > 0.0);
             ++k)
        {
            share *= 0.5;
            next = m_gas.state(u + share * step[c]);
        }
        if (!std::isfinite(next.pressure) || !(next.pressure > 0.0) || !next.velocity.allFinite())
            throw std::runtime_error("CompressibleSolver: the flow diverged in step "
                                     + std::to_string(m_iteration + 1) + advice());
        least      = std::min(least, share);
        collapsed  = collapsed || !(next.temperature > coldest);
        m_state[c] = next;
    }
    // During the first steps this can happen for a while without harm.
    m_collapsedFor = collapsed ? m_collapsedFor + 1 : 0;
    if (m_collapsedFor > COLLAPSED_STEPS)
        throw std::runtime_error("CompressibleSolver: the flow diverged, the temperature of some cells is close to 0 K"
                                 + advice());
    if (m_turbulence)
        for (int k = 0; k < TURBULENCE_STEPS; ++k)
            solveTurbulence(flux);
    m_currentCfl = least < 0.5 ? std::max(1.0, 0.5 * m_currentCfl)
                               : std::min(m_cfl, CFL_GROWTH * m_currentCfl);

    ++m_iteration;
    if (isTransient())
    {
        m_imbalance   = std::sqrt(inTime);
        m_stepChange  = std::max(m_stepChange, m_imbalance);
        m_firstChange = std::max(m_firstChange, m_imbalance);
        m_residual    = m_stepChange > 0.0 ? m_imbalance / m_stepChange : 0.0;
        return;
    }
    imbalance = std::sqrt(imbalance);
    if (m_iteration <= REFERENCE_STEPS)
        m_firstChange = std::max(m_firstChange, imbalance);
    m_residual = m_firstChange > 0.0 ? imbalance / m_firstChange : 0.0;
}

template <int Dim>
auto CompressibleSolverIn<Dim>::wallFriction(FaceId face) const -> Vector
{
    const int f = toInt(face);
    if (f < m_mesh.numInteriorFaces() || !isStickyWall(f))
        return Vector::Zero();
    const double area = m_geometry[at(f)].area.norm();
    if (!(area > 0.0))
        return Vector::Zero();
    const Vector stress = viscousFlux(f).template segment<Dim>(1) / area, n = normal(f);
    return -(stress - stress.dot(n) * n);
}

template <int Dim>
double CompressibleSolverIn<Dim>::largestYPlus() const
{
    double most = 0.0;
    for (int f = m_mesh.numInteriorFaces(); f < m_mesh.numFaces(); ++f)
    {
        if (!isStickyWall(f))
            continue;
        const Face& face    = m_mesh.face(FaceId{f});
        const double    density = m_gas.density(m_state[at(toInt(face.owner))]);
        const double    away    = (face.centre - m_mesh.cell(face.owner).centre).dot(face.normal);
        most = std::max(most, away * std::sqrt(wallFriction(FaceId{f}).norm() * density)
                                  / m_gas.viscosity);
    }
    return most;
}

template <int Dim>
bool CompressibleSolverIn<Dim>::isOpen(const std::string& patch) const
{
    const std::vector<FaceId>& faces = m_mesh.patchFaces(patch);
    return !faces.empty() && ::isOpen(m_side[at(toInt(faces.front()))].type);
}

template <int Dim>
double CompressibleSolverIn<Dim>::massFlowOut(const std::string& patch) const
{
    double sum = 0.0;
    for (FaceId f : m_mesh.patchFaces(patch))
        sum += boundaryFlux(toInt(f), atFace(m_mesh.face(f).owner, toInt(f)))[0]
               * m_geometry[at(toInt(f))].area.norm();
    return m_axisymmetric ? TURN * sum : sum;
}

template <int Dim>
std::vector<WallForceIn<Dim>> CompressibleSolverIn<Dim>::wallForces() const
{
    std::vector<WallForceIn<Dim>> forces;
    for (int p = 0; p < m_mesh.numPatches(); ++p)
    {
        const std::vector<FaceId>& faces = m_mesh.patchFaces(p);
        if (faces.empty() || m_side[at(toInt(faces.front()))].type != BoundaryType::WALL)
            continue;
        WallForceIn<Dim> force;
        force.wall = m_mesh.patchName(p);
        for (FaceId f : faces)
        {
            const int k = toInt(f);
            force.pressure += (atFace(m_mesh.face(f).owner, k).pressure - m_reference) * m_geometry[at(k)].area;
            force.viscous -= viscousFlux(k).template segment<Dim>(1);
        }
        if (m_axisymmetric)
            for (Vector* part : {&force.pressure, &force.viscous})
                *part = TURN * part->x() * Vector::UnitX();  // across the axis it cancels
        forces.push_back(force);
    }
    return forces;
}

template <int Dim>
std::vector<WallHeat> CompressibleSolverIn<Dim>::wallHeat() const
{
    std::vector<WallHeat> result;
    bool                  any = false;
    for (int p = 0; p < m_mesh.numPatches(); ++p)
    {
        const std::vector<FaceId>& faces = m_mesh.patchFaces(p);
        if (faces.empty() || m_side[at(toInt(faces.front()))].type != BoundaryType::WALL)
            continue;
        const Side& side = m_side[at(toInt(faces.front()))];
        any              = any || side.hasTemperature || std::abs(side.heatFlux) > 0.0;
        WallHeat wall{m_mesh.patchName(p), 0.0};
        for (FaceId f : faces)
            wall.heat += viscousFlux(toInt(f))[Dim + 1];  // the gas sticks to the wall, so friction does no work
        if (m_axisymmetric)
            wall.heat *= TURN;
        result.push_back(wall);
    }
    return any ? result : std::vector<WallHeat>{};
}

template class CompressibleSolverIn<2>;
template class CompressibleSolverIn<3>;
