/**
 * Laminar flow over a backward-facing step, Re = 800 on the channel height and the mean speed
 * at the inlet. The inlet is the upper half of the channel, right at the step.
 *
 * Reference: Gartling (1990), Int. J. Numer. Methods Fluids 11(7), 953-967: the flow comes back
 * to the floor 6.10 channel heights behind the step, and leaves the ceiling from 4.85 to 10.48.
 */
#include "mesh/ShapeMesher.hpp"
#include "solver/UnstructuredNavierStokesSolver.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <utility>
#include <vector>

namespace
{
constexpr double LENGTH = 20.0;  ///< Behind the step, in channel heights.

constexpr double CORNER = 0.5;   ///< Part behind the step with a small eddy of its own.

struct Separation
{
    double floorEnd = 0.0, ceilingStart = 0.0, ceilingEnd = 0.0;
};

/// Distances from the step where the flow next to a wall changes direction.
std::vector<double> turningPoints(const UnstructuredNavierStokesSolver& solver, const char* wall,
                                  double step)
{
    const UnstructuredMesh&                mesh = solver.mesh();
    std::vector<std::pair<double, double>> along;
    for (FaceId f : mesh.patchFaces(wall))
    {
        const CellId cell = mesh.face(f).owner;
        const double x    = mesh.cell(cell).centre.x() - step;
        if (x > CORNER)
            along.emplace_back(x, solver.velocity()[cell].x());
    }
    std::ranges::sort(along);
    std::vector<double> points;
    for (std::size_t k = 1; k < along.size(); ++k)
    {
        const auto& [a, before] = along[k - 1];
        const auto& [b, after]  = along[k];
        if (before * after < 0.0)
            points.push_back(a - before * (b - a) / (after - before));
    }
    return points;
}

/// @param n Cells across the channel.
Separation solve(int n)
{
    const double step = 1.0 / n;  // one column of cells, as far upstream as the mesh goes
    Config       c;
    c.set("mesh.Lx", LENGTH + step);
    c.set("mesh.Ly", 1.0);
    c.set("mesh.Nx", static_cast<int>(LENGTH) * n + 1);
    c.set("mesh.Ny", n);
    c.set("shape.type", "rectangle");
    c.set("shape.x", 0.5 * step);
    c.set("shape.y", 0.25);
    c.set("shape.width", step);
    c.set("shape.height", 0.5);
    c.set("solver.nu", 1.0 / 800.0);
    c.set("solver.convection_scheme", "linear_upwind");
    c.set("solver.tolerance", 1e-6);
    c.set("solver.tolerance_continuity", 1e-5);
    c.set("bc.left.type", "PARABOLIC_INLET");
    c.set("bc.left.value_x", 1.0);
    c.set("bc.right.type", "OUTLET");
    c.set("bc.top.type", "WALL");
    c.set("bc.bottom.type", "WALL");
    UnstructuredNavierStokesSolver solver(c);
    solver.initialize(ShapeMesher::mesh(c));
    int k = 0;
    do
        solver.iterate();
    while (++k < 10000 && !solver.isConverged());
    EXPECT_TRUE(solver.isConverged());

    const std::vector<double> floor = turningPoints(solver, "bottom", step);
    const std::vector<double> ceiling = turningPoints(solver, "top", step);
    EXPECT_EQ(floor.size(), 1u);
    EXPECT_EQ(ceiling.size(), 2u);
    if (floor.size() != 1 || ceiling.size() != 2)
        return {};
    std::printf("%d cells across: floor %.3f, ceiling %.3f to %.3f\n", n, floor[0], ceiling[0],
                ceiling[1]);
    return {floor[0], ceiling[0], ceiling[1]};
}
}  // namespace

TEST(Step, Re800_Separation_MatchesGartling)
{
    const Separation coarse = solve(20), fine = solve(40);
    // For a second-order method.
    const auto extrapolate = [](double a, double b) { return b + (b - a) / 3.0; };
    const double floorEnd     = extrapolate(coarse.floorEnd, fine.floorEnd);
    const double ceilingStart = extrapolate(coarse.ceilingStart, fine.ceilingStart);
    const double ceilingEnd   = extrapolate(coarse.ceilingEnd, fine.ceilingEnd);
    std::printf("extrapolated: floor %.3f, ceiling %.3f to %.3f; reference 6.10, 4.85 to 10.48\n",
                floorEnd, ceilingStart, ceilingEnd);
    EXPECT_NEAR(fine.floorEnd / 6.10, 1.0, 0.04);
    EXPECT_NEAR(floorEnd / 6.10, 1.0, 0.015);
    EXPECT_NEAR(ceilingStart / 4.85, 1.0, 0.015);
    EXPECT_NEAR(ceilingEnd / 10.48, 1.0, 0.015);
}
