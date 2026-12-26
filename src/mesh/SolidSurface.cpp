#include "mesh/SolidSurface.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>

namespace
{
constexpr double      JOIN        = 1e-6;  ///< Largest gap between equal corners, over the size.
constexpr std::size_t HEADER      = 84;    ///< Bytes before the triangles of a binary file.
constexpr std::size_t RECORD      = 50;    ///< Bytes of one triangle.

[[noreturn]] void fail(const std::filesystem::path& path, const std::string& why)
{
    const std::u8string name = path.filename().u8string();
    throw std::invalid_argument("'" + std::string(name.begin(), name.end()) + "' " + why);
}

/// Corners of the triangles, three in a row.
std::vector<Eigen::Vector3d> corners(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in)
        fail(path, "cannot be opened.");
    const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());

    std::vector<Eigen::Vector3d> found;
    // Binary files may begin with "solid" as well, but their length follows from the count.
    if (bytes.size() >= HEADER)
    {
        std::uint32_t count = 0;
        std::memcpy(&count, bytes.data() + HEADER - sizeof count, sizeof count);
        if (bytes.size() == HEADER + RECORD * static_cast<std::size_t>(count))
        {
            found.reserve(3 * static_cast<std::size_t>(count));
            for (std::size_t t = 0; t < count; ++t)
                for (std::size_t corner = 0; corner < 3; ++corner)
                {
                    std::array<float, 3> x{};
                    // The normal comes first, 12 bytes.
                    std::memcpy(x.data(), bytes.data() + HEADER + RECORD * t + 12 * (corner + 1),
                                sizeof x);
                    found.emplace_back(x[0], x[1], x[2]);
                }
            return found;
        }
    }
    std::istringstream text(bytes);
    std::string        word;
    while (text >> word)
        if (word == "vertex" || word == "VERTEX")
        {
            Eigen::Vector3d p;
            if (!(text >> p.x() >> p.y() >> p.z()))
                fail(path, "has a corner that is not three numbers.");
            found.push_back(p);
        }
    return found;
}
}  // namespace

std::array<Eigen::Vector3d, 2> SolidSurface::bounds() const
{
    Eigen::Vector3d low = points.front(), high = low;
    for (const Eigen::Vector3d& p : points)
    {
        low  = low.cwiseMin(p);
        high = high.cwiseMax(p);
    }
    return {low, high};
}

double SolidSurface::volume() const
{
    // Divergence theorem: the pyramids from the origin to each triangle.
    double sum = 0.0;
    for (const auto& [a, b, c] : triangles)
        sum += points[static_cast<std::size_t>(a)].dot(
            points[static_cast<std::size_t>(b)].cross(points[static_cast<std::size_t>(c)]));
    return sum / 6.0;
}

SolidSurface readStl(const std::filesystem::path& path)
{
    const std::vector<Eigen::Vector3d> all = corners(path);
    if (all.empty() || all.size() % 3 != 0)
        fail(path, "is not an STL file, or has no triangles.");
    for (const Eigen::Vector3d& p : all)
        if (!p.allFinite())
            fail(path, "has a corner that is not a number.");

    SolidSurface  surface;
    Eigen::Vector3d low = all.front(), high = low;
    for (const Eigen::Vector3d& p : all)
    {
        low  = low.cwiseMin(p);
        high = high.cwiseMax(p);
    }
    const double join = JOIN * (high - low).maxCoeff();
    if (!(join > 0.0))
        fail(path, "has no size.");

    // Corners sorted into cubes of that size; an equal one lies in the same or the next cube.
    using Cube = std::array<long long, 3>;
    std::map<Cube, int> cubes;
    const auto idOf = [&](const Eigen::Vector3d& p) {
        Cube home{};
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            const auto k = static_cast<Eigen::Index>(axis);
            home[axis]   = std::llround((p[k] - low[k]) / join);
        }
        for (long long i = -1; i <= 1; ++i)
            for (long long j = -1; j <= 1; ++j)
                for (long long k = -1; k <= 1; ++k)
                    if (const auto known = cubes.find({home[0] + i, home[1] + j, home[2] + k});
                        known != cubes.end())
                        return known->second;
        const int id = static_cast<int>(surface.points.size());
        surface.points.push_back(p);
        cubes.emplace(home, id);
        return id;
    };
    std::map<std::pair<int, int>, int> uses;  // of each edge in its direction
    for (std::size_t t = 0; t + 2 < all.size(); t += 3)
    {
        const std::array<int, 3> triangle{idOf(all[t]), idOf(all[t + 1]), idOf(all[t + 2])};
        if (triangle[0] == triangle[1] || triangle[1] == triangle[2] || triangle[2] == triangle[0])
            continue;
        surface.triangles.push_back(triangle);
        for (std::size_t k = 0; k < 3; ++k)
            ++uses[{triangle[k], triangle[(k + 1) % 3]}];
    }
    // Neighbours run along their edge in opposite directions, once each.
    const auto open = std::ranges::count_if(uses, [&](const auto& edge) {
        const auto back = uses.find({edge.first.second, edge.first.first});
        return edge.second != 1 || back == uses.end() || back->second != 1;
    });
    if (surface.triangles.empty() || open > 0)
        fail(path, "is not a closed surface: " + std::to_string(open)
                       + " edges do not have exactly two triangles that agree on which side is "
                         "outside. Repair it where it was drawn.");
    if (surface.volume() < 0.0)
        for (auto& triangle : surface.triangles)
            std::swap(triangle[1], triangle[2]);
    return surface;
}
