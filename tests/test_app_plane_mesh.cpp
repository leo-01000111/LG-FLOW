#include "core/PlaneMesh.hpp"
#include "core/ShapeRaster.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <numbers>

namespace
{
/// Squares of 1 m from (-2, 3), 5 wide and 4 high, without the squares that `missing` names.
/// The left edge of the domain is the patch "in", all other edges are "walls".
UnstructuredMesh squares(const std::vector<std::pair<int, int>>& missing)
{
    constexpr int    WIDE = 5, HIGH = 4;
    UnstructuredMesh mesh;
    for (int j = 0; j <= HIGH; ++j)
        for (int i = 0; i <= WIDE; ++i)
            mesh.addNode({{-2.0 + i, 3.0 + j}});
    const int in = mesh.addPatch("in"), walls = mesh.addPatch("walls");
    std::map<std::pair<int, int>, int> times;
    for (int j = 0; j < HIGH; ++j)
        for (int i = 0; i < WIDE; ++i)
        {
            if (std::ranges::find(missing, std::pair(i, j)) != missing.end())
                continue;
            const int a = j * (WIDE + 1) + i, b = a + 1, c = b + WIDE + 1, d = a + WIDE + 1;
            mesh.addCell(std::array{NodeId{a}, NodeId{b}, NodeId{c}, NodeId{d}});
            for (const auto& edge : {std::pair(a, b), std::pair(b, c), std::pair(d, c),
                                     std::pair(a, d)})
                ++times[edge];
        }
    std::unordered_map<std::pair<int, int>, int, PairHash> patches;
    for (const auto& [edge, count] : times)
        if (count == 1)
            patches[edge] = edge.first % (WIDE + 1) == 0 && edge.second % (WIDE + 1) == 0 ? in
                                                                                         : walls;
    mesh.buildConnectivity(patches);
    return mesh;
}
}  // namespace

TEST(PlaneMesh, Constructor_MeshAwayFromTheOrigin_CountsFromItsCorner)
{
    const PlaneMesh plane(squares({}));
    EXPECT_NEAR(plane.lx(), 5.0, 1e-12);
    EXPECT_NEAR(plane.ly(), 4.0, 1e-12);
    EXPECT_EQ(plane.cells(), 20);
    ASSERT_EQ(plane.loops().size(), 1u);
    EXPECT_EQ(plane.loops().front().boundingRect(), QRectF(0.0, 0.0, 5.0, 4.0));
    EXPECT_EQ(plane.sides()[0].name, "in");
    EXPECT_EQ(plane.sides()[1].name, "walls");
    EXPECT_NEAR(plane.characteristicSize(), 4.0, 1e-12);
}

TEST(PlaneMesh, Constructor_HoleAndStep_GivesTwoLoops)
{
    // A hole two squares wide, and a step in the lower left corner.
    const PlaneMesh plane(squares({{2, 2}, {3, 2}, {0, 0}}));
    ASSERT_EQ(plane.loops().size(), 2u);
    EXPECT_NEAR(plane.characteristicSize(), 2.0, 1e-12);
    EXPECT_EQ(plane.sides()[0].name, "in");
    EXPECT_FALSE(plane.sides()[0].whole);  // the step takes a part of the left side
    EXPECT_TRUE(plane.sides()[3].whole);
    const auto inside = [&](QPointF p) {
        int loops = 0;
        for (const QPolygonF& loop : plane.loops())
            loops += loop.containsPoint(p, Qt::OddEvenFill) ? 1 : 0;
        return loops == 1;
    };
    EXPECT_TRUE(inside({1.5, 1.5}));
    EXPECT_FALSE(inside({0.5, 0.5}));
    EXPECT_FALSE(inside({3.5, 2.5}));
}

TEST(PlaneMesh, WorstCells_OneFlatTriangle_ComesFirst)
{
    // A square of 1 m cut along its diagonal, and a triangle 0.1 m high on its right side.
    UnstructuredMesh mesh;
    for (const Eigen::Vector2d& p : {Eigen::Vector2d(0, 0), Eigen::Vector2d(1, 0), Eigen::Vector2d(1, 1),
                                     Eigen::Vector2d(0, 1), Eigen::Vector2d(1.1, 0.5)})
        mesh.addNode({p});
    mesh.addCell(std::array{NodeId{0}, NodeId{1}, NodeId{2}});
    mesh.addCell(std::array{NodeId{0}, NodeId{2}, NodeId{3}});
    mesh.addCell(std::array{NodeId{1}, NodeId{4}, NodeId{2}});
    const int wall = mesh.addPatch("wall");
    std::unordered_map<std::pair<int, int>, int, PairHash> patches;
    for (const auto& edge : {std::pair(0, 1), std::pair(2, 3), std::pair(0, 3), std::pair(1, 4),
                             std::pair(2, 4)})
        patches[edge] = wall;
    mesh.buildConnectivity(patches);
    const PlaneMesh plane(mesh);
    EXPECT_NEAR(plane.smallestAngle(), std::atan(0.2) * 180.0 / std::numbers::pi, 1e-9);
    ASSERT_EQ(plane.worstCells().size(), 3u);
    EXPECT_NEAR(plane.worstCells()[0].boundingRect().right(), 1.1, 1e-12);
}
