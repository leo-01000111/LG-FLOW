#include "mesh/BoxMesher.hpp"
#include "mesh/RectangleMesher.hpp"
#include "solver/UnstructuredNavierStokesSolver.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <string>
#include <vector>

namespace
{
Config settings(const std::string& model)
{
    Config c;
    c.set("solver.nu", 1e-4);
    c.set("solver.turbulence", model);
    c.set("solver.convection_scheme", "upwind");
    c.set("solver.tolerance", 1e-8);
    c.set("solver.tolerance_continuity", 1e-8);
    c.set("bc.bottom.type", "WALL");
    c.set("bc.top.type", "WALL");
    return c;
}

template <typename Solver>
void converge(Solver& solver)
{
    for (int k = 0; k < 2000 && !solver.isConverged(); ++k)
        solver.iterate();
    EXPECT_TRUE(solver.isConverged());
}

/// A channel in the y-z plane, two cells deep in x, against the same channel in 2D. The cells
/// are so deep that their diffusion in x does not count. Upwind, because how far linear upwind
/// may reach depends on all neighbours of a cell.
void expectSameAsInTwoDimensions(const std::string& model)
{
    Config c = settings(model);
    c.set("mesh.Ny", 10);
    c.set("mesh.wall_cell", 0.02);
    const std::vector<double> y = gridLines(c, "y", "bottom", "top");
    const std::vector<double> along{0.0, 0.1, 0.25, 0.45, 0.7, 1.0, 1.4, 2.0};

    Config flat = c;
    flat.set("bc.left.type", "INLET");
    flat.set("bc.left.value_x", 1.0);
    flat.set("bc.right.type", "OUTLET");
    UnstructuredNavierStokesSolver two(flat);
    two.initialize(rectangleMesh(along, y));

    Config deep = c;
    deep.set("mesh.dimensions", 3);
    deep.set("bc.back.type", "INLET");
    deep.set("bc.back.value_z", 1.0);
    deep.set("bc.front.type", "OUTLET");
    deep.set("bc.left.type", "SYMMETRY");
    deep.set("bc.right.type", "SYMMETRY");
    VolumeNavierStokesSolver three(deep);
    three.initialize(boxMesh(std::vector<double>{0.0, 50.0, 150.0}, y, along));

    converge(two);
    converge(three);
    for (int k = 0; k < three.mesh().numCells(); ++k)
    {
        const Eigen::Vector3d x = three.mesh().cell(CellId{k}).centre;
        int                   same = 0;
        while ((two.mesh().cell(CellId{same}).centre - Eigen::Vector2d(x.z(), x.y())).norm() > 1e-9)
            ASSERT_LT(++same, two.mesh().numCells());
        const Eigen::Vector3d u = three.velocity()[CellId{k}];
        const Eigen::Vector2d v = two.velocity()[CellId{same}];
        EXPECT_NEAR(u.x(), 0.0, 1e-5);
        EXPECT_NEAR(u.y(), v.y(), 1e-5);
        EXPECT_NEAR(u.z(), v.x(), 1e-5);
        const double eddy = two.turbulence()->inCell(CellId{same});
        EXPECT_NEAR(three.turbulence()->inCell(CellId{k}) / eddy, 1.0, 1e-4);
    }
    EXPECT_NEAR(three.largestYPlus() / two.largestYPlus(), 1.0, 1e-4);
}
}  // namespace

TEST(VolumeTurbulence, SpalartAllmaras_ChannelOfTwoCells_IsTheFlowInTwoDimensions)
{
    expectSameAsInTwoDimensions("SA");
}

TEST(VolumeTurbulence, Sst_ChannelOfTwoCells_IsTheFlowInTwoDimensions)
{
    expectSameAsInTwoDimensions("SST");
}

TEST(VolumeTurbulence, BoxMesh_WallCell_IsThinAtWallsOnly)
{
    Config c = settings("SA");
    c.set("mesh.wall_cell", 0.01);
    const VolumeMesh mesh = boxMesh(c);
    for (const char* side : {"bottom", "top"})
        for (const FaceId f : mesh.patchFaces(side))
            EXPECT_NEAR(std::abs(mesh.cell(mesh.face(f).owner).centre.y()
                                 - mesh.face(f).centre.y()),
                        0.005, 1e-12);
    for (const FaceId f : mesh.patchFaces("left"))
        EXPECT_NEAR(mesh.cell(mesh.face(f).owner).centre.x(), 0.5 / 16.0, 1e-12);
}
