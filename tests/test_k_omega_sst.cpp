#include "TestMeshes.hpp"
#include "solver/UnstructuredNavierStokesSolver.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <stdexcept>

namespace
{
/// Channel 2 x 1 between two walls.
Config channel(double nu)
{
    Config c;
    c.set("solver.nu", nu);
    c.set("solver.convection_scheme", "upwind");
    c.set("solver.turbulence", "SST");
    c.set("bc.left.type", "INLET");
    c.set("bc.left.value_x", 1.0);
    c.set("bc.right.type", "OUTLET");
    c.set("bc.bottom.type", "WALL");
    c.set("bc.top.type", "WALL");
    return c;
}
}  // namespace

TEST(KOmegaSst, Initialize_Channel_StartsFromTheInletRatio)
{
    Config c = channel(1e-3);
    c.set("turbulence.inlet_ratio", 5.0);
    UnstructuredNavierStokesSolver solver(c);
    solver.initialize(testmesh::rectangle(4, 4, 2.0, 1.0, testmesh::Cells::QUADS));
    ASSERT_NE(solver.turbulence(), nullptr);
    for (int k = 0; k < solver.mesh().numCells(); ++k)
        EXPECT_NEAR(solver.turbulence()->inCell(CellId{k}), 5e-3, 1e-12);
    for (FaceId f : solver.mesh().patchFaces("left"))
        EXPECT_NEAR(solver.turbulence()->atFace(toInt(f)), 5e-3, 1e-12);
    for (FaceId f : solver.mesh().patchFaces("top"))
        EXPECT_NEAR(solver.turbulence()->atFace(toInt(f)), 0.0, 1e-15);
}

TEST(KOmegaSst, Solve_HighReynoldsNumber_RaisesTheFriction)
{
    const auto mesh = testmesh::rectangle(20, 16, 2.0, 1.0, testmesh::Cells::QUADS);
    Config     c    = channel(1e-5);
    UnstructuredNavierStokesSolver turbulent(c);
    c.set("solver.turbulence", "laminar");
    UnstructuredNavierStokesSolver laminar(c);
    laminar.initialize(mesh);
    turbulent.initialize(mesh);
    for (int k = 0; k < 300; ++k)
    {
        laminar.iterate();
        turbulent.iterate();
    }
    double largest = 0.0;
    for (int k = 0; k < mesh.numCells(); ++k)
    {
        EXPECT_GE(turbulent.turbulence()->inCell(CellId{k}), 0.0);
        largest = std::max(largest, turbulent.turbulence()->inCell(CellId{k}));
    }
    EXPECT_GT(largest, 10.0 * 1e-5);
    EXPECT_GT(turbulent.wallForces().front().viscous.x(),
              laminar.wallForces().front().viscous.x());
}

TEST(KOmegaSst, Construct_BadInletValues_Throw)
{
    for (const char* key : {"turbulence.inlet_ratio", "turbulence.intensity"})
    {
        Config c = channel(1e-3);
        c.set(key, 0.0);
        EXPECT_THROW(UnstructuredNavierStokesSolver{c}, std::invalid_argument) << key;
    }
}
