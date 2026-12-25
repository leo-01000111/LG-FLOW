/**
 * Turbulent flow over a bump on a channel floor with both turbulence models, Re = 3 million per
 * unit length. The wall goes from x = 0 to 1.5, with the bump from 0.3 to 1.2; the domain is
 * 5 high and reaches 25 before and behind the wall, with symmetry above and beside it.
 *
 * Reference: NASA Turbulence Modeling Resource, https://tmbwg.github.io/turbmodels/bump.html,
 * finest grid, Mach 0.2, CFL3D and FUN3D.
 *
 * The wake behind the wall settles slowly in the thin cells, and with it the lift, so the runs
 * stop after a fixed number of iterations. Measured once on 16 128 cells: with Spalart-Allmaras
 * after 20 000 iterations lift 0.02538, drag 0.003601 and friction 0.006455; with SST after
 * 17 000 iterations lift 0.02527. The friction on top is still too high on the small mesh here.
 */
#include "../TestMeshes.hpp"
#include "solver/UnstructuredNavierStokesSolver.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <string_view>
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

/// 7 n x 4 n cells.
UnstructuredMesh bump(int n)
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

    testmesh::Builder                b;
    std::vector<std::vector<NodeId>> node;
    for (const double xi : x)
    {
        node.emplace_back();
        for (const double s : up)
            node.back().push_back(b.node(xi, floorHeight(xi) + s * (5.0 - floorHeight(xi))));
    }
    for (std::size_t i = 0; i + 1 < x.size(); ++i)
    {
        for (std::size_t j = 0; j + 1 < up.size(); ++j)
            b.quad({node[i][j], node[i + 1][j], node[i + 1][j + 1], node[i][j + 1]},
                   testmesh::Cells::QUADS, false);
        const double middle = 0.5 * (x[i] + x[i + 1]);
        b.edge(node[i].front(), node[i + 1].front(),
               middle < 0.0 || middle > 1.5 ? "beside" : "wall");
        b.edge(node[i].back(), node[i + 1].back(), "top");
    }
    for (std::size_t j = 0; j + 1 < up.size(); ++j)
    {
        b.edge(node.front()[j], node.front()[j + 1], "inlet");
        b.edge(node.back()[j], node.back()[j + 1], "outlet");
    }
    return b.build();
}

constexpr int ITERATIONS = 8000;

struct Result
{
    double lift, drag, friction;  ///< Friction coefficient on the top of the bump.
};

Result run(const char* model, int n)
{
    constexpr double NU = 1.0 / 3e6;
    Config           c;
    c.set("solver.nu", NU);
    c.set("solver.turbulence", model);
    c.set("solver.alpha_u", 0.9);
    c.set("solver.alpha_p", 0.1);
    if (std::string_view(model) == "SST")
    {
        c.set("turbulence.intensity", 3.9e-4);
        c.set("turbulence.inlet_ratio", 0.009);
    }
    c.set("bc.inlet.type", "INLET");
    c.set("bc.inlet.value_x", 1.0);
    c.set("bc.outlet.type", "OUTLET");
    c.set("bc.top.type", "SYMMETRY");
    c.set("bc.beside.type", "SYMMETRY");
    c.set("bc.wall.type", "WALL");
    UnstructuredNavierStokesSolver solver(c);
    solver.initialize(bump(n));
    solver.setVelocity(
        UnstructuredField<Eigen::Vector2d>(solver.mesh(), Eigen::Vector2d(1.0, 0.0)));
    for (int k = 0; k < ITERATIONS; ++k)
        solver.iterate();
    EXPECT_LT(solver.velocityResidual(), 1e-5);

    const UnstructuredMesh& mesh = solver.mesh();
    double                  friction = 0.0, nearest = 1.0;
    for (FaceId f : mesh.patchFaces("wall"))
    {
        const MeshFace& face = mesh.face(f);
        const double    off  = std::abs(face.centre.x() - 0.75);
        if (off >= nearest)
            continue;
        nearest = off;
        const Eigen::Vector2d along(-face.normal.y(), face.normal.x());
        const double distance = (face.centre - mesh.cell(face.owner).centre).dot(face.normal);
        friction = 2.0 * NU * std::abs(solver.velocity()[face.owner].dot(along)) / distance;
    }
    const Eigen::Vector2d force = solver.wallForces().front().total();
    const Result          r{2.0 * force.y() / 1.5, 2.0 * force.x() / 1.5, friction};
    std::printf("%s, %d cells: lift %.5f, drag %.6f, friction %.6f, y+ %.2f, residual %.1e\n",
                model, mesh.numCells(), r.lift, r.drag, r.friction, solver.largestYPlus(),
                solver.velocityResidual());
    return r;
}
}  // namespace

TEST(Bump, SpalartAllmaras_LiftDragAndFriction)
{
    const Result r = run("SA", 12);
    EXPECT_NEAR(r.lift / 0.0249, 1.0, 0.05);
    EXPECT_NEAR(r.drag / 0.003567, 1.0, 0.05);
    EXPECT_NEAR(r.friction / 0.00615, 1.0, 0.20);
}

TEST(Bump, Sst_LiftDragAndFriction)
{
    const Result r = run("SST", 12);
    EXPECT_NEAR(r.lift / 0.02506, 1.0, 0.05);
    EXPECT_NEAR(r.drag / 0.003598, 1.0, 0.05);
    EXPECT_NEAR(r.friction / 0.005851, 1.0, 0.20);
}
