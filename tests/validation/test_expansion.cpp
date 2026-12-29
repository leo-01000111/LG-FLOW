/**
 * Turbulent water flow through a pipe that suddenly widens from 0.0788 m to 0.1524 m, with the
 * k-epsilon model. Re = 200 000 on the diameter and the mean speed of the wide pipe.
 *
 * Reference: the measurements that come with exercise 3 of
 * https://ccfd.github.io/courses/momp_lab03.html. At r = 0.07271 m the flow turns back
 * towards the inlet up to x = 0.331 m, at most with 13.1 % of the speed on the axis before the step.
 */
#include "solver/UnstructuredNavierStokesSolver.hpp"

#include "mesh/ShapeMesher.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace
{
constexpr double LINE = 0.07271, LENGTH = 0.331, BACKFLOW = 0.131;

struct Eddy
{
    double length{0.0};    ///< Where the flow at LINE no longer goes back [m].
    double backflow{0.0};  ///< Largest speed towards the inlet there over that on the axis.
};

Eddy solve(const char* file)
{
    Config c;
    c.load(std::string("cases/expansion/") + file);
    c.set("mesh.file", std::string("cases/expansion/expansion.draw"));
    c.set("bc.inlet.profile", std::string("cases/expansion/inlet.csv"));
    UnstructuredNavierStokesSolver solver(c);
    solver.initialize();
    int k = 0;
    while (k < 5000 && !solver.isConverged())
    {
        solver.iterate();
        ++k;
    }
    EXPECT_TRUE(solver.isConverged());

    const UnstructuredMesh&                mesh = solver.mesh();
    std::vector<std::pair<double, double>> along;
    double                                 axis = 0.0;
    for (int i = 0; i < mesh.numCells(); ++i)
    {
        const Eigen::Vector2d& centre = mesh.cell(CellId{i}).centre;
        const double           u      = solver.velocity()[CellId{i}].x();
        if (centre.x() > 0.0 && std::abs(centre.y() - LINE) < 0.001)
            along.emplace_back(centre.x(), u);
        if (centre.x() < 0.0)
            axis = std::max(axis, u);
    }
    std::ranges::sort(along);
    Eddy eddy;
    for (const auto& [x, u] : along)
    {
        eddy.backflow = std::max(eddy.backflow, -u / axis);
        if (u < 0.0)
            eddy.length = x;
    }
    std::printf("%s: %d cells, %d iterations, y+ %.2f: length %.3f m (%.3f), backflow %.3f (%.3f)\n",
                file, mesh.numCells(), k, solver.largestYPlus(), eddy.length, LENGTH, eddy.backflow,
                BACKFLOW);
    return eddy;
}
}  // namespace

TEST(Expansion, WallFunctions_Eddy_IsNearTheMeasurement)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    const Eddy eddy = solve("case.cfg");
    EXPECT_NEAR(eddy.length, LENGTH, 0.12 * LENGTH);
    EXPECT_NEAR(eddy.backflow, BACKFLOW, 0.04);
}

TEST(Expansion, TwoLayer_Eddy_IsNearTheMeasurement)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    const Eddy eddy = solve("case_walls.cfg");
    EXPECT_NEAR(eddy.length, LENGTH, 0.12 * LENGTH);
    EXPECT_NEAR(eddy.backflow, BACKFLOW, 0.04);
}
