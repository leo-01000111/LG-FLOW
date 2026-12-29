#include "mesh/DrawingMesher.hpp"
#include "mesh/FineRegion.hpp"
#include "mesh/ShapeMesher.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <sstream>
#include <string>

namespace
{
Drawing draw(const std::string& text)
{
    std::istringstream in(text);
    return Drawing::read(in);
}

std::string complaint(const std::string& text)
{
    try
    {
        (void)draw(text);
    }
    catch (const std::invalid_argument& e)
    {
        return e.what();
    }
    return {};
}

double area(const UnstructuredMesh& mesh)
{
    double sum = 0.0;
    for (int c = 0; c < mesh.numCells(); ++c)
        sum += mesh.cell(CellId{c}).volume;
    return sum;
}

constexpr const char* BOX = "unit 0.01\noutline\nfrom 0 0\nline 200 0 floor\nline 200 200 outlet\n"
                            "line 0 200 lid # a comment\nline 0 0 inlet\n";
}  // namespace

TEST(Drawing, Read_LinesArcsAndRepeats_GivesClosedLoopsInMetres)
{
    const Drawing d = draw(std::string(BOX)
                           + "hole\nfrom 150 100\narc 100 100 180 wall\nline 150 100 wall\n"
                             "circle 100 40 10 pipe\nrepeat 4 100 100\n");
    ASSERT_EQ(d.outline().size(), 4U);
    EXPECT_EQ(d.outline()[1].patch, "outlet");
    EXPECT_NEAR((d.outline()[1].end - Eigen::Vector2d(2.0, 2.0)).norm(), 0.0, 1e-12);
    ASSERT_EQ(d.holes().size(), 5U);
    EXPECT_NEAR((d.holes()[0][0].end - Eigen::Vector2d(0.5, 1.0)).norm(), 0.0, 1e-12);
    // The second pipe is a quarter turn on.
    EXPECT_NEAR((d.holes()[2][0].centre - Eigen::Vector2d(1.6, 1.0)).norm(), 0.0, 1e-12);
}

TEST(Drawing, Read_Mistakes_NamesTheLine)
{
    EXPECT_NE(complaint("outline\nfrom 0 0\nline 1 0 a\nline 1 1 a\n").find("not closed"),
              std::string::npos);
    EXPECT_NE(complaint("outline\nfrom 0 0\nline 1 zero a\n").find("line 3"), std::string::npos);
    EXPECT_NE(complaint("outline\nfrom 0 0\nline 1 0\n").find("name"), std::string::npos);
    EXPECT_NE(complaint("outline\nSystemCall \"dir\";\n").find("unknown word"), std::string::npos);
    EXPECT_NE(complaint("circle 0 0 1 a\n").find("no outline"), std::string::npos);
    EXPECT_NE(complaint(std::string(BOX) + "repeat 3 0 0\n").find("no hole"), std::string::npos);
    EXPECT_NE(complaint(std::string(BOX) + "circle 0 0 1 a b\n").find("'b'"), std::string::npos);
}

TEST(DrawingMesher, Mesh_BladesInARotor_FollowsTheCirclesAndKeepsTheArea)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    const Drawing d = draw(std::string(BOX)
                           + "circle 100 100 10 hub\nhole\nfrom 98 130\nline 102 130 blade\n"
                             "line 102 150 blade\nline 98 150 blade\nline 98 130 blade\n"
                             "repeat 5 100 100\n");
    for (const double wallCell : {0.0, 0.002})
    {
        Config c;
        c.set("mesh.cell", 0.1);
        c.set("mesh.wall_cell", wallCell);
        c.set("bc.inlet.type", "INLET");
        c.set("bc.outlet.type", "OUTLET");
        c.set("rotor.speed", 5.0);
        c.set("rotor.x", 1.0);
        c.set("rotor.y", 1.0);
        c.set("rotor.radius", 0.7);
        c.set("rotor.inner_radius", 0.2);
        c.set("rotor.cell", 0.05);
        const UnstructuredMesh mesh = drawingMesh(d, c);
        // 5 blades of 0.04 x 0.2 and a hub with polygon sides.
        EXPECT_NEAR(area(mesh), 4.0 - 5 * 0.008 - std::numbers::pi * 0.01, 2e-3);
        // Every edge between a cell in the zone and one outside lies on a circle.
        int onCircle = 0;
        const auto zone = [](const Eigen::Vector2d& x) {
            const double r = (x - Eigen::Vector2d(1.0, 1.0)).norm();
            return r < 0.7 && r > 0.2;
        };
        for (int f = 0; f < mesh.numInteriorFaces(); ++f)
        {
            const auto& face = mesh.face(FaceId{f});
            if (zone(mesh.cell(face.owner).centre) == zone(mesh.cell(face.neighbour).centre))
                continue;
            ++onCircle;
            for (const NodeId n : face.nodes)
            {
                const double r = (mesh.position(n) - Eigen::Vector2d(1.0, 1.0)).norm();
                EXPECT_LT(std::min(std::abs(r - 0.7), std::abs(r - 0.2)), 1e-9);
            }
        }
        EXPECT_GT(onCircle, 100);
        double thinnest = 1.0;
        for (int f = mesh.numInteriorFaces(); f < mesh.numFaces(); ++f)
        {
            const auto& face = mesh.face(FaceId{f});
            ASSERT_GE(face.patchId, 0);
            if (mesh.patchName(face.patchId) == "blade")
                thinnest = std::min(thinnest,
                                    (mesh.cell(face.owner).centre - face.centre).dot(-face.normal));
        }
        if (wallCell > 0.0)
        {
            EXPECT_NEAR(thinnest, 0.5 * wallCell, 0.05 * wallCell);
        }
        for (const char* patch : {"floor", "outlet", "lid", "inlet", "hub", "blade"})
        {
            bool found = false;
            for (int p = 0; p < mesh.numPatches(); ++p)
                found = found || (mesh.patchName(p) == patch && !mesh.patchFaces(p).empty());
            EXPECT_TRUE(found) << patch;
        }
    }
}

TEST(DrawingMesher, Mesh_FinerSide_HasItsSizeAndGrowsAway)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    const Drawing d = draw(std::string(BOX) + "circle 100 100 20 pipe\n");
    Config        c;
    c.set("mesh.cell", 0.1);
    const double before = expectedCells(d, c);
    c.set("mesh.cell.pipe", 0.02);
    c.set("mesh.cell.lid", 0.5);  // coarser than elsewhere, which has no effect
    const UnstructuredMesh mesh = drawingMesh(d, c);
    const auto             edge = [&](const std::string& patch) {
        double sum = 0.0;
        int    count = 0;
        for (int f = mesh.numInteriorFaces(); f < mesh.numFaces(); ++f)
            if (const auto& face = mesh.face(FaceId{f}); mesh.patchName(face.patchId) == patch)
            {
                sum += (mesh.position(face.nodes[1]) - mesh.position(face.nodes[0])).norm();
                ++count;
            }
        return sum / count;
    };
    EXPECT_NEAR(edge("pipe"), 0.02, 0.002);
    EXPECT_NEAR(edge("lid"), 0.1, 0.01);
    EXPECT_GT(expectedCells(d, c), 1.5 * before);
    EXPECT_NEAR(expectedCells(d, c), mesh.numCells(), 0.3 * mesh.numCells());
    c.set("mesh.cell.pipe", -1.0);
    EXPECT_THROW((void)drawingMesh(d, c), std::invalid_argument);
}

TEST(FineRegion, Read_BoxAndCircle_GiveDistancesAndRefuseNonsense)
{
    const Eigen::AlignedBox2d box(Eigen::Vector2d(-1.0, 0.0), Eigen::Vector2d(5.0, 2.0));
    Config                    c;
    EXPECT_TRUE(FineRegion::read(c, box, 0.4).empty());
    c.set("mesh.region.1.shape", std::string("box"));
    c.set("mesh.region.1.x", 1.0);
    c.set("mesh.region.1.y", 0.0);
    c.set("mesh.region.1.width", 2.0);
    c.set("mesh.region.2.shape", std::string("none"));
    c.set("mesh.region.3.shape", std::string("circle"));
    c.set("mesh.region.3.x", 0.0);
    c.set("mesh.region.3.y", 2.0);
    c.set("mesh.region.3.radius", 0.5);
    c.set("mesh.region.3.cell", 0.2);
    const std::vector<FineRegion> regions = FineRegion::read(c, box, 0.4);
    ASSERT_EQ(regions.size(), 2U);
    EXPECT_NEAR(regions[0].distance({0.5, 0.4}), 0.0, 1e-12);
    EXPECT_NEAR(regions[0].distance({5.0, 4.5}), 5.0, 1e-12);
    EXPECT_NEAR(regions[1].distance({0.0, 0.0}), 1.5, 1e-12);
    // What is left out follows from the domain and its cells.
    EXPECT_NEAR(regions[0].half.y(), 0.5, 1e-12);
    EXPECT_NEAR(regions[0].cell, 0.2, 1e-12);
    c.set("mesh.region.3.radius", 0.0);
    EXPECT_THROW((void)FineRegion::read(c, box, 0.4), std::invalid_argument);
    c.set("mesh.region.3.shape", std::string("star"));
    EXPECT_THROW((void)FineRegion::read(c, box, 0.4), std::invalid_argument);
}

TEST(DrawingMesher, Mesh_Regions_HaveTheirSizeAndTheCellsAreCounted)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    const Drawing d = draw(std::string(BOX) + "circle 100 100 20 pipe\n");
    Config        c;
    c.set("mesh.cell", 0.1);
    // A wake that reaches out of the domain, a circle that overlaps it, and one that is too coarse.
    c.set("mesh.region.1.shape", std::string("box"));
    c.set("mesh.region.1.x", 1.75);
    c.set("mesh.region.1.y", 1.0);
    c.set("mesh.region.1.width", 1.0);
    c.set("mesh.region.1.height", 0.4);
    c.set("mesh.region.1.cell", 0.02);
    c.set("mesh.region.2.shape", std::string("circle"));
    c.set("mesh.region.2.x", 1.2);
    c.set("mesh.region.2.y", 1.0);
    c.set("mesh.region.2.radius", 0.3);
    c.set("mesh.region.2.cell", 0.04);
    c.set("mesh.region.3.shape", std::string("circle"));
    c.set("mesh.region.3.radius", 0.5);
    c.set("mesh.region.3.cell", 0.3);
    const UnstructuredMesh mesh = drawingMesh(d, c);
    // Side of a triangle with the mean area of the cells in a part of the domain.
    const auto sideIn = [&](const auto& within) {
        double sum   = 0.0;
        int    count = 0;
        for (int k = 0; k < mesh.numCells(); ++k)
            if (const auto& cell = mesh.cell(CellId{k}); within(cell.centre))
            {
                sum += cell.volume;
                ++count;
            }
        return std::sqrt(sum / count / (0.25 * std::sqrt(3.0)));
    };
    using Eigen::Vector2d;
    EXPECT_NEAR(sideIn([](const Vector2d& p) { return p.x() > 1.35 && std::abs(p.y() - 1.0) < 0.15; }),
                0.02, 0.003);
    EXPECT_NEAR(sideIn([](const Vector2d& p) { return p.x() > 0.95 && p.x() < 1.05
                                                      && std::abs(p.y() - 1.0) < 0.3; }),
                0.04, 0.008);
    EXPECT_NEAR(sideIn([](const Vector2d& p) { return p.x() < 0.4 && p.y() < 0.4; }), 0.1, 0.015);
    EXPECT_NEAR(expectedCells(d, c), mesh.numCells(), 0.15 * mesh.numCells());
    // A region with cells far too small is refused before Gmsh begins.
    c.set("mesh.region.2.radius", 1e-3);
    c.set("mesh.region.2.cell", 1e-7);
    c.set("mesh.region.2.x", 0.5);
    EXPECT_THROW((void)drawingMesh(d, c), std::invalid_argument);
}

TEST(DrawingMesher, Mesh_HoleAcrossTheRotorEdge_Throws)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    Config c;
    c.set("rotor.speed", 5.0);
    c.set("rotor.x", 1.0);
    c.set("rotor.y", 1.0);
    c.set("rotor.radius", 0.5);
    EXPECT_THROW((void)drawingMesh(draw(std::string(BOX) + "circle 150 100 10 pipe\n"), c),
                 std::invalid_argument);
}

TEST(DrawingMesher, Mesh_ThinCellsAtAStep_WorksForManySizes)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    // For some of these sizes the thin cells of the two walls at the edge cross on the first try.
    const Drawing d = draw("outline\nfrom -0.05 0\nline 0.4 0 axis\nline 0.4 0.0762 outlet\n"
                           "line 0 0.0762 pipe\nline 0 0.0394 step\nline -0.05 0.0394 entry\n"
                           "line -0.05 0 inlet\n");
    for (const double cell : {0.0034, 0.0045, 0.006, 0.008})
        for (const double first : {2e-5, 3.3e-5, 7e-5})
        {
            Config c;
            c.set("mesh.cell", cell);
            c.set("mesh.wall_cell", first);
            for (const char* wall : {"pipe", "step", "entry"})
                c.set(std::string("bc.") + wall + ".type", std::string("WALL"));
            double found = 0.0;
            ASSERT_NO_THROW(found = area(drawingMesh(d, c))) << cell << " " << first;
            EXPECT_NEAR(found, 0.4 * 0.0762 + 0.05 * 0.0394, 1e-6) << cell << " " << first;
        }
}
