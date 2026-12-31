#include "mesh/RectangleMesher.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <map>
#include <string>
#include <vector>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace
{
constexpr int MAX_CELLS_ALONG = 100'000;  ///< In one direction.

/// Grid lines from 0 to `length`, the first cell `first` thick and each thicker than the last by the
/// same factor of WALL_GROWTH at most.
std::vector<double> growingLines(double length, double first)
{
    const auto total = [&](int cells, double growth) {
        double sum = 0.0, h = first;
        for (int k = 0; k < cells; ++k, h *= growth)
            sum += h;
        return sum;
    };
    int cells = 1;
    while (total(cells, WALL_GROWTH) < length)
        ++cells;
    double low = 0.5, high = WALL_GROWTH;
    constexpr int HALVINGS = 60;
    for (int k = 0; k < HALVINGS; ++k)
        (total(cells, 0.5 * (low + high)) < length ? low : high) = 0.5 * (low + high);
    std::vector<double> lines{0.0};
    double              h = first;
    for (int k = 1; k < cells; ++k, h *= low)
        lines.push_back(lines.back() + h);
    lines.push_back(length);
    return lines;
}

/// Grid lines from 0 to `length` with cells of about `uniform`, or thin ones at the ends asked for
/// that start at `first`. @param axis For the message. @param meet Layers that do not fit meet in the
/// middle. Otherwise that is an error.
std::vector<double> gradedLines(double length, double uniform, double first, bool thinLow,
                                bool thinHigh, const std::string& axis, bool meet = false)
{
    std::vector<double> layer{0.0};
    for (double h = first; h > 0.0 && h < uniform; h *= WALL_GROWTH)
        layer.push_back(layer.back() + h);
    const double start  = thinLow ? layer.back() : 0.0;
    const double middle = length - start - (thinHigh ? layer.back() : 0.0);
    if (meet && first > 0.0 && (thinLow || thinHigh) && middle < uniform)
    {
        const bool          both = thinLow && thinHigh;
        const double        part = both ? 0.5 * length : length;
        std::vector<double> up   = growingLines(part, std::min(first, part));
        std::vector<double> lines;
        if (thinLow)
            lines = up;
        if (thinHigh)
            for (std::size_t k = up.size() - (both ? 1 : 0); k-- > 0;)
                lines.push_back(length - up[k]);
        return lines;
    }
    if (first > 0.0 && (thinLow || thinHigh) && middle < uniform)
        throw std::invalid_argument("the thin cells of mesh.wall_cell do not fit; use more cells in "
                                    "mesh.N" + axis);
    std::vector<double> lines{0.0};
    if (thinLow)
        lines = layer;
    const int cells = std::max(1, static_cast<int>(std::lround(middle / uniform)));
    for (int k = 1; k <= cells; ++k)
        lines.push_back(start + middle * k / cells);
    if (thinHigh)
        for (std::size_t k = layer.size() - 1; k-- > 0;)
            lines.push_back(length - layer[k]);
    return lines;
}
}  // namespace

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
    if (n > MAX_CELLS_ALONG)
        throw std::invalid_argument("mesh.N" + axis + " must be at most " + std::to_string(MAX_CELLS_ALONG));
    return gradedLines(length, length / n, first, wallLow, wallHigh, axis);
}

UnstructuredMesh rectangleMesh(const Config& config)
{
    return rectangleMesh(gridLines(config, "x", "left", "right"),
                         gridLines(config, "y", "bottom", "top"));
}

UnstructuredMesh rectangleMeshAround(const Config& config, const Eigen::Vector2d& low,
                                     const Eigen::Vector2d& high)
{
    const double first = wallCell(config);
    // Where the block begins and ends in each direction, as numbers of grid lines.
    std::array<std::size_t, 2>         from{}, to{};
    std::array<std::vector<double>, 2> lines;
    const std::array<std::string, 2>   axes{"x", "y"};
    const std::array<std::array<std::string, 2>, 2> sides{{{"left", "right"}, {"bottom", "top"}}};
    for (std::size_t d = 0; d < 2; ++d)
    {
        const int    n      = config.get<int>("mesh.N" + axes[d], 16);
        const double length = config.get<double>("mesh.L" + axes[d], 1.0);
        const double a      = low[static_cast<Eigen::Index>(d)];
        const double b      = high[static_cast<Eigen::Index>(d)];
        if (n <= 0 || !(length > 0.0) || !(a >= 0.0 && a < b && b <= length))
            throw std::invalid_argument("rectangleMeshAround: the block must lie in the domain");
        lines[d] = {0.0};
        const auto add = [&](double end, bool thinLow, bool thinHigh) {
            const double start = lines[d].back();
            if (!(end > start))
                return;
            const std::vector<double> part =
                gradedLines(end - start, length / n, first, thinLow, thinHigh, axes[d], true);
            for (std::size_t k = 1; k + 1 < part.size(); ++k)
                lines[d].push_back(start + part[k]);
            lines[d].push_back(end);
        };
        const bool wallLow = isWallSide(config, sides[d][0]);
        const bool wallHigh = isWallSide(config, sides[d][1]);
        add(a, wallLow, true);
        from[d] = lines[d].size() - 1;
        add(b, a > 0.0 || wallLow, b < length || wallHigh);
        to[d] = lines[d].size() - 1;
        add(length, true, wallHigh);
    }

    const std::size_t nx = lines[0].size() - 1, ny = lines[1].size() - 1;
    const auto isFluid = [&](std::size_t i, std::size_t j) {
        return i < from[0] || i >= to[0] || j < from[1] || j >= to[1];
    };
    UnstructuredMesh                                       mesh;
    std::map<std::pair<std::size_t, std::size_t>, NodeId>  nodes;  // only those that are used
    std::unordered_map<std::pair<int, int>, int, PairHash> edges;
    const auto node = [&](std::size_t i, std::size_t j) {
        const auto [known, isNew] = nodes.try_emplace({i, j}, NodeId{0});
        if (isNew)
            known->second = mesh.addNode({Eigen::Vector2d(lines[0][i], lines[1][j])});
        return known->second;
    };
    const int left = mesh.addPatch("left"), right = mesh.addPatch("right");
    const int bottom = mesh.addPatch("bottom"), top = mesh.addPatch("top");
    const int shape = mesh.addPatch("shape");
    for (std::size_t i = 0; i < nx; ++i)
        for (std::size_t j = 0; j < ny; ++j)
        {
            if (!isFluid(i, j))
                continue;
            const std::array corners{node(i, j), node(i + 1, j), node(i + 1, j + 1), node(i, j + 1)};
            mesh.addCell(corners);
            // The side of the domain or of the block behind each edge of the cell, if any.
            const auto side = [&](std::size_t k, bool isEnd, int patch, bool isOpen) {
                if (isEnd || !isOpen)
                    edges[std::minmax(toInt(corners[k]), toInt(corners[(k + 1) % 4]))] =
                        isEnd ? patch : shape;
            };
            side(0, j == 0, bottom, j == 0 || isFluid(i, j - 1));
            side(1, i + 1 == nx, right, i + 1 == nx || isFluid(i + 1, j));
            side(2, j + 1 == ny, top, j + 1 == ny || isFluid(i, j + 1));
            side(3, i == 0, left, i == 0 || isFluid(i - 1, j));
        }
    mesh.buildConnectivity(edges);
    return mesh;
}
