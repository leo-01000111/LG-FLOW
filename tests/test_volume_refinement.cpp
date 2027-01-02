#include "mesh/VolumeQuality.hpp"
#include "mesh/VolumeRefinement.hpp"
#include "solver/CompressibleSolver.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
/// Box of n x n x n blocks, each one hexahedron, two prisms, six pyramids or six tetrahedra. All of its sides are
/// the patch "sides", apart from x = 0, which is "left".
VolumeMesh box(int n, int nodesPerCell, const Eigen::Vector3d& size = Eigen::Vector3d::Ones())
{
    VolumeMesh mesh;
    const auto id = [n](int i, int j, int k) { return NodeId{(k * (n + 1) + j) * (n + 1) + i}; };
    for (int k = 0; k <= n; ++k)
        for (int j = 0; j <= n; ++j)
            for (int i = 0; i <= n; ++i)
                (void)mesh.addNode(size.cwiseProduct(Eigen::Vector3d(i, j, k)) / n);
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i)
            {
                const std::array c{id(i, j, k),         id(i + 1, j, k),         id(i + 1, j + 1, k),
                                   id(i, j + 1, k),     id(i, j, k + 1),         id(i + 1, j, k + 1),
                                   id(i + 1, j + 1, k + 1), id(i, j + 1, k + 1)};
                std::vector<std::vector<std::size_t>> cells;
                if (nodesPerCell == 8)
                    cells = {{0, 1, 2, 3, 4, 5, 6, 7}};
                if (nodesPerCell == 6)
                    cells = {{0, 1, 2, 4, 5, 6}, {0, 2, 3, 4, 6, 7}};
                if (nodesPerCell == 4)  // around the diagonal 0-6
                    cells = {{0, 1, 2, 6}, {0, 2, 3, 6}, {0, 3, 7, 6}, {0, 7, 4, 6}, {0, 4, 5, 6}, {0, 5, 1, 6}};
                NodeId middle{-1};
                if (nodesPerCell == 5)
                {
                    middle = mesh.addNode(size.cwiseProduct(Eigen::Vector3d(i + 0.5, j + 0.5, k + 0.5)) / n);
                    cells  = {{0, 1, 2, 3, 8}, {4, 7, 6, 5, 8}, {0, 4, 5, 1, 8},
                              {1, 5, 6, 2, 8}, {2, 6, 7, 3, 8}, {3, 7, 4, 0, 8}};
                }
                for (const std::vector<std::size_t>& corners : cells)
                {
                    std::vector<NodeId> nodes;
                    for (const std::size_t corner : corners)
                        nodes.push_back(corner == 8 ? middle : c[corner]);
                    (void)mesh.addCell(nodes);
                }
            }
    // Once to find the sides, and again with their names.
    mesh.buildConnectivity({});
    const int                          left = mesh.addPatch("left"), sides = mesh.addPatch("sides");
    std::map<VolumeMesh::FaceKey, int> patches;
    for (int f = mesh.numInteriorFaces(); f < mesh.numFaces(); ++f)
    {
        const VolumeFace& face = mesh.face(FaceId{f});
        patches[VolumeMesh::keyOf(face.nodes)] = face.normal.x() < -0.5 ? left : sides;
    }
    mesh.buildConnectivity(patches);
    return mesh;
}

/// Cells fill the box, each is closed, and every side still has its patch.
void check(const VolumeMesh& mesh, double volume, double leftArea)
{
    std::vector<Eigen::Vector3d> sum(static_cast<std::size_t>(mesh.numCells()), Eigen::Vector3d::Zero());
    double                       left = 0.0, filled = 0.0;
    for (int f = 0; f < mesh.numFaces(); ++f)
    {
        const VolumeFace& face = mesh.face(FaceId{f});
        sum[static_cast<std::size_t>(toInt(face.owner))] += face.area * face.normal;
        EXPECT_GT((face.centre - mesh.cell(face.owner).centre).dot(face.normal), 0.0);
        if (f < mesh.numInteriorFaces())
        {
            sum[static_cast<std::size_t>(toInt(face.neighbour))] -= face.area * face.normal;
            EXPECT_GT((mesh.cell(face.neighbour).centre - face.centre).dot(face.normal), 0.0);
            EXPECT_EQ(face.patchId, -1);
        }
        else
        {
            ASSERT_GE(face.patchId, 0);
            left += mesh.patchName(face.patchId) == "left" ? face.area : 0.0;
        }
    }
    for (const Eigen::Vector3d& open : sum)
        EXPECT_LT(open.norm(), 1e-12);
    for (int c = 0; c < mesh.numCells(); ++c)
        filled += mesh.cell(CellId{c}).volume;
    EXPECT_NEAR(filled, volume, 1e-12);
    EXPECT_NEAR(left, leftArea, 1e-12);
}

std::vector<CellChange> only(const VolumeMesh& mesh, int cell)
{
    std::vector<CellChange> wanted(static_cast<std::size_t>(mesh.numCells()), CellChange::KEEP);
    wanted[static_cast<std::size_t>(cell)] = CellChange::REFINE;
    return wanted;
}
}  // namespace

TEST(VolumeRefinement, Change_OneCellOfEachShape_FillsTheSameSpace)
{
    for (const auto& [nodes, parts] : std::map<int, int>{{4, 8}, {5, 10}, {6, 8}, {8, 8}})
    {
        SCOPED_TRACE(nodes);
        const VolumeMesh mesh = box(3, nodes);
        VolumeRefinement refinement(mesh, 2);
        const auto       origin = refinement.change(only(mesh, mesh.numCells() / 2));
        EXPECT_EQ(refinement.mesh().numCells(), mesh.numCells() + parts - 1);
        ASSERT_EQ(origin.size(), static_cast<std::size_t>(refinement.mesh().numCells()));
        check(refinement.mesh(), 1.0, 1.0);
    }
}

TEST(VolumeRefinement, Change_Twice_KeepsNeighboursWithinOneLevel)
{
    for (const int nodes : {4, 5, 6, 8})
    {
        SCOPED_TRACE(nodes);
        VolumeRefinement refinement(box(4, nodes), 2);
        for (int times = 0; times < 2; ++times)
        {
            // The cell at a corner of the box and at the same time one inside.
            std::vector<CellChange> wanted = only(refinement.mesh(), 0);
            wanted[wanted.size() / 2]      = CellChange::REFINE;
            (void)refinement.change(wanted);
        }
        const VolumeMesh& mesh = refinement.mesh();
        check(mesh, 1.0, 1.0);
        int deepest = 0;
        for (int f = 0; f < mesh.numInteriorFaces(); ++f)
        {
            const VolumeFace& face = mesh.face(FaceId{f});
            const int         a = refinement.level(face.owner), b = refinement.level(face.neighbour);
            EXPECT_LE(std::abs(a - b), 1);
            deepest = std::max({deepest, a, b});
        }
        EXPECT_EQ(deepest, 2);
    }
}

TEST(VolumeRefinement, Change_CoarsenEverything_GivesTheFirstMeshAgain)
{
    const VolumeMesh first = box(3, 8);
    VolumeRefinement refinement(first, 2);
    (void)refinement.change(only(first, 13));
    (void)refinement.change(only(refinement.mesh(), 13));
    for (int times = 0; times < 2; ++times)
        (void)refinement.change(
            std::vector<CellChange>(static_cast<std::size_t>(refinement.mesh().numCells()), CellChange::COARSEN));
    ASSERT_EQ(refinement.mesh().numCells(), first.numCells());
    EXPECT_EQ(refinement.mesh().numNodes(), first.numNodes());
    EXPECT_EQ(refinement.mesh().numFaces(), first.numFaces());
    for (int c = 0; c < first.numCells(); ++c)
        EXPECT_LT((refinement.mesh().cell(CellId{c}).centre - first.cell(CellId{c}).centre).norm(), 1e-14);
}

TEST(VolumeRefinement, Change_ThinCells_SplitsTheWholeLayer)
{
    // Three layers of flat cells. Splitting one takes the two that lie on its broad sides with it.
    const VolumeMesh mesh = box(3, 8, {1.0, 1.0, 0.1});
    VolumeRefinement refinement(mesh, 1);
    (void)refinement.change(only(mesh, 13));
    EXPECT_EQ(refinement.mesh().numCells(), 27 + 3 * 7);
    check(refinement.mesh(), 0.1, 0.1);
}

TEST(VolumeQuality, Of_LeaningBox_IsTheAngleItLeans)
{
    EXPECT_NEAR(VolumeQuality::of(box(3, 8)).angle, 0.0, 1e-5);
    // Every layer is moved by its height: the line to the cell above leans by 45 degrees.
    VolumeMesh mesh;
    for (int k = 0; k < 3; ++k)
        for (const auto& [x, y] : std::array<std::array<double, 2>, 4>{{{0, 0}, {1, 0}, {1, 1}, {0, 1}}})
            (void)mesh.addNode({x + k, y, static_cast<double>(k)});
    for (int k = 0; k < 2; ++k)
    {
        std::vector<NodeId> nodes;
        for (int n = 0; n < 8; ++n)
            nodes.push_back(NodeId{4 * k + n});
        (void)mesh.addCell(nodes);
    }
    mesh.buildConnectivity({});
    const VolumeQuality quality = VolumeQuality::of(mesh);
    EXPECT_NEAR(quality.angle, 45.0, 1e-9);
    EXPECT_NEAR(quality.worst.z(), 1.0, 1e-12);
    EXPECT_EQ(quality.steep, 0);
}

TEST(VolumeRefinement, Change_WrongInput_Throws)
{
    EXPECT_THROW(VolumeRefinement(box(1, 8), -1), std::invalid_argument);
    VolumeRefinement refinement(box(2, 8), 1);
    EXPECT_THROW((void)refinement.change(std::vector<CellChange>(3, CellChange::KEEP)), std::invalid_argument);
}

TEST(VolumeRefinement, Change_EvenFlow_StaysEven)
{
    // Faces that are divided on one side only must not disturb a flow that is the same everywhere.
    for (const int nodes : {4, 5, 6, 8})
    {
        SCOPED_TRACE(nodes);
        const VolumeMesh mesh = box(3, nodes);
        VolumeRefinement refinement(mesh, 2);
        (void)refinement.change(only(mesh, mesh.numCells() / 2));
        Config config;
        config.set("gas.viscosity", 0.0);
        for (const char* side : {"left", "sides"})
        {
            const std::string key = std::string("bc.") + side;
            config.set<std::string>(key + ".type", "INLET");
            config.set(key + ".value_x", 700.0);
            config.set(key + ".value_y", 200.0);
            config.set(key + ".pressure", 1e5);
            config.set(key + ".temperature", 300.0);
        }
        VolumeCompressibleSolver solver(config);
        solver.initialize(refinement.mesh());
        for (int step = 0; step < 5; ++step)
            solver.iterate();
        for (int c = 0; c < refinement.mesh().numCells(); ++c)
        {
            EXPECT_NEAR(solver.state(CellId{c}).pressure, 1e5, 1e-4);
            EXPECT_NEAR(solver.state(CellId{c}).velocity.z(), 0.0, 1e-7);
        }
    }
}
