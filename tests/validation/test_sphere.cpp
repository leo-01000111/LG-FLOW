/**
 * Steady flow past a sphere at Re = 100, on the mesh file of cases/sphere: tetrahedra around a
 * quarter of the sphere.
 *
 * Reference: Schiller and Naumann (1933), Z. Ver. Dtsch. Ing. 77, 318-320, a fit to
 * measurements: C_D = 24/Re (1 + 0.15 Re^0.687) = 1.092. The mesh is coarse, to keep the file
 * small. With 20 470 cells the drag is 3 % above the fit, with 65 494 cells 1.6 %.
 */
#include "solver/UnstructuredNavierStokesSolver.hpp"
#include "utils/Config.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <numbers>

TEST(Sphere, Drag_Re100_MatchesSchillerNaumann)
{
    Config config;
    config.load("cases/sphere/case_re100.cfg");
    config.set<std::string>("mesh.file", "cases/sphere/sphere.msh");
    VolumeNavierStokesSolver solver(config);
    solver.initialize();
    for (int k = 0; k < 1000 && !solver.isConverged(); ++k)
        solver.iterate();
    ASSERT_TRUE(solver.isConverged());

    double force = 0.0;
    for (const WallForceIn<3>& wall : solver.wallForces())
        force += wall.pressure.x() + wall.viscous.x();
    // A quarter of ρ U² / 2 times the area of the circle.
    const double drag      = force / (0.5 * std::numbers::pi / 16.0);
    const double reference = 24.0 / 100.0 * (1.0 + 0.15 * std::pow(100.0, 0.687));
    std::printf("cells %d  C_D %.4f  reference %.4f\n", solver.mesh().numCells(), drag, reference);
    EXPECT_NEAR(drag / reference, 1.0, 0.08);
}
