/**
 * Air in a square cavity with a hot and a cold side wall and insulated floor and ceiling,
 * Pr = 0.71, Ra = 10³ to 10⁶.
 *
 * Reference: de Vahl Davis (1983), Int. J. Numer. Methods Fluids 3(3), 249-264: average
 * Nusselt numbers 1.118, 2.243, 4.519 and 8.800.
 *
 * HeatedCavityBlock puts a conducting square block of half the side in the middle.
 * Reference: House, Beckermann and Smith (1990), Numer. Heat Transfer A 18, 213-225, Table 3,
 * as quoted in https://github.com/tangency-labs/fieldcraft/pull/609: 4.6257, 4.5061 and
 * 4.3221 at Ra = 10⁵ for a block that conducts 0.2, 1 and 5 times as well as the fluid.
 */
#include "../TestMeshes.hpp"
#include "mesh/RectangleMesher.hpp"
#include "solver/HeatTransfer.hpp"
#include "solver/UnstructuredNavierStokesSolver.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <utility>

namespace
{
/// Average Nusselt number of the hot wall. Lengths, temperatures and speeds are scaled with
/// the side, the temperature difference and sqrt(g beta dT L).
double nusselt(double rayleigh, const UnstructuredMesh& mesh,
               const UnstructuredMesh* block = nullptr, double ratio = 1.0)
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
    if (block)
    {
        c.set("bc.shape.type", "WALL");
        c.set("bc.shape.thermal", "solid");
        c.set("solid.conductivity", ratio * conductivity);
    }
    UnstructuredNavierStokesSolver solver(c);
    solver.initialize(mesh, block);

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

/// The cells of an n x n mesh of the unit square inside the middle block, or all the others.
UnstructuredMesh region(int n, bool block)
{
    testmesh::Builder                     b;
    std::map<std::pair<int, int>, NodeId> nodes;
    const auto at = [&](int i, int j) {
        const auto found = nodes.find({i, j});
        if (found != nodes.end())
            return found->second;
        return nodes[{i, j}] = b.node(static_cast<double>(i) / n, static_cast<double>(j) / n);
    };
    const int  low = n / 4, high = 3 * n / 4;
    const auto inside = [&](int k) { return k >= low && k < high; };
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j)
            if ((inside(i) && inside(j)) == block)
                b.quad({at(i, j), at(i + 1, j), at(i + 1, j + 1), at(i, j + 1)},
                       testmesh::Cells::QUADS, false);
    for (int k = low; k < high; ++k)
    {
        b.edge(at(k, low), at(k + 1, low), "shape");
        b.edge(at(k, high), at(k + 1, high), "shape");
        b.edge(at(low, k), at(low, k + 1), "shape");
        b.edge(at(high, k), at(high, k + 1), "shape");
    }
    for (int k = 0; k < n && !block; ++k)
    {
        b.edge(at(k, 0), at(k + 1, 0), "bottom");
        b.edge(at(k, n), at(k + 1, n), "top");
        b.edge(at(0, k), at(0, k + 1), "left");
        b.edge(at(n, k), at(n, k + 1), "right");
    }
    return b.build();
}

/// Error on 80 x 80 cells, and extrapolated from 40 and 80 for a second-order method.
void compare(double rayleigh, double reference, double limitFine, double limitExtrapolated)
{
    const double coarse       = nusselt(rayleigh, rectangleMesh(40, 40, 1.0, 1.0));
    const double fine         = nusselt(rayleigh, rectangleMesh(80, 80, 1.0, 1.0));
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

TEST(HeatedCavityBlock, Rayleigh1e5)
{
    for (const auto& [ratio, reference] : {std::pair{0.2, 4.6257}, {1.0, 4.5061}, {5.0, 4.3221}})
    {
        std::array<double, 2> nu{};
        for (int level = 0; level < 2; ++level)
        {
            const int              n     = 40 << level;
            const UnstructuredMesh block = region(n, true);
            nu[static_cast<std::size_t>(level)] = nusselt(1e5, region(n, false), &block, ratio);
        }
        const double extrapolated = nu[1] + (nu[1] - nu[0]) / 3.0;
        std::printf("k ratio %.1f: Nu %.4f (40x40), %.4f (80x80), %.4f extrapolated, "
                    "reference %.4f\n", ratio, nu[0], nu[1], extrapolated, reference);
        EXPECT_NEAR(nu[1] / reference, 1.0, 0.01);
        EXPECT_NEAR(extrapolated / reference, 1.0, 0.005);
    }
}
