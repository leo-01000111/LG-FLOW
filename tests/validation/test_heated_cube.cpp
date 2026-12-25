/**
 * Air in a cube with a hot and a cold side wall and four insulated sides, Pr = 0.71,
 * Ra = 10³ to 10⁶, solved for one half with symmetry in the middle.
 *
 * Reference: Tric, Labrosse and Betrouni (2000), Int. J. Heat Mass Transfer 43, 4043-4056:
 * average Nusselt numbers of a wall 1.0700, 2.0542, 4.3371 and 8.6407 (spectral method), as
 * quoted in Table 1 of Wang, Sadat and Prax (2012), https://arxiv.org/abs/1809.02502.
 */
#include "mesh/BoxMesher.hpp"
#include "solver/HeatTransfer.hpp"
#include "solver/UnstructuredNavierStokesSolver.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace
{
/// n steps from 0 to 1, about a third of the mean size at both ends.
std::vector<double> refined(int n)
{
    constexpr double    S = 1.5;
    std::vector<double> x;
    for (int i = 0; i <= n; ++i)
        x.push_back(0.5 + 0.5 * std::tanh(S * (2.0 * i / n - 1.0)) / std::tanh(S));
    return x;
}

/// Average Nusselt number of the hot wall. Lengths, temperatures and speeds are scaled with
/// the side, the temperature difference and sqrt(g beta dT L).
double nusselt(double rayleigh, int n)
{
    constexpr double PRANDTL      = 0.71;
    const double     conductivity = 1.0 / std::sqrt(PRANDTL * rayleigh);
    Config           c;
    for (const char* side : {"left", "right", "bottom", "top", "back"})
        c.set(std::string("bc.") + side + ".type", "WALL");
    c.set("bc.front.type", "SYMMETRY");
    c.set("solver.nu", std::sqrt(PRANDTL / rayleigh));
    c.set("solver.tolerance", 1e-6);
    c.set("heat.enabled", "true");
    c.set("heat.conductivity", conductivity);
    c.set("heat.expansion", 1.0);
    c.set("heat.gravity_y", -1.0);
    c.set("heat.reference_temperature", 0.0);
    c.set("bc.left.temperature", 0.5);
    c.set("bc.right.temperature", -0.5);

    const std::vector<double> x = refined(n);
    VolumeNavierStokesSolver  solver(c);
    solver.initialize(boxMesh(x, x, std::vector<double>(x.begin(), x.begin() + n / 2 + 1)));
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
    EXPECT_NEAR(hot, -cold, 1e-3 * hot);
    std::printf("Ra %.0e, %d cells: %d iterations\n", rayleigh, solver.mesh().numCells(), k);
    return hot / (0.5 * conductivity);  // half of the wall
}

void compare(double rayleigh, int n, double reference, double limit)
{
    const double found = nusselt(rayleigh, n);
    std::printf("Ra %.0e: Nu %.4f (%d^3), reference %.4f\n", rayleigh, found, n, reference);
    EXPECT_NEAR(found / reference, 1.0, limit);
}
}  // namespace

TEST(HeatedCube, Rayleigh1e3) { compare(1e3, 20, 1.0700, 0.002); }
TEST(HeatedCube, Rayleigh1e4) { compare(1e4, 40, 2.0542, 0.002); }
TEST(HeatedCube, Rayleigh1e5) { compare(1e5, 40, 4.3371, 0.002); }
TEST(HeatedCube, Rayleigh1e6) { compare(1e6, 48, 8.6407, 0.005); }
