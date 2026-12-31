#include "mesh/BoxMesher.hpp"
#include "mesh/CellOrder.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <map>

namespace
{
double volume(const VolumeMesh& mesh)
{
    double sum = 0.0;
    for (int c = 0; c < mesh.numCells(); ++c)
        sum += mesh.cell(CellId{c}).volume;
    return sum;
}

/// Mean distance in number between the two cells of a face.
double spread(const VolumeMesh& mesh)
{
    double sum = 0.0;
    for (int f = 0; f < mesh.numInteriorFaces(); ++f)
        sum += std::abs(toInt(mesh.face(FaceId{f}).owner) - toInt(mesh.face(FaceId{f}).neighbour));
    return sum / mesh.numInteriorFaces();
}

/// The cells of a mesh in an order that jumps about, as a generator could make it.
VolumeMesh shuffled(const VolumeMesh& mesh)
{
    VolumeMesh result;
    for (int n = 0; n < mesh.numNodes(); ++n)
        result.addNode(mesh.position(NodeId{n}));
    const int count = mesh.numCells();
    for (int c = 0; c < count; ++c)
        result.addCell(mesh.cell(CellId{c * 1237 % count}).nodes);  // 1237 is a prime
    std::map<VolumeMesh::FaceKey, int> patches;
    for (int p = 0; p < mesh.numPatches(); ++p)
    {
        (void)result.addPatch(mesh.patchName(p));
        for (const FaceId f : mesh.patchFaces(p))
            patches[VolumeMesh::keyOf(mesh.face(f).nodes)] = p;
    }
    result.buildConnectivity(patches);
    return result;
}
}  // namespace

TEST(CellOrder, InSpatialOrder_ShuffledBox_KeepsTheMeshAndPutsNeighboursTogether)
{
    Config c;
    for (const char* key : {"mesh.Nx", "mesh.Ny", "mesh.Nz"})
        c.set(key, 16);
    const VolumeMesh given   = shuffled(boxMesh(c));
    const VolumeMesh ordered = inSpatialOrder(given);
    ASSERT_EQ(ordered.numCells(), given.numCells());
    ASSERT_EQ(ordered.numFaces(), given.numFaces());
    EXPECT_NEAR(volume(ordered), volume(given), 1e-12);
    for (int p = 0; p < given.numPatches(); ++p)
    {
        EXPECT_EQ(ordered.patchName(p), given.patchName(p));
        EXPECT_EQ(ordered.patchFaces(p).size(), given.patchFaces(p).size());
    }
    EXPECT_LT(spread(ordered), 0.2 * spread(given));
    // Each cell along a Hilbert curve touches the one before.
    int touching = 0;
    for (int f = 0; f < ordered.numInteriorFaces(); ++f)
    {
        const VolumeFace& face = ordered.face(FaceId{f});
        touching += std::abs(toInt(face.owner) - toInt(face.neighbour)) == 1 ? 1 : 0;
    }
    EXPECT_EQ(touching, ordered.numCells() - 1);
}

TEST(CellOrder, InSpatialOrder_EmptyMesh_StaysEmpty)
{
    EXPECT_EQ(inSpatialOrder(VolumeMesh{}).numCells(), 0);
}
