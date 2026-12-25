#include "solver/EddyViscosity.hpp"

#include <algorithm>
#include <cmath>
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
    : TurbulenceModel(config), m_linearUpwind(linearUpwind)
{
    const double ratio = config.get<double>("turbulence.inlet_ratio", 3.0);
    require(ratio >= 0.0 && std::isfinite(ratio), "turbulence.inlet_ratio must be 0 or more");
    m_inlet     = ratio * m_nu;
    m_inletEddy = m_inlet * fv1(ratio);
}

void EddyViscosity::initialize(const UnstructuredMesh&       mesh,
                               std::span<const FaceGeometry> geometry,
                               std::span<const BoundaryType> faceTypes, double speed)
{
    TurbulenceModel::initialize(mesh, geometry, faceTypes, speed);
    m_faceValue.assign(at(mesh.numFaces()), 0.0);
    for (int f = mesh.numInteriorFaces(); f < mesh.numFaces(); ++f)
        if (m_faceType[at(f)] != BoundaryType::WALL)
            m_faceValue[at(f)] = m_inlet;
    m_nuTilde.emplace(mesh, m_inlet);
}

void EddyViscosity::solve(std::span<const double>                   flux,
                          const UnstructuredField<Eigen::Matrix2d>& gradient)
{
    const int           N    = m_mesh->numCells();
    auto&               v    = *m_nuTilde;
    const auto          grad = m_gradientOf->compute(v, m_faceValue);
    std::vector<double> diffusivity(at(N)), source(at(N)), damping(at(N));
    for (int c = 0; c < N; ++c)
    {
        const CellId           id{c};
        const Eigen::Matrix2d& G           = gradient[id];
        const double           d           = m_distance[at(c)];
        const double           vorticity   = std::abs(G(1, 0) - G(0, 1));
        const double           strain      = modifiedVorticity(vorticity, v[id], m_nu, d);
        const double           production  = CB1 * strain;  // both per ν̃ [1/s]
        const double           destruction = CW1 * fw(v[id], strain, d) * v[id] / (d * d);
        diffusivity[at(c)] = (m_nu + v[id]) / SIGMA;
        source[at(c)] =
            (production - destruction) * v[id] + CB2 / SIGMA * grad[id].squaredNorm();
        // Only what damps goes into the matrix; the destruction grows as ν̃².
        damping[at(c)] = std::max(2.0 * destruction - production, 0.0);
    }
    m_residual = advance({v, grad, m_faceValue, diffusivity, m_nu / SIGMA, (m_nu + m_inlet) / SIGMA,
                          source, damping, m_linearUpwind},
                         flux);
}

double EddyViscosity::inCell(CellId cell) const
{
    const double value = (*m_nuTilde)[cell];
    return value * fv1(value / m_nu);
}
