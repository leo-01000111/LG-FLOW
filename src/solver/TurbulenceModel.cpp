#include "solver/TurbulenceModel.hpp"

#include "solver/EddyViscosity.hpp"
#include "solver/KOmegaSst.hpp"
#include "solver/ThinCellPreconditioner.hpp"
#include "solver/Turbulence.hpp"
#include "solver/WallDistance.hpp"

#include <Eigen/IterativeLinearSolvers>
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
    return type == BoundaryType::INLET || type == BoundaryType::PARABOLIC_INLET;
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
    m_residual = 1.0;
    std::vector<FaceId> walls;
    for (int f = mesh.numInteriorFaces(); f < mesh.numFaces(); ++f)
        if (m_faceType[at(f)] == BoundaryType::WALL)
            walls.push_back(FaceId{f});
    require(!walls.empty(), "a turbulent case needs a wall");
    m_distance = distanceToFaces<Dim>(mesh, walls);
}

template <int Dim>
double TurbulenceModelIn<Dim>::advance(const Transport& e, std::span<const double> flux) const
{
    const int   N    = m_mesh->numCells();
    auto&       v    = e.q;
    const auto& grad = e.gradient;

    std::vector<double>                 diagonal(at(N), 0.0);
    std::vector<Eigen::Triplet<double>> entries;
    Eigen::VectorXd                     residual = Eigen::VectorXd::Zero(N);
    for (int f = 0; f < m_mesh->numFaces(); ++f)
    {
        const Face&                face = m_mesh->face(FaceId{f});
        const FaceGeometryIn<Dim>& g    = m_geometry[at(f)];
        const int           P    = toInt(face.owner);
        const double        F    = flux[at(f)];
        if (f < m_mesh->numInteriorFaces())
        {
            const int    Q         = toInt(face.neighbour);
            const double w         = g.weight;
            const double viscosity = (1.0 - w) * e.diffusivity[at(P)] + w * e.diffusivity[at(Q)];
            const double direct    = viscosity * g.diffusion;
            const double diffusive =
                direct * (v[face.neighbour] - v[face.owner])
                + viscosity
                      * ((1.0 - w) * grad[face.owner] + w * grad[face.neighbour]).dot(g.oblique);
            const CellId up      = F >= 0.0 ? face.owner : face.neighbour;
            double       carried = v[up];
            if (e.linearUpwind)
            {
                const Vector offset = face.centre - m_mesh->cell(up).centre;
                carried = std::max(
                    carried + m_gradientOf->safeShare(up, offset) * grad[up].dot(offset), e.lowest);
            }
            residual[P] += diffusive - F * (carried - v[face.owner]);
            residual[Q] -= diffusive - F * (carried - v[face.neighbour]);
            const double toP = direct + std::max(-F, 0.0);
            const double toQ = direct + std::max(F, 0.0);
            diagonal[at(P)] += toP;
            diagonal[at(Q)] += toQ;
            entries.emplace_back(P, Q, -toP);
            entries.emplace_back(Q, P, -toQ);
        }
        else if (m_faceType[at(f)] != BoundaryType::OUTLET
                 && m_faceType[at(f)] != BoundaryType::SYMMETRY)
        {
            const double value     = e.faceValue[at(f)];
            const double viscosity =
                m_faceType[at(f)] == BoundaryType::WALL ? e.atWall : e.atInlet;
            residual[P] += viscosity
                               * (g.diffusion * (value - v[face.owner])
                                  + grad[face.owner].dot(g.oblique))
                           - F * (value - v[face.owner]);
            diagonal[at(P)] += viscosity * g.diffusion + std::max(-F, 0.0);
        }
    }
    for (int c = 0; c < N; ++c)
    {
        const double volume = m_mesh->cell(CellId{c}).volume;
        residual[c] += volume * e.source[at(c)];
        diagonal[at(c)] += volume * e.damping[at(c)];
    }
    for (int c = 0; c < N; ++c)
        entries.emplace_back(c, c, diagonal[at(c)] / m_alpha);

    const double    scale  = residual.norm();
    Eigen::VectorXd change = Eigen::VectorXd::Zero(N);
    if (scale > TINY)
    {
        Eigen::SparseMatrix<double, Eigen::RowMajor> matrix(N, N);
        matrix.setFromTriplets(entries.begin(), entries.end());
        Eigen::BiCGSTAB<Eigen::SparseMatrix<double, Eigen::RowMajor>, ThinCellPreconditioner> solver;
        solver.setTolerance(REDUCTION);
        solver.setMaxIterations(MAX_STEPS);
        solver.compute(matrix);
        change = scale * solver.solve(residual / scale);
    }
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
    case BoundaryType::WALL: return 0.0;
    default: return m_inletEddy;
    }
}

template <int Dim>
double TurbulenceModelIn<Dim>::wallDistance(CellId cell) const
{
    return m_distance[at(toInt(cell))];
}

template class TurbulenceModelIn<2>;
template class TurbulenceModelIn<3>;
