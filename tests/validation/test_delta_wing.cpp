/**
 * Surfaces without thickness and fans in 3D.
 *
 * Wing: a flat delta wing of aspect ratio 1 with sharp edges at 20 degrees. Reference: the lift
 * measured by Tosti (1947) in Polhamus, "A concept of the vortex lift of sharp-edge delta wings
 * based on a leading-edge-suction analogy", NASA TN D-3767 (1966), fig. 12: CL = 0.71, read from
 * the chart. His formula, eq. 15, with Kp = 1.3 and Kv = 3.15 from figs. 6 and 9, gives 0.74.
 *
 * Disc: a fan alone in moving air. Reference: actuator disc theory. The pressure rise is
 * rho / 2 (V2^2 - V0^2), and the mean speed through the disc is (V0 + V2) / 2.
 */
#include "solver/UnstructuredNavierStokesSolver.hpp"

#include "mesh/ShapeMesher.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <numbers>
#include <string>

namespace
{
constexpr double SPEED = 10.0, DENSITY = 1.2;

/// Air moving in x through a box whose other sides are open to slip along; half of the flow, with
/// the symmetry plane at z = 0.
Config freeAir(double lx, double ly, double lz, double cell)
{
    Config c;
    c.set("mesh.dimensions", 3);
    c.set("mesh.Lx", lx);
    c.set("mesh.Ly", ly);
    c.set("mesh.Lz", lz);
    c.set("mesh.Nx", static_cast<int>(std::lround(lx / cell)));
    c.set("mesh.Ny", static_cast<int>(std::lround(ly / cell)));
    c.set("mesh.Nz", static_cast<int>(std::lround(lz / cell)));
    c.set("solver.rho", DENSITY);
    c.set("solver.nu", 1e-5);
    c.set("solver.convection_scheme", std::string("linear_upwind"));
    c.set("solver.tolerance", 1e-5);
    c.set("solver.tolerance_continuity", 1e-4);
    c.set("bc.left.type", std::string("INLET"));
    c.set("bc.left.value_x", SPEED);
    c.set("bc.right.type", std::string("OUTLET"));
    for (const char* side : {"bottom", "top", "back", "front"})
        c.set(std::string("bc.") + side + ".type", std::string("SYMMETRY"));
    return c;
}

int solve(VolumeNavierStokesSolver& solver)
{
    solver.initialize();
    int k = 0;
    for (; k < 2000 && !solver.isConverged(); ++k)
        solver.iterate();
    EXPECT_TRUE(solver.isConverged());
    return k;
}
}  // namespace

TEST(DeltaWing, At20Degrees_Lift_IsNearTheMeasurement)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    constexpr double MEASURED = 0.71, HALF_AREA = 0.125;
    Config c = freeAir(8.0, 5.0, 2.5, 0.41);
    c.set("solver.turbulence", std::string("SA"));
    c.set("sheet.1.file", std::string("cases/delta_wing/slender.draw"));
    c.set("sheet.1.name", std::string("wing"));
    c.set("sheet.1.plane", std::string("xz"));
    c.set("sheet.1.x", 3.0);
    c.set("sheet.1.y", 2.5);
    c.set("sheet.1.angle", -20.0);
    c.set("sheet.1.cell", 0.03);
    c.set("mesh.region.1.shape", std::string("sphere"));
    c.set("mesh.region.1.x", 3.1);
    c.set("mesh.region.1.y", 2.55);
    c.set("mesh.region.1.z", 0.0);
    c.set("mesh.region.1.radius", 0.6);
    c.set("mesh.region.1.cell", 0.06);
    VolumeNavierStokesSolver solver(c);
    const int                iterations = solve(solver);
    for (const auto& wall : solver.wallForces())
    {
        const Eigen::Vector3d force = wall.total() / (0.5 * DENSITY * SPEED * SPEED * HALF_AREA);
        std::printf("%d cells, %d iterations: CL %.3f (%.2f), CD %.3f\n", solver.mesh().numCells(),
                    iterations, force.y(), MEASURED, force.x());
        EXPECT_NEAR(force.y(), MEASURED, 0.1 * MEASURED);
        // Without suction at the edges the force is square to the wing.
        EXPECT_NEAR(force.x() / force.y(), std::tan(20.0 * std::numbers::pi / 180.0), 0.03);
    }
}

TEST(FanDisc, InMovingAir_Flow_MatchesActuatorDiscTheory)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    constexpr double JUMP = 200.0;
    Config c = freeAir(0.8, 0.5, 0.25, 0.04);
    c.set("solver.nu", 5e-4);  // so that the edge of the jet stays smooth; Re = 1000 on the disc
    c.set("sheet.1.file", std::string("cases/delta_wing/fan.draw"));
    c.set("sheet.1.name", std::string("fan"));
    c.set("sheet.1.plane", std::string("yz"));
    c.set("sheet.1.x", 0.3);
    c.set("sheet.1.y", 0.25);
    c.set("sheet.1.cell", 0.003);
    c.set("bc.fan.type", std::string("FAN"));
    c.set("bc.fan.pressure_jump", JUMP);
    VolumeNavierStokesSolver solver(c);
    const int                iterations = solve(solver);
    ASSERT_EQ(solver.fans().size(), 1u);
    const FanResult fan    = solver.fans().front();
    const double    speed  = fan.flow / fan.area;
    const double    theory = 0.5 * (SPEED + std::sqrt(SPEED * SPEED + 2.0 * JUMP / DENSITY));
    std::printf("%d cells, %d iterations: %.2f m/s through the disc (%.2f)\n",
                solver.mesh().numCells(), iterations, speed, theory);
    EXPECT_NEAR(speed, theory, 0.05 * theory);
}
