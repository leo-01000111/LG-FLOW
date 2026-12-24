/**
 * Laminar flow around a cylinder in a channel: DFG benchmarks 2D-1 (steady, Re = 20) and
 * 2D-2 (periodic, Re = 100).
 *
 * References: Schäfer & Turek (1996), and the values published by the FEATFLOW project.
 */
#include "../TestMeshes.hpp"

#include "solver/UnstructuredNavierStokesSolver.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

namespace
{
constexpr double CD = 5.57953523384;
constexpr double CL = 0.010618948146;
constexpr double DP = 0.11752016697;

struct Level
{
    double drag;
    double lift;
    double pressureDrop;
};

Level solveCylinder(int n)
{
    Config config;
    config.set("solver.nu", 1e-3);
    config.set("solver.tolerance", 1e-8);
    config.set("solver.tolerance_continuity", 1e-7);
    config.set<std::string>("bc.inlet.type", "PARABOLIC_INLET");
    config.set("bc.inlet.value_x", 0.2);  // mean of a profile with maximum 0.3
    config.set<std::string>("bc.outlet.type", "OUTLET");
    config.set<std::string>("bc.walls.type", "WALL");
    config.set<std::string>("bc.cylinder.type", "WALL");
    UnstructuredNavierStokesSolver solver(config);
    solver.initialize(testmesh::cylinderChannel(n));

    const auto start = std::chrono::steady_clock::now();
    int        k     = 0;
    while (k < 5000 && !solver.isConverged())
    {
        solver.iterate();
        ++k;
    }
    EXPECT_TRUE(solver.isConverged());
    const std::chrono::duration<double> seconds = std::chrono::steady_clock::now() - start;

    Level result{};
    for (const WallForce& f : solver.wallForces())
        if (f.wall == "cylinder")
        {
            // 2 F/(rho U^2 D) with U = 0.2 and D = 0.1
            result.drag = 500.0 * f.total().x();
            result.lift = 500.0 * f.total().y();
        }
    // Pressure at the front and back of the cylinder: mean of the two faces that meet there,
    // or the face itself.
    const auto pressureAt = [&](double x) {
        double nearest = 1e9, sum = 0.0;
        int    count   = 0;
        for (FaceId f : solver.mesh().patchFaces("cylinder"))
        {
            const double d = (solver.mesh().face(f).centre - Eigen::Vector2d(x, 0.2)).norm();
            if (d < nearest * (1.0 - 1e-6))
            {
                nearest = d;
                sum     = 0.0;
                count   = 0;
            }
            if (d < nearest * (1.0 + 1e-6))
            {
                sum += solver.boundaryPressure(f);
                ++count;
            }
        }
        return sum / count;
    };
    result.pressureDrop = pressureAt(0.15) - pressureAt(0.25);
    std::printf("%4d %8d cells %5d iterations %7.1f s  cD %.5f (%+.2f %%)  cL %.6f  dp %.6f (%+.2f %%)\n",
                n, solver.mesh().numCells(), k, seconds.count(), result.drag,
                100.0 * (result.drag / CD - 1.0), result.lift, result.pressureDrop,
                100.0 * (result.pressureDrop / DP - 1.0));
    std::fflush(stdout);
    return result;
}
}  // namespace

TEST(CylinderRe20, RefinementStudy_AgainstReference_Converges)
{
    std::vector<Level> levels;
    for (const int n : {20, 40})  // 80: cD 5.5809, 0.02 % high, in about 4 minutes
        levels.push_back(solveCylinder(n));
    EXPECT_NEAR(levels.back().drag / CD, 1.0, 0.002);
    EXPECT_NEAR(levels.back().lift, CL, 0.001);
    EXPECT_NEAR(levels.back().pressureDrop / DP, 1.0, 0.003);
    EXPECT_LT(std::abs(levels[1].drag - CD), std::abs(levels[0].drag - CD));
}

// Vortex shedding at Re = 100, started from rest; the off-centre cylinder is enough to set it
// off. On 9 600 cells c_D reaches 3.225, c_L runs from -1.018 to 0.977 and St is 0.294.
TEST(CylinderRe100, PeriodicShedding_AgainstReference_Agrees)
{
    constexpr double CD_MAX = 3.2200, CL_MIN = -1.0206, CL_MAX = 0.9859, STROUHAL = 0.30188;
    constexpr double DT = 0.005, SETTLED = 5.5, END = 7.0;  // [s]

    Config config;
    config.set("solver.nu", 1e-3);
    config.set("solver.alpha_u", 0.9);
    config.set("solver.tolerance", 1e-5);
    config.set("solver.tolerance_continuity", 1e-3);
    config.set<std::string>("solver.time_scheme", "bdf2");
    config.set("solver.dt", DT);
    config.set<std::string>("bc.inlet.type", "PARABOLIC_INLET");
    config.set("bc.inlet.value_x", 1.0);  // mean of a profile with maximum 1.5
    config.set<std::string>("bc.outlet.type", "OUTLET");
    config.set<std::string>("bc.walls.type", "WALL");
    config.set<std::string>("bc.cylinder.type", "WALL");
    UnstructuredNavierStokesSolver solver(config);
    solver.initialize(testmesh::cylinderChannel(30));

    double              cdMax = 0.0, clMin = 0.0, clMax = 0.0, previous = 0.0;
    std::vector<double> upCrossings;  // times at which the lift turns positive
    while (solver.time() < END)
    {
        solver.advance();
        double cd = 0.0, cl = 0.0;
        for (const WallForce& f : solver.wallForces())
            if (f.wall == "cylinder")
            {
                cd = 20.0 * f.total().x();  // 2 F/(rho U^2 D) with U = 1 and D = 0.1
                cl = 20.0 * f.total().y();
            }
        if (solver.time() > SETTLED)
        {
            cdMax = std::max(cdMax, cd);
            clMin = std::min(clMin, cl);
            clMax = std::max(clMax, cl);
            if (previous < 0.0 && cl >= 0.0)
                upCrossings.push_back(solver.time() - DT * cl / (cl - previous));
        }
        previous = cl;
    }
    ASSERT_GE(upCrossings.size(), 3u);
    const double period = (upCrossings.back() - upCrossings.front())
                          / static_cast<double>(upCrossings.size() - 1);
    const double strouhal = 0.1 / period;
    std::printf("cD max %.4f  cL %.4f to %.4f  St %.4f\n", cdMax, clMin, clMax, strouhal);
    EXPECT_NEAR(cdMax / CD_MAX, 1.0, 0.01);
    EXPECT_NEAR(clMin / CL_MIN, 1.0, 0.05);
    EXPECT_NEAR(clMax / CL_MAX, 1.0, 0.06);
    EXPECT_NEAR(strouhal / STROUHAL, 1.0, 0.06);
}
