#include "mesh/BoxMesher.hpp"
#include "solver/WallDistance.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace
{
const std::vector<double> X{0.0, 0.1, 0.35, 0.5, 0.8, 1.0}, Y{0.0, 0.02, 0.1, 0.4, 0.7},
    Z{0.0, 0.5, 0.6, 0.9, 1.5, 2.0};
}

TEST(WallDistance, DistanceToFaces_ClosedBox_IsDistanceToTheNearestSide)
{
    const VolumeMesh    mesh = boxMesh(X, Y, Z);
    std::vector<FaceId> walls;
    for (int f = mesh.numInteriorFaces(); f < mesh.numFaces(); ++f)
        walls.push_back(FaceId{f});
    const std::vector<double> distance = distanceToFaces<3>(mesh, walls);
    for (int c = 0; c < mesh.numCells(); ++c)
    {
        const Eigen::Vector3d x = mesh.cell(CellId{c}).centre;
        const double          expected =
            std::min({x.x(), 1.0 - x.x(), x.y(), 0.7 - x.y(), x.z(), 2.0 - x.z()});
        EXPECT_NEAR(distance[static_cast<std::size_t>(c)], expected, 1e-12);
    }
}

// Beside a wall that ends, the nearest point is on its edge or corner.
TEST(WallDistance, DistanceToFaces_PartOfTheFloor_FindsEdgesAndCorners)
{
    const VolumeMesh    mesh = boxMesh(X, Y, Z);
    std::vector<FaceId> walls;
    for (const FaceId f : mesh.patchFaces("bottom"))
        if (mesh.face(f).centre.x() < 0.5 && mesh.face(f).centre.z() < 0.9)
            walls.push_back(f);
    const std::vector<double> distance = distanceToFaces<3>(mesh, walls);
    for (int c = 0; c < mesh.numCells(); ++c)
    {
        const Eigen::Vector3d x = mesh.cell(CellId{c}).centre;
        const Eigen::Vector3d nearest(std::min(x.x(), 0.5), 0.0, std::min(x.z(), 0.9));
        EXPECT_NEAR(distance[static_cast<std::size_t>(c)], (x - nearest).norm(), 1e-12);
    }
}
