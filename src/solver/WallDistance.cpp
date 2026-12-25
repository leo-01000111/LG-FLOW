#include "solver/WallDistance.hpp"

#include <Eigen/Geometry>

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <limits>
#include <utility>

namespace
{
/// An edge in 2D, a triangle in 3D.
template <int Dim>
using Piece = std::array<typename MeshTraits<Dim>::Vector, static_cast<std::size_t>(Dim)>;

constexpr std::size_t PIECES_PER_LEAF = 4;

template <typename Vector>
double squaredDistance(const Vector& x, const Vector& a, const Vector& b)
{
    const Vector ab     = b - a;
    const double length = ab.squaredNorm();
    const double s      = length > 0.0 ? std::clamp((x - a).dot(ab) / length, 0.0, 1.0) : 0.0;
    return (x - a - s * ab).squaredNorm();
}

double squaredDistance(const Eigen::Vector2d& x, const Piece<2>& edge)
{
    return squaredDistance(x, edge[0], edge[1]);
}

/// Above the triangle this is the distance to its plane, elsewhere that to its nearest edge.
double squaredDistance(const Eigen::Vector3d& x, const Piece<3>& t)
{
    const Eigen::Vector3d normal = (t[1] - t[0]).cross(t[2] - t[0]);
    bool                  above  = normal.squaredNorm() > 0.0;
    double                edges  = std::numeric_limits<double>::max();
    for (std::size_t k = 0; k < 3; ++k)
    {
        const Eigen::Vector3d& a = t[k];
        const Eigen::Vector3d& b = t[(k + 1) % 3];
        above = above && (b - a).cross(x - a).dot(normal) >= 0.0;
        edges = std::min(edges, squaredDistance(x, a, b));
    }
    if (!above)
        return edges;
    const double height = (x - t[0]).dot(normal);
    return height * height / normal.squaredNorm();
}

std::vector<Piece<2>> piecesOf(const UnstructuredMesh& mesh, std::span<const FaceId> faces)
{
    std::vector<Piece<2>> result;
    for (const FaceId f : faces)
        result.push_back({mesh.node(mesh.face(f).nodes[0]).position,
                          mesh.node(mesh.face(f).nodes[1]).position});
    return result;
}

std::vector<Piece<3>> piecesOf(const VolumeMesh& mesh, std::span<const FaceId> faces)
{
    std::vector<Piece<3>> result;
    for (const FaceId f : faces)
    {
        const std::vector<NodeId>& nodes = mesh.face(f).nodes;
        if (nodes.size() == 3)
        {
            result.push_back(
                {mesh.position(nodes[0]), mesh.position(nodes[1]), mesh.position(nodes[2])});
            continue;
        }
        Eigen::Vector3d middle = Eigen::Vector3d::Zero();
        for (const NodeId n : nodes)
            middle += mesh.position(n) / static_cast<double>(nodes.size());
        for (std::size_t k = 0; k < nodes.size(); ++k)
            result.push_back({mesh.position(nodes[k]),
                              mesh.position(nodes[(k + 1) % nodes.size()]), middle});
    }
    return result;
}

/// Boxes in boxes, each around some of the pieces.
template <int Dim>
class Tree
{
public:
    using Vector = typename MeshTraits<Dim>::Vector;

    explicit Tree(std::vector<Piece<Dim>> pieces) : m_pieces(std::move(pieces))
    {
        build(0, m_pieces.size());
    }

    /// Squared distance to the nearest piece.
    [[nodiscard]] double nearest(const Vector& x) const
    {
        double best = std::numeric_limits<double>::max();
        search(0, x, best);
        return best;
    }

private:
    struct Box
    {
        Eigen::AlignedBox<double, Dim> bounds;
        std::size_t                    first{0}, last{0};  ///< Pieces inside.
        std::size_t                    left{0}, right{0};  ///< Smaller boxes; 0 in a leaf.
    };

    std::size_t build(std::size_t first, std::size_t last)
    {
        Box box;
        box.first = first;
        box.last  = last;
        for (std::size_t p = first; p < last; ++p)
            for (const Vector& corner : m_pieces[p])
                box.bounds.extend(corner);
        const std::size_t index = m_boxes.size();
        m_boxes.push_back(box);
        if (last - first <= PIECES_PER_LEAF)
            return index;

        Eigen::Index axis = 0;
        box.bounds.sizes().maxCoeff(&axis);
        const auto position = [axis](const Piece<Dim>& piece) {
            double sum = 0.0;
            for (const Vector& corner : piece)
                sum += corner[axis];
            return sum;
        };
        const std::size_t middle = first + (last - first) / 2;
        const auto        begin  = m_pieces.begin();
        std::nth_element(begin + static_cast<std::ptrdiff_t>(first),
                         begin + static_cast<std::ptrdiff_t>(middle),
                         begin + static_cast<std::ptrdiff_t>(last),
                         [&](const Piece<Dim>& a, const Piece<Dim>& b) {
                             return position(a) < position(b);
                         });
        const std::size_t left  = build(first, middle);
        const std::size_t right = build(middle, last);
        m_boxes[index].left     = left;
        m_boxes[index].right    = right;
        return index;
    }

    void search(std::size_t index, const Vector& x, double& best) const
    {
        const Box& box = m_boxes[index];
        if (box.left == 0)
        {
            for (std::size_t p = box.first; p < box.last; ++p)
                best = std::min(best, squaredDistance(x, m_pieces[p]));
            return;
        }
        double      near = m_boxes[box.left].bounds.squaredExteriorDistance(x);
        double      far  = m_boxes[box.right].bounds.squaredExteriorDistance(x);
        std::size_t one = box.left, two = box.right;
        if (far < near)
        {
            std::swap(near, far);
            std::swap(one, two);
        }
        if (near < best)
            search(one, x, best);
        if (far < best)
            search(two, x, best);
    }

    std::vector<Piece<Dim>> m_pieces;
    std::vector<Box>        m_boxes;
};
}  // namespace

template <int Dim>
std::vector<double> distanceToFaces(const typename MeshTraits<Dim>::Mesh& mesh,
                                    std::span<const FaceId>               faces)
{
    assert(!faces.empty());
    const Tree<Dim>     tree(piecesOf(mesh, faces));
    std::vector<double> result;
    result.reserve(static_cast<std::size_t>(mesh.numCells()));
    for (int c = 0; c < mesh.numCells(); ++c)
        result.push_back(std::sqrt(tree.nearest(mesh.cell(CellId{c}).centre)));
    return result;
}

template std::vector<double> distanceToFaces<2>(const UnstructuredMesh&, std::span<const FaceId>);
template std::vector<double> distanceToFaces<3>(const VolumeMesh&, std::span<const FaceId>);
