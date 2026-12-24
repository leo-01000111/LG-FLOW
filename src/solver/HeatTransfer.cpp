#include "solver/HeatTransfer.hpp"

#include <Eigen/IterativeLinearSolvers>
#include <Eigen/SparseCore>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <stdexcept>

namespace
{
/// Each solve reduces its residual by this factor; the outer loop does the rest.
constexpr double REDUCTION = 1e-3;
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

bool HeatTransfer::isEnabled(const Config& config)
{
    const std::string value = config.get<std::string>("heat.enabled", std::string("false"));
    require(value == "true" || value == "false", "heat.enabled must be true or false");
    return value == "true";
}

HeatTransfer::HeatTransfer(const Config& config, bool linearUpwind)
    : m_config(config), m_linearUpwind(linearUpwind)
{
    const double specificHeat = config.get<double>("heat.specific_heat", 1.0);
    m_rho                     = config.get<double>("solver.rho", 1.0);
    m_conductivity            = config.get<double>("heat.conductivity", 0.01);
    m_expansion               = config.get<double>("heat.expansion", 0.0034);
    m_reference               = config.get<double>("heat.reference_temperature", 293.15);
    m_alpha                   = config.get<double>("solver.alpha_t", 1.0);
    m_gravity = {config.get<double>("heat.gravity_x", 0.0),
                 config.get<double>("heat.gravity_y", -9.81)};
    require(m_rho > 0.0, "solver.rho must be > 0");
    require(specificHeat > 0.0, "heat.specific_heat must be > 0");
    require(m_conductivity > 0.0, "heat.conductivity must be > 0");
    require(m_alpha > 0.0 && m_alpha <= 1.0, "solver.alpha_t must be in (0, 1]");
    m_diffusivity = m_conductivity / (m_rho * specificHeat);
}

void HeatTransfer::initialize(const UnstructuredMesh& mesh, std::span<const FaceGeometry> geometry,
                              std::span<const BoundaryType> faceTypes, bool steady)
{
    m_mesh     = &mesh;
    m_geometry = geometry;
    m_faceType.assign(faceTypes.begin(), faceTypes.end());
    m_condition.assign(at(mesh.numFaces()), Condition::FLUX);
    m_faceTemperature.assign(at(mesh.numFaces()), m_reference);
    m_faceFlux.assign(at(mesh.numFaces()), 0.0);

    std::vector<bool> known(at(mesh.numFaces()), false);
    bool              anchored = false;
    for (int p = 0; p < mesh.numPatches(); ++p)
    {
        const std::vector<FaceId>& faces = mesh.patchFaces(p);
        if (faces.empty())
            continue;
        const std::string  key  = "bc." + mesh.patchName(p);
        const BoundaryType type = m_faceType[at(toInt(faces.front()))];
        const bool inlet = type == BoundaryType::INLET || type == BoundaryType::PARABOLIC_INLET;
        const bool wall  = type == BoundaryType::WALL;
        bool hasTemperature = m_config.has(key + ".temperature");
        bool hasFlux        = m_config.has(key + ".heat_flux");
        if (wall && m_config.has(key + ".thermal"))
        {
            const std::string thermal = m_config.get<std::string>(key + ".thermal");
            hasTemperature            = thermal == "temperature";
            hasFlux                   = thermal == "heat_flux";
            require(hasTemperature || hasFlux || thermal == "insulated",
                    key + ".thermal must be insulated, temperature or heat_flux");
        }
        require(!(hasTemperature && hasFlux),
                key + " has both a temperature and a heat_flux; keep one, or add " + key
                    + ".thermal");
        hasTemperature = hasTemperature && (wall || inlet);
        hasFlux        = hasFlux && wall;

        const bool given = hasTemperature || inlet;
        anchored         = anchored || given;
        for (FaceId f : faces)
        {
            m_condition[at(toInt(f))] = given ? Condition::TEMPERATURE : Condition::FLUX;
            known[at(toInt(f))]       = given;
            m_faceTemperature[at(toInt(f))] =
                m_config.get<double>(key + ".temperature", m_reference);
            m_faceFlux[at(toInt(f))] =
                hasFlux ? m_config.get<double>(key + ".heat_flux", 0.0) * m_diffusivity
                              / m_conductivity
                        : 0.0;
        }
    }
    require(anchored || !steady,
            "a steady run needs bc.<patch>.temperature on at least one wall or inlet");

    m_gradientOf.emplace(mesh, known);
    m_temperature.emplace(mesh, m_reference);
    m_gradient.emplace(mesh, Eigen::Vector2d::Zero());
    m_old.clear();
    m_residual = 1.0;
}

void HeatTransfer::setTemperature(const UnstructuredField<double>& temperature)
{
    require(m_temperature && temperature.size() == m_temperature->size(),
            "setTemperature: wrong number of cells");
    for (int c = 0; c < m_mesh->numCells(); ++c)
        (*m_temperature)[CellId{c}] = temperature[CellId{c}];
    *m_gradient = m_gradientOf->compute(*m_temperature, m_faceTemperature);
}

double HeatTransfer::diffusiveFlux(int face) const
{
    const MeshFace&     f = m_mesh->face(FaceId{face});
    const FaceGeometry& g = m_geometry[at(face)];
    const auto&         T = *m_temperature;
    if (face < m_mesh->numInteriorFaces())
    {
        const Eigen::Vector2d gradient =
            (1.0 - g.weight) * (*m_gradient)[f.owner] + g.weight * (*m_gradient)[f.neighbour];
        return m_diffusivity
               * (g.diffusion * (T[f.neighbour] - T[f.owner]) + gradient.dot(g.oblique));
    }
    if (m_condition[at(face)] == Condition::FLUX)
        return m_faceFlux[at(face)] * f.area;
    return m_diffusivity
           * (g.diffusion * (m_faceTemperature[at(face)] - T[f.owner])
              + (*m_gradient)[f.owner].dot(g.oblique));
}

void HeatTransfer::solve(std::span<const double> flux, std::optional<double> timeStep)
{
    const int N = m_mesh->numCells();
    auto&     T = *m_temperature;
    *m_gradient = m_gradientOf->compute(T, m_faceTemperature);

    std::vector<double>                 diagonal(at(N), 0.0);
    std::vector<Eigen::Triplet<double>> entries;
    entries.reserve(at(N + 2 * m_mesh->numInteriorFaces()));
    Eigen::VectorXd residual = Eigen::VectorXd::Zero(N);
    for (int f = 0; f < m_mesh->numFaces(); ++f)
    {
        const MeshFace& face      = m_mesh->face(FaceId{f});
        const int       P         = toInt(face.owner);
        const double    F         = flux[at(f)];
        const double    diffusive = diffusiveFlux(f);
        const double    direct    = m_diffusivity * m_geometry[at(f)].diffusion;
        if (f < m_mesh->numInteriorFaces())
        {
            const int    Q       = toInt(face.neighbour);
            const CellId up      = F >= 0.0 ? face.owner : face.neighbour;
            double       carried = T[up];
            if (m_linearUpwind)
                carried += (*m_gradient)[up].dot(face.centre - m_mesh->cell(up).centre);
            // Subtracting T_P Σ F keeps a uniform temperature uniform.
            residual[P] += diffusive - F * (carried - T[face.owner]);
            residual[Q] -= diffusive - F * (carried - T[face.neighbour]);
            const double toP = direct + std::max(-F, 0.0);
            const double toQ = direct + std::max(F, 0.0);
            diagonal[at(P)] += toP;
            diagonal[at(Q)] += toQ;
            entries.emplace_back(P, Q, -toP);
            entries.emplace_back(Q, P, -toQ);
        }
        else if (m_condition[at(f)] == Condition::TEMPERATURE)
        {
            residual[P] += diffusive - F * (m_faceTemperature[at(f)] - T[face.owner]);
            diagonal[at(P)] += direct + std::max(-F, 0.0);
        }
        else
            residual[P] += diffusive;  // the fluid leaves (or returns) at the cell temperature
    }
    if (timeStep)
    {
        // BDF2, or implicit Euler while there is only one old state.
        const bool second = m_old.size() > 1;
        for (int c = 0; c < N; ++c)
        {
            const CellId id{c};
            const double inertia = m_mesh->cell(id).volume / *timeStep;
            residual[c] -= inertia
                           * (second ? 1.5 * T[id] - 2.0 * m_old[0][id] + 0.5 * m_old[1][id]
                                     : T[id] - m_old[0][id]);
            diagonal[at(c)] += (second ? 1.5 : 1.0) * inertia;
        }
    }
    for (int c = 0; c < N; ++c)
        entries.emplace_back(c, c, diagonal[at(c)] / m_alpha);

    // Solved for the change of T, scaled because Eigen 5 takes the tolerance as absolute.
    const double    scale  = residual.norm();
    Eigen::VectorXd change = Eigen::VectorXd::Zero(N);
    if (scale > TINY)
    {
        Eigen::SparseMatrix<double, Eigen::RowMajor> matrix(N, N);
        matrix.setFromTriplets(entries.begin(), entries.end());
        Eigen::BiCGSTAB<Eigen::SparseMatrix<double, Eigen::RowMajor>> solver;
        solver.setTolerance(REDUCTION);
        solver.setMaxIterations(MAX_STEPS);
        solver.compute(matrix);
        change = scale * solver.solve(residual / scale);
    }
    if (!change.allFinite())
        throw std::runtime_error("HeatTransfer: non-finite temperature");
    double excess = 0.0;
    for (int c = 0; c < N; ++c)
    {
        T[CellId{c}] += change[c];
        excess += (T[CellId{c}] - m_reference) * (T[CellId{c}] - m_reference);
    }
    m_residual = change.norm() / std::max(std::sqrt(excess), TINY);
}

void HeatTransfer::storeOldState()
{
    m_old.insert(m_old.begin(), *m_temperature);
    if (m_old.size() > 2)
        m_old.pop_back();
}

Eigen::Vector2d HeatTransfer::buoyancy(CellId cell) const
{
    return -m_expansion * ((*m_temperature)[cell] - m_reference) * m_gravity;
}

double HeatTransfer::residual() const { return m_residual; }

const UnstructuredField<double>& HeatTransfer::temperature() const { return *m_temperature; }

double HeatTransfer::temperatureAt(CellId cell, const Eigen::Vector2d& point) const
{
    return (*m_temperature)[cell] + (*m_gradient)[cell].dot(point - m_mesh->cell(cell).centre);
}

std::vector<WallHeat> HeatTransfer::wallHeat() const
{
    std::vector<WallHeat> result;
    for (int p = 0; p < m_mesh->numPatches(); ++p)
    {
        const std::vector<FaceId>& faces = m_mesh->patchFaces(p);
        if (faces.empty() || m_faceType[at(toInt(faces.front()))] != BoundaryType::WALL)
            continue;
        WallHeat wall{m_mesh->patchName(p), 0.0};
        for (FaceId f : faces)
            wall.heat += diffusiveFlux(toInt(f)) * m_conductivity / m_diffusivity;
        result.push_back(wall);
    }
    return result;
}

void writeWallHeat(const std::filesystem::path& path, std::span<const WallHeat> heat)
{
    std::ofstream out(path);
    out << "wall,heat_w_per_m\n" << std::scientific << std::setprecision(8);
    for (const WallHeat& w : heat)
        out << w.wall << ',' << w.heat << '\n';
    if (!out)
        throw std::runtime_error("writeWallHeat: cannot write '" + path.string() + "'");
}
