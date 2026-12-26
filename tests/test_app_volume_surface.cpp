#include "core/VolumeSurface.hpp"
#include "io/GmshReader.hpp"
#include "mesh/BoxMesher.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <map>
#include <string>
#include <vector>

namespace
{
VolumeSurface sphere()
{
    VolumeMesh mesh;
    GmshReader().read(std::string(LGFLOW_SOURCE_DIR) + "/cases/sphere/sphere.msh", mesh);
    return VolumeSurface(mesh);
}
}  // namespace

TEST(VolumeSurface, Hits_ThroughABox_ComeNearestFirst)
{
    const VolumeSurface box = VolumeSurface::box({2.0, 1.0, 3.0});
    EXPECT_EQ(box.sides().size(), 6u);
    EXPECT_EQ(box.hits({1.0, 0.4, 9.0}, {0.0, 0.0, -1.0}),
              (std::vector<std::string>{"front", "back"}));
    EXPECT_EQ(box.hits({-4.0, 0.4, 1.0}, {2.0, 0.0, 0.0}),
              (std::vector<std::string>{"left", "right"}));
    EXPECT_EQ(box.hits({1.0, 5.0, 1.0}, {0.0, -1.0, 0.0}),
              (std::vector<std::string>{"top", "bottom"}));
    EXPECT_TRUE(box.hits({1.0, 5.0, 1.0}, {0.0, 1.0, 0.0}).empty());  // behind the viewer
    EXPECT_NEAR(box.characteristicSize(), 1.0, 1e-12);
}

TEST(VolumeSurface, Constructor_BoxMesh_HasTheSidesOfTheBox)
{
    const std::vector<double> x{0.0, 1.0, 2.0}, y{0.0, 0.5, 1.0}, z{0.0, 3.0};
    const VolumeSurface       surface(boxMesh(x, y, z));
    ASSERT_EQ(surface.sides().size(), 6u);
    for (const VolumeSurface::Side& side : surface.sides())
        EXPECT_EQ(side.kind, VolumeSurface::Kind::FLAT) << side.name;
    EXPECT_EQ(surface.hits({1.2, 0.4, 9.0}, {0.0, 0.0, -1.0}),
              (std::vector<std::string>{"front", "back"}));
}

TEST(VolumeSurface, Constructor_SphereMesh_FindsTheBody)
{
    const VolumeSurface surface = sphere();
    ASSERT_NE(surface.find("sphere"), nullptr);
    EXPECT_EQ(surface.find("sphere")->kind, VolumeSurface::Kind::BODY);
    EXPECT_EQ(surface.find("inlet")->kind, VolumeSurface::Kind::FLAT);
    EXPECT_EQ(surface.find("nothing"), nullptr);
    EXPECT_NEAR(surface.low().x(), -5.0, 1e-9);
    EXPECT_NEAR(surface.size().x(), 15.0, 1e-9);
    EXPECT_NEAR(surface.characteristicSize(), 1.0, 1e-9);  // though half of it is missing
    // The sphere is seen through the side in front of it.
    const std::vector<std::string> hits = surface.hits({0.1, 0.1, 20.0}, {0.0, 0.0, -1.0});
    ASSERT_GE(hits.size(), 2u);
    EXPECT_EQ(hits.front(), "sphere");
}

TEST(VolumeSurface, Constructor_Pipe_IsAShellAroundTheFluid)
{
    // A duct with eight corners, whose wall is one patch.
    VolumeMesh          mesh;
    std::vector<NodeId> low, high;
    const NodeId        axisLow  = mesh.addNode({0.0, 0.0, 0.0});
    const NodeId        axisHigh = mesh.addNode({0.0, 0.0, 1.0});
    for (int k = 0; k < 8; ++k)
    {
        const double angle = 0.785398163397448 * k;
        low.push_back(mesh.addNode({std::cos(angle), std::sin(angle), 0.0}));
        high.push_back(mesh.addNode({std::cos(angle), std::sin(angle), 1.0}));
    }
    const int                             wall = mesh.addPatch("wall"), end = mesh.addPatch("end");
    std::map<VolumeMesh::FaceKey, int>    patches;
    for (std::size_t k = 0; k < 8; ++k)
    {
        const std::size_t next = (k + 1) % 8;
        const std::vector<NodeId> prism{axisLow, low[k], low[next], axisHigh, high[k], high[next]};
        mesh.addCell(prism);
        patches[VolumeMesh::keyOf(std::vector{low[k], low[next], high[next], high[k]})] = wall;
        patches[VolumeMesh::keyOf(std::vector{axisLow, low[k], low[next]})]             = end;
        patches[VolumeMesh::keyOf(std::vector{axisHigh, high[k], high[next]})]          = end;
    }
    mesh.buildConnectivity(patches);
    const VolumeSurface surface(mesh);
    EXPECT_EQ(surface.find("wall")->kind, VolumeSurface::Kind::SHELL);
    EXPECT_EQ(surface.find("end")->kind, VolumeSurface::Kind::FLAT);
}
