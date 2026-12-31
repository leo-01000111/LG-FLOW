/**
 * A shock in a slender nozzle without friction, against the theory of one-dimensional flow.
 *
 * Behind the throat the gas is faster than sound up to a shock, which stands where the pressure behind it
 * leads to that at the outlet. Reference: Anderson, Modern Compressible Flow (2003), eqs. 3.30, 3.51,
 * 3.57, 3.63 and 5.20.
 */
#include "mesh/ShapeMesher.hpp"
#include "solver/CompressibleSolver.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{
constexpr double GAMMA = 1.4, REST_PRESSURE = 1e5, REST_TEMPERATURE = 300.0;
constexpr double LENGTH = 10.0, THROAT = 0.4 * LENGTH;
constexpr double AT_SHOCK = 1.25;  ///< Height there over that of the throat.

/// Height of the nozzle over that of the throat, 1.5 at both ends.
double height(double x)
{
    const double from = x < THROAT ? (THROAT - x) / THROAT : (x - THROAT) / (LENGTH - THROAT);
    return 1.0 + 0.5 * from * from;
}

double warmth(double mach) { return 1.0 + 0.5 * (GAMMA - 1.0) * mach * mach; }

double restPressureOver(double mach) { return std::pow(warmth(mach), GAMMA / (GAMMA - 1.0)); }

/// Area over that at the speed of sound.
double areaRatio(double mach)
{
    return std::pow(2.0 / (GAMMA + 1.0) * warmth(mach), 0.5 * (GAMMA + 1.0) / (GAMMA - 1.0)) / mach;
}

double machFor(double ratio, bool supersonic)
{
    double low = supersonic ? 1.0 : 1e-3, high = supersonic ? 5.0 : 1.0;
    for (int k = 0; k < 100; ++k)
    {
        const double middle = 0.5 * (low + high);
        ((areaRatio(middle) < ratio) == supersonic ? low : high) = middle;
    }
    return low;
}

struct Theory
{
    double before, behind;  ///< Mach numbers at the shock.
    double outlet;          ///< Pressure [Pa].
};

Theory theory()
{
    Theory t{};
    t.before = machFor(AT_SHOCK, true);
    t.behind = std::sqrt(warmth(t.before) / (GAMMA * t.before * t.before - 0.5 * (GAMMA - 1.0)));
    const double jump = 1.0 + 2.0 * GAMMA / (GAMMA + 1.0) * (t.before * t.before - 1.0);
    const double rest = REST_PRESSURE * jump * restPressureOver(t.behind) / restPressureOver(t.before);
    const double end  = machFor(height(LENGTH) / AT_SHOCK * areaRatio(t.behind), false);
    t.outlet          = rest / restPressureOver(end);
    return t;
}
}  // namespace

TEST(NozzleShock, Frictionless_StandsWhereOneDimensionalFlowSays)
{
    const Theory expected = theory();
    // Slender: the lower half is the straight line of symmetry, so the walls slope by 9 degrees at most.
    constexpr int       NX = 200, NY = 12;
    std::vector<double> x;
    for (int i = 0; i <= NX; ++i)
        x.push_back(LENGTH * i / NX);
    UnstructuredMesh             mesh;
    for (int j = 0; j <= NY; ++j)
        for (const double along : x)
            mesh.addNode(MeshNode{{along, height(along) * j / NY}});
    const auto id = [&](int i, int j) { return NodeId{j * (NX + 1) + i}; };
    std::unordered_map<std::pair<int, int>, int, PairHash> sides;
    const int  in = mesh.addPatch("in"), out = mesh.addPatch("out"), wall = mesh.addPatch("wall");
    const auto side = [&](NodeId a, NodeId b, int patch) {
        sides[{std::min(toInt(a), toInt(b)), std::max(toInt(a), toInt(b))}] = patch;
    };
    for (int j = 0; j < NY; ++j)
    {
        for (int i = 0; i < NX; ++i)
            mesh.addCell(std::array{id(i, j), id(i + 1, j), id(i + 1, j + 1), id(i, j + 1)});
        side(id(0, j), id(0, j + 1), in);
        side(id(NX, j), id(NX, j + 1), out);
    }
    for (int i = 0; i < NX; ++i)
    {
        side(id(i, 0), id(i + 1, 0), wall);
        side(id(i, NY), id(i + 1, NY), wall);
    }
    mesh.buildConnectivity(sides);

    Config c;
    c.set("gas.viscosity", 0.0);
    c.set("solver.tolerance", 1e-6);
    c.set("solver.cfl", 50.0);
    c.set("bc.in.type", std::string("PRESSURE_INLET"));
    c.set("bc.in.pressure", REST_PRESSURE);
    c.set("bc.in.temperature", REST_TEMPERATURE);
    c.set("bc.out.type", std::string("OUTLET"));
    c.set("bc.out.pressure", expected.outlet);
    c.set("bc.wall.type", std::string("SYMMETRY"));
    CompressibleSolver solver(c);
    solver.initialize(mesh);
    int steps = 0;
    for (; steps < 3000 && !solver.isConverged(); ++steps)
        solver.iterate();

    // Mean over the height of every column.
    std::vector<double> mach(NX, 0.0);
    for (int k = 0; k < NX * NY; ++k)
        mach[static_cast<std::size_t>(k % NX)] += solver.gas().mach(solver.state(CellId{k})) / NY;
    const auto   fastest = std::ranges::max_element(mach);
    const double largest = *fastest;
    auto         slower  = fastest;
    while (slower + 1 != mach.end() && *slower > 1.0)
        ++slower;
    const double shock = LENGTH * static_cast<double>(slower - mach.begin()) / NX;
    const double stands = THROAT + (LENGTH - THROAT) * std::sqrt(2.0 * (AT_SHOCK - 1.0));
    // At the speed of sound in the throat: Anderson eq. 5.21.
    const double choked = REST_PRESSURE * std::sqrt(GAMMA / (287.05 * REST_TEMPERATURE))
                          * std::pow(2.0 / (GAMMA + 1.0), 0.5 * (GAMMA + 1.0) / (GAMMA - 1.0));
    std::printf("nozzle shock: %d steps, residual %.1e, at %.3f (theory %.3f), Mach %.4f (theory "
                "%.4f to %.4f), mass flow %.3f (theory %.3f)\n",
                steps, solver.residual(), shock, stands, largest, expected.before, expected.behind,
                solver.massFlowOut("out"), choked);
    EXPECT_TRUE(solver.isConverged());
    EXPECT_NEAR(shock, stands, 0.01 * LENGTH);
    EXPECT_NEAR(largest, expected.before, 0.02 * expected.before);
    EXPECT_NEAR(solver.massFlowOut("out"), choked, 0.005 * choked);
}

TEST(NozzleShock, SeparatedFlow_SecondOrder_Settles)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    Config c;
    c.load("cases/nozzle/case.cfg");
    c.set("mesh.file", std::string("cases/nozzle/nozzle.draw"));
    c.set("mesh.cell", 0.006);
    c.set("solver.convection_scheme", std::string("linear_upwind"));
    c.set("solver.cfl", 30.0);
    c.set("bc.inlet.pressure", 111457.5);
    CompressibleSolver solver(c);
    solver.initialize();
    int steps = 0;
    for (; steps < 5000 && !solver.isConverged(); ++steps)
        solver.iterate();

    // Where the gas near the axis falls below the speed of sound again.
    double shock = 0.0;
    for (int k = 0; k < solver.mesh().numCells(); ++k)
    {
        const Eigen::Vector2d& centre = solver.mesh().cell(CellId{k}).centre;
        if (centre.y() < 0.012 && solver.gas().mach(solver.state(CellId{k})) > 1.0)
            shock = std::max(shock, centre.x());
    }
    std::printf("separated nozzle: %d steps, residual %.1e, shock at %.4f, mass flow %.4f\n", steps,
                solver.residual(), shock, solver.massFlowOut("outlet"));
    EXPECT_TRUE(solver.isConverged());
    // 0.247 to 0.248 on meshes from 3.5 to 6 mm; the first cell past it is the next one.
    EXPECT_NEAR(shock, 0.246, 0.006);
    EXPECT_NEAR(solver.massFlowOut("outlet"), 5.198, 0.02);
    EXPECT_NEAR(solver.massFlowOut("inlet"), -solver.massFlowOut("outlet"), 0.002);
}
