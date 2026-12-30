#include "core/ShapeRaster.hpp"

#include "core/PlaneMesh.hpp"

#include <algorithm>
#include <cmath>
#include <deque>

namespace
{
/// Grid points for each mesh cell, so that the small cells at the shape show, and the most.
constexpr double POINTS_PER_CELL = 8.0;
constexpr double MAX_POINTS      = 40000.0;

bool contains(const UnstructuredMesh& mesh, const MeshCell& cell, const Eigen::Vector2d& x)
{
    bool left = true, right = true;
    for (std::size_t k = 0; k < cell.nodes.size(); ++k)
    {
        const Eigen::Vector2d a = mesh.node(cell.nodes[k]).position;
        const Eigen::Vector2d b = mesh.node(cell.nodes[(k + 1) % cell.nodes.size()]).position;
        const double          side =
            (b.x() - a.x()) * (x.y() - a.y()) - (b.y() - a.y()) * (x.x() - a.x());
        const double margin = 1e-9 * (b - a).squaredNorm();  // points on an edge belong to both
        left  = left && side >= -margin;
        right = right && side <= margin;
    }
    return left || right;
}

template <typename Solver>
std::vector<WallPiece> wallsOf(const Solver& solver)
{
    const UnstructuredMesh& mesh   = solver.mesh();
    const Eigen::Vector2d   corner = PlaneMesh::corner(mesh);
    std::vector<WallPiece>  pieces;
    for (const WallForce& wall : solver.wallForces())
        for (FaceId f : mesh.patchFaces(wall.wall))
        {
            const Eigen::Vector2d a = mesh.node(mesh.face(f).nodes[0]).position - corner;
            const Eigen::Vector2d b = mesh.node(mesh.face(f).nodes[1]).position - corner;
            const Eigen::Vector2d friction = solver.wallFriction(f);
            pieces.push_back({QLineF(a.x(), a.y(), b.x(), b.y()),
                              QPointF(friction.x(), friction.y())});
        }
    return pieces;
}
}  // namespace

ShapeRaster::ShapeRaster(const UnstructuredNavierStokesSolver& solver, double lx, double ly)
    : ShapeRaster(solver.mesh(), solver.heat() ? solver.heat()->solidMesh() : nullptr, lx, ly)
{
}

ShapeRaster::ShapeRaster(const CompressibleSolver& solver, double lx, double ly)
    : ShapeRaster(solver.mesh(), nullptr, lx, ly)
{
}

ShapeRaster::ShapeRaster(const UnstructuredMesh& mesh, const UnstructuredMesh* solid, double lx,
                         double ly)
    : m_lx(lx), m_ly(ly), m_corner(PlaneMesh::corner(mesh))
{
    const double points = std::min(POINTS_PER_CELL * mesh.numCells(), MAX_POINTS);
    const double step   = std::sqrt(lx * ly / points);
    m_nx                = std::max(static_cast<int>(std::lround(lx / step)), 8);
    m_ny                = std::max(static_cast<int>(std::lround(ly / step)), 8);
    m_cell = locate(mesh);
    if (solid)
        m_solidCell = locate(*solid);

    // Breadth-first from the fluid into the shape.
    m_nearest.assign(m_cell.size(), -1);
    std::deque<int> queue;
    for (int k = 0; k < static_cast<int>(m_cell.size()); ++k)
        if (m_cell[static_cast<std::size_t>(k)] >= 0)
        {
            m_nearest[static_cast<std::size_t>(k)] = k;
            queue.push_back(k);
        }
    while (!queue.empty())
    {
        const int k = queue.front(), i = k / m_ny, j = k % m_ny;
        queue.pop_front();
        const auto visit = [&](int a, int b) {
            if (a < 0 || a >= m_nx || b < 0 || b >= m_ny)
                return;
            const auto at = static_cast<std::size_t>(a * m_ny + b);
            if (m_nearest[at] >= 0)
                return;
            m_nearest[at] = m_nearest[static_cast<std::size_t>(k)];
            queue.push_back(static_cast<int>(at));
        };
        visit(i - 1, j);
        visit(i + 1, j);
        visit(i, j - 1);
        visit(i, j + 1);
    }
}

std::vector<int> ShapeRaster::locate(const UnstructuredMesh& mesh) const
{
    std::vector<int> cells(static_cast<std::size_t>(m_nx) * static_cast<std::size_t>(m_ny), -1);
    const double dx = m_lx / m_nx, dy = m_ly / m_ny;
    for (int c = 0; c < mesh.numCells(); ++c)
    {
        const MeshCell& cell = mesh.cell(CellId{c});
        Eigen::Vector2d low  = mesh.node(cell.nodes.front()).position;
        Eigen::Vector2d high = low;
        for (NodeId n : cell.nodes)
        {
            low  = low.cwiseMin(mesh.node(n).position);
            high = high.cwiseMax(mesh.node(n).position);
        }
        low -= m_corner;
        high -= m_corner;
        const int i0 = std::max(static_cast<int>(low.x() / dx - 0.5), 0);
        const int i1 = std::min(static_cast<int>(high.x() / dx + 0.5), m_nx - 1);
        const int j0 = std::max(static_cast<int>(low.y() / dy - 0.5), 0);
        const int j1 = std::min(static_cast<int>(high.y() / dy + 0.5), m_ny - 1);
        for (int i = i0; i <= i1; ++i)
            for (int j = j0; j <= j1; ++j)
                if (contains(mesh, cell, m_corner + Eigen::Vector2d((i + 0.5) * dx, (j + 0.5) * dy)))
                    cells[static_cast<std::size_t>(i * m_ny + j)] = c;
    }
    return cells;
}

void ShapeRaster::fill(const UnstructuredNavierStokesSolver& solver, FlowSnapshot& snapshot) const
{
    snapshot.nx = m_nx;
    snapshot.ny = m_ny;
    snapshot.lx = m_lx;
    snapshot.ly = m_ly;
    snapshot.u.assign(m_cell.size(), 0.0);
    snapshot.v.assign(m_cell.size(), 0.0);
    snapshot.p.assign(m_cell.size(), 0.0);
    const HeatTransfer* heat = solver.heat();
    snapshot.t.assign(heat ? m_cell.size() : 0, 0.0);
    const TurbulenceModel* turbulence = solver.turbulence();
    snapshot.eddy.assign(turbulence ? m_cell.size() : 0, 0.0);
    const UnstructuredField<double>* energy = turbulence ? turbulence->energy() : nullptr;
    snapshot.energy.assign(energy ? m_cell.size() : 0, 0.0);
    for (int i = 0; i < m_nx; ++i)
        for (int j = 0; j < m_ny; ++j)
        {
            const auto k = static_cast<std::size_t>(i * m_ny + j);
            if (m_cell[k] < 0)
                continue;
            if (turbulence)
                snapshot.eddy[k] = turbulence->inCell(CellId{m_cell[k]}) / turbulence->molecular();
            if (energy)
                snapshot.energy[k] = (*energy)[CellId{m_cell[k]}];
            const Eigen::Vector2d x =
                m_corner + Eigen::Vector2d((i + 0.5) * m_lx / m_nx, (j + 0.5) * m_ly / m_ny);
            const Eigen::Vector2d u = solver.velocityAt(CellId{m_cell[k]}, x);
            snapshot.u[k]           = u.x();
            snapshot.v[k]           = u.y();
            snapshot.p[k]           = solver.pressureAt(CellId{m_cell[k]}, x);
            if (heat)
                snapshot.t[k] = heat->temperatureAt(CellId{m_cell[k]}, x);
        }
    for (std::size_t k = 0; k < m_solidCell.size(); ++k)
        if (m_cell[k] < 0 && m_solidCell[k] >= 0)
        {
            const auto i = k / static_cast<std::size_t>(m_ny), j = k % static_cast<std::size_t>(m_ny);
            snapshot.t[k] = heat->solidTemperatureAt(
                CellId{m_solidCell[k]}, {(static_cast<double>(i) + 0.5) * m_lx / m_nx,
                                         (static_cast<double>(j) + 0.5) * m_ly / m_ny});
        }
    for (std::size_t k = 0; k < m_cell.size(); ++k)
        if (m_cell[k] < 0 && m_nearest[k] >= 0)
        {
            const auto from = static_cast<std::size_t>(m_nearest[k]);
            snapshot.p[k]   = snapshot.p[from];
            if (heat && (m_solidCell.empty() || m_solidCell[k] < 0))
                snapshot.t[k] = snapshot.t[from];
        }
}

Eigen::Vector2d ShapeRaster::pointAt(std::size_t k) const
{
    const int i = static_cast<int>(k) / m_ny, j = static_cast<int>(k) % m_ny;
    return m_corner + Eigen::Vector2d((i + 0.5) * m_lx / m_nx, (j + 0.5) * m_ly / m_ny);
}

void ShapeRaster::fill(const CompressibleSolver& solver, FlowSnapshot& snapshot) const
{
    snapshot.nx = m_nx;
    snapshot.ny = m_ny;
    snapshot.lx = m_lx;
    snapshot.ly = m_ly;
    const TurbulenceModel*           turbulence = solver.turbulence();
    const UnstructuredField<double>* energy     = turbulence ? turbulence->energy() : nullptr;
    for (std::vector<double>* field : {&snapshot.u, &snapshot.v, &snapshot.p, &snapshot.t,
                                       &snapshot.mach, &snapshot.density})
        field->assign(m_cell.size(), 0.0);
    snapshot.eddy.assign(turbulence ? m_cell.size() : 0, 0.0);
    snapshot.energy.assign(energy ? m_cell.size() : 0, 0.0);
    for (std::size_t k = 0; k < m_cell.size(); ++k)
    {
        // In the shape, pressure, temperature and density are those of the nearest fluid.
        const bool fluid = m_cell[k] >= 0;
        if (!fluid && m_nearest[k] < 0)
            continue;
        const std::size_t from = fluid ? k : static_cast<std::size_t>(m_nearest[k]);
        const CellId      cell{m_cell[from]};
        const Gas::State  state = solver.stateAt(cell, pointAt(from));
        snapshot.p[k]           = state.pressure;
        snapshot.t[k]           = state.temperature;
        snapshot.density[k]     = solver.gas().density(state);
        if (!fluid)
            continue;
        snapshot.u[k]    = state.velocity.x();
        snapshot.v[k]    = state.velocity.y();
        snapshot.mach[k] = solver.gas().mach(state);
        if (turbulence)
            snapshot.eddy[k] = turbulence->inCell(cell) / turbulence->molecular();
        if (energy)
            snapshot.energy[k] = (*energy)[cell];
    }
}

std::vector<QLineF> ShapeRaster::edges(const UnstructuredMesh& mesh)
{
    const Eigen::Vector2d corner = PlaneMesh::corner(mesh);
    std::vector<QLineF>   lines;
    lines.reserve(static_cast<std::size_t>(mesh.numFaces()));
    for (int f = 0; f < mesh.numFaces(); ++f)
    {
        const MeshFace&       face = mesh.face(FaceId{f});
        const Eigen::Vector2d a    = mesh.node(face.nodes[0]).position - corner;
        const Eigen::Vector2d b    = mesh.node(face.nodes[1]).position - corner;
        lines.emplace_back(a.x(), a.y(), b.x(), b.y());
    }
    return lines;
}

std::vector<WallPiece> ShapeRaster::walls(const UnstructuredNavierStokesSolver& solver)
{
    return wallsOf(solver);
}

std::vector<WallPiece> ShapeRaster::walls(const CompressibleSolver& solver) { return wallsOf(solver); }
