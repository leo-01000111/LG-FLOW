#pragma once

#include "mesh/UnstructuredMesh.hpp"

#include <array>
#include <cmath>
#include <unordered_map>
#include <utility>
#include <vector>

/// Meshes for the tests of the unstructured solver.
namespace testmesh
{
enum class Cells { QUADS, TRIANGLES };

/// Collects nodes and patch edges, then builds the mesh.
class Builder
{
public:
    NodeId node(double x, double y) { return mesh.addNode({Eigen::Vector2d(x, y)}); }

    /// Counter-clockwise quadrilateral, or two triangles split along alternating diagonals.
    void quad(const std::array<NodeId, 4>& n, Cells cells, bool flip)
    {
        if (cells == Cells::QUADS)
        {
            mesh.addCell(n);
            return;
        }
        const int s = flip ? 1 : 0;
        const auto at = [&](int k) { return n[static_cast<std::size_t>((k + s) % 4)]; };
        mesh.addCell(std::array{at(0), at(1), at(2)});
        mesh.addCell(std::array{at(0), at(2), at(3)});
    }

    void edge(NodeId a, NodeId b, const char* patch)
    {
        edges[std::minmax(toInt(a), toInt(b))] = mesh.addPatch(patch);
    }

    UnstructuredMesh build()
    {
        mesh.buildConnectivity(edges);
        return std::move(mesh);
    }

    UnstructuredMesh                                       mesh;
    std::unordered_map<std::pair<int, int>, int, PairHash> edges;
};

/// Rectangle with patches left, right, bottom and top. Inner nodes are shifted by up to
/// `distortion` of a cell.
inline UnstructuredMesh rectangle(int nx, int ny, double lx, double ly, Cells cells,
                                  double distortion = 0.0)
{
    Builder                          b;
    std::vector<std::vector<NodeId>> n(static_cast<std::size_t>(nx + 1));
    for (int i = 0; i <= nx; ++i)
        for (int j = 0; j <= ny; ++j)
        {
            const bool inner = i > 0 && i < nx && j > 0 && j < ny;
            const double x = i + (inner ? distortion * std::sin(12.9 * i + 78.2 * j) : 0.0);
            const double y = j + (inner ? distortion * std::cos(39.3 * i + 11.1 * j) : 0.0);
            n[static_cast<std::size_t>(i)].push_back(b.node(x * lx / nx, y * ly / ny));
        }
    const auto at = [&](int i, int j) {
        return n[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)];
    };
    for (int i = 0; i < nx; ++i)
        for (int j = 0; j < ny; ++j)
            b.quad({at(i, j), at(i + 1, j), at(i + 1, j + 1), at(i, j + 1)}, cells, (i + j) % 2 == 1);
    for (int i = 0; i < nx; ++i)
    {
        b.edge(at(i, 0), at(i + 1, 0), "bottom");
        b.edge(at(i, ny), at(i + 1, ny), "top");
    }
    for (int j = 0; j < ny; ++j)
    {
        b.edge(at(0, j), at(0, j + 1), "left");
        b.edge(at(nx, j), at(nx, j + 1), "right");
    }
    return b.build();
}

/// The DFG benchmark channel, 2.2 x 0.41 with a cylinder of diameter 0.1 at (0.2, 0.2).
/// Rings around the cylinder fill the first 0.41; `n` cells over the channel height.
/// Patches: inlet, outlet, walls, cylinder.
inline UnstructuredMesh cylinderChannel(int n, Cells cells = Cells::QUADS)
{
    constexpr double H = 0.41, LENGTH = 2.2, RADIUS = 0.05;
    const Eigen::Vector2d centre(0.2, 0.2);
    const int around = 4 * n;
    const int rings  = n;
    const int along  = 2 * n;
    // Cell sizes grow geometrically by a factor `growth` from the first to the last cell.
    const auto graded = [](int k, int count, double growth) {
        const double ratio = std::pow(growth, 1.0 / (count - 1));
        return (std::pow(ratio, k) - 1.0) / (std::pow(ratio, count) - 1.0);
    };

    Builder                          b;
    std::vector<std::vector<NodeId>> ring(static_cast<std::size_t>(rings + 1));
    for (int r = 0; r <= rings; ++r)
        for (int k = 0; k < around; ++k)
        {
            // Around the square, counter-clockwise from its lower left corner.
            const double s    = H * (k % n) / n;
            const std::array<Eigen::Vector2d, 4> side{Eigen::Vector2d(s, 0.0), {H, s},
                                                      {H - s, H}, {0.0, H - s}};
            const Eigen::Vector2d outer = side[static_cast<std::size_t>(k / n)];
            const Eigen::Vector2d inner = centre + RADIUS * (outer - centre).normalized();
            const Eigen::Vector2d x     = inner + graded(r, rings, 6.0) * (outer - inner);
            ring[static_cast<std::size_t>(r)].push_back(b.node(x.x(), x.y()));
        }
    const auto at = [&](int r, int k) {
        return ring[static_cast<std::size_t>(r)][static_cast<std::size_t>(k % around)];
    };
    for (int r = 0; r < rings; ++r)
        for (int k = 0; k < around; ++k)
            b.quad({at(r, k), at(r + 1, k), at(r + 1, k + 1), at(r, k + 1)}, cells,
                   (r + k) % 2 == 1);
    for (int k = 0; k < around; ++k)
    {
        b.edge(at(0, k), at(0, k + 1), "cylinder");
        if (k / n == 3)
            b.edge(at(rings, k), at(rings, k + 1), "inlet");
        else if (k / n != 1)
            b.edge(at(rings, k), at(rings, k + 1), "walls");
    }

    std::vector<NodeId> previous;
    for (int j = 0; j <= n; ++j)
        previous.push_back(at(rings, n + j));
    for (int i = 1; i <= along; ++i)
    {
        std::vector<NodeId> next;
        for (int j = 0; j <= n; ++j)
            next.push_back(b.node(H + graded(i, along, 3.0) * (LENGTH - H), H * j / n));
        for (int j = 0; j < n; ++j)
        {
            const auto a = static_cast<std::size_t>(j);
            b.quad({previous[a], next[a], next[a + 1], previous[a + 1]}, cells, (i + j) % 2 == 1);
            if (i == along)
                b.edge(next[a], next[a + 1], "outlet");
        }
        b.edge(previous.front(), next.front(), "walls");
        b.edge(previous.back(), next.back(), "walls");
        previous = std::move(next);
    }
    return b.build();
}
}  // namespace testmesh
