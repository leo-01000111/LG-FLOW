#include "solver/TurbulenceModel.hpp"

#include "solver/EddyViscosity.hpp"
#include "solver/KEpsilon.hpp"
#include "solver/KOmegaSst.hpp"
#include "solver/TransportSolver.hpp"
#include "utils/Logger.hpp"
#include "utils/Parallel.hpp"
#include "solver/Turbulence.hpp"
#include "solver/WallDistance.hpp"

#include <Eigen/SparseCore>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

namespace
{
/// Each solve reduces its residual by this factor; the outer loop does the rest.
constexpr double REDUCTION = 1e-2;
constexpr int    MAX_STEPS = 200;
constexpr double TINY      = 1e-300;

void require(bool ok, const std::string& message)
{
    if (!ok)
        throw std::invalid_argument("TurbulenceModel: " + message);
}

std::size_t at(int index) { return static_cast<std::size_t>(index); }

bool isInlet(BoundaryType type)
{
    return type == BoundaryType::INLET || type == BoundaryType::PARABOLIC_INLET
           || type == BoundaryType::PRESSURE_INLET;
}
}  // namespace

template <int Dim>
std::unique_ptr<TurbulenceModelIn<Dim>> TurbulenceModelIn<Dim>::create(const Config& config,
                                                                       bool linearUpwind)
{
    switch (turbulenceKind(config))
    {
    case TurbulenceKind::SPALART_ALLMARAS:
        return std::make_unique<EddyViscosityIn<Dim>>(config, linearUpwind);
    case TurbulenceKind::SST: return std::make_unique<KOmegaSstIn<Dim>>(config);
    case TurbulenceKind::K_EPSILON: return std::make_unique<KEpsilonIn<Dim>>(config);
    default: return nullptr;
    }
}

template <int Dim>
TurbulenceModelIn<Dim>::TurbulenceModelIn(const Config& config)
    : m_nu(config.get<double>("solver.nu", 0.01)),
      m_alpha(config.get<double>("turbulence.alpha", 0.7))
{
    require(m_alpha > 0.0 && m_alpha <= 1.0, "turbulence.alpha must be in (0, 1]");
}

template <int Dim>
void TurbulenceModelIn<Dim>::initialize(const Mesh&                          mesh,
                                        std::span<const FaceGeometryIn<Dim>> geometry,
                                        std::span<const BoundaryType> faceTypes, double /*speed*/)
{
    m_mesh     = &mesh;
    m_geometry = geometry;
    m_faceType.assign(faceTypes.begin(), faceTypes.end());
    std::vector<bool> known(at(mesh.numFaces()), false);
    for (int f = mesh.numInteriorFaces(); f < mesh.numFaces(); ++f)
        known[at(f)] = isInlet(m_faceType[at(f)]) || m_faceType[at(f)] == BoundaryType::WALL;
    m_gradientOf.emplace(mesh, known);
    m_reach.clear();
    m_system   = FaceSystem(mesh.numCells(), faceLinks<Dim>(mesh));
    m_residual = 1.0;
    std::vector<FaceId> walls;
    for (int f = mesh.numInteriorFaces(); f < mesh.numFaces(); ++f)
        if (m_faceType[at(f)] == BoundaryType::WALL)
            walls.push_back(FaceId{f});
    require(!walls.empty(), "a turbulent case needs a wall");
    m_distance = distanceToFaces<Dim>(mesh, walls);
}

template <int Dim>
double TurbulenceModelIn<Dim>::advance(const Transport& e, std::span<const double> flux)
{
    const int   N    = m_mesh->numCells();
    auto&       v    = e.q;
    const auto& grad = e.gradient;
    const auto  isGiven = [&e](CellId c) {
        return !e.given.empty() && !std::isnan(e.given[at(toInt(c))]);
    };

    if (e.linearUpwind && m_reach.empty())
    {
        m_reach.resize(at(m_mesh->numInteriorFaces()));
        Parallel::forRange(m_mesh->numInteriorFaces(), [&](int first, int last) {
            for (int f = first; f < last; ++f)
            {
                const Face& face = m_mesh->face(FaceId{f});
                const auto  from = [&](CellId cell) -> Vector {
                    const Vector offset = face.centre - m_mesh->cell(cell).centre;
                    return m_gradientOf->safeShare(cell, offset) * offset;
                };
                m_reach[at(f)] = {from(face.owner), from(face.neighbour)};
            }
        });
    }

    auto& shares = m_shares;
    shares.resize(at(m_mesh->numFaces()));
    Parallel::forRange(m_mesh->numFaces(), [&](int first, int last) {
        for (int f = first; f < last; ++f)
        {
            const Face&                face  = m_mesh->face(FaceId{f});
            const FaceGeometryIn<Dim>& g     = m_geometry[at(f)];
            const double               F     = flux[at(f)];
            FaceSystem::Share<1>&      share = shares[at(f)];
            share                            = {};
            if (f < m_mesh->numInteriorFaces())
            {
                const double w         = g.weight;
                const int    p = toInt(face.owner), q = toInt(face.neighbour);
                const double viscosity = (1.0 - w) * density(p) * e.diffusivity[at(p)]
                                         + w * density(q) * e.diffusivity[at(q)];
                const double direct    = viscosity * g.diffusion;
                const double diffusive =
                    direct * (v[face.neighbour] - v[face.owner])
                    + viscosity
                          * ((1.0 - w) * grad[face.owner] + w * grad[face.neighbour])
                                .dot(g.oblique);
                const CellId up      = F >= 0.0 ? face.owner : face.neighbour;
                double       carried = v[up];
                if (e.linearUpwind)
                    carried = std::max(
                        carried + grad[up].dot(m_reach[at(f)][F >= 0.0 ? 0 : 1]), e.lowest);
                share.owner[0]     = diffusive - F * (carried - v[face.owner]);
                share.neighbour[0] = -(diffusive - F * (carried - v[face.neighbour]));
                share.ofOwner      = direct + std::max(-F, 0.0);
                share.ofNeighbour  = direct + std::max(F, 0.0);
            }
            else if (m_faceType[at(f)] != BoundaryType::OUTLET
                     && m_faceType[at(f)] != BoundaryType::SYMMETRY)
            {
                const double value = e.faceValue[at(f)];
                const double viscosity =
                    m_faceType[at(f)] == BoundaryType::WALL ? e.atWall : e.atInlet;
                share.owner[0] = viscosity
                                     * (g.diffusion * (value - v[face.owner])
                                        + grad[face.owner].dot(g.oblique))
                                 - F * (value - v[face.owner]);
                share.ofOwner = viscosity * g.diffusion + std::max(-F, 0.0);
            }
            if (isGiven(face.owner))
            {
                share.owner[0] = 0.0;
                share.ofOwner  = 0.0;
            }
            if (f < m_mesh->numInteriorFaces() && isGiven(face.neighbour))
            {
                share.neighbour[0] = 0.0;
                share.ofNeighbour  = 0.0;
            }
        }
    });
    Eigen::VectorXd residual;
    m_system.assemble<1>(shares, residual);
    for (int c = 0; c < N; ++c)
    {
        if (isGiven(CellId{c}))
        {
            residual[c]          = 0.0;
            m_system.diagonal(c) = 1.0;
            continue;
        }
        const double volume = m_mesh->cell(CellId{c}).volume;
        residual[c] += volume * density(c) * e.source[at(c)];
        double& diagonal = m_system.diagonal(c);
        diagonal         = (diagonal + volume * density(c) * e.damping[at(c)]) / m_alpha;
        if (!e.earlier.empty())
        {
            residual[c] -= volume * density(c) * (e.inertia * v[CellId{c}] - e.earlier[at(c)]);
            diagonal += volume * density(c) * e.inertia;
        }
    }

    const Eigen::VectorXd change =
        TransportSolver(m_system.matrix(), TransportSolver::Preconditioner::INCOMPLETE_LU)
            .solve(residual, REDUCTION, MAX_STEPS);
    if (!change.allFinite())
        throw std::runtime_error("TurbulenceModel: the solution is not finite");
    double changed = 0.0;
    for (int c = 0; c < N; ++c)
    {
        double&      value = v[CellId{c}];
        const double next  = std::max(value + change[c], e.lowest);
        changed += (next - value) * (next - value);
        value = next;
    }
    return std::sqrt(changed) / std::max(v.norm(), TINY);
}

template <int Dim>
void TurbulenceModelIn<Dim>::setInlet(std::vector<double>, std::vector<double>)
{
    Logger::get().warn("The turbulence of the inlet profile is only used by the k-epsilon model");
}

template <int Dim>
void TurbulenceModelIn<Dim>::beginStep(double)
{
    throw std::logic_error("TurbulenceModel: this model only works in steady flow");
}

template <int Dim>
double TurbulenceModelIn<Dim>::atFace(int face) const
{
    const Face& f = m_mesh->face(FaceId{face});
    if (face < m_mesh->numInteriorFaces())
    {
        const double w = m_geometry[at(face)].weight;
        return (1.0 - w) * inCell(f.owner) + w * inCell(f.neighbour);
    }
    switch (m_faceType[at(face)])
    {
    case BoundaryType::OUTLET:
    case BoundaryType::SYMMETRY: return inCell(f.owner);
    case BoundaryType::WALL: return m_faceEddy.empty() ? 0.0 : m_faceEddy[at(face)];
    default: return m_faceEddy.empty() ? m_inletEddy : m_faceEddy[at(face)];
    }
}

template <int Dim>
double TurbulenceModelIn<Dim>::wallDistance(CellId cell) const
{
    return m_distance[at(toInt(cell))];
}

template <int Dim>
void saveTurbulence(Checkpoint& checkpoint, const Config& config, const TurbulenceModelIn<Dim>* model)
{
    if (!model)
        return;
    checkpoint.set("turbulence.model", static_cast<double>(turbulenceKind(config)));
    const auto add = [&](const std::string& name, const std::vector<std::vector<double>>& lists) {
        for (std::size_t q = 0; q < lists.size(); ++q)
            checkpoint.set(name + std::to_string(q), lists[q]);
    };
    add("turbulence.", model->unknowns());
    add("turbulence.before.", model->earlierUnknowns());
}

template <int Dim>
void resumeTurbulence(const Checkpoint& checkpoint, const Config& config, TurbulenceModelIn<Dim>* model, bool withOld)
{
    if (!model)
        return;
    if (!checkpoint.has("turbulence.model")
        || checkpoint.count("turbulence.model") != static_cast<int>(turbulenceKind(config)))
    {
        Logger::get().warn("The stopped run had another turbulence model, so the turbulence starts anew");
        return;
    }
    const std::size_t cells = model->unknowns().front().size();
    const auto        take  = [&](const std::string& name) {
        std::vector<std::vector<double>> lists;
        for (int q = 0; checkpoint.has(name + std::to_string(q)); ++q)
            lists.push_back(checkpoint.list(name + std::to_string(q), cells));
        return lists;
    };
    model->setUnknowns(take("turbulence."));
    if (withOld)
        model->setEarlierUnknowns(take("turbulence.before."));
}

template void saveTurbulence<2>(Checkpoint&, const Config&, const TurbulenceModelIn<2>*);
template void saveTurbulence<3>(Checkpoint&, const Config&, const TurbulenceModelIn<3>*);
template void resumeTurbulence<2>(const Checkpoint&, const Config&, TurbulenceModelIn<2>*, bool);
template void resumeTurbulence<3>(const Checkpoint&, const Config&, TurbulenceModelIn<3>*, bool);

template class TurbulenceModelIn<2>;
template class TurbulenceModelIn<3>;
