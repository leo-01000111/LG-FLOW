/**
 * Air in a square cavity with a hot and a cold side wall and insulated floor and ceiling,
 * Pr = 0.71, Ra = 10³ to 10⁶.
 *
 * Reference: de Vahl Davis (1983), Int. J. Numer. Methods Fluids 3(3), 249-264: average
 * Nusselt numbers 1.118, 2.243, 4.519 and 8.800.
 */
#include "mesh/RectangleMesher.hpp"
#include "solver/HeatTransfer.hpp"
#include "solver/UnstructuredNavierStokesSolver.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <string>

namespace
{
/// Average Nusselt number of the hot wall. Lengths, temperatures and speeds are scaled with
/// the side, the temperature difference and sqrt(g beta dT L).
double nusselt(double rayleigh, int n)
{
    constexpr double PRANDTL      = 0.71;
    const double     conductivity = 1.0 / std::sqrt(PRANDTL * rayleigh);
    Config           c;
    for (const char* side : {"left", "right", "bottom", "top"})
        c.set(std::string("bc.") + side + ".type", "WALL");
    c.set("solver.nu", std::sqrt(PRANDTL / rayleigh));
    c.set("solver.tolerance", 1e-7);
    c.set("solver.tolerance_continuity", 1e-6);
    c.set("heat.enabled", "true");
    c.set("heat.conductivity", conductivity);
    c.set("heat.expansion", 1.0);
    c.set("heat.gravity_y", -1.0);
    c.set("heat.reference_temperature", 0.0);
    c.set("bc.left.temperature", 0.5);
    c.set("bc.right.temperature", -0.5);
    UnstructuredNavierStokesSolver solver(c);
    solver.initialize(rectangleMesh(n, n, 1.0, 1.0));

    int k = 0;
    do
        solver.iterate();
    while (++k < 5000 && !solver.isConverged());
    EXPECT_TRUE(solver.isConverged());

    double hot = 0.0, cold = 0.0;
    for (const WallHeat& w : solver.heat()->wallHeat())
    {
        if (w.wall == "left")
            hot = w.heat;
        if (w.wall == "right")
            cold = w.heat;
    }
    EXPECT_NEAR(hot, -cold, 1e-4 * hot);
    return hot / conductivity;
}

/// Error on 80 x 80 cells, and extrapolated from 40 and 80 for a second-order method.
void compare(double rayleigh, double reference, double limitFine, double limitExtrapolated)
{
    const double coarse       = nusselt(rayleigh, 40);
    const double fine         = nusselt(rayleigh, 80);
    const double extrapolated = fine + (fine - coarse) / 3.0;
    std::printf("Ra %.0e: Nu %.4f (40x40), %.4f (80x80), %.4f extrapolated, reference %.3f\n",
                rayleigh, coarse, fine, extrapolated, reference);
    EXPECT_NEAR(fine / reference, 1.0, limitFine);
    EXPECT_NEAR(extrapolated / reference, 1.0, limitExtrapolated);
}
}  // namespace

// The limits are about 1.3 times the measured errors on 80 x 80 cells: 0.0, 0.2, 0.6 and
// 2.0 %. The reference itself is given as accurate to about 1 % at Ra = 10⁶.
TEST(HeatedCavity, Rayleigh1e3) { compare(1e3, 1.118, 0.002, 0.002); }
TEST(HeatedCavity, Rayleigh1e4) { compare(1e4, 2.243, 0.003, 0.003); }
TEST(HeatedCavity, Rayleigh1e5) { compare(1e5, 4.519, 0.008, 0.003); }
TEST(HeatedCavity, Rayleigh1e6) { compare(1e6, 8.800, 0.026, 0.006); }
