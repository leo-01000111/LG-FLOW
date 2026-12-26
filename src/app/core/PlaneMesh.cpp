#include "core/PlaneMesh.hpp"

#include "core/ShapeRaster.hpp"

#include <algorithm>
#include <cmath>
#include <map>

PlaneMesh::PlaneMesh(const UnstructuredMesh& mesh)
    : m_cells(mesh.numCells()), m_edges(ShapeRaster::edges(mesh))
{
    const Eigen::Vector2d low  = corner(mesh);
    Eigen::Vector2d       high = low;
    for (int n = 0; n < mesh.numNodes(); ++n)
        high = high.cwiseMax(mesh.position(NodeId{n}));
    m_lx = high.x() - low.x();
    m_ly = high.y() - low.y();

    for (int p = 0; p < mesh.numPatches(); ++p)
    {
        Patch patch{QString::fromStdString(mesh.patchName(p)), {}};
        for (const FaceId f : mesh.patchFaces(p))
            patch.edges.push_back(m_edges[static_cast<std::size_t>(toInt(f))]);
        if (!patch.edges.empty())
            m_patches.push_back(std::move(patch));
    }
    findLoops(mesh, low);
    findSides();
}

Eigen::Vector2d PlaneMesh::corner(const UnstructuredMesh& mesh)
{
    if (mesh.numNodes() == 0)
        return Eigen::Vector2d::Zero();
    Eigen::Vector2d low = mesh.position(NodeId{0});
    for (int n = 1; n < mesh.numNodes(); ++n)
        low = low.cwiseMin(mesh.position(NodeId{n}));
    return low;
}

void PlaneMesh::findLoops(const UnstructuredMesh& mesh, const Eigen::Vector2d& corner)
{
    std::multimap<int, int> facesOfNode;
    for (int f = mesh.numInteriorFaces(); f < mesh.numFaces(); ++f)
        for (const NodeId n : mesh.face(FaceId{f}).nodes)
            facesOfNode.emplace(toInt(n), f);

    std::vector<bool> used(static_cast<std::size_t>(mesh.numFaces()), false);
    for (int start = mesh.numInteriorFaces(); start < mesh.numFaces(); ++start)
    {
        if (used[static_cast<std::size_t>(start)])
            continue;
        QPolygonF loop;
        int       face = start;
        int       node = toInt(mesh.face(FaceId{start}).nodes[0]);
        while (face >= 0)
        {
            used[static_cast<std::size_t>(face)] = true;
            const Eigen::Vector2d at = mesh.position(NodeId{node}) - corner;
            loop << QPointF(at.x(), at.y());
            const auto& ends = mesh.face(FaceId{face}).nodes;
            node             = toInt(ends[0]) == node ? toInt(ends[1]) : toInt(ends[0]);
            face             = -1;
            const auto [first, last] = facesOfNode.equal_range(node);
            for (auto next = first; next != last && face < 0; ++next)
                if (!used[static_cast<std::size_t>(next->second)])
                    face = next->second;
        }
        m_loops.push_back(std::move(loop));
    }
}

void PlaneMesh::findSides()
{
    constexpr double ALL       = 0.999;  // all but round-off
    const double     tolerance = 1e-6 * std::max(m_lx, m_ly);
    std::array<int, 4> patches{};
    for (const Patch& patch : m_patches)
    {
        std::array<double, 4> covered{};
        for (const QLineF& edge : patch.edges)
        {
            const auto lies = [&](double a, double b, double at) {
                return std::abs(a - at) < tolerance && std::abs(b - at) < tolerance;
            };
            if (lies(edge.x1(), edge.x2(), 0.0))
                covered[0] += edge.length();
            if (lies(edge.x1(), edge.x2(), m_lx))
                covered[1] += edge.length();
            if (lies(edge.y1(), edge.y2(), 0.0))
                covered[2] += edge.length();
            if (lies(edge.y1(), edge.y2(), m_ly))
                covered[3] += edge.length();
        }
        for (std::size_t k = 0; k < covered.size(); ++k)
            if (covered[k] > 0.0)
            {
                ++patches[k];
                m_sides[k] = {patch.name, covered[k] > ALL * (k < 2 ? m_ly : m_lx)};
            }
    }
    for (std::size_t k = 0; k < patches.size(); ++k)
        if (patches[k] > 1)
            m_sides[k] = {};
}

double PlaneMesh::lx() const { return m_lx; }
double PlaneMesh::ly() const { return m_ly; }
int    PlaneMesh::cells() const { return m_cells; }
const std::vector<PlaneMesh::Patch>& PlaneMesh::patches() const { return m_patches; }
const std::vector<QPolygonF>&        PlaneMesh::loops() const { return m_loops; }
const std::vector<QLineF>&           PlaneMesh::edges() const { return m_edges; }
const std::array<PlaneMesh::SidePatch, 4>& PlaneMesh::sides() const { return m_sides; }

double PlaneMesh::characteristicSize() const
{
    // The outside is the loop with the largest rectangle around it; the others are holes.
    const auto area = [](const QPolygonF& loop) {
        const QRectF box = loop.boundingRect();
        return box.width() * box.height();
    };
    const auto outside = std::ranges::max_element(m_loops, {}, area);
    QRectF     holes;
    for (auto loop = m_loops.begin(); loop != m_loops.end(); ++loop)
        if (loop != outside)
            holes = holes.united(loop->boundingRect());
    return holes.isEmpty() ? m_ly : std::max(holes.width(), holes.height());
}
