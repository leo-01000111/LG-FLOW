#include "io/GmshReader.hpp"
#include "mesh/VolumeMesh.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace
{
/// Unit cube of n³ blocks, each one hexahedron, two prisms or six tetrahedra. Inner
/// nodes are moved, which bends the faces with four corners.
VolumeMesh cube(int n, int nodesPerCell, double distortion)
{
    VolumeMesh mesh;
    const auto id = [n](int i, int j, int k) { return NodeId{(k * (n + 1) + j) * (n + 1) + i}; };
    for (int k = 0; k <= n; ++k)
        for (int j = 0; j <= n; ++j)
            for (int i = 0; i <= n; ++i)
            {
                Eigen::Vector3d x(i, j, k);
                if (i % n != 0 && j % n != 0 && k % n != 0)
                    x += distortion * Eigen::Vector3d(std::sin(3.0 * j), std::cos(5.0 * k), std::sin(7.0 * i));
                mesh.addNode(x / n);
            }
    std::map<VolumeMesh::FaceKey, int> patches;
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i)
            {
                const std::vector<NodeId> c{id(i, j, k),         id(i + 1, j, k),
                                            id(i + 1, j + 1, k), id(i, j + 1, k),
                                            id(i, j, k + 1),     id(i + 1, j, k + 1),
                                            id(i + 1, j + 1, k + 1), id(i, j + 1, k + 1)};
                const auto add = [&](const std::vector<std::size_t>& corners) {
                    std::vector<NodeId> nodes;
                    for (std::size_t corner : corners)
                        nodes.push_back(c[corner]);
                    mesh.addCell(nodes);
                };
                if (nodesPerCell == 8)
                    add({0, 1, 2, 3, 4, 5, 6, 7});
                if (nodesPerCell == 6)
                {
                    add({0, 1, 2, 4, 5, 6});
                    add({0, 2, 3, 4, 6, 7});
                }
                if (nodesPerCell == 4)  // around the diagonal 0-6
                    for (const auto& [a, b] : std::vector<std::pair<std::size_t, std::size_t>>{
                             {1, 2}, {2, 3}, {3, 7}, {7, 4}, {4, 5}, {5, 1}})
                        add({0, a, b, 6});
                if (nodesPerCell == 8 && k == 0)
                    patches[VolumeMesh::keyOf(std::vector<NodeId>{c[0], c[1], c[2], c[3]})] =
                        mesh.addPatch("floor");
            }
    mesh.buildConnectivity(patches);
    return mesh;
}

/// Cells fill the unit cube, are closed, and face centres lie on the outward side.
void checkGeometry(const VolumeMesh& mesh)
{
    double          volume = 0.0;
    Eigen::Vector3d moment = Eigen::Vector3d::Zero();
    for (int c = 0; c < mesh.numCells(); ++c)
    {
        const VolumeCell& cell = mesh.cell(CellId{c});
        volume += cell.volume;
        moment += cell.volume * cell.centre;
        Eigen::Vector3d sum  = Eigen::Vector3d::Zero();
        double          flux = 0.0;  // of the position, 3 V by Gauss's theorem
        for (FaceId f : cell.faces)
        {
            const VolumeFace& face = mesh.face(f);
            const double      sign = face.owner == CellId{c} ? 1.0 : -1.0;
            const Eigen::Vector3d out = sign * face.area * face.normal;
            sum += out;
            flux += out.dot(face.centre - cell.centre);
            EXPECT_GT(out.dot(face.centre - cell.centre), 0.0);
        }
        EXPECT_NEAR(sum.norm(), 0.0, 1e-14);
        EXPECT_NEAR(flux / (3.0 * cell.volume), 1.0, 0.05);
    }
    EXPECT_NEAR(volume, 1.0, 1e-13);
    EXPECT_NEAR((moment - Eigen::Vector3d::Constant(0.5)).norm(), 0.0, 1e-13);
}
}  // namespace

TEST(VolumeMesh, BuildConnectivity_AnyShape_FillsTheCube)
{
    for (const int shape : {4, 6, 8})
        for (const double distortion : {0.0, 0.1})
        {
            SCOPED_TRACE(std::to_string(shape) + " nodes, distortion " + std::to_string(distortion));
            checkGeometry(cube(3, shape, distortion));
        }
}

TEST(VolumeMesh, BuildConnectivity_Hexahedra_CountsFacesAndPatches)
{
    const VolumeMesh mesh = cube(3, 8, 0.0);
    EXPECT_EQ(mesh.numCells(), 27);
    EXPECT_EQ(mesh.numInteriorFaces(), 54);
    EXPECT_EQ(mesh.numFaces(), 108);
    ASSERT_EQ(mesh.patchFaces("floor").size(), 9u);
    for (FaceId f : mesh.patchFaces("floor"))
    {
        EXPECT_TRUE(mesh.isBoundaryFace(f));
        EXPECT_NEAR(mesh.face(f).normal.z(), -1.0, 1e-14);
        EXPECT_NEAR(mesh.face(f).area, 1.0 / 9.0, 1e-14);
    }
    EXPECT_THROW((void)mesh.patchFaces("roof"), std::out_of_range);
}

TEST(VolumeMesh, BuildConnectivity_PyramidEitherWayRound_HasTheRightVolume)
{
    for (const bool mirrored : {false, true})
    {
        VolumeMesh          mesh;
        std::vector<NodeId> n{mesh.addNode({0, 0, 0}), mesh.addNode({1, 0, 0}),
                              mesh.addNode({1, 1, 0}), mesh.addNode({0, 1, 0})};
        if (mirrored)
            std::swap(n[1], n[3]);
        n.push_back(mesh.addNode({0.5, 0.5, 3.0}));
        mesh.addCell(n);
        mesh.buildConnectivity({});
        const VolumeCell& cell = mesh.cell(CellId{0});
        EXPECT_NEAR(cell.volume, 1.0, 1e-14);
        EXPECT_NEAR((cell.centre - Eigen::Vector3d(0.5, 0.5, 0.75)).norm(), 0.0, 1e-14);
        for (FaceId f : cell.faces)
            EXPECT_GT(mesh.face(f).normal.dot(mesh.face(f).centre - cell.centre), 0.0);
    }
}

TEST(VolumeMesh, WrongInput_Throws)
{
    VolumeMesh                mesh;
    const std::vector<NodeId> flat{mesh.addNode({0, 0, 0}), mesh.addNode({1, 0, 0}),
                                   mesh.addNode({1, 1, 0}), mesh.addNode({0, 1, 0})};
    EXPECT_THROW(mesh.addCell(std::vector<NodeId>(flat.begin(), flat.begin() + 3)),
                 std::invalid_argument);
    mesh.addCell(flat);
    EXPECT_THROW(mesh.buildConnectivity({}), std::runtime_error);
}

TEST(GmshReader, Read_ThreeDimensions_KeepsCellsAndPatches)
{
    const auto path = std::filesystem::temp_directory_path() / "lgflow_volume.msh";
    std::ofstream(path) << "$MeshFormat\n2.2 0 8\n$EndMeshFormat\n"
                           "$PhysicalNames\n2\n2 1 \"floor\"\n3 2 \"air\"\n$EndPhysicalNames\n"
                           "$Nodes\n5\n1 0 0 0\n2 1 0 0\n3 0 1 0\n4 0 0 1\n5 1 1 1\n$EndNodes\n"
                           "$Elements\n4\n1 1 2 0 1 1 2\n2 2 2 1 1 1 2 3\n3 4 2 2 1 1 2 3 4\n"
                           "4 4 2 2 1 2 3 4 5\n$EndElements\n";
    VolumeMesh mesh;
    GmshReader reader;
    reader.read(path.string(), mesh);
    EXPECT_EQ(mesh.numCells(), 2);
    EXPECT_EQ(mesh.numInteriorFaces(), 1);
    EXPECT_NEAR(mesh.cell(CellId{0}).volume, 1.0 / 6.0, 1e-15);
    EXPECT_NEAR(mesh.cell(CellId{1}).volume, 1.0 / 3.0, 1e-15);
    ASSERT_EQ(mesh.patchFaces("floor").size(), 1u);
    EXPECT_NEAR(mesh.face(mesh.patchFaces("floor").front()).normal.z(), -1.0, 1e-14);

    UnstructuredMesh flat;
    EXPECT_THROW(reader.read(path.string(), flat), std::runtime_error);
    std::filesystem::remove(path);
}
