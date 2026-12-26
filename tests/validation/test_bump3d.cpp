/**
 * Turbulent flow over a bump on a channel floor whose place varies across the channel, in 3D, with
 * the Spalart-Allmaras model at Re = 3 million per unit length. As in test_bump.cpp, but every
 * section is shifted along the flow by 0.3 sin^4(pi z), the wall with it. Symmetry at both sides.
 *
 * Reference: NASA Turbulence Modeling Resource, https://tmbwg.github.io/turbmodels/bump3d_sa.html,
 * Mach 0.2. On its finest grid of 14 million cells CFL3D has lift 0.02501 and drag 0.003590.
 */
#include "solver/UnstructuredNavierStokesSolver.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <numbers>
#include <vector>

namespace
{
/// From 0 to 1 in n steps, growing geometrically from `first`.
std::vector<double> graded(int n, double first)
{
    double low = 1.0, high = 3.0;
    for (int i = 0; i < 100; ++i)
    {
        const double r = 0.5 * (low + high);
        (first * (std::pow(r, n) - 1.0) / (r - 1.0) < 1.0 ? low : high) = r;
    }
    std::vector<double> x;
    for (int k = 0; k <= n; ++k)
        x.push_back((std::pow(low, k) - 1.0) / (std::pow(low, n) - 1.0));
    return x;
}

double floorHeight(double x)
{
    if (x <= 0.3 || x >= 1.2)
        return 0.0;
    return 0.05 * std::pow(std::sin(std::numbers::pi * (x / 0.9 - 1.0 / 3.0)), 4);
}

/// 7 n x 4 n x `across` cells.
VolumeMesh bump(int n, int across)
{
    const std::vector<double> far  = graded(n, 1e-3 / n);
    const std::vector<double> near = graded(n, 0.1 / n);
    const std::vector<double> up   = graded(4 * n, 1.28e-5 / n);
    std::vector<double>       x;
    for (std::size_t k = far.size(); k-- > 1;)
        x.push_back(-25.0 * far[k]);
    for (const double s : near)
        x.push_back(0.3 * s);
    for (int k = 1; k < 3 * n; ++k)
        x.push_back(0.3 + 0.9 * k / (3 * n));
    for (std::size_t k = near.size(); k-- > 0;)
        x.push_back(1.5 - 0.3 * near[k]);
    for (std::size_t k = 1; k < far.size(); ++k)
        x.push_back(1.5 + 25.0 * far[k]);

    VolumeMesh mesh;
    const int  nx = static_cast<int>(x.size()), ny = static_cast<int>(up.size());
    for (int k = 0; k <= across; ++k)
    {
        const double z     = static_cast<double>(k) / across;
        const double shift = 0.3 * std::pow(std::sin(std::numbers::pi * z), 4);
        for (const double s : up)
            for (const double xi : x)
            {
                // Straight again one length away. Long slanted cells upset second-order convection.
                const double away = std::max({0.0, -xi, xi - 1.5});
                const double fade = std::max(0.0, 1.0 - away);
                const double floor = floorHeight(xi);
                mesh.addNode({xi + shift * fade, floor + s * (5.0 - floor), z});
            }
    }
    const auto id = [=](int i, int j, int k) { return NodeId{(k * ny + j) * nx + i}; };
    std::map<VolumeMesh::FaceKey, int> patches;
    const auto patch = [&](const char* name, const std::vector<NodeId>& nodes) {
        patches[VolumeMesh::keyOf(nodes)] = mesh.addPatch(name);
    };
    for (int k = 0; k < across; ++k)
        for (int j = 0; j + 1 < ny; ++j)
            for (int i = 0; i + 1 < nx; ++i)
            {
                const std::vector<NodeId> c{id(i, j, k),     id(i + 1, j, k),
                                            id(i + 1, j + 1, k), id(i, j + 1, k),
                                            id(i, j, k + 1),     id(i + 1, j, k + 1),
                                            id(i + 1, j + 1, k + 1), id(i, j + 1, k + 1)};
                mesh.addCell(c);
                const double middle =
                    0.5 * (x[static_cast<std::size_t>(i)] + x[static_cast<std::size_t>(i) + 1]);
                if (i == 0)
                    patch("inlet", {c[0], c[3], c[7], c[4]});
                if (i + 2 == nx)
                    patch("outlet", {c[1], c[2], c[6], c[5]});
                if (j == 0)
                    patch(middle < 0.0 || middle > 1.5 ? "around" : "wall", {c[0], c[1], c[5], c[4]});
                if (j + 2 == ny)
                    patch("around", {c[3], c[2], c[6], c[7]});
                if (k == 0)
                    patch("around", {c[0], c[1], c[2], c[3]});
                if (k + 1 == across)
                    patch("around", {c[4], c[5], c[6], c[7]});
            }
    mesh.buildConnectivity(patches);
    return mesh;
}
}  // namespace

// On this mesh the pressure drag is too high, as it is with the codes of NASA: on 28 160 cells CFL3D
// has 0.00198 of it and 0.00517 in all. Measured once on
// 258 048 cells (24 and 16 in bump()): lift 0.02567, drag 0.003671, 0.003213 of it friction.
TEST(Bump3D, SpalartAllmaras_LiftAndDrag)
{
    constexpr int ITERATIONS = 3000;
    Config        c;
    c.set("mesh.dimensions", 3);
    c.set("solver.nu", 1.0 / 3e6);
    c.set("solver.turbulence", "SA");
    c.set("solver.alpha_u", 0.9);
    c.set("solver.alpha_p", 0.1);
    c.set("bc.inlet.type", "INLET");
    c.set("bc.inlet.value_x", 1.0);
    c.set("bc.outlet.type", "OUTLET");
    c.set("bc.around.type", "SYMMETRY");
    c.set("bc.wall.type", "WALL");
    VolumeNavierStokesSolver solver(c);
    solver.initialize(bump(12, 8));
    solver.setVelocity(VolumeNavierStokesSolver::CellField<Eigen::Vector3d>(
        solver.mesh(), Eigen::Vector3d(1.0, 0.0, 0.0)));
    for (int k = 0; k < ITERATIONS; ++k)
        solver.iterate();
    EXPECT_LT(solver.velocityResidual(), 1e-5);

    const auto   force    = solver.wallForces().front();
    const double lift     = 2.0 * force.total().y() / 1.5;
    const double drag     = 2.0 * force.total().x() / 1.5;
    const double friction = 2.0 * force.viscous.x() / 1.5;
    std::printf("lift %.5f, drag %.6f, of friction %.6f, across %.1e, y+ %.2f, residual %.1e\n", lift,
                drag, friction, 2.0 * force.total().z() / 1.5, solver.largestYPlus(),
                solver.velocityResidual());
    EXPECT_NEAR(lift / 0.02501, 1.0, 0.05);
    EXPECT_NEAR(friction / 0.003206, 1.0, 0.08);
    EXPECT_NEAR(drag / 0.003590, 1.0, 0.18);
}
