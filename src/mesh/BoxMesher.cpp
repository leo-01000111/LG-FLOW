#include "mesh/BoxMesher.hpp"

#include <cstddef>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

VolumeMesh boxMesh(std::span<const double> x, std::span<const double> y, std::span<const double> z)
{
    if (x.size() < 2 || y.size() < 2 || z.size() < 2)
        throw std::invalid_argument("boxMesh: needs two grid planes in each direction");
    VolumeMesh        mesh;
    const std::size_t nx = x.size() - 1, ny = y.size() - 1, nz = z.size() - 1;
    for (const double zk : z)
        for (const double yj : y)
            for (const double xi : x)
                mesh.addNode({xi, yj, zk});
    const auto id = [=](std::size_t i, std::size_t j, std::size_t k) {
        return NodeId{static_cast<int>((k * (ny + 1) + j) * (nx + 1) + i)};
    };
    std::map<VolumeMesh::FaceKey, int> patches;
    const auto patch = [&](const char* name, const std::vector<NodeId>& nodes) {
        patches[VolumeMesh::keyOf(nodes)] = mesh.addPatch(name);
    };
    for (std::size_t k = 0; k < nz; ++k)
        for (std::size_t j = 0; j < ny; ++j)
            for (std::size_t i = 0; i < nx; ++i)
            {
                const std::vector<NodeId> c{id(i, j, k),         id(i + 1, j, k),
                                            id(i + 1, j + 1, k), id(i, j + 1, k),
                                            id(i, j, k + 1),     id(i + 1, j, k + 1),
                                            id(i + 1, j + 1, k + 1), id(i, j + 1, k + 1)};
                mesh.addCell(c);
                if (i == 0)
                    patch("left", {c[0], c[3], c[7], c[4]});
                if (i + 1 == nx)
                    patch("right", {c[1], c[2], c[6], c[5]});
                if (j == 0)
                    patch("bottom", {c[0], c[1], c[5], c[4]});
                if (j + 1 == ny)
                    patch("top", {c[3], c[2], c[6], c[7]});
                if (k == 0)
                    patch("back", {c[0], c[1], c[2], c[3]});
                if (k + 1 == nz)
                    patch("front", {c[4], c[5], c[6], c[7]});
            }
    mesh.buildConnectivity(patches);
    return mesh;
}

VolumeMesh boxMesh(const Config& config)
{
    const auto planes = [&](const std::string& axis) {
        const int    n      = config.get<int>("mesh.N" + axis, 16);
        const double length = config.get<double>("mesh.L" + axis, 1.0);
        if (n <= 0 || !(length > 0.0))
            throw std::invalid_argument("boxMesh: mesh.N" + axis + " and mesh.L" + axis
                                        + " must be > 0");
        std::vector<double> result;
        for (int i = 0; i <= n; ++i)
            result.push_back(length * i / n);
        return result;
    };
    return boxMesh(planes("x"), planes("y"), planes("z"));
}
