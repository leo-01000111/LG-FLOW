/**
 * Flow in a cube with a moving lid, solved for one half with symmetry in the middle.
 *
 * Reference: Oueslati, Ben Beya and Lili (2011), C. R. Mecanique 339, 655-665, Table 1: smallest
 * velocities on the centrelines of the middle plane, 48^3 cells refined at the walls. They quote
 * Ding et al. (41^3) beside it, who are up to 6 % away from them at Re = 1000.
 */
#include "../TestMeshes.hpp"
#include "solver/UnstructuredNavierStokesSolver.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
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

struct Smallest
{
    double value, position;
};

/// Smallest value of a profile, on the parabola through the three points around it.
Smallest smallest(const std::vector<double>& s, const std::vector<double>& v)
{
    const auto   k = static_cast<std::size_t>(std::min_element(v.begin() + 1, v.end() - 1) - v.begin());
    const double a = s[k] - s[k - 1], b = s[k + 1] - s[k];
    const double left = (v[k] - v[k - 1]) / a, right = (v[k + 1] - v[k]) / b;
    const double curvature = (right - left) / (a + b), slope = (left * b + right * a) / (a + b);
    const double step = -slope / (2.0 * curvature);
    return {v[k] + 0.5 * slope * step, s[k] + step};
}

struct Case
{
    double reynolds, u, y, v, x;
};

void compare(const Case& c, int n, double tolerance)
{
    Config config;
    config.set("solver.nu", 1.0 / c.reynolds);
    config.set("solver.tolerance", 1e-6);
    for (const std::string side : {"left", "right", "bottom", "top", "back"})
        config.set("bc." + side + ".type", "WALL");
    config.set("bc.top.value_x", 1.0);
    config.set("bc.front.type", "SYMMETRY");

    const std::vector<double> x = refined(n);
    VolumeNavierStokesSolver  solver(config);
    solver.initialize(testmesh::box(
        x, x, std::vector<double>(x.begin(), x.begin() + n / 2 + 1)));
    int k = 0;
    for (; k < 3000 && !solver.isConverged(); ++k)
        solver.iterate();
    EXPECT_TRUE(solver.isConverged());

    // The centrelines lie between cells of the last layer.
    const auto cell = [&](int i, int j) { return CellId{((n / 2 - 1) * n + j) * n + i}; };
    const auto at   = [&](const Eigen::Vector3d& point, CellId a, CellId b) -> Eigen::Vector3d {
        return 0.5 * (solver.velocityAt(a, point) + solver.velocityAt(b, point));
    };
    std::vector<double> middle, u, v;
    for (int i = 0; i < n; ++i)
    {
        const double s = solver.mesh().cell(cell(i, 0)).centre.x();
        middle.push_back(s);
        u.push_back(at({0.5, s, 0.5}, cell(n / 2 - 1, i), cell(n / 2, i)).x());
        v.push_back(at({s, 0.5, 0.5}, cell(i, n / 2 - 1), cell(i, n / 2)).y());
    }
    const Smallest su = smallest(middle, u), sv = smallest(middle, v);
    std::printf("Re %.0f, %d cells: u %.5f at y %.4f, v %.5f at x %.4f, %d iterations\n",
                c.reynolds, solver.mesh().numCells(), su.value, su.position, sv.value,
                sv.position, k);
    EXPECT_NEAR(su.value / c.u, 1.0, tolerance);
    EXPECT_NEAR(sv.value / c.v, 1.0, tolerance);
    EXPECT_NEAR(su.position, c.y, 0.02);
    EXPECT_NEAR(sv.position, c.x, 0.02);
}
}  // namespace

TEST(CubeCavity, Re100_SmallestVelocities)
{
    compare({100.0, -0.21361, 0.47702, -0.24971, 0.81026}, 32, 0.03);
}

TEST(CubeCavity, Re400_SmallestVelocities)
{
    compare({400.0, -0.22979, 0.22433, -0.37685, 0.87127}, 32, 0.03);
}

TEST(CubeCavity, Re1000_SmallestVelocities)
{
    compare({1000.0, -0.27447, 0.12162, -0.42946, 0.90410}, 48, 0.05);
}
