#include "solver/KOmegaSst.hpp"
#include "utils/Parallel.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

namespace
{
/// The constants of set 1 hold near walls, those of set 2 away from them.
constexpr double SIGMA_K1  = 0.85;
constexpr double SIGMA_K2  = 1.0;
constexpr double SIGMA_W1  = 0.5;
constexpr double SIGMA_W2  = 0.856;
constexpr double BETA1     = 0.075;
constexpr double BETA2     = 0.0828;
constexpr double GAMMA1    = 5.0 / 9.0;
constexpr double GAMMA2    = 0.44;
constexpr double BETA_STAR = 0.09;
constexpr double A1        = 0.31;
/// Production is at most this many times the dissipation of k.
constexpr double LIMIT     = 10.0;
constexpr double CROSS_MIN = 1e-10;
/// ω stays above this part of its inlet value, because it divides.
constexpr double OMEGA_FLOOR = 1e-6;

void require(bool ok, const std::string& message)
{
    if (!ok)
        throw std::invalid_argument("KOmegaSst: " + message);
}

std::size_t at(int index) { return static_cast<std::size_t>(index); }
}  // namespace

template <int Dim>
KOmegaSstIn<Dim>::KOmegaSstIn(const Config& config)
    : TurbulenceModelIn<Dim>(config),
      m_ratio(config.get<double>("turbulence.inlet_ratio", 3.0)),
      m_intensity(config.get<double>("turbulence.intensity", 0.01))
{
    require(m_nu > 0.0, "solver.nu must be positive");
    require(m_ratio > 0.0 && std::isfinite(m_ratio), "turbulence.inlet_ratio must be positive");
    require(m_intensity > 0.0 && m_intensity <= 1.0, "turbulence.intensity must be in (0, 1]");
    m_inletEddy = m_ratio * m_nu;
}

template <int Dim>
void KOmegaSstIn<Dim>::initialize(const Mesh& mesh, std::span<const FaceGeometryIn<Dim>> geometry,
                                  std::span<const BoundaryType> faceTypes, double speed)
{
    TurbulenceModelIn<Dim>::initialize(mesh, geometry, faceTypes, speed);
    require(speed > 0.0, "nothing drives the flow; give a speed, a pressure or a fan");
    const double k = 1.5 * m_intensity * m_intensity * speed * speed;
    m_inletOmega   = k / m_inletEddy;
    m_faceK.assign(at(mesh.numFaces()), k);
    m_faceOmega.assign(at(mesh.numFaces()), m_inletOmega);
    for (int f = mesh.numInteriorFaces(); f < mesh.numFaces(); ++f)
        if (m_faceType[at(f)] == BoundaryType::WALL)
        {
            m_faceK[at(f)] = 0.0;
        }
    updateWalls();
    m_k.emplace(mesh, k);
    m_omega.emplace(mesh, m_inletOmega);
    m_eddy.assign(at(mesh.numCells()), m_inletEddy);
    m_inertia = 0.0;
    m_earlierK.clear();
    m_earlierOmega.clear();
    m_before.clear();
}

template <int Dim>
std::vector<std::vector<double>> KOmegaSstIn<Dim>::unknowns() const
{
    std::vector<std::vector<double>> values(3, m_eddy);
    for (std::size_t c = 0; c < m_eddy.size(); ++c)
    {
        values[0][c] = (*m_k)[CellId{static_cast<int>(c)}];
        values[1][c] = (*m_omega)[CellId{static_cast<int>(c)}];
    }
    return values;
}

template <int Dim>
void KOmegaSstIn<Dim>::setUnknowns(const std::vector<std::vector<double>>& values)
{
    require(values.size() == 3
                && std::ranges::all_of(values, [this](const std::vector<double>& v) {
                       return v.size() == m_eddy.size();
                   }),
            "k, omega and the eddy viscosity are needed in every cell");
    for (std::size_t c = 0; c < m_eddy.size(); ++c)
    {
        (*m_k)[CellId{static_cast<int>(c)}]     = values[0][c];
        (*m_omega)[CellId{static_cast<int>(c)}] = values[1][c];
    }
    m_eddy = values[2];
}

template <int Dim>
void KOmegaSstIn<Dim>::beginStep(double length)
{
    require(length > 0.0, "a time step must be > 0");
    std::vector<std::vector<double>> now    = unknowns();
    const bool                       second = !m_before.empty();
    m_inertia = (second ? 1.5 : 1.0) / length;
    m_earlierK.resize(m_eddy.size());
    m_earlierOmega.resize(m_eddy.size());
    for (std::size_t c = 0; c < m_eddy.size(); ++c)
    {
        const auto from = [&](std::size_t q) {
            return (second ? 2.0 * now[q][c] - 0.5 * m_before[q][c] : now[q][c]) / length;
        };
        m_earlierK[c]     = from(0);
        m_earlierOmega[c] = from(1);
    }
    m_before = std::move(now);
}

template <int Dim>
void KOmegaSstIn<Dim>::updateWalls()
{
    for (int f = m_mesh->numInteriorFaces(); f < m_mesh->numFaces(); ++f)
        if (m_faceType[at(f)] == BoundaryType::WALL)
        {
            const CellId owner = m_mesh->face(FaceId{f}).owner;
            const double d     = this->wallDistance(owner);
            m_faceOmega[at(f)] = 60.0 * this->molecularIn(toInt(owner)) / (BETA1 * d * d);
        }
}

template <int Dim>
void KOmegaSstIn<Dim>::solve(std::span<const double> flux, const CellField<Tensor>& gradient)
{
    const int  N         = m_mesh->numCells();
    auto&      k         = *m_k;
    auto&      omega     = *m_omega;
    updateWalls();
    const auto gradK     = m_gradientOf->compute(k, m_faceK);
    const auto gradOmega = m_gradientOf->compute(omega, m_faceOmega);

    std::vector<double> diffusivityK(at(N)), sourceK(at(N)), dampingK(at(N));
    std::vector<double> diffusivityW(at(N)), sourceW(at(N)), dampingW(at(N));
    std::vector<double> strainF2(at(N));
    Parallel::forRange(N, [&](int first, int last) {
        for (int c = first; c < last; ++c)
        {
            const CellId  id{c};
            const Tensor& G      = gradient[id];
            const double  d      = m_distance[at(c)];
            const double  w      = omega[id];
            const double  nu     = this->molecularIn(c);
            const double  strain = std::sqrt(this->strainSquared(c, G));

            const double cross    = 2.0 * SIGMA_W2 / w * gradK[id].dot(gradOmega[id]);
            const double length   = std::sqrt(k[id]) / (BETA_STAR * w * d);
            const double viscous  = 500.0 * nu / (d * d * w);
            const double argument = std::min(
                std::max(length, viscous),
                4.0 * SIGMA_W2 * k[id] / (std::max(cross, CROSS_MIN) * d * d));
            const double F1    = std::tanh(std::pow(argument, 4));
            const double F2    = std::tanh(std::pow(std::max(2.0 * length, viscous), 2));
            const auto   blend = [F1](double one, double two) { return F1 * one + (1.0 - F1) * two; };

            strainF2[at(c)]   = strain * F2;
            const double eddy = A1 * k[id] / std::max(A1 * w, strainF2[at(c)]);
            const double production = std::min(eddy * strain * strain, LIMIT * BETA_STAR * w * k[id]);
            // P/ν_t, also where there is no turbulence yet.
            const double perEddy =
                std::min(strain * strain, LIMIT * BETA_STAR * w * std::max(A1 * w, strainF2[at(c)]) / A1);

            diffusivityK[at(c)] = nu + blend(SIGMA_K1, SIGMA_K2) * eddy;
            sourceK[at(c)]      = production - BETA_STAR * w * k[id];
            dampingK[at(c)]     = BETA_STAR * w;

            const double beta   = blend(BETA1, BETA2);
            const double mixed  = (1.0 - F1) * cross;
            diffusivityW[at(c)] = nu + blend(SIGMA_W1, SIGMA_W2) * eddy;
            sourceW[at(c)]      = blend(GAMMA1, GAMMA2) * perEddy - beta * w * w + mixed;
            dampingW[at(c)]     = 2.0 * beta * w + std::max(-mixed, 0.0) / w;
        }
    });
    const double changeK =
        this->advance({k, gradK, m_faceK, diffusivityK, m_nu, m_nu + SIGMA_K2 * m_inletEddy,
                       sourceK, dampingK, false, 0.0, {}, m_inertia, m_earlierK},
                      flux);
    const double changeW =
        this->advance({omega, gradOmega, m_faceOmega, diffusivityW, m_nu,
                       m_nu + SIGMA_W2 * m_inletEddy, sourceW, dampingW, false,
                       OMEGA_FLOOR * m_inletOmega, {}, m_inertia, m_earlierOmega},
                      flux);
    m_residual = std::max(changeK, changeW);
    Parallel::forRange(N, [&](int first, int last) {
        for (int c = first; c < last; ++c)
            m_eddy[at(c)] =
                A1 * k[CellId{c}] / std::max(A1 * omega[CellId{c}], strainF2[at(c)]);
    });
}

template <int Dim>
double KOmegaSstIn<Dim>::inCell(CellId cell) const { return m_eddy[at(toInt(cell))]; }

template class KOmegaSstIn<2>;
template class KOmegaSstIn<3>;
