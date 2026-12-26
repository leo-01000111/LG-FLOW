#include "TestMeshes.hpp"
#include "mesh/RectangleMesher.hpp"
#include "solver/UnstructuredNavierStokesSolver.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <stdexcept>

namespace
{
/// Channel 2 x 1 between two walls at Re = 10 / nu.
Config channel(double nu)
{
    Config c;
    c.set("solver.nu", nu);
    c.set("bc.left.type", "INLET");
    c.set("bc.left.value_x", 1.0);
    c.set("bc.right.type", "OUTLET");
    c.set("bc.bottom.type", "WALL");
    c.set("bc.top.type", "WALL");
    return c;
}
}  // namespace

TEST(EddyViscosity, WallDistance_Channel_IsDistanceToTheNearestWall)
{
    Config c = channel(0.01);
    c.set("solver.turbulence", "SA");
    UnstructuredNavierStokesSolver solver(c);
    solver.initialize(testmesh::rectangle(8, 8, 2.0, 1.0, testmesh::Cells::TRIANGLES, 0.2));
    ASSERT_NE(solver.turbulence(), nullptr);
    for (int k = 0; k < solver.mesh().numCells(); ++k)
    {
        const double y = solver.mesh().cell(CellId{k}).centre.y();
        EXPECT_NEAR(solver.turbulence()->wallDistance(CellId{k}), std::min(y, 1.0 - y), 1e-12);
    }
}

// A start from rest blows up around tilted aerofoils.
TEST(EddyViscosity, Initialize_WithAnInlet_StartsFromItsVelocity)
{
    const auto mesh = testmesh::rectangle(8, 8, 2.0, 1.0, testmesh::Cells::QUADS, 0.2);
    Config     c    = channel(0.01);
    c.set("bc.left.value_y", 0.5);
    UnstructuredNavierStokesSolver laminar(c);
    c.set("solver.turbulence", "SA");
    UnstructuredNavierStokesSolver turbulent(c);
    laminar.initialize(mesh);
    turbulent.initialize(mesh);
    EXPECT_NEAR(laminar.velocity()[CellId{20}].norm(), 0.0, 1e-14);
    EXPECT_NEAR((turbulent.velocity()[CellId{20}] - Eigen::Vector2d(1.0, 0.5)).norm(), 0.0, 1e-14);
}

// Without turbulence at the inlet the model has nothing to amplify.
TEST(EddyViscosity, Solve_NoTurbulenceAtTheInlet_StaysLaminar)
{
    const auto mesh = testmesh::rectangle(8, 8, 2.0, 1.0, testmesh::Cells::QUADS, 0.2);
    Config     c    = channel(0.01);
    UnstructuredNavierStokesSolver laminar(c);
    c.set("solver.turbulence", "SA");
    c.set("turbulence.inlet_ratio", 0.0);
    UnstructuredNavierStokesSolver turbulent(c);
    laminar.initialize(mesh);
    turbulent.initialize(mesh);
    for (int k = 0; k < 1000 && !(laminar.isConverged() && turbulent.isConverged()); ++k)
    {
        laminar.iterate();
        turbulent.iterate();
    }
    for (int k = 0; k < mesh.numCells(); ++k)
        EXPECT_NEAR((laminar.velocity()[CellId{k}] - turbulent.velocity()[CellId{k}]).norm(), 0.0,
                    1e-4);
}

// Fast flow between walls raises the eddy viscosity well above its inlet value, and with it
// the friction.
TEST(EddyViscosity, Solve_HighReynoldsNumber_RaisesTheFriction)
{
    const auto mesh = testmesh::rectangle(20, 16, 2.0, 1.0, testmesh::Cells::QUADS);
    Config     c    = channel(1e-5);
    c.set("solver.convection_scheme", "upwind");
    UnstructuredNavierStokesSolver laminar(c);
    c.set("solver.turbulence", "SA");
    UnstructuredNavierStokesSolver turbulent(c);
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

// ν̃ jumps between two states here if the slope of f_w is not in the matrix.
TEST(EddyViscosity, Solve_ShortChannel_Converges)
{
    Config c = channel(1e-4);
    c.set("solver.turbulence", "SA");
    c.set("solver.tolerance", 1e-6);
    c.set("mesh.Lx", 2.0);
    c.set("mesh.wall_cell", 0.02);
    UnstructuredNavierStokesSolver solver(c);
    solver.initialize(rectangleMesh(c));
    for (int k = 0; k < 500 && !solver.isConverged(); ++k)
        solver.iterate();
    EXPECT_TRUE(solver.isConverged());
}

TEST(EddyViscosity, Construct_UnsupportedCombinations_Throw)
{
    Config c = channel(0.01);
    c.set("solver.turbulence", "SA");
    Config transient = c, heat = c, inlet = c;
    transient.set("solver.time_scheme", "bdf2");
    heat.set("heat.enabled", "true");
    inlet.set("turbulence.inlet_ratio", -1.0);
    EXPECT_THROW(UnstructuredNavierStokesSolver{transient}, std::invalid_argument);
    EXPECT_THROW(UnstructuredNavierStokesSolver{heat}, std::invalid_argument);
    EXPECT_THROW(UnstructuredNavierStokesSolver{inlet}, std::invalid_argument);
}
