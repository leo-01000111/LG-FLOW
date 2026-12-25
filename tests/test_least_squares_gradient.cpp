#include "TestMeshes.hpp"
#include "solver/LeastSquaresGradient.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace
{
/// 20 x 4 quadrilaterals, 0.025 long and 1e-5 high, on a floor y = height x³.
UnstructuredMesh thinLayers(double height)
{
    testmesh::Builder                b;
    std::vector<std::vector<NodeId>> node;
    for (int i = 0; i <= 20; ++i)
    {
        node.emplace_back();
        const double x = 0.025 * i;
        for (int j = 0; j <= 4; ++j)
            node.back().push_back(b.node(x, height * std::pow(x, 3) + 1e-5 * j));
    }
    for (std::size_t i = 0; i < 20; ++i)
    {
        for (std::size_t j = 0; j < 4; ++j)
            b.quad({node[i][j], node[i + 1][j], node[i + 1][j + 1], node[i][j + 1]},
                   testmesh::Cells::QUADS, false);
        b.edge(node[i].front(), node[i + 1].front(), "floor");
        b.edge(node[i].back(), node[i + 1].back(), "top");
    }
    for (std::size_t j = 0; j < 4; ++j)
    {
        b.edge(node.front()[j], node.front()[j + 1], "left");
        b.edge(node.back()[j], node.back()[j + 1], "right");
    }
    return b.build();
}

/// Smallest share over the interior faces, extrapolating from both sides.
double smallestShare(const UnstructuredMesh& mesh)
{
    const LeastSquaresGradient gradient(
        mesh, std::vector<bool>(static_cast<std::size_t>(mesh.numFaces()), true));
    double smallest = 1.0;
    for (int f = 0; f < mesh.numInteriorFaces(); ++f)
    {
        const MeshFace& face = mesh.face(FaceId{f});
        for (const CellId cell : {face.owner, face.neighbour})
            smallest = std::min(
                smallest, gradient.safeShare(cell, face.centre - mesh.cell(cell).centre));
    }
    return smallest;
}
}  // namespace

TEST(LeastSquaresGradient, SafeShare_StraightCells_IsOne)
{
    EXPECT_NEAR(smallestShare(thinLayers(0.0)), 1.0, 1e-9);
    for (const auto cells : {testmesh::Cells::QUADS, testmesh::Cells::TRIANGLES})
        EXPECT_NEAR(smallestShare(testmesh::rectangle(6, 6, 1.0, 1.0, cells)), 1.0, 1e-9);
}

TEST(LeastSquaresGradient, SafeShare_ThinCellsOnACurvedFloor_IsSmall)
{
    EXPECT_LT(smallestShare(thinLayers(5.0)), 0.5);
}
