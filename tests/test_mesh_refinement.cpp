#include "mesh/MeshRefinement.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{
constexpr double SMALL = 1e-12;

/// nx by ny rectangles over width by height, with the sides "low" (y = 0) and "rest".
UnstructuredMesh grid(int nx, int ny, double width, double height, bool triangles = false)
{
    UnstructuredMesh mesh;
    const auto       id = [&](int i, int j) { return NodeId{j * (nx + 1) + i}; };
    for (int j = 0; j <= ny; ++j)
        for (int i = 0; i <= nx; ++i)
            mesh.addNode(MeshNode{{width * i / nx, height * j / ny}});
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i)
        {
            const NodeId a = id(i, j), b = id(i + 1, j), c = id(i + 1, j + 1), d = id(i, j + 1);
            if (triangles)
            {
                mesh.addCell(std::array{a, b, c});
                mesh.addCell(std::array{a, c, d});
            }
            else
                mesh.addCell(std::array{a, b, c, d});
        }
    const int low = mesh.addPatch("low"), rest = mesh.addPatch("rest");
    std::unordered_map<std::pair<int, int>, int, PairHash> sides;
    const auto side = [&](NodeId a, NodeId b, int patch) {
        sides[{std::min(toInt(a), toInt(b)), std::max(toInt(a), toInt(b))}] = patch;
    };
    for (int i = 0; i < nx; ++i)
    {
        side(id(i, 0), id(i + 1, 0), low);
        side(id(i, ny), id(i + 1, ny), rest);
    }
    for (int j = 0; j < ny; ++j)
    {
        side(id(0, j), id(0, j + 1), rest);
        side(id(nx, j), id(nx, j + 1), rest);
    }
    mesh.buildConnectivity(sides);
    return mesh;
}

/// The faces of every cell close it, the sides have their length, and the area is all there.
void expectSound(const UnstructuredMesh& mesh, double width, double height)
{
    std::vector<Eigen::Vector2d> open(static_cast<std::size_t>(mesh.numCells()),
                                      Eigen::Vector2d::Zero());
    for (int f = 0; f < mesh.numFaces(); ++f)
    {
        const MeshFace& face = mesh.face(FaceId{f});
        open[static_cast<std::size_t>(toInt(face.owner))] += face.area * face.normal;
        if (f < mesh.numInteriorFaces())
            open[static_cast<std::size_t>(toInt(face.neighbour))] -= face.area * face.normal;
        else
        {
            EXPECT_GE(face.patchId, 0);
        }
    }
    for (const Eigen::Vector2d& gap : open)
        EXPECT_NEAR(gap.norm(), 0.0, SMALL);
    double area = 0.0, low = 0.0, rest = 0.0;
    for (int c = 0; c < mesh.numCells(); ++c)
        area += mesh.cell(CellId{c}).volume;
    for (FaceId f : mesh.patchFaces("low"))
        low += mesh.face(f).area;
    for (FaceId f : mesh.patchFaces("rest"))
        rest += mesh.face(f).area;
    EXPECT_NEAR(area, width * height, SMALL);
    EXPECT_NEAR(low, width, SMALL);
    EXPECT_NEAR(rest, width + 2.0 * height, SMALL);
}

std::vector<CellChange> only(const UnstructuredMesh& mesh, int cell)
{
    std::vector<CellChange> wanted(static_cast<std::size_t>(mesh.numCells()), CellChange::KEEP);
    wanted[static_cast<std::size_t>(cell)] = CellChange::REFINE;
    return wanted;
}

/// The cell around a point near its centre.
int cellAt(const UnstructuredMesh& mesh, const Eigen::Vector2d& point)
{
    int best = 0;
    for (int c = 1; c < mesh.numCells(); ++c)
        if ((mesh.cell(CellId{c}).centre - point).norm()
            < (mesh.cell(CellId{best}).centre - point).norm())
            best = c;
    return best;
}
}  // namespace

TEST(MeshRefinement, Change_OneSquare_GivesFourAndCornersInTheSidesAround)
{
    MeshRefinement refinement(grid(3, 3, 3.0, 3.0), 2);
    const auto     origin = refinement.change(only(refinement.mesh(), 4));
    ASSERT_EQ(refinement.mesh().numCells(), 12);
    expectSound(refinement.mesh(), 3.0, 3.0);
    int parts = 0;
    for (std::size_t c = 0; c < origin.size(); ++c)
    {
        ASSERT_EQ(origin[c].size(), 1u);
        const CellId cell{static_cast<int>(c)};
        parts += toInt(origin[c].front()) == 4 ? 1 : 0;
        EXPECT_EQ(refinement.level(cell), toInt(origin[c].front()) == 4 ? 1 : 0);
    }
    EXPECT_EQ(parts, 4);
    const MeshCell& beside = refinement.mesh().cell(CellId{cellAt(refinement.mesh(), {0.5, 1.5})});
    EXPECT_EQ(beside.nodes.size(), 5u);
}

TEST(MeshRefinement, Change_TwiceAtOnePlace_KeepsNeighboursWithinOneLevel)
{
    for (const bool triangles : {false, true})
    {
        MeshRefinement refinement(grid(5, 5, 5.0, 5.0, triangles), 3);
        for (int k = 0; k < 3; ++k)
            (void)refinement.change(
                only(refinement.mesh(), cellAt(refinement.mesh(), {2.1, 2.05})));
        const UnstructuredMesh& mesh = refinement.mesh();
        expectSound(mesh, 5.0, 5.0);
        int deepest = 0;
        for (int f = 0; f < mesh.numInteriorFaces(); ++f)
        {
            const MeshFace& face = mesh.face(FaceId{f});
            EXPECT_LE(std::abs(refinement.level(face.owner) - refinement.level(face.neighbour)), 1);
            deepest = std::max(deepest, refinement.level(face.owner));
        }
        EXPECT_EQ(deepest, 3);
        // No deeper than asked for.
        std::vector<CellChange> all(static_cast<std::size_t>(mesh.numCells()), CellChange::REFINE);
        (void)refinement.change(all);
        for (int c = 0; c < refinement.mesh().numCells(); ++c)
            EXPECT_LE(refinement.level(CellId{c}), 3);
    }
}

TEST(MeshRefinement, Change_StretchedCell_SplitsTheWholeLayerAlongTheWall)
{
    // Cells of 1 by 0.1.
    MeshRefinement refinement(grid(4, 6, 4.0, 0.6), 1);
    (void)refinement.change(only(refinement.mesh(), cellAt(refinement.mesh(), {1.5, 0.05})));
    const UnstructuredMesh& mesh = refinement.mesh();
    expectSound(mesh, 4.0, 0.6);
    EXPECT_EQ(mesh.numCells(), 24 + 6);
    for (int c = 0; c < mesh.numCells(); ++c)
    {
        EXPECT_EQ(mesh.cell(CellId{c}).nodes.size(), 4u);
        EXPECT_NEAR(mesh.cell(CellId{c}).volume, refinement.level(CellId{c}) == 1 ? 0.05 : 0.1, SMALL);
    }
}

TEST(MeshRefinement, Change_CoarsenEverything_GivesTheFirstMeshAgain)
{
    MeshRefinement refinement(grid(4, 4, 4.0, 4.0), 2);
    std::vector<CellChange> all(16, CellChange::REFINE);
    (void)refinement.change(all);
    ASSERT_EQ(refinement.mesh().numCells(), 64);
    // One that stays keeps its three siblings, too.
    std::vector<CellChange> most(64, CellChange::COARSEN);
    most[0] = CellChange::KEEP;
    const auto origin = refinement.change(most);
    ASSERT_EQ(refinement.mesh().numCells(), 15 + 4);
    expectSound(refinement.mesh(), 4.0, 4.0);
    std::size_t joined = 0;
    for (const std::vector<CellId>& from : origin)
        joined += from.size() == 4 ? 1 : 0;
    EXPECT_EQ(joined, 15u);
    (void)refinement.change(std::vector<CellChange>(19, CellChange::COARSEN));
    EXPECT_EQ(refinement.mesh().numCells(), 16);
    expectSound(refinement.mesh(), 4.0, 4.0);
}

TEST(MeshRefinement, Change_WrongInput_Throws)
{
    EXPECT_THROW(MeshRefinement(grid(1, 1, 1.0, 1.0), -1), std::invalid_argument);
    MeshRefinement refinement(grid(2, 1, 2.0, 1.0), 1);
    EXPECT_THROW((void)refinement.change(std::vector<CellChange>(1)), std::invalid_argument);
}

TEST(MeshRefinement, Change_RingWithLayers_NewNodesLieOnTheCircles)
{
    // Rings around a circle of radius 1, thinner at it than the sides of the circle bend.
    constexpr int       AROUND = 24;
    std::vector<double> radius{1.0};
    for (double step = 1e-3; radius.back() < 1.5; step *= 1.5)
        radius.push_back(radius.back() + step);
    const int        rings = static_cast<int>(radius.size()) - 1;
    UnstructuredMesh mesh;
    for (const double r : radius)
        for (int i = 0; i < AROUND; ++i)
        {
            const double angle = 2.0 * std::numbers::pi * i / AROUND;
            mesh.addNode(MeshNode{{r * std::cos(angle), r * std::sin(angle)}});
        }
    const auto id = [&](int ring, int i) { return NodeId{ring * AROUND + i % AROUND}; };
    std::unordered_map<std::pair<int, int>, int, PairHash> sides;
    const int inner = mesh.addPatch("inner"), outer = mesh.addPatch("outer");
    for (int i = 0; i < AROUND; ++i)
    {
        for (int r = 0; r < rings; ++r)
            mesh.addCell(std::array{id(r, i), id(r + 1, i), id(r + 1, i + 1), id(r, i + 1)});
        for (const auto& [ring, patch] : {std::pair{0, inner}, std::pair{rings, outer}})
        {
            const int a = toInt(id(ring, i)), b = toInt(id(ring, i + 1));
            sides[{std::min(a, b), std::max(a, b)}] = patch;
        }
    }
    mesh.buildConnectivity(sides);
    MeshRefinement refinement(mesh, 2);
    for (int k = 0; k < 2; ++k)
        (void)refinement.change(std::vector<CellChange>(
            static_cast<std::size_t>(refinement.mesh().numCells()), CellChange::REFINE));
    const UnstructuredMesh& fine = refinement.mesh();
    EXPECT_GE(fine.patchFaces("inner").size(), 4u * AROUND);
    for (const char* patch : {"inner", "outer"})
        for (FaceId f : fine.patchFaces(patch))
            for (NodeId n : fine.face(f).nodes)
                EXPECT_NEAR(fine.position(n).norm(), patch[0] == 'i' ? 1.0 : radius.back(), 3e-5);
    for (int c = 0; c < fine.numCells(); ++c)
        EXPECT_GT(fine.cell(CellId{c}).volume, 0.0);
}

TEST(MeshRefinement, Change_LineIntoAnArc_LeavesTheLineStraight)
{
    // The top goes along y = 1 up to x = 0 and then down along a circle.
    UnstructuredMesh mesh;
    const auto       height = [](double x) { return x <= 0.0 ? 1.0 : std::sqrt(4.0 - x * x) - 1.0; };
    for (int i = -4; i <= 4; ++i)
        for (const double y : {0.0, height(0.25 * i)})
            mesh.addNode(MeshNode{{0.25 * i, y}});
    std::unordered_map<std::pair<int, int>, int, PairHash> sides;
    const int wall = mesh.addPatch("wall"), rest = mesh.addPatch("rest");
    for (int i = 0; i < 8; ++i)
    {
        mesh.addCell(std::array{NodeId{2 * i}, NodeId{2 * i + 2}, NodeId{2 * i + 3}, NodeId{2 * i + 1}});
        sides[{2 * i, 2 * i + 2}]     = rest;
        sides[{2 * i + 1, 2 * i + 3}] = wall;
    }
    sides[{0, 1}] = sides[{16, 17}] = rest;
    mesh.buildConnectivity(sides);
    MeshRefinement refinement(mesh, 1);
    (void)refinement.change(std::vector<CellChange>(8, CellChange::REFINE));
    for (FaceId f : refinement.mesh().patchFaces("wall"))
        for (NodeId n : refinement.mesh().face(f).nodes)
        {
            const Eigen::Vector2d& p = refinement.mesh().position(n);
            // The first side of the arc gets half of its bend, 0.25 squared over 8 over 2.
            EXPECT_NEAR(p.y(), height(p.x()), p.x() <= 0.0 ? SMALL : p.x() < 0.25 ? 2.1e-3 : 2e-4);
        }
    for (FaceId f : refinement.mesh().patchFaces("rest"))
    {
        EXPECT_NEAR(std::min(refinement.mesh().face(f).centre.y(),
                             1.0 - std::abs(refinement.mesh().face(f).centre.x())), 0.0, SMALL);
    }
}
