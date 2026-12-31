#include "solver/FreeEdge.hpp"

#include <gtest/gtest.h>

#include <array>

namespace
{
/// A square of 4 x 4 cells of 1 m with a wall without thickness from its left side to the middle.
UnstructuredMesh slitSquare()
{
    UnstructuredMesh   mesh;
    std::array<int, 25> below{}, above{};
    for (int j = 0; j < 5; ++j)
        for (int i = 0; i < 5; ++i)
        {
            const auto k = static_cast<std::size_t>(5 * j + i);
            below[k] = above[k] = mesh.numNodes();
            mesh.addNode({Eigen::Vector2d(i, j)});
            if (j == 2 && i < 2)  // the two sides have their own nodes
            {
                above[k] = mesh.numNodes();
                mesh.addNode({Eigen::Vector2d(i, j)});
            }
        }
    for (int j = 0; j < 4; ++j)
        for (int i = 0; i < 4; ++i)
        {
            const auto node = [&](int a, int b) {
                const auto k = static_cast<std::size_t>(5 * b + a);
                return NodeId{j < 2 ? below[k] : above[k]};
            };
            mesh.addCell(std::array{node(i, j), node(i + 1, j), node(i + 1, j + 1), node(i, j + 1)});
        }
    mesh.buildConnectivity({});
    return mesh;
}
}  // namespace

TEST(FreeEdge, FreeEdges_SlitInASquare_FindsItsEndOnly)
{
    const UnstructuredMesh mesh  = slitSquare();
    const auto             edges = freeEdges(mesh);
    ASSERT_EQ(edges.size(), static_cast<std::size_t>(mesh.numNodes()));
    int atTheEnd = 0;
    for (std::size_t n = 0; n < edges.size(); ++n)
        if (edges[n].normal.squaredNorm() > 0.0)
        {
            ++atTheEnd;
            EXPECT_LT((edges[n].place - Eigen::Vector2d(2, 2)).norm(), 1e-12);
            // Through the wall, past its end, and along it.
            EXPECT_TRUE(edges[n].isBetween({1.5, 1.5}, {1.5, 2.5}));
            EXPECT_FALSE(edges[n].isBetween({2.5, 1.5}, {2.5, 2.5}));
            EXPECT_FALSE(edges[n].isBetween({1.5, 1.5}, {2.5, 1.5}));
        }
    EXPECT_GE(atTheEnd, 1);
}

TEST(FreeEdge, IsBetween_CornersOfAWall_KnowBothEdges)
{
    FreeEdge<3> corner;
    corner.normal  = Eigen::Vector3d::UnitZ();
    corner.inwards = {Eigen::Vector3d::UnitX(), Eigen::Vector3d::UnitY()};
    const auto crosses = [&corner](double x, double y) {
        return corner.isBetween({x, y, -0.1}, {x, y, 0.1});
    };
    EXPECT_TRUE(crosses(1, 1));
    EXPECT_FALSE(crosses(-1, 1));
    EXPECT_FALSE(crosses(1, -1));
    corner.isConvex = false;  // the wall is everywhere but in one quarter
    EXPECT_TRUE(crosses(-1, 1));
    EXPECT_FALSE(crosses(-1, -1));
}
