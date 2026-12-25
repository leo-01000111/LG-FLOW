#include "mesh/RectangleMesher.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <string>
#include <vector>
#include <stdexcept>
#include <unordered_map>
#include <utility>

UnstructuredMesh rectangleMesh(int nx, int ny, double lx, double ly)
{
    if (nx <= 0 || ny <= 0 || !(lx > 0.0) || !(ly > 0.0))
        throw std::invalid_argument("rectangleMesh: mesh.Nx, mesh.Ny, mesh.Lx and mesh.Ly must "
                                    "be > 0");
    std::vector<double> x, y;
    for (int i = 0; i <= nx; ++i)
        x.push_back(i * lx / nx);
    for (int j = 0; j <= ny; ++j)
        y.push_back(j * ly / ny);
    return rectangleMesh(x, y);
}

UnstructuredMesh rectangleMesh(std::span<const double> x, std::span<const double> y)
{
    if (x.size() < 2 || y.size() < 2)
        throw std::invalid_argument("rectangleMesh: needs two grid lines in each direction");
    const int nx = static_cast<int>(x.size()) - 1, ny = static_cast<int>(y.size()) - 1;
    UnstructuredMesh mesh;
    for (const double xi : x)
        for (const double yj : y)
            mesh.addNode({Eigen::Vector2d(xi, yj)});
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

double wallCell(const Config& config)
{
    const double first = config.get<double>("mesh.wall_cell", 0.0);
    if (!(first >= 0.0) || !std::isfinite(first))
        throw std::invalid_argument("mesh.wall_cell must be 0 or more");
    return first;
}

bool isWallSide(const Config& config, const std::string& side)
{
    std::string type = config.get<std::string>("bc." + side + ".type", std::string());
    std::transform(type.begin(), type.end(), type.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return type == "WALL";
}

std::vector<double> gridLines(const Config& config, const std::string& axis,
                              const std::string& low, const std::string& high)
{
    const int    n        = config.get<int>("mesh.N" + axis, 16);
    const double length   = config.get<double>("mesh.L" + axis, 1.0);
    const double first    = wallCell(config);
    const bool   wallLow  = isWallSide(config, low);
    const bool   wallHigh = isWallSide(config, high);
    if (n <= 0 || !(length > 0.0))
        throw std::invalid_argument("mesh.N" + axis + " and mesh.L" + axis + " must be > 0");
    const double        uniform = length / n;
    std::vector<double> layer{0.0};
    for (double h = first; h > 0.0 && h < uniform; h *= WALL_GROWTH)
        layer.push_back(layer.back() + h);
    const double start  = wallLow ? layer.back() : 0.0;
    const double middle = length - start - (wallHigh ? layer.back() : 0.0);
    if (middle < uniform)
        throw std::invalid_argument("the thin cells of mesh.wall_cell do not fit; use more cells in "
                                    "mesh.N" + axis);
    std::vector<double> lines{0.0};
    if (wallLow)
        lines = layer;
    const int cells = std::max(1, static_cast<int>(std::lround(middle / uniform)));
    for (int k = 1; k <= cells; ++k)
        lines.push_back(start + middle * k / cells);
    if (wallHigh)
        for (std::size_t k = layer.size() - 1; k-- > 0;)
            lines.push_back(length - layer[k]);
    return lines;
}

UnstructuredMesh rectangleMesh(const Config& config)
{
    return rectangleMesh(gridLines(config, "x", "left", "right"),
                         gridLines(config, "y", "bottom", "top"));
}
