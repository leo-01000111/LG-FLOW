#include "solver/EddyViscosity.hpp"

#include <Eigen/IterativeLinearSolvers>
#include <Eigen/SparseCore>

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>

namespace
{
constexpr double CB1   = 0.1355;
constexpr double CB2   = 0.622;
constexpr double SIGMA = 2.0 / 3.0;
constexpr double KAPPA = 0.41;
constexpr double CW1   = CB1 / (KAPPA * KAPPA) + (1.0 + CB2) / SIGMA;
constexpr double CW2   = 0.3;
constexpr double CW3   = 2.0;
constexpr double CV1   = 7.1;
constexpr double R_MAX = 10.0;
/// Limit of S̃ from Allmaras, Johnson and Spalart (2012), eq. 12.
constexpr double C2 = 0.7;
constexpr double C3 = 0.9;

/// Each solve reduces its residual by this factor; the outer loop does the rest.
constexpr double REDUCTION = 1e-2;
constexpr int    MAX_STEPS = 200;
constexpr double TINY      = 1e-300;

void require(bool ok, const std::string& message)
{
    if (!ok)
        throw std::invalid_argument("EddyViscosity: " + message);
}

std::size_t at(int index) { return static_cast<std::size_t>(index); }

double fv1(double chi)
{
    const double cube = chi * chi * chi;
    return cube / (cube + CV1 * CV1 * CV1);
}

/// S̃, which stays positive.
double modifiedVorticity(double vorticity, double nuTilde, double nu, double distance)
{
    const double chi   = nuTilde / nu;
    const double fv2   = 1.0 - chi / (1.0 + chi * fv1(chi));
    const double extra = nuTilde / (KAPPA * KAPPA * distance * distance) * fv2;
    if (extra >= -C2 * vorticity)
        return vorticity + extra;
    return vorticity
           + vorticity * (C2 * C2 * vorticity + C3 * extra)
                 / ((C3 - 2.0 * C2) * vorticity - extra);
}

double fw(double nuTilde, double strain, double distance)
{
    const double scale = strain * KAPPA * KAPPA * distance * distance;
    const double r     = nuTilde < R_MAX * scale ? nuTilde / scale : R_MAX;
    const double g     = r + CW2 * (std::pow(r, 6) - r);
    const double c     = std::pow(CW3, 6);
    return g * std::pow((1.0 + c) / (std::pow(g, 6) + c), 1.0 / 6.0);
}
}  // namespace

EddyViscosity::EddyViscosity(const Config& config, bool linearUpwind)
    : m_nu(config.get<double>("solver.nu", 0.01)),
      m_alpha(config.get<double>("turbulence.alpha", 0.7)),
      m_linearUpwind(linearUpwind)
{
    const double ratio = config.get<double>("turbulence.inlet_ratio", 3.0);
    require(ratio >= 0.0 && std::isfinite(ratio), "turbulence.inlet_ratio must be 0 or more");
    require(m_alpha > 0.0 && m_alpha <= 1.0, "turbulence.alpha must be in (0, 1]");
    m_inlet = ratio * m_nu;
}

void EddyViscosity::initialize(const UnstructuredMesh&       mesh,
                               std::span<const FaceGeometry> geometry,
                               std::span<const BoundaryType> faceTypes)
{
    m_mesh     = &mesh;
    m_geometry = geometry;
    m_faceType.assign(faceTypes.begin(), faceTypes.end());
    m_faceValue.assign(at(mesh.numFaces()), 0.0);
    std::vector<bool> known(at(mesh.numFaces()), false);
    for (int f = mesh.numInteriorFaces(); f < mesh.numFaces(); ++f)
    {
        const BoundaryType type = m_faceType[at(f)];
        const bool inlet = type == BoundaryType::INLET || type == BoundaryType::PARABOLIC_INLET;
        known[at(f)]     = inlet || type == BoundaryType::WALL;
        if (inlet)
            m_faceValue[at(f)] = m_inlet;
    }
    m_gradientOf.emplace(mesh, known);
    m_nuTilde.emplace(mesh, m_inlet);
    m_residual = 1.0;
    computeWallDistance();
}

void EddyViscosity::computeWallDistance()
{
    std::vector<int> walls;
    for (int f = m_mesh->numInteriorFaces(); f < m_mesh->numFaces(); ++f)
        if (m_faceType[at(f)] == BoundaryType::WALL)
            walls.push_back(f);
    require(!walls.empty(), "a turbulent case needs a wall");
    m_distance.assign(at(m_mesh->numCells()), 0.0);
    for (int c = 0; c < m_mesh->numCells(); ++c)
    {
        const Eigen::Vector2d x       = m_mesh->cell(CellId{c}).centre;
        double                nearest = std::numeric_limits<double>::max();
        for (const int f : walls)
        {
            const MeshFace&       face = m_mesh->face(FaceId{f});
            const Eigen::Vector2d a    = m_mesh->node(face.nodes[0]).position;
            const Eigen::Vector2d ab   = m_mesh->node(face.nodes[1]).position - a;
            const double s = std::clamp((x - a).dot(ab) / ab.squaredNorm(), 0.0, 1.0);
            nearest        = std::min(nearest, (x - a - s * ab).squaredNorm());
        }
        m_distance[at(c)] = std::sqrt(nearest);
    }
}

void EddyViscosity::solve(std::span<const double>                   flux,
                          const UnstructuredField<Eigen::Matrix2d>& gradient)
{
    const int   N    = m_mesh->numCells();
    auto&       v    = *m_nuTilde;
    const auto  grad = m_gradientOf->compute(v, m_faceValue);

    std::vector<double>                 diagonal(at(N), 0.0);
    std::vector<Eigen::Triplet<double>> entries;
    Eigen::VectorXd                     residual = Eigen::VectorXd::Zero(N);
    for (int f = 0; f < m_mesh->numFaces(); ++f)
    {
        const MeshFace&     face = m_mesh->face(FaceId{f});
        const FaceGeometry& g    = m_geometry[at(f)];
        const int           P    = toInt(face.owner);
        const double        F    = flux[at(f)];
        if (f < m_mesh->numInteriorFaces())
        {
            const int    Q         = toInt(face.neighbour);
            const double w         = g.weight;
            const double viscosity =
                (m_nu + (1.0 - w) * v[face.owner] + w * v[face.neighbour]) / SIGMA;
            const double direct    = viscosity * g.diffusion;
            const double diffusive =
                direct * (v[face.neighbour] - v[face.owner])
                + viscosity
                      * ((1.0 - w) * grad[face.owner] + w * grad[face.neighbour]).dot(g.oblique);
            const CellId up      = F >= 0.0 ? face.owner : face.neighbour;
            double       carried = v[up];
            if (m_linearUpwind)
                carried = std::max(
                    carried + grad[up].dot(face.centre - m_mesh->cell(up).centre), 0.0);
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
            const double value     = m_faceValue[at(f)];
            const double viscosity = (m_nu + value) / SIGMA;
            residual[P] += viscosity
                               * (g.diffusion * (value - v[face.owner])
                                  + grad[face.owner].dot(g.oblique))
                           - F * (value - v[face.owner]);
            diagonal[at(P)] += viscosity * g.diffusion + std::max(-F, 0.0);
        }
    }
    for (int c = 0; c < N; ++c)
    {
        const CellId           id{c};
        const Eigen::Matrix2d& G         = gradient[id];
        const double           d         = m_distance[at(c)];
        const double           volume    = m_mesh->cell(id).volume;
        const double           vorticity = std::abs(G(1, 0) - G(0, 1));
        const double strain      = modifiedVorticity(vorticity, v[id], m_nu, d);
        const double production  = CB1 * strain;  // both per ν̃ [1/s]
        const double destruction = CW1 * fw(v[id], strain, d) * v[id] / (d * d);
        residual[c] += volume
                       * ((production - destruction) * v[id]
                          + CB2 / SIGMA * grad[id].squaredNorm());
        // Only what damps goes into the matrix; the destruction grows as ν̃².
        diagonal[at(c)] += volume * std::max(2.0 * destruction - production, 0.0);
    }
    for (int c = 0; c < N; ++c)
        entries.emplace_back(c, c, diagonal[at(c)] / m_alpha);

    const double    scale  = residual.norm();
    Eigen::VectorXd change = Eigen::VectorXd::Zero(N);
    if (scale > TINY)
    {
        Eigen::SparseMatrix<double, Eigen::RowMajor> matrix(N, N);
        matrix.setFromTriplets(entries.begin(), entries.end());
        // Cells at a wall are thin, which is too much for a diagonal preconditioner.
        Eigen::BiCGSTAB<Eigen::SparseMatrix<double, Eigen::RowMajor>, Eigen::IncompleteLUT<double>>
            solver;
        solver.setTolerance(REDUCTION);
        solver.setMaxIterations(MAX_STEPS);
        solver.compute(matrix);
        change = scale * solver.solve(residual / scale);
    }
    if (!change.allFinite())
        throw std::runtime_error("EddyViscosity: non-finite eddy viscosity");
    double changed = 0.0;
    for (int c = 0; c < N; ++c)
    {
        double&      value = v[CellId{c}];
        const double next  = std::max(value + change[c], 0.0);
        changed += (next - value) * (next - value);
        value = next;
    }
    m_residual = std::sqrt(changed) / std::max(v.norm(), TINY);
}

double EddyViscosity::atFace(int face) const
{
    const MeshFace& f = m_mesh->face(FaceId{face});
    if (face < m_mesh->numInteriorFaces())
    {
        const double w = m_geometry[at(face)].weight;
        return (1.0 - w) * inCell(f.owner) + w * inCell(f.neighbour);
    }
    switch (m_faceType[at(face)])
    {
    case BoundaryType::OUTLET:
    case BoundaryType::SYMMETRY: return inCell(f.owner);
    default: return m_faceValue[at(face)] * fv1(m_faceValue[at(face)] / m_nu);
    }
}

double EddyViscosity::inCell(CellId cell) const
{
    const double value = (*m_nuTilde)[cell];
    return value * fv1(value / m_nu);
}

double EddyViscosity::wallDistance(CellId cell) const { return m_distance[at(toInt(cell))]; }

double EddyViscosity::residual() const { return m_residual; }
