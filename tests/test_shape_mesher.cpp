#include "mesh/ShapeMesher.hpp"
#include "solver/UnstructuredNavierStokesSolver.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <string>

namespace
{
Config domain(const std::string& type)
{
    Config config;
    config.set("mesh.Lx", 2.0);
    config.set("mesh.Ly", 1.0);
    config.set("mesh.Nx", 20);
    config.set("mesh.Ny", 10);
    config.set("shape.type", type);
    config.set("shape.x", 0.6);
    config.set("shape.y", 0.5);
    config.set("shape.width", 0.2);
    config.set("shape.height", 0.1);
    return config;
}

double area(const UnstructuredMesh& mesh)
{
    double sum = 0.0;
    for (int c = 0; c < mesh.numCells(); ++c)
        sum += mesh.cell(CellId{c}).volume;
    return sum;
}
}  // namespace

TEST(ShapeMesher, HasShape_AbsentOrNone_IsFalse)
{
    EXPECT_FALSE(ShapeMesher::hasShape(Config()));
    EXPECT_FALSE(ShapeMesher::hasShape(domain("none")));
    EXPECT_TRUE(ShapeMesher::hasShape(domain("Circle")));
}

TEST(ShapeMesher, Outline_RotatedRectangle_IsPlacedAndCounterClockwise)
{
    Config config = domain("rectangle");
    config.set("shape.angle", 90.0);
    const auto points = ShapeMesher::outline(config);
    ASSERT_EQ(points.size(), 4u);
    EXPECT_NEAR(points[0].x(), 0.65, 1e-12);
    EXPECT_NEAR(points[0].y(), 0.4, 1e-12);
    EXPECT_NEAR(points[1].y(), 0.6, 1e-12);
}

TEST(ShapeMesher, Outline_InvalidShapes_Throw)
{
    EXPECT_THROW((void)ShapeMesher::outline(domain("star")), std::invalid_argument);
    Config outside = domain("circle");
    outside.set("shape.x", 0.05);
    EXPECT_THROW((void)ShapeMesher::outline(outside), std::invalid_argument);
    Config flat = domain("rectangle");
    flat.set("shape.height", 0.0);
    EXPECT_THROW((void)ShapeMesher::outline(flat), std::invalid_argument);
    EXPECT_THROW((void)ShapeMesher::outline(domain("outline")), std::invalid_argument);
}

TEST(ShapeMesher, Outline_File_IsReadScaledAndChecked)
{
    const auto path = std::filesystem::temp_directory_path() / "lgflow_outline.csv";
    Config config = domain("outline");
    config.set("shape.file", path.generic_string());
    config.set("shape.scale", 0.1);

    std::ofstream(path) << "x,y\n0,0\n0,1\n1,1  # clockwise\n1,0\n0,0\n";
    const auto points = ShapeMesher::outline(config);
    ASSERT_EQ(points.size(), 4u);
    EXPECT_NEAR(points[0].x(), 0.7, 1e-12);  // reversed: starts at (1, 0)
    EXPECT_NEAR(points[0].y(), 0.5, 1e-12);

    std::ofstream(path) << "0 0\n1 1\n1 0\n0 1\n";
    EXPECT_THROW((void)ShapeMesher::outline(config), std::invalid_argument);
    std::filesystem::remove(path);
}

TEST(ShapeMesher, Mesh_RectangleInACorner_IsAGridWithAStep)
{
    Config config = domain("rectangle");
    config.set("shape.x", 0.25);
    config.set("shape.y", 0.1);
    config.set("shape.width", 0.7);  // from -0.1 to 0.6, cut off at 0
    config.set("shape.height", 0.4);
    ASSERT_TRUE(ShapeMesher::touchesEdge(config));
    const auto corners = ShapeMesher::outline(config);
    EXPECT_NEAR(corners[0].norm(), 0.0, 1e-12);
    EXPECT_NEAR((corners[2] - Eigen::Vector2d(0.6, 0.3)).norm(), 0.0, 1e-12);

    const UnstructuredMesh mesh = ShapeMesher::mesh(config);
    EXPECT_EQ(mesh.numCells(), 20 * 10 - 6 * 3);
    EXPECT_NEAR(area(mesh), 2.0 - 0.18, 1e-12);
    const auto length = [&](const char* patch) {
        double sum = 0.0;
        for (FaceId f : mesh.patchFaces(patch))
            sum += mesh.face(f).area;
        return sum;
    };
    EXPECT_NEAR(length("left"), 0.7, 1e-12);
    EXPECT_NEAR(length("bottom"), 1.4, 1e-12);
    EXPECT_NEAR(length("right"), 1.0, 1e-12);
    EXPECT_NEAR(length("top"), 2.0, 1e-12);
    EXPECT_NEAR(length("shape"), 0.9, 1e-12);
}

TEST(ShapeMesher, Mesh_RibWithWallCell_HasThinCellsOnAllItsSides)
{
    Config config = domain("rectangle");
    config.set("shape.y", 0.05);  // from 0 to 0.1 on the bottom, 0.5 to 0.7 along it
    config.set("mesh.wall_cell", 0.002);
    config.set("mesh.Ny", 40);
    config.set("mesh.Nx", 80);
    config.set("bc.bottom.type", "WALL");
    const UnstructuredMesh mesh = ShapeMesher::mesh(config);
    EXPECT_NEAR(area(mesh), 2.0 - 0.02, 1e-12);
    for (const char* patch : {"shape", "bottom"})
        for (FaceId f : mesh.patchFaces(patch))
            EXPECT_NEAR(mesh.cell(mesh.face(f).owner).volume / mesh.face(f).area, 0.002, 1e-9);
}

TEST(ShapeMesher, Outline_RectangleAcrossTheDomain_Throws)
{
    Config config = domain("rectangle");
    config.set("shape.height", 1.0);
    EXPECT_THROW((void)ShapeMesher::outline(config), std::invalid_argument);
    config.set("shape.height", 0.5);
    config.set("shape.y", -0.3);
    EXPECT_THROW((void)ShapeMesher::outline(config), std::invalid_argument);
    config.set("shape.y", 0.2);
    config.set("shape.angle", 10.0);  // only a level one may touch
    EXPECT_THROW((void)ShapeMesher::outline(config), std::invalid_argument);
}

TEST(ShapeMesher, Mesh_EveryShape_LeavesTheShapeOut)
{
    if (!ShapeMesher::isAvailable())
    {
        EXPECT_THROW((void)ShapeMesher::mesh(domain("circle")), std::runtime_error);
        GTEST_SKIP() << "built without Gmsh";
    }
    const UnstructuredMesh round = ShapeMesher::mesh(domain("circle"));
    EXPECT_NEAR(area(round), 2.0 - std::numbers::pi * 0.01, 4e-4);
    EXPECT_NEAR(area(ShapeMesher::mesh(domain("rectangle"))), 2.0 - 0.02, 1e-10);
    double around = 0.0;
    for (FaceId f : round.patchFaces("shape"))
    {
        around += round.face(f).area;
        EXPECT_LT(round.face(f).area, 0.03);  // a quarter of the 0.1 m cells
    }
    EXPECT_NEAR(around, std::numbers::pi * 0.2, 2e-3);
    EXPECT_FALSE(round.patchFaces("left").empty());
}

TEST(ShapeMesher, Mesh_CircleInFlow_GivesDragAndNoLift)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    Config config = domain("circle");
    config.set("solver.nu", 0.01);
    for (const std::string side : {"top", "bottom"})
        config.set<std::string>("bc." + side + ".type", "SYMMETRY");
    config.set<std::string>("bc.left.type", "INLET");
    config.set("bc.left.value_x", 1.0);
    config.set<std::string>("bc.right.type", "OUTLET");
    config.set<std::string>("bc.shape.type", "WALL");
    UnstructuredNavierStokesSolver solver(config);
    solver.initialize();
    for (int k = 0; k < 1000 && !solver.isConverged(); ++k)
        solver.iterate();
    EXPECT_TRUE(solver.isConverged());
    const auto forces = solver.wallForces();
    ASSERT_EQ(forces.size(), 1u);
    EXPECT_EQ(forces[0].wall, "shape");
    EXPECT_GT(forces[0].total().x(), 0.0);
    EXPECT_NEAR(forces[0].total().y() / forces[0].total().x(), 0.0, 0.02);
}

TEST(ShapeMesher, Mesh_WallCell_PutsThinCellsAlongTheShape)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    for (const char* type : {"circle", "rectangle"})
    {
        Config config = domain(type);
        config.set("bc.bottom.type", "WALL");
        config.set("mesh.wall_cell", 1e-4);
        const UnstructuredMesh mesh = ShapeMesher::mesh(config);
        for (const char* patch : {"shape", "bottom"})
            for (FaceId f : mesh.patchFaces(patch))
            {
                const MeshFace& face = mesh.face(f);
                // The cell centre lies half a cell above the wall.
                const double height =
                    2.0 * (face.centre - mesh.cell(face.owner).centre).dot(face.normal);
                EXPECT_NEAR(height, 1e-4, 2e-5) << type << ' ' << patch;
            }
        double area = 0.0;
        for (int c = 0; c < mesh.numCells(); ++c)
            area += mesh.cell(CellId{c}).volume;
        const double hole = std::string(type) == "circle" ? std::numbers::pi * 0.01 : 0.02;
        EXPECT_NEAR(area, 2.0 - hole, 1e-3) << type;
    }
}
