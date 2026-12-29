#include "mesh/SheetMesher.hpp"
#include "mesh/ShapeMesher.hpp"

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
