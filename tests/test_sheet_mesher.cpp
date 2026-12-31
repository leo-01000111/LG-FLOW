#include "mesh/SheetMesher.hpp"
#include "mesh/ShapeMesher.hpp"
#include "solver/UnstructuredNavierStokesSolver.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <set>
#include <string>

namespace
{
/// Writes a drawing for the test that is running and returns its path.
std::string drawingFile(const std::string& name, const std::string& text)
{
    const std::filesystem::path path =
        std::filesystem::temp_directory_path()
        / (std::string("lgflow_sheet_") + ::testing::UnitTest::GetInstance()->current_test_info()->name()
           + "_" + name + ".draw");
    std::ofstream(path) << text;
    return path.string();
}

Config box()
{
    Config c;
    for (const char* key : {"mesh.Lx", "mesh.Ly", "mesh.Lz"})
        c.set(key, 1.0);
    for (const char* key : {"mesh.Nx", "mesh.Ny", "mesh.Nz"})
        c.set(key, 6);
    return c;
}

std::string rectangle(double w, double h)
{
    const std::string x = std::to_string(w), y = std::to_string(h);
    return "outline\nfrom 0 0\nline " + x + " 0 e\nline " + x + " " + y + " e\nline 0 " + y
           + " e\nline 0 0 e\n";
}

double volume(const VolumeMesh& mesh)
{
    double sum = 0.0;
    for (int c = 0; c < mesh.numCells(); ++c)
        sum += mesh.cell(CellId{c}).volume;
    return sum;
}

double area(const VolumeMesh& mesh, const std::string& patch)
{
    double sum = 0.0;
    for (const FaceId f : mesh.patchFaces(patch))
        sum += mesh.face(f).area;
    return sum;
}

/// The least number of cells that share a node with a cell and lie across a wall at y = 0.5.
int cellsAcross(const VolumeMesh& mesh, const Eigen::Vector3d& low, const Eigen::Vector3d& high)
{
    std::set<int> above, below;
    for (const FaceId f : mesh.patchFaces("wing"))
        for (const NodeId n : mesh.face(f).nodes)
        {
            const Eigen::Vector3d& p = mesh.position(n);
            if (((p - low).array() > 1e-6).all() && ((high - p).array() > 1e-6).all())
                (mesh.face(f).normal.y() > 0.0 ? below : above).insert(toInt(n));
        }
    int shared = 0;
    for (const int n : above)
        shared += below.contains(n) ? 1 : 0;
    EXPECT_FALSE(above.empty());
    return shared;
}
}  // namespace

TEST(SheetMesher, Mesh_WallInTheMiddle_HasTwoSidesThatShareOnlyTheirRim)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    Config c = box();
    c.set("sheet.1.file", drawingFile("wing", rectangle(0.4, 0.5)));
    c.set("sheet.1.name", std::string("wing"));
    c.set("sheet.1.plane", std::string("xz"));
    c.set("sheet.1.x", 0.3);
    c.set("sheet.1.y", 0.5);
    c.set("sheet.1.cell", 0.05);
    const VolumeMesh mesh = sheetMesh(c);  // one edge lies on the side `back`
    EXPECT_NEAR(volume(mesh), 1.0, 1e-9);
    EXPECT_NEAR(area(mesh, "wing"), 2 * 0.4 * 0.5, 1e-9);
    EXPECT_NEAR(area(mesh, "back"), 1.0, 1e-9);
    // On the side `back` the two are apart as well.
    EXPECT_EQ(cellsAcross(mesh, {0.3, 0.0, -1.0}, {0.7, 1.0, 0.5}), 0);
    Eigen::Vector3d total = Eigen::Vector3d::Zero();
    for (const FaceId f : mesh.patchFaces("wing"))
        total += mesh.face(f).area * mesh.face(f).normal;
    EXPECT_NEAR(total.norm(), 0.0, 1e-12);
}

TEST(SheetMesher, Mesh_FanThroughAWall_KeepsItsFacesInTheFluid)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    Config c = box();
    c.set("sheet.1.file", drawingFile("wing", "outline\nfrom -0.3 0\nline 0.2 0 e\n"
                                              "line 0.2 0.3 e\nline -0.3 0 e\n"));
    c.set("sheet.1.name", std::string("wing"));
    c.set("sheet.1.plane", std::string("xz"));
    c.set("sheet.2.file", drawingFile("fan", "outline\nfrom 0 -0.1\narc 0 0 180 e\nline 0 0 e\nline 0 -0.1 e\n"));
    c.set("sheet.2.name", std::string("fan"));
    c.set("sheet.2.plane", std::string("yz"));
    c.set("bc.fan.type", std::string("fan"));
    for (const char* k : {"1", "2"})
    {
        const std::string sheet = std::string("sheet.") + k;
        c.set(sheet + ".x", 0.5);
        c.set(sheet + ".y", 0.5);
        c.set(sheet + ".angle", -30.0);
        c.set(sheet + ".cell", 0.03);
    }
    // The disc is drawn with its straight edge up; half of it would leave the box.
    EXPECT_THROW((void)sheetMesh(c), std::invalid_argument);
    c.set("sheet.2.file", drawingFile("fan", "outline\nfrom 0.1 0\narc 0 0 180 e\nline 0.1 0 e\n"));
    const VolumeMesh mesh = sheetMesh(c);
    EXPECT_NEAR(volume(mesh), 1.0, 1e-9);
    EXPECT_NEAR(area(mesh, "wing"), 2 * 0.5 * 0.5 * 0.3, 1e-9);
    EXPECT_TRUE(mesh.patchFaces("fan").empty());
    double found = 0.0;
    for (int f = 0; f < mesh.numInteriorFaces(); ++f)
        if (const VolumeFace& face = mesh.face(FaceId{f}); face.patchId >= 0)
        {
            ASSERT_EQ(mesh.patchName(face.patchId), "fan");
            const std::optional<Eigen::Vector3d> across = mesh.passage(face.patchId);
            ASSERT_TRUE(across.has_value());
            EXPECT_NEAR(std::abs(across->dot(face.normal)), 1.0, 1e-9);
            EXPECT_NEAR(across->x(), std::cos(std::numbers::pi / 6.0), 1e-12);
            found += face.area;
        }
    EXPECT_NEAR(found, 0.5 * std::numbers::pi * 0.01, 5e-4);
}

TEST(SheetMesher, Mesh_Regions_AreFiner)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    Config c = box();
    c.set("sheet.1.file", drawingFile("plate", rectangle(0.2, 0.2)));
    c.set("sheet.1.x", 0.1);
    c.set("sheet.1.y", 0.1);
    c.set("sheet.1.z", 0.1);
    c.set("mesh.region.1.shape", std::string("sphere"));
    c.set("mesh.region.1.radius", 0.2);
    c.set("mesh.region.1.cell", 0.04);
    const VolumeMesh mesh = sheetMesh(c);
    double           sum  = 0.0;
    int              count = 0;
    for (int k = 0; k < mesh.numCells(); ++k)
        if (const VolumeCell& cell = mesh.cell(CellId{k});
            (cell.centre - Eigen::Vector3d(0.5, 0.5, 0.5)).norm() < 0.17)
        {
            sum += cell.volume;
            ++count;
        }
    // The cells of Gmsh are a little larger than asked for; the normal size is 0.17.
    EXPECT_NEAR(std::cbrt(sum / count / 0.118), 0.045, 0.01);
    c.set("mesh.region.1.cell", 1e-4);
    EXPECT_THROW((void)sheetMesh(c), std::invalid_argument);
}

TEST(SheetMesher, Mesh_Nonsense_Throws)
{
    Config c = box();
    c.set("sheet.1.file", drawingFile("plate", rectangle(0.2, 0.2)));
    EXPECT_THROW((void)sheetMesh(c), std::invalid_argument);  // on the side `back`
    c.set("sheet.1.z", 0.5);
    c.set("sheet.2.file", drawingFile("other", rectangle(0.1, 0.1)));
    c.set("sheet.2.z", 0.5);
    c.set("sheet.2.x", 0.05);
    c.set("sheet.2.y", 0.05);
    EXPECT_THROW((void)sheetMesh(c), std::invalid_argument);  // one within the other
    c.set("sheet.2.x", 0.95);
    EXPECT_THROW((void)sheetMesh(c), std::invalid_argument);  // leaves the box
    c.set("sheet.2.x", 0.5);
    c.set("sheet.2.name", std::string("sheet1"));
    EXPECT_THROW((void)sheetMesh(c), std::invalid_argument);
}

TEST(SheetMesher, Mesh_WallCell_PutsThinCellsOnBothSidesAndFillsTheBox)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    // Half a wing on the side z = 0 with a fan through it, and a wall that meets it from below.
    constexpr double FIRST = 1e-4;
    Config           c     = box();
    c.set("mesh.wall_cell", FIRST);
    const auto sheet = [&](const std::string& k, const std::string& name, const std::string& plane,
                           const std::string& file, double x, double y, double z) {
        c.set("sheet." + k + ".file", file);
        c.set("sheet." + k + ".name", name);
        c.set("sheet." + k + ".plane", plane);
        c.set("sheet." + k + ".x", x);
        c.set("sheet." + k + ".y", y);
        c.set("sheet." + k + ".z", z);
        c.set("sheet." + k + ".cell", 0.05);
    };
    sheet("1", "wing", "xz", drawingFile("wing", rectangle(0.4, 0.5)), 0.3, 0.5, 0.0);
    sheet("2", "fan", "yz", drawingFile("fan", rectangle(0.2, 0.2)), 0.5, 0.4, 0.0);
    sheet("3", "strut", "xy", drawingFile("strut", rectangle(0.2, 0.2)), 0.4, 0.3, 0.35);
    c.set("bc.fan.type", std::string("FAN"));
    const VolumeMesh mesh = sheetMesh(c);

    EXPECT_NEAR(volume(mesh), 1.0, 1e-9);
    EXPECT_NEAR(area(mesh, "wing"), 0.4, 1e-9);
    EXPECT_NEAR(area(mesh, "strut"), 0.08, 1e-9);
    for (const char* side : {"left", "right", "bottom", "top", "back", "front"})
        EXPECT_NEAR(area(mesh, side), 1.0, 1e-9) << side;
    double through = 0.0;
    int    fan     = -1;
    for (int p = 0; p < mesh.numPatches(); ++p)
        fan = mesh.patchName(p) == "fan" ? p : fan;
    for (int f = 0; f < mesh.numInteriorFaces(); ++f)
        through += mesh.face(FaceId{f}).patchId == fan ? mesh.face(FaceId{f}).area : 0.0;
    EXPECT_NEAR(through, 0.04, 1e-9);

    double thin = 0.0;
    for (const FaceId id : mesh.patchFaces("wing"))
    {
        const VolumeFace& face   = mesh.face(id);
        const VolumeCell& cell   = mesh.cell(face.owner);
        const double      height = cell.volume / face.area;
        EXPECT_EQ(cell.nodes.size(), 6u);
        thin += height < 1.5 * FIRST ? face.area : 0.0;
    }
    EXPECT_GT(thin, 0.99 * 0.4);
}

TEST(SheetMesher, Mesh_SolidInTheSameBox_IsLeftOutAndGetsThinCells)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    // A tetrahedron with legs of 0.2 m behind a wing with a fan.
    const std::filesystem::path stl = std::filesystem::temp_directory_path() / "lgflow_sheet_solid.stl";
    std::ofstream(stl) << "solid t\n"
                          "facet normal 0 0 0\nouter loop\nvertex 0 0 0\nvertex 0 1 0\nvertex 1 0 0\nendloop\nendfacet\n"
                          "facet normal 0 0 0\nouter loop\nvertex 0 0 0\nvertex 1 0 0\nvertex 0 0 1\nendloop\nendfacet\n"
                          "facet normal 0 0 0\nouter loop\nvertex 0 0 0\nvertex 0 0 1\nvertex 0 1 0\nendloop\nendfacet\n"
                          "facet normal 0 0 0\nouter loop\nvertex 1 0 0\nvertex 0 1 0\nvertex 0 0 1\nendloop\nendfacet\n"
                          "endsolid t\n";
    Config c = box();
    c.set("shape.type", std::string("stl"));
    c.set("shape.file", stl.string());
    c.set("shape.scale", 0.2);
    c.set("shape.x", 0.75);
    c.set("sheet.1.file", drawingFile("wing", rectangle(0.3, 0.4)));
    c.set("sheet.1.name", std::string("wing"));
    c.set("sheet.1.plane", std::string("xz"));
    c.set("sheet.1.x", 0.2);
    c.set("sheet.1.y", 0.5);
    c.set("sheet.1.z", 0.3);
    c.set("sheet.1.cell", 0.05);
    c.set("sheet.2.file", drawingFile("fan", rectangle(0.2, 0.2)));
    c.set("sheet.2.name", std::string("fan"));
    c.set("sheet.2.plane", std::string("yz"));
    c.set("sheet.2.x", 0.3);
    c.set("sheet.2.y", 0.4);
    c.set("sheet.2.z", 0.4);
    c.set("sheet.2.cell", 0.05);
    c.set("bc.fan.type", std::string("FAN"));
    const double solid = std::pow(0.2, 3) / 6.0;
    for (const double first : {0.0, 1e-4})
    {
        c.set("mesh.wall_cell", first);
        const VolumeMesh mesh = sheetMesh(c);
        EXPECT_NEAR(volume(mesh), 1.0 - solid, 0.01 * solid);
        EXPECT_NEAR(area(mesh, "wing"), 0.24, 1e-9);
        EXPECT_NEAR(area(mesh, "shape"), (1.5 + std::sqrt(0.75)) * 0.04, 1e-3);
        for (int p = 0; p < mesh.numPatches(); ++p)
            EXPECT_EQ(mesh.passage(p).has_value(), mesh.patchName(p) == "fan");
        if (first > 0.0)
        {
            for (const char* wall : {"wing", "shape"})
                for (const FaceId id : mesh.patchFaces(wall))
                    EXPECT_EQ(mesh.cell(mesh.face(id).owner).nodes.size(), 6u) << wall;
        }
    }

    // A side of the box gets them too, also where the wing touches it.
    c.set("bc.front.type", std::string("WALL"));
    c.set("sheet.1.z", 0.6);
    const VolumeMesh touching = sheetMesh(c);
    EXPECT_NEAR(volume(touching), 1.0 - solid, 0.01 * solid);
    EXPECT_NEAR(area(touching, "front"), 1.0, 1e-9);
    for (const FaceId id : touching.patchFaces("front"))
        EXPECT_EQ(touching.cell(touching.face(id).owner).nodes.size(), 6u);

    c.set("sheet.1.z", 0.3);
    c.set("shape.x", 0.5);  // now they meet
    EXPECT_THROW((void)sheetMesh(c), std::invalid_argument);
    c.set("shape.scale", 0.9);  // or one is inside the other
    c.set("sheet.1.cell", 0.02);
    EXPECT_THROW((void)sheetMesh(c), std::invalid_argument);
}

TEST(SheetMesher, Run_PlateWithVeryThinCells_HasTheDragOfTheory)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    // A plate of 1 m along the flow, from side to side, at Re = 1000.
    Config c;
    c.set("mesh.Lx", 8.0);
    c.set("mesh.Ly", 6.0);
    c.set("mesh.Lz", 0.2);
    c.set("mesh.Nx", 16);
    c.set("mesh.Ny", 12);
    c.set("mesh.Nz", 1);
    c.set("sheet.1.file", drawingFile("plate", rectangle(1.0, 0.2)));
    c.set("sheet.1.name", std::string("plate"));
    c.set("sheet.1.plane", std::string("xz"));
    c.set("sheet.1.x", 3.0);
    c.set("sheet.1.y", 3.0);
    c.set("sheet.1.cell", 0.1);  // diverged when skewness corrections had no limit
    c.set("mesh.wall_cell", 2e-5);
    c.set("mesh.dimensions", 3);
    c.set("solver.rho", 1.0);
    c.set("solver.nu", 1e-3);
    c.set("solver.convection_scheme", std::string("linear_upwind"));
    c.set("solver.tolerance", 1e-5);
    c.set("solver.tolerance_continuity", 1e-4);
    c.set("bc.left.type", std::string("INLET"));
    c.set("bc.left.value_x", 1.0);
    c.set("bc.right.type", std::string("OUTLET"));
    for (const char* side : {"top", "bottom", "front", "back"})
        c.set(std::string("bc.") + side + ".type", std::string("SYMMETRY"));
    VolumeNavierStokesSolver solver(c);
    solver.initialize();
    for (int i = 0; i < 1500 && !solver.isConverged(); ++i)
        solver.iterate();
    ASSERT_TRUE(solver.isConverged());
    // 1.328 / Re^(1/2) + 2.668 / Re^(7/8) for each side (Messiter 1970, SIAM J. Appl. Math. 18).
    const double theory = 0.2 * (1.328 / std::sqrt(1000.0) + 2.668 / std::pow(1000.0, 7.0 / 8.0));
    const WallForceIn<3> drag = solver.wallForces().at(0);
    EXPECT_NEAR(drag.pressure.x() + drag.viscous.x(), theory, 0.08 * theory);
}
