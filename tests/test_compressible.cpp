#include "mesh/RectangleMesher.hpp"
#include "solver/BlockSystem.hpp"
#include "solver/CompressibleSolver.hpp"
#include "utils/Parallel.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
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

/// Hexahedra on a grid of nx x ny x nz cells, with corners at `place` of three numbers from 0 to 1.
VolumeMesh block(int nx, int ny, int nz, const std::function<Eigen::Vector3d(double, double, double)>& place)
{
    VolumeMesh mesh;
    const auto id = [&](int i, int j, int k) { return NodeId{(k * (ny + 1) + j) * (nx + 1) + i}; };
    for (int k = 0; k <= nz; ++k)
        for (int j = 0; j <= ny; ++j)
            for (int i = 0; i <= nx; ++i)
                mesh.addNode(place(static_cast<double>(i) / nx, static_cast<double>(j) / ny,
                                   static_cast<double>(k) / nz));
    const std::array<int, 6> sides{mesh.addPatch("left"), mesh.addPatch("right"), mesh.addPatch("bottom"),
                                   mesh.addPatch("top"),  mesh.addPatch("back"),  mesh.addPatch("front")};
    std::map<VolumeMesh::FaceKey, int> patches;
    for (int k = 0; k < nz; ++k)
        for (int j = 0; j < ny; ++j)
            for (int i = 0; i < nx; ++i)
            {
                const std::array n{id(i, j, k),         id(i + 1, j, k),         id(i + 1, j + 1, k),
                                   id(i, j + 1, k),     id(i, j, k + 1),         id(i + 1, j, k + 1),
                                   id(i + 1, j + 1, k + 1), id(i, j + 1, k + 1)};
                mesh.addCell(n);
                const auto side = [&](bool there, int patch, int a, int b, int c, int d) {
                    if (there)
                        patches[VolumeMesh::keyOf(std::array{n[static_cast<std::size_t>(a)], n[static_cast<std::size_t>(b)],
                                                             n[static_cast<std::size_t>(c)], n[static_cast<std::size_t>(d)]})] =
                            sides[static_cast<std::size_t>(patch)];
                };
                side(i == 0, 0, 0, 3, 7, 4);
                side(i == nx - 1, 1, 1, 2, 6, 5);
                side(j == 0, 2, 0, 1, 5, 4);
                side(j == ny - 1, 3, 3, 2, 6, 7);
                side(k == 0, 4, 0, 1, 2, 3);
                side(k == nz - 1, 5, 4, 5, 6, 7);
            }
    mesh.buildConnectivity(patches);
    return mesh;
}

template <int Dim>
int solve(CompressibleSolverIn<Dim>& solver, int most)
{
    int k = 0;
    for (; k < most && !solver.isConverged(); ++k)
        solver.iterate();
    return k;
}
}  // namespace

TEST(BlockSystem, Solve_RandomDominantSystem_FindsTheSolution)
{
    const UnstructuredMesh          mesh = rectangleMesh(60, 40, 1.0, 1.0);  // several blocks of the factorisation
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

TEST(CompressibleSolver, Iterate_AnyNumberOfThreads_GivesTheSameNumbers)
{
    std::vector<std::vector<Eigen::Vector4d>> results;
    for (const char* threads : {"1", "3", "8"})
    {
        Config c;
        for (const auto& [key, value] : std::map<std::string, std::string>{
                 {"mesh.Nx", "64"}, {"mesh.Ny", "40"}, {"solver.compressible", "true"}, {"solver.turbulence", "SST"},
                 {"gas.viscosity", "1e-4"}, {"solver.threads", threads}, {"bc.left.type", "INLET"},
                 {"bc.left.value_x", "200"}, {"bc.left.temperature", "300"}, {"bc.left.pressure", "100000"},
                 {"bc.right.type", "OUTLET"}, {"bc.right.pressure", "100000"}, {"bc.bottom.type", "WALL"},
                 {"bc.top.type", "SYMMETRY"}})
            c.set(key, value);
        CompressibleSolver solver(c);
        solver.initialize();
        for (int k = 0; k < 8; ++k)
            solver.iterate();
        std::vector<Eigen::Vector4d>& result = results.emplace_back();
        for (int k = 0; k < solver.mesh().numCells(); ++k)
        {
            const CompressibleSolver::State& s = solver.state(CellId{k});
            result.emplace_back(s.pressure, s.velocity.x(), s.velocity.y(), s.temperature);
        }
    }
    Parallel::setThreads(0);
    EXPECT_TRUE(results[0] == results[1]);
    EXPECT_TRUE(results[0] == results[2]);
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

TEST(Gas, FluxJacobian_AnyStateIn3D_IsTheDerivativeOfTheFlux)
{
    using Gas3 = GasIn<3>;
    const Gas3            gas;
    const Gas3::State     s{9e4, {120.0, -310.0, 75.0}, 280.0};
    const Eigen::Vector3d n = Eigen::Vector3d(0.6, 0.8, -0.5).normalized();
    const Gas3::Conserved u = gas.conserved(s);
    const Gas3::Jacobian  a = gas.fluxJacobian(s, n);
    for (int k = 0; k < 5; ++k)
    {
        const double    h    = 1e-5 * std::abs(u[k]);
        Gas3::Conserved high = u, low = u;
        high[k] += h;
        low[k] -= h;
        const Gas3::Conserved slope = (gas.flux(gas.state(high), n) - gas.flux(gas.state(low), n)) / (2.0 * h);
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

TEST(CompressibleSolver, Iterate_OutletIntoVeryLowPressure_LeavesAtTheSpeedOfSound)
{
    Config     c;
    c.set("gas.viscosity", 0.0);
    c.set("solver.tolerance", 1e-6);
    c.set("bc.left.type", std::string("PRESSURE_INLET"));
    c.set("bc.left.pressure", 2e5);
    c.set("bc.left.temperature", 300.0);
    c.set("bc.right.type", std::string("OUTLET"));
    c.set("bc.right.pressure", 1e3);
    c.set("bc.top.type", std::string("SYMMETRY"));
    c.set("bc.bottom.type", std::string("SYMMETRY"));
    CompressibleSolver solver(c);
    solver.initialize(between(30, 3, 1.0, [](double) { return 0.0; }, [](double x) { return 0.13 - 0.03 * x; }));
    solve(solver, 1000);
    // As much as can pass the opening: Anderson (2003), eq. 5.21.
    const double ideal = 0.1 * 2e5 * std::sqrt(1.4 / (287.05 * 300.0)) * std::pow(1.2, -3.0);
    std::printf("out %.4f, ideal %.4f, %d steps\n", solver.massFlowOut("right"), ideal, solver.iteration());
    EXPECT_TRUE(solver.isConverged());
    EXPECT_NEAR(solver.massFlowOut("right"), ideal, 0.01 * ideal);
}

TEST(CompressibleSolver, Iterate_ShockAtASupersonicInlet_LeavesThroughIt)
{
    const auto   flat = [](double y) { return [y](double) { return y; }; };
    const double speed = 2.0 * std::sqrt(1.4 * 287.05 * 300.0);
    Config       c;
    c.set("gas.viscosity", 0.0);
    c.set("solver.tolerance", 1e-8);
    c.set("bc.left.type", std::string("INLET"));
    c.set("bc.left.value_x", speed);
    c.set("bc.left.pressure", 1e5);
    c.set("bc.left.temperature", 300.0);
    c.set("bc.right.type", std::string("OUTLET"));
    c.set("bc.right.pressure", 5e5);  // more than behind a normal shock, 4.5e5, so the shock runs upstream
    c.set("bc.top.type", std::string("SYMMETRY"));
    c.set("bc.bottom.type", std::string("SYMMETRY"));
    CompressibleSolver solver(c);
    solver.initialize(between(30, 3, 1.0, flat(0.0), flat(0.1)));
    solver.setState([](const Eigen::Vector2d&) { return Gas::State{5e5, Eigen::Vector2d::Zero(), 500.0}; });
    solve(solver, 1500);
    // The shock has left upstream, at the speed that gives this pressure: Anderson (2003), eq. 7.13 and 7.16.
    const double sound = std::sqrt(1.4 * 287.05 * 300.0), shock = std::sqrt(4.0 * 6.0 / 7.0 + 1.0);
    const double behind = speed - sound / 1.2 * (shock - 1.0 / shock);
    std::printf("steps %d  residual %.1e  speed %.2f (%.2f)\n", solver.iteration(), solver.residual(),
                solver.state(CellId{15}).velocity.x(), behind);
    EXPECT_TRUE(solver.isConverged());
    // The cells at the inlet show the smeared shock. It leaves the rows a little uneven, so the mean counts.
    double mean = 0.0;
    int    cells = 0;
    for (int k = 0; k < solver.mesh().numCells(); ++k)
    {
        if (solver.mesh().cell(CellId{k}).centre.x() < 0.2)
            continue;
        EXPECT_NEAR(solver.state(CellId{k}).pressure, 5e5, 0.01 * 5e5);
        mean += solver.state(CellId{k}).velocity.x();
        ++cells;
    }
    EXPECT_NEAR(mean / cells, behind, 0.02 * behind);
}

TEST(CompressibleSolver, Advance_ShockTube_FollowsTheExactSolution)
{
    // Sod (1978), scaled to 1 bar and 1 kg/m3 on the left. The exact solution, Toro (2009), sec. 4.3.3:
    // 30313 Pa and 293.3 m/s between the waves, and 0.42632 and 0.26557 kg/m3 at the two sides of the
    // contact. The shock runs at 554.1 m/s.
    constexpr int CELLS = 400;
    const double  end   = 0.2 / std::sqrt(1e5), gas = 287.05;
    Config        c;
    c.set("gas.viscosity", 0.0);
    c.set("solver.time_scheme", std::string("bdf2"));
    c.set("solver.dt", end / 400.0);
    for (const char* side : {"left", "top", "bottom"})
        c.set(std::string("bc.") + side + ".type", std::string("WALL"));
    c.set("bc.right.type", std::string("OUTLET"));
    c.set("bc.right.pressure", 1e4);
    CompressibleSolver solver(c);
    solver.initialize(between(CELLS, 3, 1.0, [](double) { return 0.0; }, [](double) { return 0.01; }));
    solver.setState([&](const Eigen::Vector2d& x) {
        return x.x() < 0.5 ? Gas::State{1e5, {0.0, 0.0}, 1e5 / gas} : Gas::State{1e4, {0.0, 0.0}, 1e4 / (0.125 * gas)};
    });
    int most = 0;
    for (int k = 0; k < 400; ++k)
    {
        most = std::max(most, solver.advance());
        ASSERT_TRUE(solver.isConverged());
    }
    EXPECT_NEAR(solver.time(), end, 1e-9);

    const auto density = [&](double x) {
        return solver.gas().density(solver.state(CellId{static_cast<int>(x * CELLS)}));
    };
    double shock = 0.0;
    for (int k = 0; k < CELLS; ++k)
        if (solver.state(CellId{k}).pressure > 2e4)
            shock = (k + 1.0) / CELLS;
    const Gas::State& middle = solver.state(CellId{static_cast<int>(0.6 * CELLS)});
    std::printf("shock tube: %d iterations at most, shock at %.4f, %.0f Pa, %.1f m/s, %.4f and %.4f kg/m3\n",
                most, shock, middle.pressure, middle.velocity.x(), density(0.6), density(0.77));
    EXPECT_NEAR(shock, 0.5 + 554.1 * end, 0.005);
    EXPECT_NEAR(middle.pressure, 30313.0, 0.01 * 30313.0);
    EXPECT_NEAR(middle.velocity.x(), 293.3, 0.01 * 293.3);
    EXPECT_NEAR(density(0.6), 0.42632, 0.01 * 0.42632);
    EXPECT_NEAR(density(0.77), 0.26557, 0.01 * 0.26557);
}

TEST(CompressibleSolver, Advance_SmallerTimeSteps_AreSecondOrder)
{
    // A warm spot that the gas carries along. The difference between two time steps falls fourfold.
    const auto run = [](int steps) {
        Config c;
        c.set("gas.viscosity", 0.0);
        c.set("solver.time_scheme", std::string("bdf2"));
        c.set("solver.dt", 2e-3 / steps);
        c.set("solver.max_inner", 200);
        c.set("bc.left.type", std::string("INLET"));
        c.set("bc.left.value_x", 100.0);
        c.set("bc.left.pressure", 1e5);
        c.set("bc.left.temperature", 300.0);
        c.set("bc.right.type", std::string("OUTLET"));
        c.set("bc.right.pressure", 1e5);
        c.set("bc.top.type", std::string("SYMMETRY"));
        c.set("bc.bottom.type", std::string("SYMMETRY"));
        CompressibleSolver solver(c);
        solver.initialize(between(80, 3, 1.0, [](double) { return 0.0; }, [](double) { return 0.01; }));
        solver.setState([](const Eigen::Vector2d& x) {
            return Gas::State{1e5, {100.0, 0.0}, 300.0 + 30.0 * std::exp(-std::pow((x.x() - 0.4) / 0.1, 2))};
        });
        int total = 0;
        for (int k = 0; k < steps; ++k)
            total += solver.advance();
        std::vector<double> temperature;
        for (int k = 0; k < 80; ++k)
            temperature.push_back(solver.state(CellId{k}).temperature);
        std::printf("warm spot: %d steps, %.1f iterations each, %.2f K at most\n", steps,
                    static_cast<double>(total) / steps, *std::ranges::max_element(temperature));
        return temperature;
    };
    const std::vector<double> coarse = run(20), middle = run(40), fine = run(80);
    double                    first = 0.0, second = 0.0;
    for (std::size_t k = 0; k < fine.size(); ++k)
    {
        first += std::abs(coarse[k] - middle[k]);
        second += std::abs(middle[k] - fine[k]);
    }
    std::printf("warm spot: order %.2f\n", std::log2(first / second));
    EXPECT_GT(std::log2(first / second), 1.6);
}

TEST(CompressibleSolver, Advance_FromTheSteadyFlow_StaysThere)
{
    // A slow channel with friction, turned on in time after the steady flow was found.
    Config c;
    c.set("gas.viscosity", 1.8e-3);
    c.set("solver.tolerance", 1e-7);
    c.set("solver.time_scheme", std::string("bdf2"));
    c.set("solver.dt", 1e-5);
    c.set("solver.steady_start", 2000);
    c.set("bc.left.type", std::string("PRESSURE_INLET"));
    c.set("bc.left.pressure", 104500.0);
    c.set("bc.right.type", std::string("OUTLET"));
    c.set("bc.right.pressure", 100000.0);
    c.set("bc.top.type", std::string("WALL"));
    c.set("bc.bottom.type", std::string("WALL"));
    CompressibleSolver solver(c);
    solver.initialize(between(20, 10, 0.01, [](double) { return 0.0; }, [](double) { return 1e-3; }));
    solver.advance();
    const double first = solver.massFlowOut("right");
    for (int k = 0; k < 20; ++k)
        solver.advance();
    EXPECT_NEAR(solver.time(), 21e-5, 1e-12);
    EXPECT_GT(first, 0.0);
    EXPECT_NEAR(solver.massFlowOut("right"), first, 1e-4 * first);
    EXPECT_NEAR(solver.massFlowOut("left"), -first, 1e-3 * first);
}

TEST(CompressibleSolver, WallHeat_GasBetweenTwoPlates_IsConduction)
{
    // Still gas, warmed from below and held at 300 K above: q = k dT / h.
    const double height = 1e-3, viscosity = 1.8e-3, flux = 5e4;
    const Gas    gas;
    const double conductivity = gas.heatCapacity() * viscosity / 0.72;
    const double hot          = 300.0 + flux * height / conductivity;
    for (const bool byFlux : {true, false})
    {
        Config c;
        c.set("gas.viscosity", viscosity);
        c.set("solver.tolerance", 1e-9);
        c.set("solver.cfl", 1e4);
        for (const char* side : {"left", "right"})
            c.set(std::string("bc.") + side + ".type", std::string("SYMMETRY"));
        c.set("bc.right.type", std::string("OUTLET"));
        c.set("bc.right.pressure", 1e5);
        c.set("bc.top.type", std::string("WALL"));
        c.set("bc.top.temperature", 300.0);
        c.set("bc.bottom.type", std::string("WALL"));
        c.set(byFlux ? "bc.bottom.heat_flux" : "bc.bottom.temperature", byFlux ? flux : hot);
        CompressibleSolver solver(c);
        solver.initialize(between(10, 20, height, [](double) { return 0.0; }, [&](double) { return height; }));
        for (int k = 0; k < 400; ++k)  // the residual is that of the mass, which hardly moves
            solver.iterate();
        const std::vector<WallHeat> heat = solver.wallHeat();
        ASSERT_EQ(heat.size(), 2u);
        const double bottom = solver.boundaryState(solver.mesh().patchFaces("bottom")[2]).temperature;
        std::printf("still gas: %d steps, residual %.1e, heat %.5f and %.5f W/m, wall at %.3f K (%.3f)\n",
                    solver.iteration(), solver.residual(), heat[0].heat, heat[1].heat, bottom, hot);
        EXPECT_EQ(heat[0].wall, "bottom");
        EXPECT_NEAR(heat[0].heat, flux * height, 0.01 * flux * height);
        EXPECT_NEAR(heat[1].heat, -flux * height, 0.01 * flux * height);
        EXPECT_NEAR(bottom, hot, 0.01 * (hot - 300.0));
    }
}

TEST(CompressibleSolver, WallHeat_HeatedChannel_WarmsTheGasAsMuch)
{
    Config c;
    c.set("gas.viscosity", 1.8e-4);
    c.set("solver.tolerance", 1e-7);
    c.set("bc.left.type", std::string("PRESSURE_INLET"));
    c.set("bc.left.pressure", 104500.0);
    c.set("bc.left.temperature", 300.0);
    c.set("bc.right.type", std::string("OUTLET"));
    c.set("bc.right.pressure", 100000.0);
    c.set("bc.top.type", std::string("WALL"));
    c.set("bc.top.heat_flux", 2e4);
    c.set("bc.bottom.type", std::string("WALL"));
    c.set("bc.bottom.temperature", 350.0);
    CompressibleSolver solver(c);
    solver.initialize(between(40, 20, 0.01, [](double) { return 0.0; }, [](double) { return 1e-3; }));
    solve(solver, 3000);
    EXPECT_TRUE(solver.isConverged());
    // The gas comes in with 300 K at rest. What it has more on the way out is the heat.
    double flow = 0.0, warmth = 0.0;
    for (FaceId f : solver.mesh().patchFaces("right"))
    {
        const Gas::State& s    = solver.boundaryState(f);
        const double      mass = solver.gas().density(s) * s.velocity.x();
        flow += mass;
        warmth += mass * solver.gas().totalTemperature(s);
    }
    const double carried = solver.massFlowOut("right") * solver.gas().heatCapacity() * (warmth / flow - 300.0);
    double heat = 0.0;
    for (const WallHeat& w : solver.wallHeat())
        heat += w.heat;
    std::printf("heated channel: %d steps, heat %.3f W/m, carried out %.3f W/m\n", solver.iteration(), heat, carried);
    EXPECT_GT(heat, 200.0);
    EXPECT_NEAR(carried, heat, 0.03 * heat);
}

TEST(CompressibleSolver, ReadBoundaries_BadWallHeat_Throws)
{
    Config c;
    c.set("bc.left.type", std::string("OUTLET"));
    c.set("bc.left.pressure", 1e5);
    for (const char* side : {"right", "top", "bottom"})
        c.set(std::string("bc.") + side + ".type", std::string("WALL"));
    c.set("bc.top.temperature", 300.0);
    const auto start = [](const Config& config) {
        CompressibleSolver solver(config);
        solver.initialize(rectangleMesh(4, 4, 1.0, 1.0));
    };
    EXPECT_NO_THROW(start(c));
    c.set("bc.top.heat_flux", 10.0);
    EXPECT_THROW(start(c), std::invalid_argument);
    c.set("bc.top.thermal", std::string("heat_flux"));
    EXPECT_NO_THROW(start(c));
    c.set("bc.top.thermal", std::string("solid"));
    EXPECT_THROW(start(c), std::invalid_argument);
    c.set("bc.top.thermal", std::string("temperature"));
    c.set("gas.viscosity", 0.0);
    EXPECT_THROW(start(c), std::invalid_argument);
}

TEST(CompressibleSolver, Advance_SoundAtAnOutlet_LeavesOrIsReflected)
{
    // A pulse of sound of 100 Pa runs to the right, where a held pressure sends it back upside down.
    const auto echo = [](const char* sound) {
        const Gas    gas;
        const double c = std::sqrt(1.4 * gas.constant * 300.0), rho = 1e5 / (gas.constant * 300.0);
        Config       config;
        config.set("gas.viscosity", 0.0);
        config.set("solver.time_scheme", std::string("bdf2"));
        config.set("solver.dt", 0.5 / 100.0 / c);
        config.set("bc.left.type", std::string("WALL"));
        config.set("bc.right.type", std::string("OUTLET"));
        config.set("bc.right.pressure", 1e5);
        config.set("bc.right.sound", std::string(sound));
        config.set("bc.top.type", std::string("SYMMETRY"));
        config.set("bc.bottom.type", std::string("SYMMETRY"));
        CompressibleSolver solver(config);
        solver.initialize(between(100, 3, 1.0, [](double) { return 0.0; }, [](double) { return 0.03; }));
        solver.setState([&](const Eigen::Vector2d& x) {
            const double p = 100.0 * std::exp(-std::pow((x.x() - 0.6) / 0.07, 2));
            return Gas::State{1e5 + p, {p / (rho * c), 0.0}, 300.0 * (1.0 + 0.4 / 1.4 * p / 1e5)};
        });
        for (int k = 0; k < 160; ++k)  // 0.8 m: past the outlet, and 0.4 m back
            solver.advance();
        double most = 0.0;
        for (int k = 0; k < solver.mesh().numCells(); ++k)
            most = std::max(most, std::abs(solver.state(CellId{k}).pressure - 1e5));
        return most;
    };
    const double held = echo("reflect"), open = echo("leave");
    std::printf("echo of a pulse of 100 Pa: %.2f Pa from a held pressure, %.2f Pa from an open outlet\n", held, open);
    EXPECT_GT(held, 60.0);
    EXPECT_LT(open, 5.0);
    EXPECT_THROW(echo("loud"), std::invalid_argument);
}

TEST(CompressibleSolver, Construct_BadTimeSettings_Throws)
{
    Config c;
    c.set("solver.time_scheme", std::string("rk4"));
    EXPECT_THROW(CompressibleSolver{c}, std::invalid_argument);
    c.set("solver.time_scheme", std::string("bdf2"));
    EXPECT_TRUE(CompressibleSolver{c}.isTransient());
    c.set("solver.dt", 0.0);
    EXPECT_THROW(CompressibleSolver{c}, std::invalid_argument);
    c.set("solver.dt", 1e-5);
    c.set("mesh.adapt", std::string("true"));
    EXPECT_THROW(CompressibleSolver{c}, std::invalid_argument);
}

TEST(VolumeCompressibleSolver, Iterate_TurnedSliceOfA2DFlow_IsThatFlow)
{
    // A channel with a bump and a warm wall, in 2D and as a slice of some depth turned in space.
    constexpr int    NX = 24, NY = 12, NZ = 3;
    constexpr double LENGTH = 0.02, HEIGHT = 0.004, DEPTH = 0.003;
    const auto       low = [](double x) { return 0.1 * HEIGHT * std::pow(std::sin(std::numbers::pi * x / LENGTH), 2); };
    for (const bool turbulent : {false, true})
    {
        // The limiter treats each component of the velocity alone, so with it only a swap of the axes
        // leaves the flow the same.
        const Eigen::Matrix3d turn =
            turbulent ? Eigen::Matrix3d{{0.0, 0.0, 1.0}, {1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}}
                      : Eigen::AngleAxisd(0.7, Eigen::Vector3d(1.0, 2.0, -0.5).normalized()).toRotationMatrix();
        Config c;
        c.set("gas.viscosity", turbulent ? 1.8e-5 : 1e-3);
        c.set("solver.tolerance", 1e-9);
        c.set("solver.convection_scheme", std::string(turbulent ? "linear_upwind" : "upwind"));
        c.set("solver.turbulence", std::string(turbulent ? "SST" : "laminar"));
        c.set("bc.left.type", std::string("PRESSURE_INLET"));
        c.set("bc.left.pressure", 1.2e5);
        c.set("bc.left.temperature", 300.0);
        c.set("bc.right.type", std::string("OUTLET"));
        c.set("bc.right.pressure", 1e5);
        c.set("bc.bottom.type", std::string("WALL"));
        c.set("bc.bottom.temperature", 350.0);
        c.set("bc.top.type", std::string("WALL"));
        c.set("bc.back.type", std::string("SYMMETRY"));
        c.set("bc.front.type", std::string("SYMMETRY"));
        CompressibleSolver flat(c);
        flat.initialize(between(NX, NY, LENGTH, low, [](double) { return HEIGHT; }));
        VolumeCompressibleSolver slice(c);
        slice.initialize(block(NX, NY, NZ, [&](double u, double v, double w) -> Eigen::Vector3d {
            const double x = LENGTH * u;
            return turn * Eigen::Vector3d(x, low(x) + (HEIGHT - low(x)) * v, DEPTH * w);
        }));
        const int first = solve(flat, 1500), second = solve(slice, 1500);
        double    worst = 0.0;
        for (int k = 0; k < NZ; ++k)
            for (int cell = 0; cell < NX * NY; ++cell)
            {
                const Gas::State&      a = flat.state(CellId{cell});
                const GasIn<3>::State& b = slice.state(CellId{k * NX * NY + cell});
                const Eigen::Vector3d  v = turn.transpose() * b.velocity;
                worst = std::max({worst, std::abs(b.pressure / a.pressure - 1.0), std::abs(b.temperature / a.temperature - 1.0),
                                  (v - Eigen::Vector3d(a.velocity.x(), a.velocity.y(), 0.0)).norm() / 340.0});
            }
        std::printf("slice: %d and %d steps, residuals %.1e and %.1e, largest difference %.1e, mass %.6f and %.6f\n", first,
                    second, flat.residual(), slice.residual(), worst, flat.massFlowOut("right"),
                    slice.massFlowOut("right") / DEPTH);
        // The neighbours across the depth change the weights in the gradients, so with second order the
        // two flows differ by a part of the error of the mesh. It shrinks on finer ones.
        const double tolerance = turbulent ? 1e-2 : 1e-3;
        EXPECT_LT(worst, 2.0 * tolerance);
        EXPECT_NEAR(slice.massFlowOut("right") / DEPTH, flat.massFlowOut("right"), 1e-3 * flat.massFlowOut("right"));
        const auto forces = flat.wallForces();
        const auto turned = slice.wallForces();
        ASSERT_EQ(turned.size(), forces.size());
        for (std::size_t w = 0; w < forces.size(); ++w)
        {
            const Eigen::Vector3d pressure = turn.transpose() * turned[w].pressure / DEPTH;
            const Eigen::Vector3d friction = turn.transpose() * turned[w].viscous / DEPTH;
            EXPECT_NEAR((pressure.head<2>() - forces[w].pressure).norm(), 0.0, tolerance * forces[w].pressure.norm());
            EXPECT_NEAR((friction.head<2>() - forces[w].viscous).norm(), 0.0, tolerance * forces[w].viscous.norm());
        }
        ASSERT_EQ(slice.wallHeat().size(), flat.wallHeat().size());
        EXPECT_NEAR(slice.wallHeat()[0].heat / DEPTH, flat.wallHeat()[0].heat, tolerance * std::abs(flat.wallHeat()[0].heat));
    }
}

TEST(VolumeCompressibleSolver, Iterate_QuarterOfARoundNozzle_PassesTheIsentropicMassFlow)
{
    // The nozzle of above. The square of the cells becomes a quarter of a circle.
    constexpr double P0 = 2e5, T0 = 300.0, THROAT = 0.05;
    Config           c;
    c.set("gas.viscosity", 0.0);
    c.set("solver.tolerance", 5e-5);  // the flat cell in the corner of the circle settles slowly
    c.set("bc.left.type", std::string("PRESSURE_INLET"));
    c.set("bc.left.pressure", P0);
    c.set("bc.left.temperature", T0);
    c.set("bc.right.type", std::string("OUTLET"));
    c.set("bc.right.pressure", 0.1 * P0);
    c.set("bc.top.type", std::string("WALL"));
    c.set("bc.front.type", std::string("WALL"));
    c.set("bc.bottom.type", std::string("SYMMETRY"));
    c.set("bc.back.type", std::string("SYMMETRY"));
    VolumeCompressibleSolver solver(c);
    solver.initialize(block(50, 8, 8, [&](double x, double u, double v) {
        const double radius = THROAT * (1.0 + 0.3 * std::pow(std::sin(std::numbers::pi * (x - 0.5)), 2));
        return Eigen::Vector3d(x, radius * u * std::sqrt(1.0 - 0.5 * v * v), radius * v * std::sqrt(1.0 - 0.5 * u * u));
    }));
    double inlet = 0.0;  // the corners lie on the circle, so the cells cover a little less
    for (FaceId f : solver.mesh().patchFaces("left"))
        inlet += solver.mesh().face(f).area;
    const double throat = inlet / (1.3 * 1.3);
    const int    steps  = solve(solver, 500);
    const double ideal  = throat * P0 * std::sqrt(1.4 / (287.05 * T0)) * std::pow(1.2, -3.0);
    std::printf("round nozzle in 3D: %d steps, residual %.1e, out %.5f, ideal %.5f\n", steps, solver.residual(),
                solver.massFlowOut("right"), ideal);
    EXPECT_TRUE(solver.isConverged());
    EXPECT_NEAR(solver.massFlowOut("right"), ideal, 0.015 * ideal);
    EXPECT_NEAR(solver.massFlowOut("left"), -solver.massFlowOut("right"), 1e-4 * ideal);
}

TEST(VolumeCompressibleSolver, Construct_SettingsFor2DOnly_Throws)
{
    Config c;
    c.set("solver.compressible", std::string("true"));
    c.set("mesh.dimensions", 3);
    EXPECT_TRUE(VolumeCompressibleSolver::isNeeded(c));
    EXPECT_FALSE(CompressibleSolver::isNeeded(c));
    EXPECT_NO_THROW(VolumeCompressibleSolver{c});
    c.set("mesh.adapt", std::string("true"));
    EXPECT_THROW(VolumeCompressibleSolver{c}, std::invalid_argument);
    c.set("mesh.adapt", std::string("false"));
    c.set("mesh.axis", std::string("x"));
    EXPECT_THROW(VolumeCompressibleSolver{c}, std::invalid_argument);
}

TEST(CompressibleSolver, Iterate_MeshFarFromTheOrigin_GivesTheSameFlow)
{
    // The wedge of above, once at the origin and once 200 m higher up.
    std::array<double, 2> pressure{};
    std::array<int, 2>    steps{};
    for (const std::size_t k : {0u, 1u})
    {
        const double up = k == 0 ? 0.0 : 200.0;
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
        solver.initialize(between(
            30, 20, 1.5, [up](double x) { return up + std::max(0.0, x - 0.5) * std::tan(0.17453); },
            [up](double) { return up + 1.0; }));
        solve(solver, 1000);
        EXPECT_TRUE(solver.isConverged());
        steps[k] = solver.iteration();
        for (int i = 0; i < solver.mesh().numCells(); ++i)
            pressure[k] += solver.state(CellId{i}).pressure;
    }
    EXPECT_NEAR(steps[1], steps[0], 2);
    EXPECT_NEAR(pressure[1] / pressure[0], 1.0, 1e-6);
}
