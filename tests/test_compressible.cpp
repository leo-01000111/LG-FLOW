#include "mesh/RectangleMesher.hpp"
#include "solver/BlockSystem.hpp"
#include "solver/CompressibleSolver.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <numbers>
#include <random>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{
/// A mesh of quadrilaterals between two curves over 0 to length.
UnstructuredMesh between(int nx, int ny, double length, const std::function<double(double)>& low,
                         const std::function<double(double)>& high)
{
    UnstructuredMesh mesh;
    const auto       id = [&](int i, int j) { return NodeId{j * (nx + 1) + i}; };
    for (int j = 0; j <= ny; ++j)
        for (int i = 0; i <= nx; ++i)
        {
            const double x = length * i / nx;
            mesh.addNode(MeshNode{{x, low(x) + (high(x) - low(x)) * j / ny}});
        }
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i)
            mesh.addCell(std::array{id(i, j), id(i + 1, j), id(i + 1, j + 1), id(i, j + 1)});
    const int bottom = mesh.addPatch("bottom"), top = mesh.addPatch("top"),
              left = mesh.addPatch("left"), right = mesh.addPatch("right");
    std::unordered_map<std::pair<int, int>, int, PairHash> sides;
    const auto side = [&](NodeId a, NodeId b, int patch) {
        sides[{std::min(toInt(a), toInt(b)), std::max(toInt(a), toInt(b))}] = patch;
    };
    for (int i = 0; i < nx; ++i)
    {
        side(id(i, 0), id(i + 1, 0), bottom);
        side(id(i, ny), id(i + 1, ny), top);
    }
    for (int j = 0; j < ny; ++j)
    {
        side(id(0, j), id(0, j + 1), left);
        side(id(nx, j), id(nx, j + 1), right);
    }
    mesh.buildConnectivity(sides);
    return mesh;
}

int solve(CompressibleSolver& solver, int most)
{
    int k = 0;
    for (; k < most && !solver.isConverged(); ++k)
        solver.iterate();
    return k;
}
}  // namespace

TEST(BlockSystem, Solve_RandomDominantSystem_FindsTheSolution)
{
    const UnstructuredMesh          mesh = rectangleMesh(12, 9, 1.0, 1.0);
    std::vector<std::array<int, 2>> links;
    for (int f = 0; f < mesh.numFaces(); ++f)
        links.push_back({toInt(mesh.face(FaceId{f}).owner), toInt(mesh.face(FaceId{f}).neighbour)});
    BlockSystem                            system(mesh.numCells(), links);
    std::mt19937                           random(1);
    std::uniform_real_distribution<double> any(-1.0, 1.0);
    const auto block = [&] { return Eigen::Matrix4d(Eigen::Matrix4d::NullaryExpr([&] { return any(random); })); };
    std::vector<Eigen::Vector4d> x(static_cast<std::size_t>(mesh.numCells())), b(x.size(), Eigen::Vector4d::Zero());
    for (Eigen::Vector4d& value : x)
        value = Eigen::Vector4d::NullaryExpr([&] { return any(random); });
    system.clear();
    for (int c = 0; c < mesh.numCells(); ++c)
    {
        system.diagonal(c) = block() + 10.0 * Eigen::Matrix4d::Identity();
        b[static_cast<std::size_t>(c)] += system.diagonal(c) * x[static_cast<std::size_t>(c)];
    }
    for (int f = 0; f < mesh.numInteriorFaces(); ++f)
    {
        const auto [p, q] = links[static_cast<std::size_t>(f)];
        system.ofNeighbour(f) = block();
        system.ofOwner(f)     = block();
        b[static_cast<std::size_t>(p)] += system.ofNeighbour(f) * x[static_cast<std::size_t>(q)];
        b[static_cast<std::size_t>(q)] += system.ofOwner(f) * x[static_cast<std::size_t>(p)];
    }
    const std::vector<Eigen::Vector4d> found = system.solve(b, 1e-12, 100);
    for (std::size_t c = 0; c < x.size(); ++c)
        EXPECT_NEAR((found[c] - x[c]).norm(), 0.0, 1e-9);
}

TEST(Gas, FluxJacobian_AnyState_IsTheDerivativeOfTheFlux)
{
    const Gas             gas;
    const Gas::State      s{9e4, {120.0, -310.0}, 280.0};
    const Eigen::Vector2d n(0.6, 0.8);
    const Gas::Conserved  u = gas.conserved(s);
    const Eigen::Matrix4d a = gas.fluxJacobian(s, n);
    for (int k = 0; k < 4; ++k)
    {
        const double   h = 1e-5 * std::abs(u[k]);
        Gas::Conserved high = u, low = u;
        high[k] += h;
        low[k] -= h;
        const Gas::Conserved slope =
            (gas.flux(gas.state(high), n) - gas.flux(gas.state(low), n)) / (2.0 * h);
        EXPECT_NEAR((slope - a.col(k)).norm(), 0.0, 1e-5 * (1.0 + a.col(k).norm()));
    }
}

TEST(Gas, Flux_ContactAtRestAndOneState_AreExact)
{
    const Gas             gas;
    const Eigen::Vector2d n(1.0, 0.0);
    // Warm and cold gas side by side: only the pressure acts.
    const Gas::Conserved f = gas.flux({1e5, {0.0, 0.0}, 300.0}, {1e5, {0.0, 0.0}, 600.0}, n);
    EXPECT_NEAR(f[0], 0.0, 1e-9);
    EXPECT_NEAR(f[1], 1e5, 1e-6);
    EXPECT_NEAR(f[3], 0.0, 1e-4);
    const Gas::State s{8e4, {150.0, 40.0}, 310.0};
    EXPECT_NEAR((gas.flux(s, s, n) - gas.flux(s, n)).norm(), 0.0, 1e-6);
}

TEST(CompressibleSolver, Iterate_SupersonicWedge_GivesTheObliqueShock)
{
    // Mach 2 on a wedge of 10 degrees. Anderson (2003), eq. 4.17: the shock stands at 39.31 degrees,
    // the pressure rises 1.707 times and the Mach number falls to 1.641.
    const double slope = std::tan(10.0 * std::numbers::pi / 180.0);
    Config       c;
    c.set("gas.viscosity", 0.0);
    c.set("solver.tolerance", 1e-5);
    c.set("bc.left.type", std::string("INLET"));
    c.set("bc.left.value_x", 2.0 * std::sqrt(1.4 * 287.05 * 300.0));
    c.set("bc.left.pressure", 1e5);
    c.set("bc.left.temperature", 300.0);
    c.set("bc.right.type", std::string("OUTLET"));
    c.set("bc.right.pressure", 1e5);
    c.set("bc.top.type", std::string("OUTLET"));
    c.set("bc.top.pressure", 1e5);
    c.set("bc.bottom.type", std::string("SYMMETRY"));
    CompressibleSolver solver(c);
    solver.initialize(between(60, 40, 1.5, [&](double x) { return std::max(0.0, x - 0.5) * slope; },
                              [](double) { return 1.2; }));
    const int steps = solve(solver, 500);
    double pressure = 0.0, mach = 0.0, area = 0.0;
    for (int k = 0; k < solver.mesh().numCells(); ++k)
    {
        const MeshCell& cell = solver.mesh().cell(CellId{k});
        const double    x    = cell.centre.x() - 0.5;
        if (x < 0.6 || cell.centre.y() > 0.6 * x)  // well behind the shock
            continue;
        pressure += cell.volume * solver.state(CellId{k}).pressure / 1e5;
        mach += cell.volume * solver.gas().mach(solver.state(CellId{k}));
        area += cell.volume;
    }
    std::printf("wedge: %d steps, residual %.1e, p %.4f, M %.4f\n", steps, solver.residual(),
                pressure / area, mach / area);
    EXPECT_NEAR(pressure / area, 1.707, 0.01);
    EXPECT_NEAR(mach / area, 1.641, 0.01);
}

TEST(CompressibleSolver, Iterate_ChokedNozzle_PassesTheIsentropicMassFlow)
{
    // Slowly changing area, so one-dimensional theory holds: Anderson (2003), eq. 5.21.
    for (const bool round : {false, true})
    {
        const double p0 = 2e5, t0 = 300.0, throat = 0.05;
        const auto   wall = [&](double x) {
            return throat * (1.0 + 0.3 * std::pow(std::sin(std::numbers::pi * (x - 0.5)), 2));
        };
        Config c;
        c.set("gas.viscosity", 0.0);
        c.set("solver.tolerance", 1e-6);
        c.set("mesh.axis", std::string(round ? "x" : "none"));
        c.set("bc.left.type", std::string("PRESSURE_INLET"));
        c.set("bc.left.pressure", p0);
        c.set("bc.left.temperature", t0);
        c.set("bc.right.type", std::string("OUTLET"));
        c.set("bc.right.pressure", 0.1 * p0);
        c.set("bc.top.type", std::string("WALL"));
        c.set("bc.bottom.type", std::string("SYMMETRY"));
        CompressibleSolver solver(c);
        solver.initialize(between(100, 10, 1.0, [](double) { return 0.0; }, wall));
        const int    steps = solve(solver, 500);
        const double area  = round ? std::numbers::pi * throat * throat : throat;
        const double ideal = area * p0 * std::sqrt(1.4 / (287.05 * t0)) * std::pow(1.2, -3.0);
        std::printf("nozzle: %d steps, residual %.1e, in %.4f, out %.4f, ideal %.4f\n", steps,
                    solver.residual(), solver.massFlowOut("left"), solver.massFlowOut("right"), ideal);
        EXPECT_TRUE(solver.isConverged());
        EXPECT_NEAR(solver.massFlowOut("right"), ideal, 0.01 * ideal);
        EXPECT_NEAR(solver.massFlowOut("left"), -solver.massFlowOut("right"), 1e-4 * ideal);
        // Without friction or shocks nothing is lost.
        for (int k = 0; k < solver.mesh().numCells(); ++k)
            EXPECT_NEAR(solver.gas().totalPressure(solver.state(CellId{k})), p0, 0.02 * p0);
    }
}

TEST(CompressibleSolver, Iterate_SlowChannelWithFriction_IsPoiseuilleFlow)
{
    const double height = 1e-3, length = 0.01, viscosity = 1.8e-3;
    Config       c;
    c.set("gas.viscosity", viscosity);
    c.set("solver.tolerance", 1e-7);
    c.set("bc.left.type", std::string("PRESSURE_INLET"));
    c.set("bc.left.pressure", 104500.0);
    c.set("bc.right.type", std::string("OUTLET"));
    c.set("bc.right.pressure", 100000.0);
    c.set("bc.top.type", std::string("WALL"));
    c.set("bc.bottom.type", std::string("WALL"));
    CompressibleSolver solver(c);
    solver.initialize(between(40, 20, length, [](double) { return 0.0; }, [&](double) { return height; }));
    const int steps = solve(solver, 2000);
    // Mean speed from the pressure gradient in the middle of the channel.
    double low = 0.0, high = 0.0, flow = 0.0;
    for (int j = 0; j < 20; ++j)
    {
        low += solver.state(CellId{j * 40 + 20}).pressure / 20.0;
        high += solver.state(CellId{j * 40 + 30}).pressure / 20.0;
        flow += solver.state(CellId{j * 40 + 25}).velocity.x() / 20.0;
    }
    const double ideal = (low - high) / (10.0 * length / 40.0) * height * height / (12.0 * viscosity);
    std::printf("channel: %d steps, residual %.1e, mean %.4f, ideal %.4f m/s\n", steps,
                solver.residual(), flow, ideal);
    EXPECT_TRUE(solver.isConverged());
    EXPECT_NEAR(flow, ideal, 0.02 * ideal);
}

TEST(CompressibleSolver, Iterate_MeshThatAdapts_IsFineAtTheShockOnly)
{
    // The wedge of above on a coarse mesh.
    const double slope = std::tan(10.0 * std::numbers::pi / 180.0);
    Config       c;
    c.set("gas.viscosity", 0.0);
    c.set("solver.tolerance", 1e-4);
    c.set("mesh.adapt", std::string("true"));
    c.set("mesh.adapt_every", 40);
    c.set("bc.left.type", std::string("INLET"));
    c.set("bc.left.value_x", 2.0 * std::sqrt(1.4 * 287.05 * 300.0));
    c.set("bc.left.pressure", 1e5);
    c.set("bc.left.temperature", 300.0);
    c.set("bc.right.type", std::string("OUTLET"));
    c.set("bc.right.pressure", 1e5);
    c.set("bc.top.type", std::string("OUTLET"));
    c.set("bc.top.pressure", 1e5);
    c.set("bc.bottom.type", std::string("SYMMETRY"));
    CompressibleSolver solver(c);
    solver.initialize(between(30, 20, 1.5, [&](double x) { return std::max(0.0, x - 0.5) * slope; },
                              [](double) { return 1.2; }));
    const int steps = solve(solver, 1000);
    EXPECT_TRUE(solver.isConverged());
    EXPECT_GE(solver.adaptions(), 2);

    // The shock starts at the wedge and stands at 39.31 degrees.
    const double angle = std::tan(39.31 * std::numbers::pi / 180.0);
    double       behind = 0.0, area = 0.0, smallest = 1.0, ahead = 1.0;
    for (int k = 0; k < solver.mesh().numCells(); ++k)
    {
        const MeshCell& cell = solver.mesh().cell(CellId{k});
        const double    x    = cell.centre.x() - 0.5;
        if (x > 0.6 && cell.centre.y() < 0.6 * x)
        {
            behind += cell.volume * solver.state(CellId{k}).pressure / 1e5;
            area += cell.volume;
        }
        if (x > 0.3 && std::abs(cell.centre.y() - angle * x) < 0.03)
            smallest = std::min(smallest, cell.volume);
        if (x < -0.1)
            ahead = std::min(ahead, cell.volume);
    }
    const double first = 0.05 * 0.06;
    std::printf("adapted wedge: %d steps, %d cells, p %.4f\n", steps, solver.mesh().numCells(),
                behind / area);
    EXPECT_NEAR(behind / area, 1.707, 0.01);
    EXPECT_LT(smallest, 0.08 * first);
    EXPECT_NEAR(ahead, first, 1e-9);
    EXPECT_LT(solver.mesh().numCells(), 600 * 16 / 2);
    // What comes in also goes out.
    EXPECT_NEAR(solver.massFlowOut("left") + solver.massFlowOut("right") + solver.massFlowOut("top"), 0.0,
                1e-3 * std::abs(solver.massFlowOut("left")));
}
