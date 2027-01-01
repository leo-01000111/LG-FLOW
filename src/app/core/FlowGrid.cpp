#include "core/FlowGrid.hpp"

#include <Eigen/SparseCholesky>

#include <algorithm>
#include <cmath>

namespace
{
constexpr double SAME_SPACING = 1e-12;  ///< Relative difference of equal cell sizes.

/// Velocity prescribed on a side at height y, or nothing for zero-gradient sides.
std::optional<std::array<double, 2>> prescribedVelocity(const SideCondition& c, double y, double ly)
{
    if (!c.type)
        return std::nullopt;
    switch (*c.type)
    {
    case BoundaryType::WALL:
    case BoundaryType::INLET:
        return std::array<double, 2>{c.u, c.v};
    case BoundaryType::PARABOLIC_INLET:
        return std::array<double, 2>{6.0 * c.u * y * (ly - y) / (ly * ly), 0.0};
    case BoundaryType::PRESSURE_INLET:
    case BoundaryType::OUTLET:
    case BoundaryType::SYMMETRY:
        break;
    }
    return std::nullopt;
}

/// Index k of the node interval [k, k+1] holding x, and the weight of node k+1.
std::pair<int, double> locate(const std::vector<double>& nodes, double x)
{
    const auto upper = std::upper_bound(nodes.begin() + 1, nodes.end() - 1, x);
    const int  k     = static_cast<int>(upper - nodes.begin()) - 1;
    const double a   = nodes[static_cast<std::size_t>(k)];
    const double b   = nodes[static_cast<std::size_t>(k + 1)];
    return {k, std::clamp((x - a) / (b - a), 0.0, 1.0)};
}

std::vector<double> nodePositions(int n, double length)
{
    std::vector<double> x(static_cast<std::size_t>(n + 2), 0.0);
    for (int i = 0; i < n; ++i)
        x[static_cast<std::size_t>(i + 1)] = (i + 0.5) * length / n;
    x.back() = length;
    return x;
}
}  // namespace

FlowGrid::FlowGrid(const FlowSnapshot& s)
    : m_nx(s.nx), m_ny(s.ny), m_lx(s.lx), m_ly(s.ly),
      m_xs(nodePositions(s.nx, s.lx)), m_ys(nodePositions(s.ny, s.ly))
{
    const std::size_t count = static_cast<std::size_t>((m_nx + 2) * (m_ny + 2));
    m_u.resize(count);
    m_v.resize(count);
    m_p.resize(count);
    m_t.assign(count, 0.0);
    m_e.assign(count, 0.0);
    m_k.assign(count, 0.0);
    m_mach.assign(count, 0.0);
    m_density.assign(count, 0.0);
    m_walls = s.walls;

    for (int i = 0; i <= m_nx + 1; ++i)
    {
        for (int j = 0; j <= m_ny + 1; ++j)
        {
            const std::size_t cell = static_cast<std::size_t>(
                std::clamp(i - 1, 0, m_nx - 1) * m_ny + std::clamp(j - 1, 0, m_ny - 1));
            m_u[node(i, j)] = s.u[cell];
            m_v[node(i, j)] = s.v[cell];
            m_p[node(i, j)] = s.p[cell];
            if (!s.t.empty())
                m_t[node(i, j)] = s.t[cell];
            if (!s.eddy.empty())
                m_e[node(i, j)] = s.eddy[cell];
            if (!s.energy.empty())
                m_k[node(i, j)] = s.energy[cell];
            if (!s.mach.empty())
                m_mach[node(i, j)] = s.mach[cell];
            if (!s.density.empty())
                m_density[node(i, j)] = s.density[cell];
        }
    }

    // Left, right, bottom, top: the top row wins at the corners (lid convention).
    const auto apply = [&](Side side, int i, int j) {
        const SideCondition& c = s.boundaries[static_cast<std::size_t>(side)];
        // With a mesh of its own a run may have a step at the inlet, so that the parabola does not
        // span the whole side. The cell next to it is close enough there.
        const bool isUnknown = s.meshEdges && c.type == BoundaryType::PARABOLIC_INLET;
        if (const auto vel = prescribedVelocity(c, m_ys[static_cast<std::size_t>(j)], m_ly);
            vel && !isUnknown)
        {
            m_u[node(i, j)] = (*vel)[0];
            m_v[node(i, j)] = (*vel)[1];
        }
        if (c.type == BoundaryType::OUTLET)
            m_p[node(i, j)] = c.pressure;
        if (c.temperature && !s.t.empty())
            m_t[node(i, j)] = *c.temperature;
        if (c.type == BoundaryType::WALL)
            m_e[node(i, j)] = m_k[node(i, j)] = 0.0;
    };
    for (int j = 1; j <= m_ny; ++j)
    {
        apply(Side::LEFT, 0, j);
        apply(Side::RIGHT, m_nx + 1, j);
    }
    for (int i = 0; i <= m_nx + 1; ++i)
    {
        apply(Side::BOTTOM, i, 0);
        apply(Side::TOP, i, m_ny + 1);
    }
    differentiate();
}

FlowGrid FlowGrid::timesDensity() const
{
    FlowGrid scaled = *this;
    for (std::size_t k = 0; k < m_density.size(); ++k)
    {
        scaled.m_u[k] *= m_density[k];
        scaled.m_v[k] *= m_density[k];
    }
    return scaled;
}

FlowGrid FlowGrid::timesRadius(double start) const
{
    FlowGrid scaled = *this;
    for (int i = 0; i <= m_nx + 1; ++i)
        for (int j = 0; j <= m_ny + 1; ++j)
        {
            const double radius = start + m_ys[static_cast<std::size_t>(j)];
            scaled.m_u[node(i, j)] *= radius;
            scaled.m_v[node(i, j)] *= radius;
        }
    scaled.differentiate();
    return scaled;
}

void FlowGrid::differentiate()
{
    m_w.resize(m_u.size());
    for (int i = 0; i <= m_nx + 1; ++i)
        for (int j = 0; j <= m_ny + 1; ++j)
        {
            const int w = std::max(i - 1, 0);
            const int e = std::min(i + 1, m_nx + 1);
            const int s = std::max(j - 1, 0);
            const int n = std::min(j + 1, m_ny + 1);
            const double dvdx = (m_v[node(e, j)] - m_v[node(w, j)])
                                / (m_xs[static_cast<std::size_t>(e)]
                                   - m_xs[static_cast<std::size_t>(w)]);
            const double dudy = (m_u[node(i, n)] - m_u[node(i, s)])
                                / (m_ys[static_cast<std::size_t>(n)]
                                   - m_ys[static_cast<std::size_t>(s)]);
            m_w[node(i, j)] = dvdx - dudy;
        }
}

const std::vector<double>& FlowGrid::values(FieldKind field) const
{
    switch (field)
    {
    case FieldKind::U:
        return m_u;
    case FieldKind::V:
        return m_v;
    case FieldKind::VORTICITY:
        return m_w;
    case FieldKind::TEMPERATURE:
        return m_t;
    case FieldKind::EDDY_VISCOSITY:
        return m_e;
    case FieldKind::TURBULENT_ENERGY:
        return m_k;
    case FieldKind::MACH:
        return m_mach;
    case FieldKind::DENSITY:
        return m_density;
    default:
        break;
    }
    return m_p;
}

const std::vector<WallPiece>& FlowGrid::walls() const { return m_walls; }

std::vector<WallPiece> wallPieces(const FlowSnapshot& s, double viscosity)
{
    std::vector<WallPiece> pieces;
    const double           dx = s.lx / s.nx, dy = s.ly / s.ny;
    const auto cell = [&](int i, int j) { return static_cast<std::size_t>(i * s.ny + j); };
    for (const Side side : {Side::BOTTOM, Side::TOP, Side::LEFT, Side::RIGHT})
    {
        const SideCondition& c = s.boundaries[static_cast<std::size_t>(side)];
        if (c.type != BoundaryType::WALL)
            continue;
        // One-sided difference over the half cell at the wall, as in the solver.
        if (side == Side::BOTTOM || side == Side::TOP)
        {
            const double y = side == Side::BOTTOM ? 0.0 : s.ly;
            const int    j = side == Side::BOTTOM ? 0 : s.ny - 1;
            for (int i = 0; i < s.nx; ++i)
                pieces.push_back({QLineF(i * dx, y, (i + 1) * dx, y),
                                  QPointF(viscosity * (s.u[cell(i, j)] - c.u) / (0.5 * dy), 0.0)});
        }
        else
        {
            const double x = side == Side::LEFT ? 0.0 : s.lx;
            const int    i = side == Side::LEFT ? 0 : s.nx - 1;
            for (int j = 0; j < s.ny; ++j)
                pieces.push_back({QLineF(x, j * dy, x, (j + 1) * dy),
                                  QPointF(0.0, viscosity * (s.v[cell(i, j)] - c.v) / (0.5 * dx))});
        }
    }
    return pieces;
}

std::size_t FlowGrid::node(int i, int j) const
{
    return static_cast<std::size_t>(i * (m_ny + 2) + j);
}

double FlowGrid::interpolate(const std::vector<double>& values, double x, double y) const
{
    const auto [i, a] = locate(m_xs, x);
    const auto [j, b] = locate(m_ys, y);
    return (1.0 - a) * ((1.0 - b) * values[node(i, j)] + b * values[node(i, j + 1)])
           + a * ((1.0 - b) * values[node(i + 1, j)] + b * values[node(i + 1, j + 1)]);
}

double FlowGrid::sample(FieldKind field, double x, double y) const
{
    if (field == FieldKind::SPEED)
        return std::hypot(interpolate(m_u, x, y), interpolate(m_v, x, y));
    return interpolate(values(field), x, y);
}

std::vector<double> FlowGrid::raster(FieldKind field, int width, int height) const
{
    return raster(field, width, height, QRectF(0.0, 0.0, m_lx, m_ly));
}

std::vector<double> FlowGrid::raster(FieldKind field, int width, int height,
                                     const QRectF& part) const
{
    std::vector<std::pair<int, double>> columns;
    columns.reserve(static_cast<std::size_t>(width));
    for (int col = 0; col < width; ++col)
        columns.push_back(locate(m_xs, part.x() + (col + 0.5) / width * part.width()));

    std::vector<double> out(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
    std::size_t k = 0;
    for (int row = 0; row < height; ++row)
    {
        const auto [j, b] = locate(m_ys, part.y() + (1.0 - (row + 0.5) / height) * part.height());
        for (const auto& [i, a] : columns)
        {
            const auto at = [&, j = j, b = b, i = i, a = a](const std::vector<double>& v) {
                return (1.0 - a) * ((1.0 - b) * v[node(i, j)] + b * v[node(i, j + 1)])
                       + a * ((1.0 - b) * v[node(i + 1, j)] + b * v[node(i + 1, j + 1)]);
            };
            out[k++] = field == FieldKind::SPEED ? std::hypot(at(m_u), at(m_v))
                                                 : at(values(field));
        }
    }
    return out;
}

std::pair<double, double> FlowGrid::range(FieldKind field) const
{
    double lo = 0.0;
    double hi = 0.0;
    for (std::size_t k = 0; k < m_u.size(); ++k)
    {
        const double value = field == FieldKind::SPEED ? std::hypot(m_u[k], m_v[k])
                                                       : values(field)[k];
        lo = k == 0 ? value : std::min(lo, value);
        hi = k == 0 ? value : std::max(hi, value);
    }
    return {lo, hi};
}

double FlowGrid::faceU(int i, int j) const
{
    if (i == 0)
        return m_u[node(0, j + 1)];
    if (i == m_nx)
        return m_u[node(m_nx + 1, j + 1)];
    return 0.5 * (m_u[node(i, j + 1)] + m_u[node(i + 1, j + 1)]);
}

double FlowGrid::faceV(int i, int j) const
{
    if (j == 0)
        return m_v[node(i + 1, 0)];
    if (j == m_ny)
        return m_v[node(i + 1, m_ny + 1)];
    return 0.5 * (m_v[node(i + 1, j)] + m_v[node(i + 1, j + 1)]);
}

double FlowGrid::lx() const { return m_lx; }
double FlowGrid::ly() const { return m_ly; }
int FlowGrid::nx() const { return m_nx; }
int FlowGrid::ny() const { return m_ny; }

struct StreamFunction::Factor
{
    int    nx;
    int    ny;
    double dx;
    double dy;
    Eigen::SimplicialLDLT<Eigen::SparseMatrix<double>> matrix;
};

StreamFunction::StreamFunction()  = default;
StreamFunction::~StreamFunction() = default;

std::vector<double> StreamFunction::solve(const FlowGrid& grid)
{
    const int    nx = grid.nx();
    const int    ny = grid.ny();
    const double dx = grid.lx() / nx;
    const double dy = grid.ly() / ny;
    const auto   at = [ny](int i, int j) { return static_cast<std::size_t>(i * (ny + 1) + j); };

    // Boundary values: flux along bottom then right, and along left then top.
    std::vector<double> psi(static_cast<std::size_t>((nx + 1) * (ny + 1)), 0.0);
    for (int i = 0; i < nx; ++i)
        psi[at(i + 1, 0)] = psi[at(i, 0)] - grid.faceV(i, 0) * dx;
    for (int j = 0; j < ny; ++j)
        psi[at(0, j + 1)] = psi[at(0, j)] + grid.faceU(0, j) * dy;
    std::vector<double> top(static_cast<std::size_t>(nx + 1), psi[at(0, ny)]);
    for (int i = 0; i < nx; ++i)
        top[static_cast<std::size_t>(i + 1)] = top[static_cast<std::size_t>(i)]
                                               - grid.faceV(i, ny) * dx;
    for (int j = 0; j < ny; ++j)
        psi[at(nx, j + 1)] = psi[at(nx, j)] + grid.faceU(nx, j) * dy;
    // Spread any net mass imbalance along the top so that the two paths meet.
    const double error = top.back() - psi[at(nx, ny)];
    for (int i = 1; i <= nx; ++i)
        psi[at(i, ny)] = top[static_cast<std::size_t>(i)]
                         - error * (grid.ly() + i * dx) / (grid.lx() + grid.ly());

    const int mx = nx - 1;  // interior nodes in each direction
    const int my = ny - 1;
    if (mx < 1 || my < 1)
        return psi;

    const double wx = 1.0 / (dx * dx);
    const double wy = 1.0 / (dy * dy);
    if (!m_factor || m_factor->nx != nx || m_factor->ny != ny
        || std::abs(m_factor->dx - dx) > SAME_SPACING * dx
        || std::abs(m_factor->dy - dy) > SAME_SPACING * dy)
    {
        std::vector<Eigen::Triplet<double>> entries;
        entries.reserve(static_cast<std::size_t>(5 * mx * my));
        for (int i = 0; i < mx; ++i)
            for (int j = 0; j < my; ++j)
            {
                const int k = i * my + j;
                entries.emplace_back(k, k, 2.0 * (wx + wy));
                if (i > 0)
                    entries.emplace_back(k, k - my, -wx);
                if (j > 0)
                    entries.emplace_back(k, k - 1, -wy);
            }
        Eigen::SparseMatrix<double> matrix(mx * my, mx * my);
        matrix.setFromTriplets(entries.begin(), entries.end());
        m_factor = std::make_unique<Factor>();
        m_factor->nx = nx;
        m_factor->ny = ny;
        m_factor->dx = dx;
        m_factor->dy = dy;
        m_factor->matrix.compute(matrix);  // reads the lower triangle
    }

    Eigen::VectorXd rhs(mx * my);
    for (int i = 1; i <= mx; ++i)
        for (int j = 1; j <= my; ++j)
        {
            // Vorticity from the face velocities around the node.
            const double dudy = (grid.faceU(i, j) - grid.faceU(i, j - 1)) / dy;
            const double dvdx = (grid.faceV(i, j) - grid.faceV(i - 1, j)) / dx;
            double value = dvdx - dudy;
            if (i == 1)
                value += wx * psi[at(0, j)];
            if (i == mx)
                value += wx * psi[at(nx, j)];
            if (j == 1)
                value += wy * psi[at(i, 0)];
            if (j == my)
                value += wy * psi[at(i, ny)];
            rhs[(i - 1) * my + (j - 1)] = value;
        }
    const Eigen::VectorXd inner = m_factor->matrix.solve(rhs);
    for (int i = 1; i <= mx; ++i)
        for (int j = 1; j <= my; ++j)
            psi[at(i, j)] = inner[(i - 1) * my + (j - 1)];
    return psi;
}

std::vector<QLineF> contourLines(const std::vector<double>& nodes, int nx, int ny, double lx,
                                 double ly, double level)
{
    std::vector<QLineF> lines;
    const auto value = [&](int i, int j) {
        return nodes[static_cast<std::size_t>(i * (ny + 1) + j)] - level;
    };
    for (int i = 0; i < nx; ++i)
    {
        for (int j = 0; j < ny; ++j)
        {
            const std::array<std::array<int, 2>, 4> corner{
                {{i, j}, {i + 1, j}, {i + 1, j + 1}, {i, j + 1}}};
            std::array<QPointF, 4> hit;
            std::size_t            hits = 0;
            for (std::size_t e = 0; e < 4; ++e)
            {
                const auto& p = corner[e];
                const auto& q = corner[(e + 1) % 4];
                const double a = value(p[0], p[1]);
                const double b = value(q[0], q[1]);
                if ((a < 0.0) == (b < 0.0))
                    continue;
                const double t = a / (a - b);
                hit[hits++] = QPointF((p[0] + (q[0] - p[0]) * t) * lx / nx,
                                      (p[1] + (q[1] - p[1]) * t) * ly / ny);
            }
            for (std::size_t k = 0; k + 1 < hits; k += 2)
                lines.emplace_back(hit[k], hit[k + 1]);
        }
    }
    return lines;
}

std::vector<double> streamLevels(const std::vector<double>& psi, bool throughFlow)
{
    std::vector<double> levels;
    if (psi.empty())
        return levels;
    const auto [lo, hi]  = std::minmax_element(psi.begin(), psi.end());
    const double extreme = std::max(std::abs(*lo), std::abs(*hi));
    constexpr double FLAT = 1e-12;
    if (extreme < FLAT)
        return levels;

    if (throughFlow)
    {
        constexpr int COUNT = 13;
        for (int k = 1; k < COUNT; ++k)
            levels.push_back(*lo + (*hi - *lo) * k / COUNT);
        return levels;
    }

    // Eddies weaker than this fraction of the main vortex are round-off.
    constexpr double NOISE = 1e-6;
    for (const double side : {*lo, *hi})
    {
        if (std::abs(side) < NOISE * extreme)
            continue;
        if (std::abs(side) > 0.1 * extreme)
            for (const double f : {0.02, 0.1, 0.22, 0.36, 0.5, 0.64, 0.78, 0.9, 0.98})
                levels.push_back(f * side);
        else
            for (const double f : {0.08, 0.35, 0.7})
                levels.push_back(f * side);
    }
    return levels;
}

std::vector<QLineF> streamlines(StreamFunction& stream, const FlowGrid& grid,
                                const BoundarySet& boundaries)
{
    bool throughFlow = false;
    for (const SideCondition& c : boundaries)
        throughFlow = throughFlow || c.type == BoundaryType::INLET
                      || c.type == BoundaryType::PARABOLIC_INLET
                      || c.type == BoundaryType::PRESSURE_INLET
                      || c.type == BoundaryType::OUTLET;
    const std::vector<double> psi = stream.solve(grid);
    std::vector<QLineF> all;
    for (const double level : streamLevels(psi, throughFlow))
    {
        const auto lines = contourLines(psi, grid.nx(), grid.ny(), grid.lx(), grid.ly(), level);
        all.insert(all.end(), lines.begin(), lines.end());
    }
    return all;
}

ViewTransform::ViewTransform(const QRectF& area, double lx, double ly)
    : m_scale(std::max(0.0, std::min(area.width() / lx, area.height() / ly))), m_ly(ly)
{
    const double w = lx * m_scale;
    const double h = ly * m_scale;
    m_rect = QRectF(area.center().x() - w / 2.0, area.center().y() - h / 2.0, w, h);
}

QRectF ViewTransform::rect() const { return m_rect; }

QPointF ViewTransform::toPixel(const QPointF& physical) const
{
    return {m_rect.left() + physical.x() * m_scale,
            m_rect.top() + (m_ly - physical.y()) * m_scale};
}

QPointF ViewTransform::toPhysical(const QPointF& pixel) const
{
    return {(pixel.x() - m_rect.left()) / m_scale, m_ly - (pixel.y() - m_rect.top()) / m_scale};
}

std::pair<double, double> colourRange(const FlowGrid& grid, FieldKind field)
{
    auto [lo, hi] = grid.range(field);
    if (field == FieldKind::SPEED)
        lo = 0.0;
    if (field == FieldKind::U || field == FieldKind::V || field == FieldKind::VORTICITY)  // pale is zero
    {
        hi = std::max(std::abs(lo), std::abs(hi));
        lo = -hi;
    }
    if (field == FieldKind::VORTICITY)
    {
        // Where a moving wall meets one at rest the vorticity has no limit; a scale
        // of the flow itself keeps the rest visible.
        const double typical = 8.0 * grid.range(FieldKind::SPEED).second / std::min(grid.lx(), grid.ly());
        if (typical > 0.0 && typical < hi)
        {
            hi = typical;
            lo = -typical;
        }
    }
    if (hi - lo < 1e-12)
        hi = lo + 1.0;
    return {lo, hi};
}

std::pair<double, double> colourRange(const FlowSnapshot& snapshot, FieldKind field)
{
    if (!snapshot.volume)
        return colourRange(snapshot.grid ? *snapshot.grid : FlowGrid(snapshot), field);
    const VolumeResult& result = *snapshot.volume;
    const auto          value  = [&](std::size_t c) {
        const auto of = [c](const std::vector<double>& values) { return values.empty() ? 0.0 : values[c]; };
        switch (field)
        {
        case FieldKind::U:
            return result.velocity[0][c];
        case FieldKind::V:
            return result.velocity[1][c];
        case FieldKind::W:
            return result.velocity[2][c];
        case FieldKind::PRESSURE:
            return result.pressure[c];
        case FieldKind::TEMPERATURE:
            return of(result.temperature);
        case FieldKind::EDDY_VISCOSITY:
            return of(result.eddy);
        case FieldKind::MACH:
            return of(result.mach);
        case FieldKind::DENSITY:
            return of(result.density);
        default:
            return std::hypot(result.velocity[0][c], result.velocity[1][c], result.velocity[2][c]);
        }
    };
    double lo = 0.0, hi = 0.0;
    for (std::size_t c = 0; c < result.pressure.size(); ++c)
    {
        const double v = value(c);
        lo             = c == 0 ? v : std::min(lo, v);
        hi             = c == 0 ? v : std::max(hi, v);
    }
    if (field == FieldKind::U || field == FieldKind::V || field == FieldKind::W)
    {
        hi = std::max(std::abs(lo), std::abs(hi));
        lo = -hi;
    }
    if (hi - lo < 1e-12)
        hi = lo + 1.0;
    return {lo, hi};
}
