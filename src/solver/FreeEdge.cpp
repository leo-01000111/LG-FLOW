#include "solver/FreeEdge.hpp"

#include <algorithm>
#include <cstddef>
#include <queue>
#include <utility>

namespace
{
/// Hands the edge on to the nodes around it, as far as the cells on the wall next to it are long.
/// Layers of thin cells that go around the edge reach about that far.
template <int Dim>
void spread(const typename MeshTraits<Dim>::Mesh& mesh, std::vector<FreeEdge<Dim>>& edges)
{
    using Step = std::pair<double, std::pair<int, int>>;  // distance, node and node at the edge
    std::priority_queue<Step, std::vector<Step>, std::greater<>> open;
    const auto          at = [](int n) { return static_cast<std::size_t>(n); };
    std::vector<double> reach(edges.size(), 0.0);
    for (int n = 0; n < mesh.numNodes(); ++n)
        if (edges[at(n)].normal.squaredNorm() > 0.0)
            open.push({0.0, {n, n}});
    if (open.empty())
        return;
    for (int f = mesh.numInteriorFaces(); f < mesh.numFaces(); ++f)
        for (const NodeId a : mesh.face(FaceId{f}).nodes)
            for (const NodeId b : mesh.face(FaceId{f}).nodes)
                reach[at(toInt(a))] =
                    std::max(reach[at(toInt(a))], (mesh.position(a) - mesh.position(b)).norm());
    std::vector<std::vector<int>> cellsOf(edges.size());
    for (int c = 0; c < mesh.numCells(); ++c)
        for (const NodeId n : mesh.cell(CellId{c}).nodes)
            cellsOf[at(toInt(n))].push_back(c);
    std::vector<bool> done(edges.size(), false);
    while (!open.empty())
    {
        const auto [distance, step] = open.top();
        const auto [node, edge]     = step;
        open.pop();
        if (done[at(node)])
            continue;
        done[at(node)] = true;
        if (node != edge)
            edges[at(node)] = edges[at(edge)];
        for (const int c : cellsOf[at(node)])
            for (const NodeId n : mesh.cell(CellId{c}).nodes)
            {
                constexpr double FACTOR = 2.0;
                const double     length = (mesh.position(n) - edges[at(edge)].place).norm();
                if (!done[at(toInt(n))] && length < FACTOR * reach[at(edge)])
                    open.push({length, {toInt(n), edge}});
            }
    }
}

/// Adds the edge that the two sides of a wall have in common, if there is one at this node.
template <int Dim, typename Face>
void addEdge(FreeEdge<Dim>& edge, const typename MeshTraits<Dim>::Mesh& mesh, NodeId node,
             const Face& side, const Face& back)
{
    using Vector   = typename MeshTraits<Dim>::Vector;
    Vector inwards = side.centre - edge.place;
    if constexpr (Dim == 3)
    {
        const auto end = std::ranges::find_if(side.nodes, [&](NodeId n) {
            return n != node && std::ranges::find(back.nodes, n) != back.nodes.end();
        });
        if (end == side.nodes.end())
            return;
        const Vector along = (mesh.position(*end) - edge.place).normalized();
        inwards -= inwards.dot(along) * along;
        inwards.normalize();
        constexpr double SAME = 0.9999;  // cosine
        if (std::ranges::any_of(edge.inwards, [&](const Vector& v) { return v.dot(inwards) > SAME; }))
            return;
        if (!edge.inwards.empty())
            edge.isConvex = along.dot(edge.inwards.front()) > 0.0;
    }
    edge.inwards.push_back(inwards);
}

template <int Dim>
std::vector<FreeEdge<Dim>> find(const typename MeshTraits<Dim>::Mesh& mesh)
{
    constexpr double OPPOSITE = -0.9999;  // cosine between the normals of the two sides
    const auto       size     = static_cast<std::size_t>(mesh.numNodes());
    std::vector<std::vector<int>> facesOf(size);
    for (int f = mesh.numInteriorFaces(); f < mesh.numFaces(); ++f)
        for (const NodeId n : mesh.face(FaceId{f}).nodes)
            facesOf[static_cast<std::size_t>(toInt(n))].push_back(f);
    std::vector<FreeEdge<Dim>> result(size);
    for (std::size_t n = 0; n < size; ++n)
        for (const int a : facesOf[n])
            for (const int b : facesOf[n])
            {
                const auto& side = mesh.face(FaceId{a});
                if (!(side.normal.dot(mesh.face(FaceId{b}).normal) < OPPOSITE))
                    continue;
                if (!(result[n].normal.squaredNorm() > 0.0))
                {
                    result[n].place  = mesh.position(NodeId{static_cast<int>(n)});
                    result[n].normal = side.normal;
                }
                addEdge(result[n], mesh, NodeId{static_cast<int>(n)}, side, mesh.face(FaceId{b}));
            }
    spread<Dim>(mesh, result);
    return result;
}
}  // namespace

template <int Dim>
bool FreeEdge<Dim>::isBetween(const Vector& a, const Vector& b) const
{
    const double above = (a - place).dot(normal), below = (b - place).dot(normal);
    if (!(above * below < 0.0))
        return false;
    const Vector crossing = a + above / (above - below) * (b - a);
    const auto   isInwards = [&](const Vector& way) { return (crossing - place).dot(way) > 0.0; };
    return isConvex ? !inwards.empty() && std::ranges::all_of(inwards, isInwards)
                    : std::ranges::any_of(inwards, isInwards);
}

template struct FreeEdge<2>;
template struct FreeEdge<3>;

std::vector<FreeEdge<2>> freeEdges(const UnstructuredMesh& mesh) { return find<2>(mesh); }

std::vector<FreeEdge<3>> freeEdges(const VolumeMesh& mesh) { return find<3>(mesh); }
