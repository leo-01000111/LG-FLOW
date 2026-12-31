#include "solver/KEpsilon.hpp"
#include "utils/Parallel.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>

namespace
{
constexpr double C_MU      = 0.09;
constexpr double C1        = 1.44;
constexpr double C2        = 1.92;
constexpr double SIGMA_K   = 1.0;
constexpr double SIGMA_EPS = 1.3;
constexpr double KAPPA     = 0.4187;
constexpr double E         = 9.793;   ///< Of a smooth wall.
constexpr double LAMINAR   = 11.225;  ///< y* where the two laws of the wall meet.
/// Production is at most this many times ε, which only matters where the flow stagnates and
/// while a run starts.
constexpr double LIMIT = 10.0;
/// k and ε stay above this part of their inlet values, because they divide.
constexpr double FLOOR = 1e-8;
/// The length scale in a pipe, as a part of its diameter.
constexpr double LENGTH = 0.07;

// The layer at the wall, with y √k/ν.
constexpr double LAYER     = 200.0;  ///< Where it ends.
/// A cell changes sides only this far past the end, or the run would flicker and not settle.
constexpr double LAYER_SLACK = 0.1;
constexpr double LAYER_MIX = 20.0;   ///< Over which ν_t changes over to 98 %.
constexpr double A_MU      = 70.0;

void require(bool ok, const std::string& message)
{
    if (!ok)
        throw std::invalid_argument("KEpsilon: " + message);
}

std::size_t at(int index) { return static_cast<std::size_t>(index); }

/// Length of the energy-carrying eddies over the distance from the wall.
double lengthRatio() { return KAPPA * std::pow(C_MU, -0.75); }

/// ε in the layer at a wall. Tends to 2 ν k/y² on it.
double layerEpsilon(double k, double y, double nu)
{
    const double c       = lengthRatio();
    const double reynolds = y * std::sqrt(k) / nu;
    if (reynolds < 1e-6)
        return 2.0 * nu * k / (y * y);
    return std::pow(k, 1.5) / (c * y * -std::expm1(-reynolds / (2.0 * c)));
}

double layerEddy(double k, double y, double nu)
{
    const double root = std::sqrt(k);
    return C_MU * root * lengthRatio() * y * -std::expm1(-y * root / nu / A_MU);
}
}  // namespace

template <int Dim>
double KEpsilonIn<Dim>::wallSpeed(double distance)
{
    return distance < LAMINAR ? distance : std::log(E * distance) / KAPPA;
}

template <int Dim>
KEpsilonIn<Dim>::KEpsilonIn(const Config& config)
    : TurbulenceModelIn<Dim>(config),
      m_ratio(config.get<double>("turbulence.inlet_ratio", 3.0)),
      m_intensity(config.get<double>("turbulence.intensity", 0.01)),
      m_diameter(config.get<double>("turbulence.hydraulic_diameter", 0.0))
{
    require(m_nu > 0.0, "solver.nu must be positive");
    require(m_ratio > 0.0 && std::isfinite(m_ratio), "turbulence.inlet_ratio must be positive");
    require(m_intensity > 0.0 && m_intensity <= 1.0, "turbulence.intensity must be in (0, 1]");
    require(m_diameter >= 0.0 && std::isfinite(m_diameter),
            "turbulence.hydraulic_diameter must be 0 or more");
    std::string walls =
        config.get<std::string>("turbulence.wall_treatment", std::string("wall_functions"));
    std::ranges::transform(walls, walls.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    require(walls == "wall_functions" || walls == "two_layer",
            "turbulence.wall_treatment must be wall_functions or two_layer");
    m_wallFunctions = walls == "wall_functions";
    m_inletEddy     = m_ratio * m_nu;
}

template <int Dim>
void KEpsilonIn<Dim>::setInlet(std::vector<double> k, std::vector<double> epsilon)
{
    m_inletK       = std::move(k);
    m_inletEpsilon = std::move(epsilon);
}

template <int Dim>
void KEpsilonIn<Dim>::initialize(const Mesh& mesh, std::span<const FaceGeometryIn<Dim>> geometry,
                                 std::span<const BoundaryType> faceTypes, double speed)
{
    TurbulenceModelIn<Dim>::initialize(mesh, geometry, faceTypes, speed);
    require(speed > 0.0, "nothing drives the flow; give a speed, a pressure or a fan");
    const double k = 1.5 * m_intensity * m_intensity * speed * speed;
    if (m_diameter > 0.0)
        m_inletEddy = std::pow(C_MU, 0.25) * std::sqrt(k) * LENGTH * m_diameter;
    const double epsilon = C_MU * k * k / m_inletEddy;
    m_smallestK          = FLOOR * k;
    m_smallestEpsilon    = FLOOR * epsilon;
    m_faceK.assign(at(mesh.numFaces()), k);
    m_faceEpsilon.assign(at(mesh.numFaces()), epsilon);
    m_faceEddy.assign(at(mesh.numFaces()), m_inletEddy);
    std::vector<bool> known(at(mesh.numFaces()), false);
    for (int f = mesh.numInteriorFaces(); f < mesh.numFaces(); ++f)
    {
        const BoundaryType type = m_faceType[at(f)];
        if (type == BoundaryType::WALL)
            m_faceK[at(f)] = m_faceEpsilon[at(f)] = m_faceEddy[at(f)] = 0.0;
        else if (!m_inletK.empty() && !std::isnan(m_inletK[at(f)]))
        {
            m_faceK[at(f)]       = m_inletK[at(f)];
            m_faceEpsilon[at(f)] = m_inletEpsilon[at(f)];
            m_faceEddy[at(f)]    = C_MU * m_inletK[at(f)] * m_inletK[at(f)] / m_inletEpsilon[at(f)];
        }
        known[at(f)] = type != BoundaryType::WALL && type != BoundaryType::OUTLET
                       && type != BoundaryType::SYMMETRY;
    }
    // With wall functions no k flows into a wall, and ε there is not a number to go by either way.
    if (m_wallFunctions)
        m_gradientOf.emplace(mesh, known);
    m_k.emplace(mesh, k);
    m_epsilon.emplace(mesh, epsilon);
    m_eddy.assign(at(mesh.numCells()), m_inletEddy);
    m_inLayer.assign(at(mesh.numCells()), 0);
    updateEddy();
}

template <int Dim>
void KEpsilonIn<Dim>::updateEddy()
{
    const double width = LAYER_MIX / std::atanh(0.98);
    Parallel::forRange(m_mesh->numCells(), [&](int first, int last) {
        for (int c = first; c < last; ++c)
        {
            const double k    = (*m_k)[CellId{c}];
            double       eddy = C_MU * k * k / (*m_epsilon)[CellId{c}];
            if (!m_wallFunctions)
            {
                const double y     = m_distance[at(c)];
                const double share = 0.5 * (1.0 + std::tanh((y * std::sqrt(k) / m_nu - LAYER) / width));
                eddy               = share * eddy + (1.0 - share) * layerEddy(k, y, m_nu);
            }
            m_eddy[at(c)] = eddy;
        }
    });
    if (!m_wallFunctions)
        return;
    for (int f = m_mesh->numInteriorFaces(); f < m_mesh->numFaces(); ++f)
        if (m_faceType[at(f)] == BoundaryType::WALL)
        {
            // Such that the viscosity times the slope to the cell centre is the stress on the wall.
            const auto&  face     = m_mesh->face(FaceId{f});
            const double y        = m_geometry[at(f)].d.dot(face.normal);
            const double distance = std::pow(C_MU, 0.25) * std::sqrt((*m_k)[face.owner]) * y / m_nu;
            m_faceEddy[at(f)] =
                distance < LAMINAR ? 0.0 : m_nu * (distance / wallSpeed(distance) - 1.0);
        }
}

template <int Dim>
void KEpsilonIn<Dim>::solve(std::span<const double> flux, const CellField<Tensor>& gradient)
{
    const int N       = m_mesh->numCells();
    auto&     k       = *m_k;
    auto&     epsilon = *m_epsilon;

    std::vector<double> production(at(N));
    Parallel::forRange(N, [&](int first, int last) {
        for (int c = first; c < last; ++c)
            production[at(c)] = std::min(m_eddy[at(c)] * this->strainSquared(c, gradient[CellId{c}]),
                                         LIMIT * epsilon[CellId{c}]);
    });

    // ε where it does not come from its equation, and P there with wall functions.
    std::vector<double> given(at(N), std::numeric_limits<double>::quiet_NaN());
    if (m_wallFunctions)
    {
        if (m_wallStress.size() != at(m_mesh->numFaces()))
            throw std::logic_error("KEpsilon: setWallStress() must come before solve()");
        std::vector<double> sumP(at(N), 0.0), sumEpsilon(at(N), 0.0), area(at(N), 0.0);
        for (int f = m_mesh->numInteriorFaces(); f < m_mesh->numFaces(); ++f)
        {
            if (m_faceType[at(f)] != BoundaryType::WALL)
                continue;
            const auto&       face  = m_mesh->face(FaceId{f});
            const std::size_t c     = at(toInt(face.owner));
            const double      y     = m_geometry[at(f)].d.dot(face.normal);
            const double      kP    = k[face.owner];
            const double      speed = std::pow(C_MU, 0.25) * std::sqrt(kP);
            area[c] += face.area;
            if (speed * y / m_nu < LAMINAR)
            {
                sumEpsilon[c] += face.area * 2.0 * m_nu * kP / (y * y);
                continue;
            }
            // Launder and Spalding: the stress on the wall times the slope of the logarithm.
            sumEpsilon[c] += face.area * speed * speed * speed / (KAPPA * y);
            sumP[c] += face.area * m_wallStress[at(f)] * speed / (KAPPA * y);
        }
        for (std::size_t c = 0; c < at(N); ++c)
            if (area[c] > 0.0)
            {
                given[c]      = std::max(sumEpsilon[c] / area[c], m_smallestEpsilon);
                production[c] = std::min(sumP[c] / area[c], LIMIT * given[c]);
            }
    }
    else
        for (int c = 0; c < N; ++c)
        {
            const double y    = m_distance[at(c)];
            const double edge = LAYER * (m_inLayer[at(c)] ? 1.0 + LAYER_SLACK : 1.0 - LAYER_SLACK);
            m_inLayer[at(c)]  = y * std::sqrt(k[CellId{c}]) / m_nu < edge ? 1 : 0;
            if (m_inLayer[at(c)])
                given[at(c)] = std::max(layerEpsilon(k[CellId{c}], y, m_nu), m_smallestEpsilon);
        }
    for (int c = 0; c < N; ++c)
        if (!std::isnan(given[at(c)]))
            epsilon[CellId{c}] = given[at(c)];

    const auto gradK       = m_gradientOf->compute(k, m_faceK);
    const auto gradEpsilon = m_gradientOf->compute(epsilon, m_faceEpsilon);
    std::vector<double> diffusivityK(at(N)), sourceK(at(N)), dampingK(at(N));
    std::vector<double> diffusivityE(at(N)), sourceE(at(N)), dampingE(at(N));
    Parallel::forRange(N, [&](int first, int last) {
        for (int c = first; c < last; ++c)
        {
            const double e    = epsilon[CellId{c}];
            const double rate = e / k[CellId{c}];
            diffusivityK[at(c)] = m_nu + m_eddy[at(c)] / SIGMA_K;
            sourceK[at(c)]      = production[at(c)] - e;
            dampingK[at(c)]     = rate;
            diffusivityE[at(c)] = m_nu + m_eddy[at(c)] / SIGMA_EPS;
            sourceE[at(c)]      = (C1 * production[at(c)] - C2 * e) * rate;
            dampingE[at(c)]     = 2.0 * C2 * rate;
        }
    });
    const double changeE =
        this->advance({epsilon, gradEpsilon, m_faceEpsilon, diffusivityE, 0.0,
                       m_nu + m_inletEddy / SIGMA_EPS, sourceE, dampingE, false, m_smallestEpsilon,
                       given},
                      flux);
    const double changeK =
        this->advance({k, gradK, m_faceK, diffusivityK, m_wallFunctions ? 0.0 : m_nu,
                       m_nu + m_inletEddy / SIGMA_K, sourceK, dampingK, false, m_smallestK},
                      flux);
    m_residual = std::max(changeK, changeE);
    updateEddy();
}

template <int Dim>
double KEpsilonIn<Dim>::inCell(CellId cell) const { return m_eddy[at(toInt(cell))]; }

template <int Dim>
std::vector<std::vector<double>> KEpsilonIn<Dim>::unknowns() const
{
    std::vector<std::vector<double>> values(2, std::vector<double>(m_eddy.size()));
    for (std::size_t c = 0; c < m_eddy.size(); ++c)
    {
        values[0][c] = (*m_k)[CellId{static_cast<int>(c)}];
        values[1][c] = (*m_epsilon)[CellId{static_cast<int>(c)}];
    }
    return values;
}

template <int Dim>
void KEpsilonIn<Dim>::setUnknowns(const std::vector<std::vector<double>>& values)
{
    require(values.size() == 2 && values[0].size() == m_eddy.size()
                && values[1].size() == m_eddy.size(),
            "k and epsilon are needed in every cell");
    for (std::size_t c = 0; c < m_eddy.size(); ++c)
    {
        (*m_k)[CellId{static_cast<int>(c)}]       = values[0][c];
        (*m_epsilon)[CellId{static_cast<int>(c)}] = values[1][c];
    }
    updateEddy();
}

template class KEpsilonIn<2>;
template class KEpsilonIn<3>;
