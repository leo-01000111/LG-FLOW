#include "solver/HeatTransfer.hpp"

#include "solver/TransportSolver.hpp"
#include "utils/Parallel.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <stdexcept>
#include <utility>

namespace
{
/// Each solve reduces its residual by this factor; the outer loop does the rest.
constexpr double REDUCTION = 1e-2;
constexpr int    MAX_STEPS = 500;
/// Keeps divisions by a norm finite while the temperature is uniform.
constexpr double TINY = 1e-300;

void require(bool ok, const std::string& message)
{
    if (!ok)
        throw std::invalid_argument("HeatTransfer: " + message);
}

std::size_t at(int index) { return static_cast<std::size_t>(index); }
}  // namespace

template <int Dim>
bool HeatTransferIn<Dim>::isEnabled(const Config& config)
{
    const std::string value = config.get<std::string>("heat.enabled", std::string("false"));
    require(value == "true" || value == "false", "heat.enabled must be true or false");
    return value == "true";
}

template <int Dim>
bool HeatTransferIn<Dim>::hasSolid(const Config& config)
{
    return isEnabled(config)
           && config.get<std::string>("bc.shape.thermal", std::string()) == "solid";
}

template <int Dim>
HeatTransferIn<Dim>::HeatTransferIn(const Config& config, bool linearUpwind)
    : m_config(config), m_linearUpwind(linearUpwind)
{
    const auto positive = [&](const char* key, double fallback) {
        const double value = config.get<double>(key, fallback);
        require(value > 0.0, std::string(key) + " must be > 0");
        return value;
    };
    m_rho                = positive("solver.rho", 1.0);
    m_fluid.capacity     = m_rho * positive("heat.specific_heat", 1.0);
    m_fluid.conductivity = positive("heat.conductivity", 0.01);
    m_expansion          = config.get<double>("heat.expansion", 0.0034);
    m_reference          = config.get<double>("heat.reference_temperature", 293.15);
    m_alpha              = positive("solver.alpha_t", 1.0);
    require(m_alpha <= 1.0, "solver.alpha_t must be in (0, 1]");
    m_gravity[0] = config.get<double>("heat.gravity_x", 0.0);
    m_gravity[1] = config.get<double>("heat.gravity_y", -9.81);
    if constexpr (Dim == 3)
        m_gravity[2] = config.get<double>("heat.gravity_z", 0.0);
    // Read here too, so that bad values are found before the domain is meshed.
    m_solidSettings.conductivity = positive("solid.conductivity", 1.0);
    m_solidSettings.capacity =
        positive("solid.density", 1.0) * positive("solid.specific_heat", 1.0);
    m_solidSettings.source = config.get<double>("solid.heat_source", 0.0);
}

template <int Dim>
bool HeatTransferIn<Dim>::readPatches(Region& region, std::span<const BoundaryType> faceTypes)
{
    const Mesh& mesh  = *region.mesh;
    const auto              faces = at(mesh.numFaces());
    region.condition.assign(faces, Condition::FLUX);
    region.faceTemperature.assign(faces, m_reference);
    region.faceFlux.assign(faces, 0.0);

    std::vector<bool> known(faces, false);
    bool              anchored = false;
    for (int p = 0; p < mesh.numPatches(); ++p)
    {
        const std::vector<FaceId>& patch = mesh.patchFaces(p);
        if (patch.empty())
            continue;
        const std::string  key  = "bc." + mesh.patchName(p);
        const BoundaryType type = faceTypes[at(toInt(patch.front()))];
        const bool inlet = type == BoundaryType::INLET || type == BoundaryType::PARABOLIC_INLET
                           || type == BoundaryType::PRESSURE_INLET;
        const bool wall  = type == BoundaryType::WALL;
        bool       hasTemperature = m_config.has(key + ".temperature");
        bool       hasFlux        = m_config.has(key + ".heat_flux");
        bool       shared         = false;
        if (wall && m_config.has(key + ".thermal"))
        {
            const std::string thermal = m_config.get<std::string>(key + ".thermal");
            hasTemperature            = thermal == "temperature";
            hasFlux                   = thermal == "heat_flux";
            shared                    = thermal == "solid";
            require(hasTemperature || hasFlux || shared || thermal == "insulated",
                    key + ".thermal must be insulated, temperature, heat_flux or solid");
            require(!shared || m_solid, key + ".thermal = solid needs a shape");
        }
        require(!(hasTemperature && hasFlux),
                key + " has both a temperature and a heat_flux; keep one, or add " + key
                    + ".thermal");

        const bool given = (hasTemperature && wall) || inlet;
        anchored         = anchored || given;
        for (FaceId f : patch)
        {
            const std::size_t k = at(toInt(f));
            region.condition[k] = shared  ? Condition::SHARED
                                  : given ? Condition::TEMPERATURE
                                          : Condition::FLUX;
            known[k]            = given || shared;
            if (given)
                region.faceTemperature[k] =
                    m_config.get<double>(key + ".temperature", m_reference);
            if (hasFlux && wall)
                region.faceFlux[k] = m_config.get<double>(key + ".heat_flux");
        }
    }
    region.gradientOf.emplace(mesh, known);
    region.temperature.emplace(mesh, m_reference);
    region.gradient.emplace(mesh, Vector::Zero());
    region.old.clear();
    return anchored;
}

template <int Dim>
void HeatTransferIn<Dim>::initialize(const Mesh&                          mesh,
                                     std::span<const FaceGeometryIn<Dim>> geometry,
                                     std::span<const BoundaryType> faceTypes, bool steady,
                                     const Mesh* solid)
{
    m_fluid.mesh     = &mesh;
    m_fluid.geometry = geometry;
    m_faceType.assign(faceTypes.begin(), faceTypes.end());
    m_solid = solid ? std::optional(m_solidSettings) : std::nullopt;
    m_solidMesh.reset();
    bool anchored = readPatches(m_fluid, faceTypes);
    m_shared.clear();
    if (solid)
    {
        m_solidMesh       = *solid;
        m_solidGeometry   = faceGeometry(*m_solidMesh);
        m_solid->mesh     = &*m_solidMesh;
        m_solid->geometry = m_solidGeometry;
        m_solid->offset   = mesh.numCells();
        const std::vector<BoundaryType> walls(at(solid->numFaces()), BoundaryType::WALL);
        anchored = readPatches(*m_solid, walls) || anchored;
        pairFaces();
    }
    std::vector<std::array<int, 2>> links = faceLinks<Dim>(mesh);
    if (m_solid)
    {
        const int offset = m_solid->offset;
        for (const auto& [owner, neighbour] : faceLinks<Dim>(*m_solidMesh))
            links.push_back({owner + offset, neighbour < 0 ? -1 : neighbour + offset});
        for (const auto& [f, g] : m_shared)
            links.push_back({toInt(mesh.face(FaceId{f}).owner),
                             offset + toInt(m_solidMesh->face(FaceId{g}).owner)});
    }
    m_system   = FaceSystem(mesh.numCells() + (m_solid ? m_solidMesh->numCells() : 0), links);
    require(anchored || !steady,
            "a steady run needs bc.<patch>.temperature on at least one wall or inlet");
    m_residual = 1.0;
}

template <int Dim>
void HeatTransferIn<Dim>::pairFaces()
{
    constexpr double SAME_POINT = 1e-6;  // relative to the size of the face
    std::vector<int> open;
    for (int f = m_solidMesh->numInteriorFaces(); f < m_solidMesh->numFaces(); ++f)
        if (m_solid->condition[at(f)] == Condition::SHARED)
            open.push_back(f);
    for (int f = m_fluid.mesh->numInteriorFaces(); f < m_fluid.mesh->numFaces(); ++f)
    {
        if (m_fluid.condition[at(f)] != Condition::SHARED)
            continue;
        const Face& face  = m_fluid.mesh->face(FaceId{f});
        const auto      match = std::find_if(open.begin(), open.end(), [&](int g) {
            return (m_solidMesh->face(FaceId{g}).centre - face.centre).norm()
                   < SAME_POINT * std::pow(face.area, 1.0 / (Dim - 1));
        });
        require(match != open.end(), "the meshes of the fluid and the solid do not match");
        m_shared.emplace_back(f, *match);
        *match = open.back();
        open.pop_back();
    }
    require(open.empty(), "the meshes of the fluid and the solid do not match");
}

template <int Dim>
void HeatTransferIn<Dim>::updateSharedFaces()
{
    // k_F ∇T_F·S_F + k_S ∇T_S·S_S = 0, solved for the common face temperature.
    const auto side = [](const Region& r, int face) {
        const FaceGeometryIn<Dim>& g = r.geometry[at(face)];
        const CellId        P = r.mesh->face(FaceId{face}).owner;
        const double        direct = r.conductivity * g.diffusion;
        return std::pair{direct, direct * (*r.temperature)[P]
                                     - r.conductivity * (*r.gradient)[P].dot(g.oblique)};
    };
    for (const auto& [f, g] : m_shared)
    {
        const auto [a, fromFluid] = side(m_fluid, f);
        const auto [b, fromSolid] = side(*m_solid, g);
        const double T = (fromFluid + fromSolid) / (a + b);
        m_fluid.faceTemperature[at(f)]  = T;
        m_solid->faceTemperature[at(g)] = T;
    }
}

template <int Dim>
void HeatTransferIn<Dim>::setTemperature(const CellField<double>& temperature)
{
    require(m_fluid.temperature && temperature.size() == m_fluid.temperature->size(),
            "setTemperature: wrong number of cells");
    for (int c = 0; c < temperature.size(); ++c)
        (*m_fluid.temperature)[CellId{c}] = temperature[CellId{c}];
    updateSharedFaces();
    *m_fluid.gradient = m_fluid.gradientOf->compute(*m_fluid.temperature, m_fluid.faceTemperature);
}

template <int Dim>
double HeatTransferIn<Dim>::diffusiveFlux(const Region& region, int face)
{
    const Face&     f        = region.mesh->face(FaceId{face});
    const FaceGeometryIn<Dim>& g        = region.geometry[at(face)];
    const auto&         T        = *region.temperature;
    const auto&         gradient = *region.gradient;
    if (face < region.mesh->numInteriorFaces())
    {
        const Vector mean =
            (1.0 - g.weight) * gradient[f.owner] + g.weight * gradient[f.neighbour];
        return region.conductivity
               * (g.diffusion * (T[f.neighbour] - T[f.owner]) + mean.dot(g.oblique));
    }
    if (region.condition[at(face)] == Condition::FLUX)
        return region.faceFlux[at(face)] * f.area;
    return region.conductivity
           * (g.diffusion * (region.faceTemperature[at(face)] - T[f.owner])
              + gradient[f.owner].dot(g.oblique));
}

template <int Dim>
void HeatTransferIn<Dim>::solve(std::span<const double> flux, std::optional<double> timeStep)
{
    std::vector<Region*> regions{&m_fluid};
    if (m_solid)
        regions.push_back(&*m_solid);
    updateSharedFaces();
    for (Region* r : regions)
        *r->gradient = r->gradientOf->compute(*r->temperature, r->faceTemperature);
    updateSharedFaces();

    // Faces of the fluid, those of the solid, and the pairs that touch, as in initialize().
    std::vector<FaceSystem::Share<1>> shares;
    for (const Region* r : regions)
    {
        const Mesh&       mesh  = *r->mesh;
        const auto&       T     = *r->temperature;
        const std::size_t start = shares.size();
        shares.resize(start + at(mesh.numFaces()));
        Parallel::forRange(mesh.numFaces(), [&](int first, int last) {
            for (int f = first; f < last; ++f)
            {
                const Face&           face      = mesh.face(FaceId{f});
                const double          F         = r == &m_fluid ? r->capacity * flux[at(f)] : 0.0;
                const double          diffusive = diffusiveFlux(*r, f);
                const double          direct    = r->conductivity * r->geometry[at(f)].diffusion;
                FaceSystem::Share<1>& share     = shares[start + at(f)];
                if (f < mesh.numInteriorFaces())
                {
                    const CellId up      = F >= 0.0 ? face.owner : face.neighbour;
                    double       carried = T[up];
                    if (m_linearUpwind)
                        carried += (*r->gradient)[up].dot(face.centre - mesh.cell(up).centre);
                    // Subtracting T_P Σ F keeps a uniform temperature uniform.
                    share.owner[0]     = diffusive - F * (carried - T[face.owner]);
                    share.neighbour[0] = -(diffusive - F * (carried - T[face.neighbour]));
                    share.ofOwner      = direct + std::max(-F, 0.0);
                    share.ofNeighbour  = direct + std::max(F, 0.0);
                }
                else if (r->condition[at(f)] == Condition::TEMPERATURE)
                {
                    share.owner[0] = diffusive - F * (r->faceTemperature[at(f)] - T[face.owner]);
                    share.ofOwner  = direct + std::max(-F, 0.0);
                }
                else  // with FLUX the fluid leaves, or returns, at the cell temperature
                    share.owner[0] = diffusive;
            }
        });
    }
    for (const auto& [f, g] : m_shared)
    {
        // Two resistances in series.
        const double a = m_fluid.conductivity * m_fluid.geometry[at(f)].diffusion;
        const double b = m_solid->conductivity * m_solid->geometry[at(g)].diffusion;
        FaceSystem::Share<1>& share = shares.emplace_back();
        share.ofOwner = share.ofNeighbour = a * b / (a + b);
    }
    Eigen::VectorXd residual;  // [W/m]
    m_system.assemble<1>(shares, residual);
    for (const Region* r : regions)
        for (int c = 0; c < r->mesh->numCells(); ++c)
        {
            const CellId id{c};
            const auto&  T        = *r->temperature;
            const int    row      = r->offset + c;
            double&      diagonal = m_system.diagonal(row);
            residual[row] += r->source * r->mesh->cell(id).volume;
            if (timeStep)
            {
                // BDF2, or implicit Euler while there is only one old state.
                const bool   second  = r->old.size() > 1;
                const double inertia = r->capacity * r->mesh->cell(id).volume / *timeStep;
                residual[row] -=
                    inertia
                    * (second ? 1.5 * T[id] - 2.0 * r->old[0][id] + 0.5 * r->old[1][id]
                              : T[id] - r->old[0][id]);
                diagonal += (second ? 1.5 : 1.0) * inertia;
            }
            diagonal /= m_alpha;
        }

    // Solved for the change of T.
    // A metal in air gives coefficients that differ by 10⁴, too much for the diagonal alone.
    const Eigen::VectorXd change =
        TransportSolver(m_system.matrix(), m_solid ? TransportSolver::Preconditioner::INCOMPLETE_LU
                                        : TransportSolver::Preconditioner::DIAGONAL)
            .solve(residual, REDUCTION, MAX_STEPS);
    if (!change.allFinite())
        throw std::runtime_error("HeatTransfer: non-finite temperature");
    double excess = 0.0;
    for (Region* r : regions)
        for (int c = 0; c < r->mesh->numCells(); ++c)
        {
            double& T = (*r->temperature)[CellId{c}];
            T += change[r->offset + c];
            excess += (T - m_reference) * (T - m_reference);
        }
    updateSharedFaces();
    m_residual = change.norm() / std::max(std::sqrt(excess), TINY);
}

template <int Dim>
void HeatTransferIn<Dim>::save(Checkpoint& checkpoint) const
{
    const auto add = [&](const std::string& name, const Region& region) {
        const auto values = [](const CellField<double>& field) {
            std::vector<double> list(at(field.size()));
            for (int c = 0; c < field.size(); ++c)
                list[at(c)] = field[CellId{c}];
            return list;
        };
        checkpoint.set(name, values(*region.temperature));
        for (std::size_t k = 0; k < region.old.size(); ++k)
            checkpoint.set(name + ".before." + std::to_string(k), values(region.old[k]));
        if (m_shared.empty())
            return;
        // The common faces start from the gradient before the last change.
        checkpoint.set(name + ".faces", region.faceTemperature);
        checkpoint.set(name + ".gradient",
                       flattened<Dim>(region.gradient->size(), [&](int c) { return (*region.gradient)[CellId{c}]; }));
    };
    add("temperature", m_fluid);
    if (m_solid)
        add("solid", *m_solid);
}

template <int Dim>
void HeatTransferIn<Dim>::resume(const Checkpoint& checkpoint, bool withOld)
{
    const auto take = [&](const std::string& name, Region& region) {
        const auto fill = [&](const std::string& list, CellField<double>& field) {
            const std::vector<double>& values = checkpoint.list(list, at(field.size()));
            for (int c = 0; c < field.size(); ++c)
                field[CellId{c}] = values[at(c)];
        };
        fill(name, *region.temperature);
        region.old.clear();
        for (int k = 0; withOld && checkpoint.has(name + ".before." + std::to_string(k)); ++k)
        {
            region.old.push_back(*region.temperature);
            fill(name + ".before." + std::to_string(k), region.old.back());
        }
        if (!m_shared.empty() && checkpoint.has(name + ".faces"))
        {
            const std::vector<double>& faces = checkpoint.list(name + ".faces", region.faceTemperature.size());
            for (std::size_t f = 0; f < faces.size(); ++f)
                if (region.condition[f] == Condition::SHARED)  // the case gives the others
                    region.faceTemperature[f] = faces[f];
        }
        *region.gradient = region.gradientOf->compute(*region.temperature, region.faceTemperature);
        if (!m_shared.empty() && checkpoint.has(name + ".gradient"))
        {
            const std::vector<double>& values = checkpoint.list(name + ".gradient", at(region.gradient->size() * Dim));
            for (int c = 0; c < region.gradient->size(); ++c)
                (*region.gradient)[CellId{c}] = unflattened<Vector>(values, c);
        }
    };
    take("temperature", m_fluid);
    if (m_solid)
        take("solid", *m_solid);
}

template <int Dim>
void HeatTransferIn<Dim>::storeOldState()
{
    for (Region* r : {&m_fluid, m_solid ? &*m_solid : nullptr})
    {
        if (!r)
            continue;
        r->old.insert(r->old.begin(), *r->temperature);
        if (r->old.size() > 2)
            r->old.pop_back();
    }
}

template <int Dim>
auto HeatTransferIn<Dim>::buoyancy(CellId cell) const -> Vector
{
    return -m_expansion * ((*m_fluid.temperature)[cell] - m_reference) * m_gravity;
}

template <int Dim>
double HeatTransferIn<Dim>::residual() const { return m_residual; }

template <int Dim>
auto HeatTransferIn<Dim>::temperature() const -> const CellField<double>& { return *m_fluid.temperature; }

template <int Dim>
double HeatTransferIn<Dim>::temperatureAt(CellId cell, const Vector& point) const
{
    return (*m_fluid.temperature)[cell]
           + (*m_fluid.gradient)[cell].dot(point - m_fluid.mesh->cell(cell).centre);
}

template <int Dim>
auto HeatTransferIn<Dim>::gradient(CellId cell) const -> const Vector&
{
    return (*m_fluid.gradient)[cell];
}

template <int Dim>
auto HeatTransferIn<Dim>::solidMesh() const -> const Mesh*
{
    return m_solidMesh ? &*m_solidMesh : nullptr;
}

template <int Dim>
auto HeatTransferIn<Dim>::solidTemperature() const -> const CellField<double>&
{
    if (!m_solidMesh)
        throw std::logic_error("HeatTransfer: there is no solid body");
    return *m_solid->temperature;
}

template <int Dim>
double HeatTransferIn<Dim>::solidTemperatureAt(CellId cell, const Vector& point) const
{
    return solidTemperature()[cell]
           + (*m_solid->gradient)[cell].dot(point - m_solidMesh->cell(cell).centre);
}

template <int Dim>
std::vector<WallHeat> HeatTransferIn<Dim>::wallHeat() const
{
    const Mesh& mesh = *m_fluid.mesh;
    std::vector<WallHeat>   result;
    for (int p = 0; p < mesh.numPatches(); ++p)
    {
        const std::vector<FaceId>& faces = mesh.patchFaces(p);
        if (faces.empty() || m_faceType[at(toInt(faces.front()))] != BoundaryType::WALL)
            continue;
        WallHeat wall{mesh.patchName(p), 0.0};
        for (FaceId f : faces)
            wall.heat += diffusiveFlux(m_fluid, toInt(f));
        result.push_back(wall);
    }
    return result;
}

void writeWallHeat(const std::filesystem::path& path, std::span<const WallHeat> heat,
                   int dimensions)
{
    std::ofstream out(path);
    out << (dimensions == 3 ? "wall,heat_w\n" : "wall,heat_w_per_m\n") << std::scientific << std::setprecision(8);
    for (const WallHeat& w : heat)
        out << w.wall << ',' << w.heat << '\n';
    if (!out)
        throw std::runtime_error("writeWallHeat: cannot write '" + path.string() + "'");
}

template class HeatTransferIn<2>;
template class HeatTransferIn<3>;
