#include "mesh/PlaneLayers.hpp"

#include <Eigen/Sparse>
#include <Eigen/SparseCholesky>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <numbers>
#include <optional>
#include <queue>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{
using Eigen::Vector2d;
using Positions = std::vector<Vector2d>;
using Edge      = std::pair<int, int>;  ///< The smaller node first.

constexpr double LEAST_FACING = 0.5;   ///< In sharper corners the layers become thinner instead.
constexpr double FOLDED       = 1e-3;  ///< Two walls back to back: the end of one without thickness.
constexpr double GOOD_SHAPE   = 0.3;   ///< Cells may get worse down to this shape()...
constexpr double WORSE        = 0.5;   ///< ...and bad ones by this factor.
constexpr double FAIR_SHAPE   = 0.6;   ///< Cells worse than this are repaired.
constexpr double TALLEST      = 1.5;   ///< Thickness of all layers over the wall's edges.
constexpr double THINNER      = 0.8;   ///< Factor on the layers under a cell that turned over.
constexpr double STEEPEST     = 1.5;   ///< Ratio of the thickness at two ends of an edge.
constexpr int    REPAIR_SWEEPS = 5;
constexpr int    REPAIR_STEPS  = 8;
constexpr int    MAX_ROUNDS    = 40;

std::size_t at(int index) { return static_cast<std::size_t>(index); }

Edge edge(int a, int b) { return std::minmax(a, b); }

double cross(const Vector2d& a, const Vector2d& b) { return a.x() * b.y() - a.y() * b.x(); }

/// Heights of layers that together are `thickness`. The first has the thickness `first` if there is
/// room, and each is thicker than the last by the same factor.
std::vector<double> levels(double first, std::size_t layers, double thickness)
{
    const auto total = [&](double growth) {
        double sum = 0.0, h = first;
        for (std::size_t k = 0; k < layers; ++k, h *= growth)
            sum += h;
        return sum;
    };
    double low = 1.0, high = 2.0;
    while (total(high) < thickness)
        high *= 2.0;
    constexpr int HALVINGS = 60;
    for (int k = 0; k < HALVINGS; ++k)
        (total(0.5 * (low + high)) < thickness ? low : high) = 0.5 * (low + high);
    double              h = std::min(first, thickness / static_cast<double>(layers));
    std::vector<double> result{0.0};
    for (std::size_t k = 0; k < layers; ++k, h *= low)
        result.push_back(std::min(result.back() + h, thickness));
    result.back() = thickness;
    return result;
}

/// The triangles, what lies on their boundary, and where the nodes at walls are to go.
class Triangles
{
public:
    Triangles(const UnstructuredMesh& mesh, const std::set<std::string>& walls,
              const std::function<bool(const Vector2d&)>& stays)
    {
        for (int n = 0; n < mesh.numNodes(); ++n)
            x.push_back(mesh.position(NodeId{n}));
        const std::size_t size = x.size();
        cellsOf.resize(size);
        onWall.assign(size, false);
        fixed.assign(size, false);
        direction.assign(size, Vector2d::Zero());
        along.assign(size, std::nullopt);
        side.assign(size, -1);
        for (int c = 0; c < mesh.numCells(); ++c)
        {
            const std::vector<NodeId>& nodes = mesh.cell(CellId{c}).nodes;
            if (nodes.size() != 3)
                throw std::invalid_argument("addPlaneLayers: only works on triangles");
            std::array<int, 3> cell{toInt(nodes[0]), toInt(nodes[1]), toInt(nodes[2])};
            if (cross(x[at(cell[1])] - x[at(cell[0])], x[at(cell[2])] - x[at(cell[0])]) < 0.0)
                std::swap(cell[1], cell[2]);
            for (std::size_t k = 0; k < 3; ++k)
            {
                cellsOf[at(cell[k])].push_back(c);
                edges.insert(edge(cell[k], cell[(k + 1) % 3]));
            }
            cells.push_back(cell);
        }

        std::map<int, Positions>                           normals;  // into the fluid
        std::map<int, Positions>                           away;     // from the neighbours on the wall
        std::map<int, std::vector<std::pair<int, int>>>    others;   // neighbour and patch
        for (int f = 0; f < mesh.numFaces(); ++f)
        {
            const MeshFace& face = mesh.face(FaceId{f});
            if (face.patchId < 0)
                continue;
            const int a = toInt(face.nodes[0]), b = toInt(face.nodes[1]);
            patches[edge(a, b)] = face.patchId;
            const bool wall = mesh.isBoundaryFace(FaceId{f}) && walls.contains(mesh.patchName(face.patchId));
            if (wall)
                wallEdges.emplace_back(a, b);
            for (const auto& [n, other] : {std::pair(a, b), std::pair(b, a)})
                if (wall)
                {
                    onWall[at(n)] = true;
                    normals[n].push_back(-face.normal);
                    away[n].push_back((x[at(n)] - x[at(other)]).normalized());
                }
                else
                    others[n].emplace_back(other, face.patchId);
        }
        for (const auto& [n, sides] : normals)
        {
            Vector2d sum = Vector2d::Zero();
            for (const Vector2d& normal : sides)
                sum += normal;
            Vector2d to = sum.norm() > FOLDED ? sum.normalized() : away.at(n).front();
            if (const auto found = others.find(n); found != others.end())
            {
                if (found->second.size() > 1)
                    throw std::invalid_argument("addPlaneLayers: more than one side or fan starts at a "
                                                "point of a wall, which leaves no room for thin cells");
                to           = (x[at(found->second.front().first)] - x[at(n)]).normalized();
                side[at(n)]  = found->second.front().second;
            }
            double facing = 1.0;
            if (sum.norm() > FOLDED)
                for (const Vector2d& normal : sides)
                    facing = std::min(facing, normal.dot(to));
            direction[at(n)] = to / std::max(facing, LEAST_FACING);
            fixed[at(n)]     = true;
        }
        // Nodes on other sides and on fans slide along them; corners stay.
        for (const auto& [n, neighbours] : others)
        {
            if (onWall[at(n)])
                continue;
            constexpr double STRAIGHT = 0.05;
            const Vector2d   first = (x[at(neighbours[0].first)] - x[at(n)]).normalized();
            if (neighbours.size() == 2)
                if (const Vector2d second = (x[at(neighbours[1].first)] - x[at(n)]).normalized();
                    (first + second).norm() < STRAIGHT)
                {
                    along[at(n)] = (first - second).normalized();
                    continue;
                }
            fixed[at(n)] = true;
        }
        for (std::size_t n = 0; n < size; ++n)
            if (!onWall[n] && stays(x[n]))
                fixed[n] = true;
    }

    /// Area over size: 1 for equal sides, 0 for a flat triangle and negative if it is turned over.
    [[nodiscard]] double shape(int cell, const Positions& p) const
    {
        const auto& [i, j, k] = cells[at(cell)];
        const Vector2d a = p[at(j)] - p[at(i)], b = p[at(k)] - p[at(i)];
        return 2.0 * std::numbers::sqrt3 * cross(a, b)
               / (a.squaredNorm() + b.squaredNorm() + (a - b).squaredNorm());
    }

    /// Spreads the displacement of the nodes at walls over the others.
    void spread(Positions& displacement)
    {
        if (m_row.empty())
            prepare();
        if (m_matrix.rows() == 0)
            return;
        Eigen::MatrixX2d right = Eigen::MatrixX2d::Zero(m_matrix.rows(), 2);
        for (const Known& k : m_known)
            right.row(k.row) += k.weight * displacement[at(k.node)].transpose();
        const Eigen::MatrixX2d result = m_solver.solve(right);
        if (m_solver.info() != Eigen::Success || !result.allFinite())
            throw std::runtime_error("addPlaneLayers: the cells could not be moved");
        for (std::size_t n = 0; n < displacement.size(); ++n)
            if (m_row[n] >= 0)
            {
                displacement[n] = result.row(m_row[n]).transpose();
                if (along[n])
                    displacement[n] = displacement[n].dot(*along[n]) * *along[n];
            }
    }

    /// Moves nodes inside the fluid to where the worst cell around them has its best shape.
    void repair(Positions& p) const
    {
        for (int sweep = 0; sweep < REPAIR_SWEEPS; ++sweep)
        {
            std::set<int> nodes;
            for (std::size_t c = 0; c < cells.size(); ++c)
                if (shape(static_cast<int>(c), p) < FAIR_SHAPE)
                    for (const int n : cells[c])
                        if (!fixed[at(n)] && !along[at(n)])
                            nodes.insert(n);
            bool changed = false;
            for (const int n : nodes)
                changed = moveNode(n, p) || changed;
            if (!changed)
                return;
        }
    }

    /// The node at a wall that is closest to each node along the edges.
    [[nodiscard]] std::vector<int> nearestAtWall() const
    {
        std::vector<std::vector<int>> next(x.size());
        for (const auto& [a, b] : edges)
        {
            next[at(a)].push_back(b);
            next[at(b)].push_back(a);
        }
        using Step = std::pair<double, std::pair<int, int>>;  // distance, node and node at the wall
        std::priority_queue<Step, std::vector<Step>, std::greater<>> open;
        std::vector<int>                                             nearest(x.size(), -1);
        for (std::size_t n = 0; n < x.size(); ++n)
            if (onWall[n])
                open.push({0.0, {static_cast<int>(n), static_cast<int>(n)}});
        while (!open.empty())
        {
            const auto [distance, step] = open.top();
            open.pop();
            if (nearest[at(step.first)] >= 0)
                continue;
            nearest[at(step.first)] = step.second;
            for (const int n : next[at(step.first)])
                if (nearest[at(n)] < 0)
                    open.push({distance + (x[at(n)] - x[at(step.first)]).norm(), {n, step.second}});
        }
        return nearest;
    }

    Positions                            x;
    std::vector<std::array<int, 3>>      cells;
    std::vector<std::vector<int>>        cellsOf;
    std::set<Edge>                       edges;
    std::map<Edge, int>                  patches;    ///< Of the boundary and of fans.
    std::vector<Edge>                    wallEdges;
    std::vector<bool>                    onWall, fixed;
    std::vector<Vector2d>                direction;  ///< Of nodes at walls, longer in corners.
    std::vector<std::optional<Vector2d>> along;      ///< The side on which a node slides.
    std::vector<int>                     side;       ///< Patch along which a node at a wall moves.

private:
    void prepare()
    {
        m_row.assign(x.size(), -1);
        int free = 0;
        for (std::size_t n = 0; n < x.size(); ++n)
            if (!fixed[n])
                m_row[n] = free++;
        std::vector<Eigen::Triplet<double>> entries;
        for (const auto& [a, b] : edges)
        {
            const double weight = 1.0 / (x[at(a)] - x[at(b)]).squaredNorm();
            for (const auto& [from, to] : {std::pair(a, b), std::pair(b, a)})
            {
                if (m_row[at(from)] < 0)
                    continue;
                entries.emplace_back(m_row[at(from)], m_row[at(from)], weight);
                if (m_row[at(to)] >= 0)
                    entries.emplace_back(m_row[at(from)], m_row[at(to)], -weight);
                else
                    m_known.push_back({m_row[at(from)], to, weight});
            }
        }
        m_matrix.resize(free, free);
        m_matrix.setFromTriplets(entries.begin(), entries.end());
        if (free > 0)
            m_solver.compute(m_matrix);
    }

    bool moveNode(int node, Positions& p) const
    {
        const auto worst = [&] {
            double least = 1.0;
            for (const int c : cellsOf[at(node)])
                least = std::min(least, shape(c, p));
            return least;
        };
        Vector2d&      here  = p[at(node)];
        const Vector2d start = here;
        double         step  = 0.0;
        for (const int c : cellsOf[at(node)])
            for (const int n : cells[at(c)])
                step = std::max(step, 0.5 * (p[at(n)] - here).norm());
        const double before = worst();
        double       best   = before;
        for (int k = 0; k < REPAIR_STEPS; ++k)
        {
            constexpr int  WAYS = 8;
            const Vector2d from = here;
            Vector2d       to   = here;
            bool           better = false;
            for (int way = 0; way < WAYS; ++way)
            {
                const double angle = 2.0 * std::numbers::pi * way / WAYS;
                here = from + step * Vector2d(std::cos(angle), std::sin(angle));
                if (const double now = worst(); now > best)
                {
                    best   = now;
                    to     = here;
                    better = true;
                }
            }
            here = to;
            if (!better)
                step *= 0.5;
        }
        constexpr double WORTHWHILE = 1e-3;
        if (best > before + WORTHWHILE)
            return true;
        here = start;
        return false;
    }

    struct Known
    {
        int    row;
        int    node;
        double weight;
    };
    std::vector<int>                                   m_row;
    std::vector<Known>                                 m_known;
    Eigen::SparseMatrix<double>                        m_matrix;
    Eigen::SimplicialLDLT<Eigen::SparseMatrix<double>> m_solver;
};
}  // namespace

UnstructuredMesh addPlaneLayers(const UnstructuredMesh& mesh, const std::set<std::string>& walls,
                                const LayerSizes&                           sizes,
                                const std::function<bool(const Vector2d&)>& stays)
{
    if (!(sizes.first > 0.0 && sizes.growth > 1.0 && sizes.last > 0.0 && sizes.thickness > 0.0))
        throw std::invalid_argument("addPlaneLayers: the sizes must be > 0 and the growth > 1");
    Triangles t(mesh, walls, stays);
    if (t.wallEdges.empty())
        return mesh;

    double      total  = 0.0;
    std::size_t layers = 0;
    double      h      = sizes.first;
    do
    {
        total += h;
        ++layers;
        h *= sizes.growth;
    } while (h < sizes.last && total + h <= sizes.thickness);

    const std::size_t   size = t.x.size();
    std::vector<double> share(size, 1.0), length(size, 0.0), count(size, 0.0);
    for (const auto& [a, b] : t.wallEdges)
        for (const int n : {a, b})
        {
            length[at(n)] += (t.x[at(a)] - t.x[at(b)]).norm();
            count[at(n)] += 1.0;
        }
    for (std::size_t n = 0; n < size; ++n)
        if (t.onWall[n])
            share[n] = std::min(1.0, TALLEST * length[n] / count[n] / total);
    const auto evenOut = [&] {
        for (bool changed = true; changed;)
        {
            changed = false;
            for (const auto& [a, b] : t.wallEdges)
                for (const auto& [low, high] : {std::pair(a, b), std::pair(b, a)})
                    if (share[at(high)] > STEEPEST * share[at(low)])
                    {
                        share[at(high)] = STEEPEST * share[at(low)];
                        changed         = true;
                    }
        }
    };
    evenOut();

    const std::vector<int> nearest = t.nearestAtWall();
    Positions              moved;
    for (int round = 0;; ++round)
    {
        moved.assign(size, Vector2d::Zero());
        for (std::size_t n = 0; n < size; ++n)
            if (t.onWall[n])
                moved[n] = share[n] * total * t.direction[n];
        t.spread(moved);
        for (std::size_t n = 0; n < size; ++n)
            moved[n] += t.x[n];
        t.repair(moved);
        std::set<int> tooThick;
        for (std::size_t c = 0; c < t.cells.size(); ++c)
            if (const int cell = static_cast<int>(c);
                t.shape(cell, moved) < std::min(GOOD_SHAPE, WORSE * t.shape(cell, t.x)))
                for (const int n : t.cells[c])
                    if (nearest[at(n)] >= 0)
                        tooThick.insert(nearest[at(n)]);
        if (tooThick.empty())
            break;
        if (round == MAX_ROUNDS)
            throw std::runtime_error("there is no room for thin cells at the walls; make the cells there "
                                     "smaller");
        for (const int n : tooThick)
            share[at(n)] *= THINNER;
        evenOut();
    }

    UnstructuredMesh result;
    for (const Vector2d& p : moved)
        (void)result.addNode({p});
    std::unordered_map<Edge, int, PairHash> patches;
    // From the wall up; the last level is the moved node itself.
    std::vector<std::vector<NodeId>> column(size);
    for (std::size_t n = 0; n < size; ++n)
        if (t.onWall[n])
        {
            const double              thickness = share[n] * total;
            const std::vector<double> heights   = levels(sizes.first, layers, thickness);
            for (std::size_t k = 0; k < layers; ++k)
                column[n].push_back(
                    result.addNode({t.x[n] + heights[k] / thickness * (moved[n] - t.x[n])}));
            column[n].push_back(NodeId{static_cast<int>(n)});
            if (t.side[n] >= 0)
                for (std::size_t k = 0; k < layers; ++k)
                    patches[edge(toInt(column[n][k]), toInt(column[n][k + 1]))] = t.side[n];
        }
    for (const auto& [a, b, c] : t.cells)
        (void)result.addCell(std::vector<NodeId>{NodeId{a}, NodeId{b}, NodeId{c}});
    for (int p = 0; p < mesh.numPatches(); ++p)
        (void)result.addPatch(mesh.patchName(p));
    for (const auto& [ends, patch] : t.patches)
        patches.emplace(ends, patch);
    for (const auto& [a, b] : t.wallEdges)
    {
        const int patch = t.patches.at(edge(a, b));
        patches.erase(edge(a, b));
        for (std::size_t k = 0; k < layers; ++k)
        {
            std::vector<NodeId> cell{column[at(a)][k], column[at(b)][k], column[at(b)][k + 1],
                                     column[at(a)][k + 1]};
            double              area = 0.0;
            for (std::size_t i = 0; i < 4; ++i)
                area += cross(result.position(cell[i]), result.position(cell[(i + 1) % 4]));
            if (area < 0.0)
                std::ranges::reverse(cell);
            (void)result.addCell(cell);
        }
        patches[edge(toInt(column[at(a)][0]), toInt(column[at(b)][0]))] = patch;
    }
    std::map<int, Vector2d> passages;
    for (int p = 0; p < mesh.numPatches(); ++p)
        if (const auto across = mesh.passage(p))
            passages[p] = *across;
    result.buildConnectivity(patches, {}, passages);
    return result;
}
