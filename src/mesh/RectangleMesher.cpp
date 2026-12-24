#include "mesh/RectangleMesher.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <unordered_map>
#include <utility>

UnstructuredMesh rectangleMesh(int nx, int ny, double lx, double ly)
{
    if (nx <= 0 || ny <= 0 || !(lx > 0.0) || !(ly > 0.0))
        throw std::invalid_argument("rectangleMesh: mesh.Nx, mesh.Ny, mesh.Lx and mesh.Ly must "
                                    "be > 0");
    UnstructuredMesh mesh;
    for (int i = 0; i <= nx; ++i)
        for (int j = 0; j <= ny; ++j)
            mesh.addNode({Eigen::Vector2d(i * lx / nx, j * ly / ny)});
    const auto node = [&](int i, int j) { return NodeId{i * (ny + 1) + j}; };
    for (int i = 0; i < nx; ++i)
        for (int j = 0; j < ny; ++j)
            mesh.addCell(std::array{node(i, j), node(i + 1, j), node(i + 1, j + 1), node(i, j + 1)});

    std::unordered_map<std::pair<int, int>, int, PairHash> edges;
    const auto edge = [&](NodeId a, NodeId b, int patch) {
        edges[std::minmax(toInt(a), toInt(b))] = patch;
    };
    const int left = mesh.addPatch("left"), right = mesh.addPatch("right");
    const int bottom = mesh.addPatch("bottom"), top = mesh.addPatch("top");
    for (int i = 0; i < nx; ++i)
    {
        edge(node(i, 0), node(i + 1, 0), bottom);
        edge(node(i, ny), node(i + 1, ny), top);
    }
    for (int j = 0; j < ny; ++j)
    {
        edge(node(0, j), node(0, j + 1), left);
        edge(node(nx, j), node(nx, j + 1), right);
    }
    mesh.buildConnectivity(edges);
    return mesh;
}
