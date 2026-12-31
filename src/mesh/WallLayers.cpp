#include "mesh/WallLayers.hpp"

#include <Eigen/IterativeLinearSolvers>
#include <Eigen/Sparse>

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <queue>
#include <set>
#include <stdexcept>
#include <utility>
#include <vector>

namespace
{
constexpr int    NORMAL_STEPS  = 100;   ///< To find the direction that all triangles face.
constexpr double LEAST_FACING  = 0.5;   ///< At sharper edges layers become thinner instead.
constexpr double FOLDED        = 1e-3;  ///< Facing less than this, the wall is without thickness and ends there.
constexpr double SAME_PLANE    = 1e-3;  ///< Length of what is left of a normal in the same plane.
constexpr double GOOD_SHAPE    = 0.15;  ///< Cells may get worse down to this shape()...
constexpr double WORSE         = 0.5;   ///< ...and bad ones by this factor.
constexpr double TALLEST       = 1.0;   ///< Thickness of all layers over the wall's edges.
constexpr double THINNER       = 0.7;   ///< Factor on the layers under a cell that turned over.
constexpr double STEEPEST      = 1.5;   ///< Ratio of the thickness at two ends of an edge.
constexpr double FLAT_SHAPE    = 0.2;   ///< Cells worse than this may be left out at the wall.
constexpr double FAIR_SHAPE    = 0.3;   ///< Cells worse than this are repaired.
constexpr int    REPAIR_SWEEPS = 10;
constexpr int    REPAIR_STEPS  = 10;
constexpr int    MAX_ROUNDS    = 40;
constexpr double SMOOTH_ERROR  = 1e-6;  ///< Relative, of the displacement.

std::size_t at(int index) { return static_cast<std::size_t>(index); }

using Positions = std::vector<Eigen::Vector3d>;
using Edges     = std::vector<std::pair<int, int>>;

double signedVolume(const std::vector<NodeId>& cell, const Positions& x)
{
    const Eigen::Vector3d& a = x[at(toInt(cell[0]))];
    return (x[at(toInt(cell[1]))] - a)
               .dot((x[at(toInt(cell[2]))] - a).cross(x[at(toInt(cell[3]))] - a))
           / 6.0;
}

/// Volume over size, 1 for a regular tetrahedron, 0 for a flat one and negative for a mirrored one.
double shape(const std::vector<NodeId>& cell, const Positions& x)
{
    double squares = 0.0;
    for (std::size_t i = 0; i < 4; ++i)
        for (std::size_t j = i + 1; j < 4; ++j)
            squares += (x[at(toInt(cell[i]))] - x[at(toInt(cell[j]))]).squaredNorm();
    return 6.0 * std::numbers::sqrt2 * signedVolume(cell, x) / std::pow(squares / 6.0, 1.5);
}

/// Heights of layers over the wall that together are `thickness`. The first has the thickness
/// `first` and each is thicker than the last by the same factor, or all are equal if there is no
/// room for that.
std::vector<double> levels(double first, std::size_t layers, double thickness)
{
    const auto   count = static_cast<double>(layers);
    const auto   total = [&](double growth) {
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
    double              h = std::min(first, thickness / count);
    std::vector<double> result{0.0};
    for (std::size_t k = 0; k < layers; ++k, h *= low)
        result.push_back(result.back() + h);
    for (double& height : result)
        height = std::min(height, thickness);
    result.back() = thickness;
    return result;
}

/// Direction with the largest smallest cosine to the normals, close to their mean.
/// @return It, divided by that cosine, so that layers keep their thickness at edges. Zero if the wall
///         folds back on itself there.
Eigen::Vector3d commonDirection(const Positions& normals)
{
    Eigen::Vector3d direction = Eigen::Vector3d::Zero();
    for (const Eigen::Vector3d& n : normals)
        direction += n;
    if (!(direction.norm() > 0.0))
        direction = normals.front();
    direction.normalize();
    Eigen::Vector3d best   = direction;
    double          facing = -1.0;
    for (int step = 0; step < NORMAL_STEPS; ++step)
    {
        const auto worst = std::ranges::min_element(
            normals, {}, [&](const Eigen::Vector3d& n) { return n.dot(direction); });
        if (worst->dot(direction) > facing)
        {
            facing = worst->dot(direction);
            best   = direction;
        }
        direction = (direction + *worst / (step + 2.0)).normalized();
    }
    if (!(facing > FOLDED))
        return Eigen::Vector3d::Zero();
    return best / std::max(facing, LEAST_FACING);
}

/// The flat sides on which a node has to stay.
class Planes
{
public:
    void add(const Eigen::Vector3d& normal)
    {
        // What the planes so far leave of it.
        Eigen::Vector3d rest = normal;
        for (const Eigen::Vector3d& n : m_normals)
            rest -= rest.dot(n) * n;
        if (rest.norm() > SAME_PLANE)
            m_normals.push_back(rest.normalized());
    }

    /// The part of a displacement that keeps the node on all of them.
    [[nodiscard]] Eigen::Vector3d along(Eigen::Vector3d displacement) const
    {
        for (const Eigen::Vector3d& n : m_normals)
            displacement -= displacement.dot(n) * n;
        return displacement;
    }

private:
    Positions m_normals;  ///< At right angles to each other.
};

/// Spreads the displacement of the fixed nodes over the others.
class Smoother
{
public:
    Smoother(const Edges& edges, const Positions& x, const std::vector<bool>& fixed)
        : m_row(x.size(), -1)
    {
        for (std::size_t n = 0; n < x.size(); ++n)
            if (!fixed[n])
                m_row[n] = m_free++;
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
        m_matrix.resize(m_free, m_free);
        m_matrix.setFromTriplets(entries.begin(), entries.end());
        m_solver.setTolerance(SMOOTH_ERROR);
        m_solver.compute(m_matrix);
    }

    void operator()(Positions& displacement)
    {
        if (m_free == 0)
            return;
        Eigen::MatrixX3d right = Eigen::MatrixX3d::Zero(m_free, 3);
        for (const Known& k : m_known)
            right.row(k.row) += k.weight * displacement[at(k.node)].transpose();
        const Eigen::MatrixX3d result = m_solver.solve(right);
        if (m_solver.info() != Eigen::Success || !result.allFinite())
            throw std::runtime_error("addWallLayers: the cells could not be moved");
        for (std::size_t n = 0; n < displacement.size(); ++n)
            if (m_row[n] >= 0)
                displacement[n] = result.row(m_row[n]).transpose();
    }

private:
    struct Known
    {
        int    row;
        int    node;
        double weight;
    };
    int                         m_free{0};
    std::vector<int>            m_row;
    std::vector<Known>          m_known;
    Eigen::SparseMatrix<double> m_matrix;
    Eigen::ConjugateGradient<Eigen::SparseMatrix<double>, Eigen::Lower | Eigen::Upper> m_solver;
};

/// Repairs badly shaped cells by moving their free nodes to where the worst cell around them has
/// the best shape (Freitag & Ollivier-Gooch 1997, Int. J. Numer. Meth. Eng. 40, 3979-4002, with
/// a plain search instead of their linear program).
class Repair
{
public:
    /// @param x Positions in which all cells are valid. They tell which way round each cell is.
    Repair(const VolumeMesh& mesh, const Positions& x, const std::vector<bool>& fixed)
        : m_mesh(&mesh), m_fixed(&fixed), m_cellsOf(x.size())
    {
        for (int c = 0; c < mesh.numCells(); ++c)
        {
            const std::vector<NodeId>& nodes = mesh.cell(CellId{c}).nodes;
            m_side.push_back(signedVolume(nodes, x) > 0.0 ? 1.0 : -1.0);
            for (const NodeId n : nodes)
                m_cellsOf[at(toInt(n))].push_back(c);
        }
    }

    /// shape() of a cell, negative when it is inside out.
    [[nodiscard]] double shapeOf(int cell, const Positions& x) const
    {
        return m_side[at(cell)] * shape(m_mesh->cell(CellId{cell}).nodes, x);
    }

    void operator()(Positions& x) const
    {
        for (int sweep = 0; sweep < REPAIR_SWEEPS; ++sweep)
        {
            std::set<int> nodes;
            for (std::size_t c = 0; c < m_side.size(); ++c)
                if (shapeOf(static_cast<int>(c), x) < FAIR_SHAPE)
                    for (const NodeId n : m_mesh->cell(CellId{static_cast<int>(c)}).nodes)
                        if (!(*m_fixed)[at(toInt(n))])
                            nodes.insert(toInt(n));
            bool changed = false;
            for (const int n : nodes)
                changed = moveNode(n, x) || changed;
            if (!changed)
                break;
        }
    }

private:
    [[nodiscard]] double worstAround(int node, const Positions& x) const
    {
        double worst = 1.0;
        for (const int c : m_cellsOf[at(node)])
            worst = std::min(worst, shapeOf(c, x));
        return worst;
    }

    bool moveNode(int node, Positions& x) const
    {
        Eigen::Vector3d&      here  = x[at(node)];
        const Eigen::Vector3d start = here;
        double                step  = 0.0;
        for (const int c : m_cellsOf[at(node)])
            for (const NodeId n : m_mesh->cell(CellId{c}).nodes)
                step = std::max(step, 0.5 * (x[at(toInt(n))] - here).norm());
        const double before = worstAround(node, x);
        double       best   = before;
        for (int k = 0; k < REPAIR_STEPS; ++k)
        {
            const Eigen::Vector3d from = here;
            Eigen::Vector3d       to   = here;
            for (int i = -1; i <= 1; ++i)
                for (int j = -1; j <= 1; ++j)
                    for (int l = -1; l <= 1; ++l)
                    {
                        if (i == 0 && j == 0 && l == 0)
                            continue;
                        here = from + step * Eigen::Vector3d(i, j, l).normalized();
                        if (const double now = worstAround(node, x); now > best)
                        {
                            best = now;
                            to   = here;
                        }
                    }
            here = to;
            if (to == from)
                step *= 0.5;
        }
        constexpr double WORTHWHILE = 1e-3;
        if (best > before + WORTHWHILE)
            return true;
        here = start;
        return false;
    }

    const VolumeMesh*             m_mesh;
    const std::vector<bool>*      m_fixed;
    std::vector<double>           m_side;  ///< Sign of the volume of each cell.
    std::vector<std::vector<int>> m_cellsOf;
};

/// The node of those in `onWall` closest to each node along the edges, or -1.
std::vector<int> nearestWallNode(const Edges& edges, const Positions& x,
                                 const std::vector<bool>& onWall)
{
    std::vector<std::vector<int>> next(x.size());
    for (const auto& [a, b] : edges)
    {
        next[at(a)].push_back(b);
        next[at(b)].push_back(a);
    }
    using Step = std::pair<double, std::pair<int, int>>;  // distance, node and wall node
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

std::map<int, Eigen::Vector3d> passagesOf(const VolumeMesh& mesh)
{
    std::map<int, Eigen::Vector3d> result;
    for (int p = 0; p < mesh.numPatches(); ++p)
        if (const auto across = mesh.passage(p))
            result[p] = *across;
    return result;
}

/// Leaves out cells that lie flat on the wall with two of their faces. All their nodes are on it,
/// so they could not be repaired. The wall then runs along their other two faces.
VolumeMesh withoutFlatCells(const VolumeMesh& mesh, const std::set<std::string>& walls)
{
    Positions  x;
    VolumeMesh result;
    for (int n = 0; n < mesh.numNodes(); ++n)
    {
        x.push_back(mesh.position(NodeId{n}));
        result.addNode(x.back());
    }
    std::map<VolumeMesh::FaceKey, int> patches;
    for (int p = 0; p < mesh.numPatches(); ++p)
        (void)result.addPatch(mesh.patchName(p));
    for (int f = 0; f < mesh.numFaces(); ++f)
        if (const VolumeFace& face = mesh.face(FaceId{f}); face.patchId >= 0)
            patches[VolumeMesh::keyOf(face.nodes)] = face.patchId;
    for (int c = 0; c < mesh.numCells(); ++c)
    {
        const VolumeCell& cell = mesh.cell(CellId{c});
        int               wall = -1, count = 0;
        for (const FaceId id : cell.faces)
            if (const auto known = patches.find(VolumeMesh::keyOf(mesh.face(id).nodes));
                known != patches.end() && walls.contains(mesh.patchName(known->second)))
            {
                count = known->second == wall ? count + 1 : 1;
                wall  = known->second;
            }
        if (std::abs(shape(cell.nodes, x)) < FLAT_SHAPE && count == 2)
            for (const FaceId id : cell.faces)
            {
                const auto key = VolumeMesh::keyOf(mesh.face(id).nodes);
                if (patches.erase(key) == 0)
                    patches[key] = wall;
            }
        else
            result.addCell(cell.nodes);
    }
    result.buildConnectivity(patches, {}, passagesOf(mesh));
    return result;
}
}  // namespace

VolumeMesh repairFlatCells(const VolumeMesh& given, const std::string& patch)
{
    for (int c = 0; c < given.numCells(); ++c)
        if (given.cell(CellId{c}).nodes.size() != 4)
            throw std::invalid_argument("repairFlatCells: only works on tetrahedra");
    const VolumeMesh  mesh = withoutFlatCells(given, {patch});
    Positions         x;
    std::vector<bool> fixed(at(mesh.numNodes()), false);
    for (int n = 0; n < mesh.numNodes(); ++n)
        x.push_back(mesh.position(NodeId{n}));

    VolumeMesh                         result;
    std::map<VolumeMesh::FaceKey, int> patches;
    for (int p = 0; p < mesh.numPatches(); ++p)
        (void)result.addPatch(mesh.patchName(p));
    for (int f = 0; f < mesh.numFaces(); ++f)
        if (const VolumeFace& face = mesh.face(FaceId{f}); face.patchId >= 0)
        {
            patches[VolumeMesh::keyOf(face.nodes)] = face.patchId;
            for (const NodeId n : face.nodes)
                fixed[at(toInt(n))] = true;
        }
    Repair(mesh, x, fixed)(x);
    for (const Eigen::Vector3d& p : x)
        result.addNode(p);
    for (int c = 0; c < mesh.numCells(); ++c)
        result.addCell(mesh.cell(CellId{c}).nodes);
    result.buildConnectivity(patches, {}, passagesOf(mesh));
    return result;
}

VolumeMesh addWallLayers(const VolumeMesh& given, const std::set<std::string>& walls,
                         const LayerSizes& sizes)
{
    if (!(sizes.first > 0.0 && sizes.growth > 1.0 && sizes.last > 0.0 && sizes.thickness > 0.0))
        throw std::invalid_argument("addWallLayers: the sizes must be > 0 and the growth > 1");
    for (const std::string& wall : walls)
        if (given.patchFaces(wall).empty())
            throw std::invalid_argument("addWallLayers: " + wall + " has no faces");
    for (int c = 0; c < given.numCells(); ++c)
        if (given.cell(CellId{c}).nodes.size() != 4)
            throw std::invalid_argument("addWallLayers: only works on tetrahedra");
    const VolumeMesh mesh = withoutFlatCells(given, walls);

    // Heights of the layers over the whole thickness.
    std::vector<double> height{0.0};
    double h = sizes.first;
    do
    {
        height.push_back(height.back() + h);
        h *= sizes.growth;
    } while (h < sizes.last && height.back() + h <= sizes.thickness);
    const double      total  = height.back();
    const std::size_t layers = height.size() - 1;

    const std::size_t numNodes = at(mesh.numNodes());
    Positions         x(numNodes);
    for (std::size_t n = 0; n < numNodes; ++n)
        x[n] = mesh.position(NodeId{static_cast<int>(n)});

    std::vector<bool>      onWall(numNodes, false), fixed(numNodes, false);
    std::vector<Positions> normals(numNodes);
    std::vector<Planes>    planes(numNodes);
    Positions              outwards(numNodes, Eigen::Vector3d::Zero());
    std::vector<int>       wall;          // the faces of all walls
    std::set<int>          touched;       // patches that share a node with a wall
    std::map<std::pair<int, int>, std::vector<int>> edgeOf;  // patches of the faces at each edge
    std::vector<int>                                others;  // faces of the other patches
    for (int f = 0; f < mesh.numFaces(); ++f)
    {
        const VolumeFace& face = mesh.face(FaceId{f});
        if (face.patchId < 0)
            continue;
        const bool isWall = walls.contains(mesh.patchName(face.patchId));
        (isWall ? wall : others).push_back(f);
        for (const NodeId n : face.nodes)
        {
            fixed[at(toInt(n))] = true;
            if (!isWall)
                continue;
            onWall[at(toInt(n))] = true;
            normals[at(toInt(n))].push_back(-face.normal);  // into the fluid
            outwards[at(toInt(n))] += (mesh.position(n) - face.centre).normalized();
        }
    }
    for (const int f : others)
    {
        const VolumeFace& face = mesh.face(FaceId{f});
        for (std::size_t k = 0; k < face.nodes.size(); ++k)
        {
            const int n = toInt(face.nodes[k]), next = toInt(face.nodes[(k + 1) % face.nodes.size()]);
            edgeOf[std::minmax(n, next)].push_back(face.patchId);
            planes[at(n)].add(face.normal);
            if (onWall[at(n)])
                touched.insert(face.patchId);
        }
    }
    // On sides that a wall touches the nodes slide. Those on the rim of a fan stay, as it may be round.
    std::vector<bool> stays = fixed;
    for (const int f : others)
        if (touched.contains(mesh.face(FaceId{f}).patchId))
            for (const NodeId n : mesh.face(FaceId{f}).nodes)
                stays[at(toInt(n))] = onWall[at(toInt(n))];
    for (const auto& [ends, patches] : edgeOf)
        if (patches.size() == 1)
            stays[at(ends.first)] = stays[at(ends.second)] = true;
    for (const int f : others)
        if (!touched.contains(mesh.face(FaceId{f}).patchId))
            for (const NodeId n : mesh.face(FaceId{f}).nodes)
                stays[at(toInt(n))] = true;

    std::set<std::pair<int, int>> unique;
    for (int c = 0; c < mesh.numCells(); ++c)
    {
        const std::vector<NodeId>& nodes = mesh.cell(CellId{c}).nodes;
        for (std::size_t i = 0; i < 4; ++i)
            for (std::size_t j = i + 1; j < 4; ++j)
                unique.insert(std::minmax(toInt(nodes[i]), toInt(nodes[j])));
    }
    const Edges edges(unique.begin(), unique.end());

    Positions direction(numNodes, Eigen::Vector3d::Zero());
    for (std::size_t n = 0; n < numNodes; ++n)
        if (onWall[n])
        {
            for (Eigen::Vector3d& normal : normals[n])
                normal = planes[n].along(normal);
            direction[n] = commonDirection(normals[n]);
            if (direction[n].norm() > 0.0)
                continue;
            // At a free edge the layers go around it.
            direction[n] = planes[n].along(outwards[n]);
            if (!(direction[n].norm() > FOLDED))
                throw std::runtime_error("addWallLayers: the wall folds back on itself at a corner");
            direction[n].normalize();
        }

    // The mesh may have flat cells to begin with, which would turn over at the first touch.
    const Repair repair(mesh, x, fixed);
    repair(x);

    const std::vector<int> nearest = nearestWallNode(edges, x, onWall);
    Smoother               smooth(edges, x, stays);
    std::vector<double>    share(numNodes, 1.0);  // of the full thickness, at wall nodes
    // Where the wall has small cells, such as at a tip, the cells above it are small as well.
    std::vector<double> length(numNodes, 0.0), count(numNodes, 0.0);
    for (const auto& [a, b] : edges)
        if (onWall[at(a)] && onWall[at(b)])
            for (const int n : {a, b})
            {
                length[at(n)] += (x[at(a)] - x[at(b)]).norm();
                count[at(n)] += 1.0;
            }
    for (std::size_t n = 0; n < numNodes; ++n)
        if (onWall[n])
            share[n] = std::min(1.0, TALLEST * length[n] / count[n] / total);
    // No steps between neighbours.
    const auto evenOut = [&] {
        for (bool changed = true; changed;)
        {
            changed = false;
            for (const auto& [a, b] : edges)
                if (onWall[at(a)] && onWall[at(b)])
                    for (const auto& [low, high] : {std::pair(a, b), std::pair(b, a)})
                        if (share[at(high)] > STEEPEST * share[at(low)])
                        {
                            share[at(high)] = STEEPEST * share[at(low)];
                            changed         = true;
                        }
        }
    };
    evenOut();
    Positions moved;
    for (int round = 0;; ++round)
    {
        Positions displacement(numNodes, Eigen::Vector3d::Zero());
        for (std::size_t n = 0; n < numNodes; ++n)
            if (onWall[n])
                displacement[n] = share[n] * total * direction[n];
        smooth(displacement);
        moved = x;
        for (std::size_t n = 0; n < numNodes; ++n)
            moved[n] += stays[n] ? displacement[n] : planes[n].along(displacement[n]);
        repair(moved);

        std::set<int> tooThick;
        for (int c = 0; c < mesh.numCells(); ++c)
        {
            if (repair.shapeOf(c, moved) < std::min(GOOD_SHAPE, WORSE * repair.shapeOf(c, x)))
                for (const NodeId n : mesh.cell(CellId{c}).nodes)
                    tooThick.insert(nearest[at(toInt(n))]);
        }
        if (tooThick.empty())
            break;
        if (round == MAX_ROUNDS)
            throw std::runtime_error("addWallLayers: there is no room for thin cells at the wall; "
                                     "use smaller cells there");
        for (const int n : tooThick)
            if (n >= 0)
                share[at(n)] *= THINNER;
        evenOut();
    }

    VolumeMesh result;
    for (const Eigen::Vector3d& p : moved)
        result.addNode(p);
    // From the wall up; the last level is the moved node itself.
    std::vector<std::vector<NodeId>> column(numNodes);
    for (std::size_t n = 0; n < numNodes; ++n)
        if (onWall[n])
        {
            const double              thickness = share[n] * total;
            const std::vector<double> heights   = levels(sizes.first, layers, thickness);
            for (std::size_t k = 0; k < layers; ++k)
                column[n].push_back(
                    result.addNode(x[n] + heights[k] / thickness * (moved[n] - x[n])));
            column[n].push_back(NodeId{static_cast<int>(n)});
        }
    for (int c = 0; c < mesh.numCells(); ++c)
        result.addCell(mesh.cell(CellId{c}).nodes);
    for (int p = 0; p < mesh.numPatches(); ++p)
        (void)result.addPatch(mesh.patchName(p));

    std::map<VolumeMesh::FaceKey, int> patches;
    for (const int f : others)
        patches[VolumeMesh::keyOf(mesh.face(FaceId{f}).nodes)] = mesh.face(FaceId{f}).patchId;
    for (const int f : wall)
    {
        const VolumeFace& face    = mesh.face(FaceId{f});
        const auto        nodesOf = [&](std::size_t k) {
            std::vector<NodeId> there;
            for (const NodeId n : face.nodes)
                there.push_back(column[at(toInt(n))][k]);
            return there;
        };
        for (std::size_t k = 0; k < layers; ++k)
        {
            std::vector<NodeId>       prism = nodesOf(k);
            const std::vector<NodeId> above = nodesOf(k + 1);
            // Where the wall ends at another side or at a fan, so do the prisms.
            for (std::size_t i = 0; i < 3; ++i)
            {
                const std::size_t j     = (i + 1) % 3;
                const auto        other = edgeOf.find(
                    std::minmax(toInt(face.nodes[i]), toInt(face.nodes[j])));
                if (other != edgeOf.end())
                    patches[VolumeMesh::keyOf(std::vector{prism[i], prism[j], above[j], above[i]})] =
                        other->second.front();
            }
            prism.insert(prism.end(), above.begin(), above.end());
            result.addCell(prism);
        }
        patches[VolumeMesh::keyOf(nodesOf(0))] = face.patchId;
    }
    result.buildConnectivity(patches, {}, passagesOf(mesh));
    return result;
}
