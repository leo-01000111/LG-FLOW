#include "mesh/ShapeMesher.hpp"
#include "mesh/SolidMesher.hpp"
#include "mesh/WallLayers.hpp"
#include "solver/UnstructuredNavierStokesSolver.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <numbers>
#include <string>
#include <vector>

namespace
{
const std::string DOUGHNUT = std::string(LGFLOW_SOURCE_DIR) + "/cases/doughnut/doughnut.stl";

/// A text STL file of a box from the origin, which is removed again.
class BoxFile
{
public:
    /// @param inwards All triangles face the wrong way. @param triangles Fewer than 12 leave holes.
    explicit BoxFile(const std::string& name, bool inwards = false, int triangles = 12)
        : m_path(std::filesystem::temp_directory_path() / ("lgflow_" + name + ".stl"))
    {
        constexpr int CORNERS[12][3] = {{0, 2, 3}, {0, 3, 1}, {4, 5, 7}, {4, 7, 6},
                                        {0, 1, 5}, {0, 5, 4}, {2, 6, 7}, {2, 7, 3},
                                        {0, 4, 6}, {0, 6, 2}, {1, 3, 7}, {1, 7, 5}};
        std::ofstream out(m_path);
        out << "solid box\n";
        for (int t = 0; t < triangles; ++t)
        {
            out << "facet normal 0 0 0\nouter loop\n";
            for (int k = 0; k < 3; ++k)
            {
                const int c = CORNERS[t][inwards ? 2 - k : k];
                out << "vertex " << (c & 1) * 2.0 << ' ' << (c >> 1 & 1) << ' ' << (c >> 2) * 0.5
                    << '\n';
            }
            out << "endloop\nendfacet\n";
        }
        out << "endsolid box\n";
    }
    ~BoxFile()
    {
        std::error_code ignored;
        std::filesystem::remove(m_path, ignored);
    }
    BoxFile(const BoxFile&)            = delete;
    BoxFile& operator=(const BoxFile&) = delete;

    [[nodiscard]] std::string path() const { return m_path.string(); }

private:
    std::filesystem::path m_path;
};

Config domain(const std::string& file)
{
    Config config;
    config.set("mesh.dimensions", 3);
    config.set("mesh.Lx", 6.0);
    config.set("mesh.Ly", 4.0);
    config.set("mesh.Lz", 4.0);
    config.set("mesh.Nx", 6);
    config.set("mesh.Ny", 4);
    config.set("mesh.Nz", 4);
    config.set("shape.type", std::string("stl"));
    config.set("shape.file", file);
    config.set("shape.refinement", 3.0);
    return config;
}

/// Checks that the cells fill the domain around the solid. @return Area of the shape.
double checkMesh(const Config& config, double solidVolume, double tolerance)
{
    const VolumeMesh mesh   = SolidMesher::mesh(config);
    double           volume = 0.0, area = 0.0;
    for (int c = 0; c < mesh.numCells(); ++c)
    {
        EXPECT_GT(mesh.cell(CellId{c}).volume, 0.0);
        volume += mesh.cell(CellId{c}).volume;
    }
    EXPECT_NEAR(volume, 6.0 * 4.0 * 4.0 - solidVolume, tolerance);
    EXPECT_EQ(mesh.numPatches(), 7);
    for (int p = 0; p < mesh.numPatches(); ++p)
    {
        EXPECT_FALSE(mesh.patchFaces(p).empty()) << mesh.patchName(p);
        if (mesh.patchName(p) == "shape")
            for (const FaceId id : mesh.patchFaces(p))
                area += mesh.face(id).area;
    }
    for (int f = mesh.numInteriorFaces(); f < mesh.numFaces(); ++f)
        EXPECT_GE(mesh.face(FaceId{f}).patchId, 0);
    return area;
}
}  // namespace

TEST(SolidSurface, ReadStl_TextBox_JoinsTheCorners)
{
    const BoxFile      file("text");
    const SolidSurface solid = readStl(file.path());
    EXPECT_EQ(solid.points.size(), 8u);
    EXPECT_EQ(solid.triangles.size(), 12u);
    EXPECT_NEAR(solid.volume(), 1.0, 1e-12);
    EXPECT_NEAR(solid.bounds()[1].x(), 2.0, 1e-12);
}

TEST(SolidSurface, ReadStl_TrianglesFacingInwards_AreTurned)
{
    const BoxFile file("inwards", true);
    EXPECT_NEAR(readStl(file.path()).volume(), 1.0, 1e-12);
}

TEST(SolidSurface, ReadStl_BinaryDoughnut_IsClosed)
{
    const SolidSurface solid = readStl(DOUGHNUT);
    EXPECT_EQ(solid.triangles.size(), 2304u);
    EXPECT_EQ(solid.points.size(), 1152u);  // as many corners as a surface with one hole has
    // Slightly less than the round one, 2 pi^2 R r^2.
    const double round = 2.0 * std::pow(std::numbers::pi, 2) * 500.0 * 180.0 * 180.0;
    EXPECT_NEAR(solid.volume() / round, 1.0, 0.02);
}

TEST(SolidSurface, ReadStl_UnusableFiles_Throw)
{
    EXPECT_THROW((void)readStl("no_such_file.stl"), std::invalid_argument);
    EXPECT_THROW((void)readStl(std::string(LGFLOW_SOURCE_DIR) + "/LICENSE"),
                 std::invalid_argument);
    const BoxFile hole("hole", false, 11);
    try
    {
        (void)readStl(hole.path());
        FAIL() << "a box with a hole was accepted";
    }
    catch (const std::invalid_argument& e)
    {
        EXPECT_NE(std::string(e.what()).find("3 edges"), std::string::npos) << e.what();
    }
}

TEST(SolidMesher, Surface_ScaledAndTurned_StandsWhereAsked)
{
    const BoxFile file("turned");
    Config        config = domain(file.path());
    config.set("shape.scale", 0.5);
    config.set("shape.x", 2.0);
    config.set("shape.angle", 90.0);
    const auto [low, high] = SolidMesher::surface(config).bounds();
    EXPECT_NEAR((0.5 * (low + high) - Eigen::Vector3d(2.0, 2.0, 2.0)).norm(), 0.0, 1e-12);
    EXPECT_NEAR((high - low - Eigen::Vector3d(0.5, 1.0, 0.25)).norm(), 0.0, 1e-12);

    config.set("shape.angle_x", 90.0);  // first about x, then about z
    const auto [low2, high2] = SolidMesher::surface(config).bounds();
    EXPECT_NEAR((high2 - low2 - Eigen::Vector3d(0.25, 1.0, 0.5)).norm(), 0.0, 1e-12);
}

TEST(SolidMesher, Surface_TouchingTheSides_Throws)
{
    const BoxFile file("touching");
    Config        config = domain(file.path());
    config.set("shape.x", 1.0);
    EXPECT_THROW((void)SolidMesher::surface(config), std::invalid_argument);
    config.set("shape.type", std::string("circle"));
    EXPECT_THROW((void)SolidMesher::surface(config), std::invalid_argument);
}

TEST(SolidMesher, Mesh_Box_FillsTheDomainAroundIt)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    const BoxFile file("mesh");
    EXPECT_NEAR(checkMesh(domain(file.path()), 1.0, 1e-9), 7.0, 1e-9);
}

TEST(SolidMesher, Mesh_Doughnut_FillsTheDomainAroundIt)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    Config config = domain(DOUGHNUT);
    config.set("shape.scale", 0.001);
    config.set("shape.refinement", 8.0);
    const double volume = SolidMesher::surface(config).volume();
    const double round  = 4.0 * std::pow(std::numbers::pi, 2) * 0.5 * 0.18;
    EXPECT_NEAR(checkMesh(config, volume, 0.1 * volume) / round, 1.0, 0.1);
}

TEST(WallLayers, SolidMesh_BoxWithCorners_HasThinPrismsOnTheWholeWall)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    const BoxFile file("layers");
    Config        config = domain(file.path());
    config.set("mesh.wall_cell", 1e-4);
    EXPECT_NEAR(checkMesh(config, 1.0, 1e-9), 7.0, 1e-9);  // still fills the domain

    const VolumeMesh mesh    = SolidMesher::mesh(config);
    double           largest = 0.0;
    for (const FaceId id : mesh.patchFaces("shape"))
    {
        const VolumeFace& face = mesh.face(id);
        const VolumeCell& cell = mesh.cell(face.owner);
        ASSERT_EQ(cell.nodes.size(), 6u);
        largest = std::max(largest, cell.volume / face.area);
    }
    EXPECT_LT(largest, 1.5e-4);  // a little more where the cells lean at an edge
    EXPECT_GT(largest, 0.9e-4);
}

TEST(WallLayers, RepairFlatCells_NodeCloseToAWall_MovesAway)
{
    // A cube of 12 tetrahedra around a node that nearly lies on the bottom.
    VolumeMesh mesh;
    for (int c = 0; c < 8; ++c)
        mesh.addNode(Eigen::Vector3i(c & 1, c >> 1 & 1, c >> 2).cast<double>());
    const NodeId     middle         = mesh.addNode({0.5, 0.5, 0.001});
    constexpr int    SIDES[12][3]   = {{0, 1, 3}, {0, 3, 2}, {4, 5, 7}, {4, 7, 6},
                                       {0, 1, 5}, {0, 5, 4}, {2, 3, 7}, {2, 7, 6},
                                       {0, 2, 6}, {0, 6, 4}, {1, 3, 7}, {1, 7, 5}};
    const int        wall = mesh.addPatch("wall"), rest = mesh.addPatch("rest");
    std::map<VolumeMesh::FaceKey, int> patches;
    for (int t = 0; t < 12; ++t)
    {
        std::vector<NodeId> nodes{NodeId{SIDES[t][0]}, NodeId{SIDES[t][1]}, NodeId{SIDES[t][2]}};
        patches[VolumeMesh::keyOf(nodes)] = t < 2 ? wall : rest;
        nodes.push_back(middle);
        mesh.addCell(nodes);
    }
    mesh.buildConnectivity(patches);

    const VolumeMesh better = repairFlatCells(mesh, "wall");
    ASSERT_EQ(better.numCells(), 12);
    double volume = 0.0, smallest = 1.0;
    for (int c = 0; c < better.numCells(); ++c)
    {
        volume += better.cell(CellId{c}).volume;
        smallest = std::min(smallest, better.cell(CellId{c}).volume);
    }
    EXPECT_NEAR(volume, 1.0, 1e-12);
    EXPECT_GT(smallest, 0.05);  // 1/12 with the node in the middle, 0.0002 before
    EXPECT_EQ(better.patchFaces("wall").size(), 2u);
    EXPECT_EQ(better.patchFaces("rest").size(), 10u);
}

TEST(WallLayers, AddWallLayers_UnusableInput_Throws)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    const BoxFile    file("layers_input");
    const VolumeMesh mesh = SolidMesher::mesh(domain(file.path()));
    EXPECT_THROW((void)addWallLayers(mesh, "shape", {0.0, 1.2, 0.1, 0.1}), std::invalid_argument);
    EXPECT_THROW((void)addWallLayers(mesh, "left", {0.01, 1.2, 0.1, 0.1}), std::invalid_argument);
    EXPECT_THROW((void)addWallLayers(mesh, "nothing", {0.01, 1.2, 0.1, 0.1}), std::out_of_range);
}

TEST(WallLayers, Run_VeryThinCellsAroundABox_StaysStable)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    const BoxFile file("layers_run");
    Config        config = domain(file.path());
    config.set("mesh.wall_cell", 2e-5);
    config.set("solver.nu", 1e-3);
    for (const std::string side : {"top", "bottom", "front", "back"})
        config.set("bc." + side + ".type", std::string("SYMMETRY"));
    config.set("bc.left.type", std::string("INLET"));
    config.set("bc.left.value_x", 1.0);
    config.set("bc.right.type", std::string("OUTLET"));
    VolumeNavierStokesSolver solver(config);
    solver.initialize();
    // Where layers were squeezed at an edge, the flow ran away within these iterations.
    double fastest = 0.0;
    for (int i = 0; i < 60; ++i)
        solver.iterate();
    for (int c = 0; c < solver.mesh().numCells(); ++c)
        fastest = std::max(fastest, solver.velocity()[CellId{c}].norm());
    EXPECT_LT(fastest, 1.5);
}
