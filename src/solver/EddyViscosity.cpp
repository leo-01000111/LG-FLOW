#include "solver/EddyViscosity.hpp"
#include "utils/Parallel.hpp"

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
/// Step for the slope of the source, relative to ν̃.
constexpr double SLOPE_STEP = 1e-4;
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

/// Production minus destruction of ν̃ [m²/s²].
double sourceOf(double nuTilde, double vorticity, double nu, double distance)
{
    const double strain = modifiedVorticity(vorticity, nuTilde, nu, distance);
    return CB1 * strain * nuTilde
           - CW1 * fw(nuTilde, strain, distance) * nuTilde * nuTilde / (distance * distance);
}
}  // namespace

template <int Dim>
EddyViscosityIn<Dim>::EddyViscosityIn(const Config& config, bool linearUpwind)
    : TurbulenceModelIn<Dim>(config), m_linearUpwind(linearUpwind)
{
    const double ratio = config.get<double>("turbulence.inlet_ratio", 3.0);
    require(ratio >= 0.0 && std::isfinite(ratio), "turbulence.inlet_ratio must be 0 or more");
    m_inlet     = ratio * m_nu;
    m_inletEddy = m_inlet * fv1(ratio);
}

template <int Dim>
void EddyViscosityIn<Dim>::initialize(const Mesh&                          mesh,
                                      std::span<const FaceGeometryIn<Dim>> geometry,
                                      std::span<const BoundaryType> faceTypes, double speed)
{
    TurbulenceModelIn<Dim>::initialize(mesh, geometry, faceTypes, speed);
    m_faceValue.assign(at(mesh.numFaces()), 0.0);
    for (int f = mesh.numInteriorFaces(); f < mesh.numFaces(); ++f)
        if (m_faceType[at(f)] != BoundaryType::WALL)
            m_faceValue[at(f)] = m_inlet;
    m_nuTilde.emplace(mesh, m_inlet);
}

template <int Dim>
void EddyViscosityIn<Dim>::solve(std::span<const double> flux, const CellField<Tensor>& gradient)
{
    const int           N    = m_mesh->numCells();
    auto&               v    = *m_nuTilde;
    const auto          grad = m_gradientOf->compute(v, m_faceValue);
    std::vector<double> diffusivity(at(N)), source(at(N)), damping(at(N));
    Parallel::forRange(N, [&](int first, int last) {
        for (int c = first; c < last; ++c)
        {
            const CellId  id{c};
            const Tensor& G           = gradient[id];
            const double  d           = m_distance[at(c)];
            const double  vorticity   = (G - G.transpose()).norm() / std::sqrt(2.0);  // |∇×u|
            const double  here        = sourceOf(v[id], vorticity, m_nu, d);
            diffusivity[at(c)] = (m_nu + v[id]) / SIGMA;
            source[at(c)]      = here + CB2 / SIGMA * grad[id].squaredNorm();
            // Only what damps goes into the matrix. f_w is steep where r is near 1, so its slope
            // has to be part of it: without, ν̃ can jump back and forth and never settle.
            const double step  = SLOPE_STEP * std::max(v[id], m_nu);
            const double slope = (sourceOf(v[id] + step, vorticity, m_nu, d) - here) / step;
            damping[at(c)]     = std::max(-slope, 0.0);
        }
    });
    m_residual = this->advance({v, grad, m_faceValue, diffusivity, m_nu / SIGMA,
                                (m_nu + m_inlet) / SIGMA, source, damping, m_linearUpwind},
                               flux);
}

template <int Dim>
double EddyViscosityIn<Dim>::inCell(CellId cell) const
{
    const double value = (*m_nuTilde)[cell];
    return value * fv1(value / m_nu);
}

template <int Dim>
std::vector<std::vector<double>> EddyViscosityIn<Dim>::unknowns() const
{
    std::vector<double> values(at(m_nuTilde->size()));
    for (std::size_t c = 0; c < values.size(); ++c)
        values[c] = (*m_nuTilde)[CellId{static_cast<int>(c)}];
    return {std::move(values)};
}

template <int Dim>
void EddyViscosityIn<Dim>::setUnknowns(const std::vector<std::vector<double>>& values)
{
    if (values.size() != 1 || values.front().size() != at(m_nuTilde->size()))
        throw std::invalid_argument("EddyViscosity: one value per cell is needed");
    for (std::size_t c = 0; c < values.front().size(); ++c)
        (*m_nuTilde)[CellId{static_cast<int>(c)}] = values.front()[c];
}

template class EddyViscosityIn<2>;
template class EddyViscosityIn<3>;
