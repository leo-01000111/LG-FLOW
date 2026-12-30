#include "TestMeshes.hpp"
#include "mesh/BoxMesher.hpp"

#include "io/GmshReader.hpp"
#include "solver/LeastSquaresGradient.hpp"
#include "solver/UnstructuredNavierStokesSolver.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numbers>
#include <string>

using testmesh::Cells;

namespace
{
struct MeshCase
{
    const char* name;
    Cells       cells;
    double      distortion;
};
constexpr std::array<MeshCase, 3> MESHES{{{"quads", Cells::QUADS, 0.0},
                                          {"distorted quads", Cells::QUADS, 0.25},
                                          {"triangles", Cells::TRIANGLES, 0.2}}};

Config steadyConfig(double nu)
{
    Config config;
    config.set("solver.nu", nu);
    config.set("solver.tolerance", 1e-10);
    config.set("solver.tolerance_continuity", 1e-9);
    return config;
}

void setPatch(Config& config, const std::string& name, const std::string& type, double x = 0.0)
{
    config.set<std::string>("bc." + name + ".type", type);
    config.set("bc." + name + ".value_x", x);
}

void converge(UnstructuredNavierStokesSolver& solver, int maxIterations = 3000)
{
    for (int k = 0; k < maxIterations && !solver.isConverged(); ++k)
        solver.iterate();
    ASSERT_TRUE(solver.isConverged()) << solver.velocityResidual() << ' '
                                      << solver.continuityResidual();
}

const WallForce& named(const std::vector<WallForce>& forces, std::string_view wall)
{
    for (const WallForce& f : forces)
        if (f.wall == wall)
            return f;
    throw std::out_of_range("no such wall");
}
}  // namespace

TEST(LeastSquaresGradient, Compute_LinearField_IsExactOnEveryMesh)
{
    for (const MeshCase& m : MESHES)
    {
        SCOPED_TRACE(m.name);
        const UnstructuredMesh mesh = testmesh::rectangle(6, 5, 2.0, 1.0, m.cells, m.distortion);
        const auto linear = [](const Eigen::Vector2d& x) { return 3.0 * x.x() - 2.0 * x.y() + 1.0; };
        UnstructuredField<double> field(mesh, 0.0);
        for (int c = 0; c < mesh.numCells(); ++c)
            field[CellId{c}] = linear(mesh.cell(CellId{c}).centre);
        std::vector<double> faces(static_cast<std::size_t>(mesh.numFaces()));
        for (int f = 0; f < mesh.numFaces(); ++f)
            faces[static_cast<std::size_t>(f)] = linear(mesh.face(FaceId{f}).centre);

        for (const bool known : {false, true})
        {
            const LeastSquaresGradient gradient(mesh, std::vector<bool>(faces.size(), known));
            const auto result = gradient.compute(field, faces);
            for (int c = 0; c < mesh.numCells(); ++c)
                EXPECT_NEAR((result[CellId{c}] - Eigen::Vector2d(3.0, -2.0)).norm(), 0.0, 1e-11);
        }
    }
}

// u = y between a wall at rest and one at speed 1 is linear, so the scheme must reproduce it
// to round-off on any mesh. This covers the non-orthogonal and skewness corrections. Viscosity
// dominates because convection of a linear profile is quadratic, so only second-order accurate.
TEST(UnstructuredSolver, Couette_AnyMesh_IsExact)
{
    constexpr double NU = 1e6;
    for (const MeshCase& m : MESHES)
    {
        SCOPED_TRACE(m.name);
        Config config = steadyConfig(NU);
        setPatch(config, "bottom", "WALL");
        setPatch(config, "top", "WALL", 1.0);
        setPatch(config, "left", "OUTLET");
        setPatch(config, "right", "OUTLET");
        UnstructuredNavierStokesSolver solver(config);
        solver.initialize(testmesh::rectangle(8, 6, 1.0, 1.0, m.cells, m.distortion));
        converge(solver);
        for (int c = 0; c < solver.mesh().numCells(); ++c)
        {
            const double y = solver.mesh().cell(CellId{c}).centre.y();
            EXPECT_NEAR(solver.velocity()[CellId{c}].x(), y, 1e-7);
            EXPECT_NEAR(solver.velocity()[CellId{c}].y(), 0.0, 1e-7);
        }
        const auto forces = solver.wallForces();
        EXPECT_NEAR(named(forces, "bottom").viscous.x() / NU, 1.0, 1e-6);
        EXPECT_NEAR(named(forces, "top").viscous.x() / NU, -1.0, 1e-6);
    }
}

TEST(UnstructuredSolver, Iterate_AnyIteration_FluxesConserveMass)
{
    Config config = steadyConfig(0.01);
    setPatch(config, "bottom", "WALL");
    setPatch(config, "top", "SYMMETRY");
    setPatch(config, "left", "INLET", 1.0);
    setPatch(config, "right", "OUTLET");
    UnstructuredNavierStokesSolver solver(config);
    solver.initialize(testmesh::rectangle(10, 8, 2.0, 1.0, Cells::TRIANGLES, 0.2));
    for (int k = 0; k < 3; ++k)
        solver.iterate();
    std::vector<double> sum(static_cast<std::size_t>(solver.mesh().numCells()), 0.0);
    for (int f = 0; f < solver.mesh().numFaces(); ++f)
    {
        const MeshFace& face = solver.mesh().face(FaceId{f});
        const double    flux = solver.faceFluxes()[static_cast<std::size_t>(f)];
        sum[static_cast<std::size_t>(toInt(face.owner))] += flux;
        if (f < solver.mesh().numInteriorFaces())
            sum[static_cast<std::size_t>(toInt(face.neighbour))] -= flux;
    }
    for (const double s : sum)
        EXPECT_NEAR(s, 0.0, 1e-12);
}

TEST(UnstructuredSolver, Cavity_Steady_ForcesBalanceAndIgnoreRelaxation)
{
    std::vector<double> lids;
    for (const double alpha : {0.7, 0.5})
    {
        Config config = steadyConfig(0.01);
        config.set("solver.alpha_u", alpha);
        for (const std::string side : {"left", "right", "bottom"})
            setPatch(config, side, "WALL");
        setPatch(config, "top", "WALL", 1.0);
        UnstructuredNavierStokesSolver solver(config);
        solver.initialize(testmesh::rectangle(8, 8, 1.0, 1.0, Cells::TRIANGLES, 0.2));
        converge(solver);
        const auto forces = solver.wallForces();
        lids.push_back(named(forces, "top").viscous.x());
        EXPECT_LT(lids.back(), 0.0);
        EXPECT_NEAR(sumWallForces(forces).total().norm() / lids.back(), 0.0, 1e-6);
    }
    EXPECT_NEAR(lids[0] / lids[1], 1.0, 1e-6);
}

TEST(UnstructuredSolver, Cavity_Multigrid_MatchesTheDirectSolver)
{
    std::vector<double> lids;
    for (const std::string method : {"direct", "multigrid"})
    {
        Config config = steadyConfig(0.01);
        config.set("solver.pressure_solver", method);
        for (const std::string side : {"left", "right", "bottom"})
            setPatch(config, side, "WALL");
        setPatch(config, "top", "WALL", 1.0);
        UnstructuredNavierStokesSolver solver(config);
        solver.initialize(testmesh::rectangle(16, 16, 1.0, 1.0, Cells::TRIANGLES, 0.2));
        converge(solver);
        lids.push_back(named(solver.wallForces(), "top").viscous.x());
    }
    EXPECT_NEAR(lids[0] / lids[1], 1.0, 1e-6);
}

// Decaying Taylor-Green vortex with free-slip walls: u = sin x cos y e^(-2 nu t). The time
// error is the difference from a run with a much smaller step on the same mesh.
TEST(UnstructuredSolver, TaylorGreen_SmallerStep_IsSecondOrderInTime)
{
    constexpr double PI = std::numbers::pi, NU = 0.2, END = 1.0;
    const UnstructuredMesh mesh = testmesh::rectangle(10, 10, PI, PI, Cells::QUADS);
    const auto energy = [&](int steps) {
        Config config = steadyConfig(NU);
        config.set<std::string>("solver.time_scheme", "bdf2");
        config.set("solver.dt", END / steps);
        config.set("solver.max_inner", 200);
        config.set("solver.tolerance", 1e-9);
        config.set("solver.tolerance_continuity", 1e-6);
        for (const std::string side : {"left", "right", "bottom", "top"})
            setPatch(config, side, "SYMMETRY");
        UnstructuredNavierStokesSolver solver(config);
        solver.initialize(mesh);
        UnstructuredField<Eigen::Vector2d> start(mesh, Eigen::Vector2d::Zero());
        for (int c = 0; c < mesh.numCells(); ++c)
        {
            const Eigen::Vector2d x = mesh.cell(CellId{c}).centre;
            start[CellId{c}] = {std::sin(x.x()) * std::cos(x.y()), -std::cos(x.x()) * std::sin(x.y())};
        }
        solver.setVelocity(start);
        for (int k = 0; k < steps; ++k)
            solver.advance();
        EXPECT_NEAR(solver.time(), END, 1e-12);
        return solver.velocity().norm() / start.norm();
    };
    const double fine = energy(50);
    const double a    = energy(5) - fine;
    const double b    = energy(10) - fine;
    std::cout << "decay " << fine << ", exact " << std::exp(-2.0 * NU * END) << ", order "
              << std::log2(a / b) << '\n';
    EXPECT_NEAR(fine, std::exp(-2.0 * NU * END), 0.02);
    EXPECT_NEAR(std::log2(a / b), 2.0, 0.35);
}

TEST(UnstructuredSolver, Initialize_PatchWithoutCondition_Throws)
{
    Config config = steadyConfig(0.01);
    setPatch(config, "bottom", "WALL");
    UnstructuredNavierStokesSolver solver(config);
    EXPECT_THROW(solver.initialize(testmesh::rectangle(3, 3, 1.0, 1.0, Cells::QUADS)),
                 std::invalid_argument);
    EXPECT_THROW(solver.iterate(), std::logic_error);
}

TEST(UnstructuredSolver, Run_EddyOnTheOutlet_LeavesTheDomain)
{
    Config config = steadyConfig(1e-3);
    config.set<std::string>("solver.convection_scheme", "linear_upwind");
    setPatch(config, "left", "INLET", 1.0);
    setPatch(config, "right", "OUTLET");
    setPatch(config, "top", "SYMMETRY");
    setPatch(config, "bottom", "SYMMETRY");
    UnstructuredNavierStokesSolver solver(config);
    solver.initialize(testmesh::rectangle(24, 12, 2.0, 1.0, testmesh::Cells::TRIANGLES, 0.0));
    // Stronger than the flow, so that fluid comes back in below its middle.
    UnstructuredField<Eigen::Vector2d> start(solver.mesh(), Eigen::Vector2d(1.0, 0.0));
    for (int c = 0; c < solver.mesh().numCells(); ++c)
    {
        const Eigen::Vector2d r = solver.mesh().cell(CellId{c}).centre - Eigen::Vector2d(1.9, 0.5);
        start[CellId{c}] += 60.0 * std::exp(-20.0 * r.squaredNorm()) * Eigen::Vector2d(r.y(), -r.x());
    }
    solver.setVelocity(start);
    for (int k = 0; k < 300; ++k)
        solver.iterate();
    double worst = 0.0;
    for (int c = 0; c < solver.mesh().numCells(); ++c)
        worst = std::max(worst, (solver.velocity()[CellId{c}] - Eigen::Vector2d(1.0, 0.0)).norm());
    EXPECT_LT(worst, 1e-3);
}

TEST(UnstructuredSolver, Constructor_BadSettings_Throw)
{
    const auto with = [](const std::string& key, const std::string& value) {
        Config config;
        config.set<std::string>(key, value);
        return UnstructuredNavierStokesSolver(config).time();
    };
    EXPECT_THROW(with("solver.nu", "0"), std::invalid_argument);
    EXPECT_THROW(with("solver.alpha_u", "1.5"), std::invalid_argument);
    EXPECT_THROW(with("solver.convection_scheme", "central"), std::invalid_argument);
    EXPECT_THROW(with("solver.time_scheme", "rk4"), std::invalid_argument);
    EXPECT_THROW(with("solver.pressure_solver", "magic"), std::invalid_argument);
}

TEST(GmshReader, Read_TwoCellFile_KeepsCellsAndPatches)
{
    const auto path = std::filesystem::temp_directory_path() / "lgflow_two_cells.msh";
    std::ofstream(path) << "$MeshFormat\n2.2 0 8\n$EndMeshFormat\n$PhysicalNames\n2\n"
                           "1 1 \"wall\"\n2 2 \"fluid\"\n$EndPhysicalNames\n$Nodes\n5\n"
                           "1 0 0 0\n2 1 0 0\n3 1 1 0\n4 0 1 0\n5 2 0 0\n$EndNodes\n"
                           "$Elements\n7\n1 1 2 1 1 1 2\n2 1 2 1 1 2 5\n3 1 2 1 1 5 3\n"
                           "4 1 2 1 1 3 4\n5 1 2 1 1 4 1\n6 3 2 2 1 1 2 3 4\n7 2 2 2 1 2 5 3\n"
                           "$EndElements\n";
    UnstructuredMesh mesh;
    GmshReader().read(path.string(), mesh);
    std::filesystem::remove(path);
    EXPECT_EQ(mesh.numCells(), 2);
    EXPECT_EQ(mesh.numInteriorFaces(), 1);
    EXPECT_EQ(mesh.patchFaces("wall").size(), 5u);
    EXPECT_NEAR(mesh.cell(CellId{0}).volume + mesh.cell(CellId{1}).volume, 1.5, 1e-12);
}

namespace
{
/// n equal steps from 0 to length.
std::vector<double> steps(int n, double length)
{
    std::vector<double> x;
    for (int i = 0; i <= n; ++i)
        x.push_back(length * i / n);
    return x;
}
}  // namespace

TEST(VolumeSolver, Couette_AlongY_IsExact)
{
    Config config = steadyConfig(0.1);
    setPatch(config, "left", "WALL");
    setPatch(config, "right", "WALL");
    config.set("bc.right.value_z", 1.0);
    for (const std::string side : {"bottom", "top"})
        setPatch(config, side, "SYMMETRY");
    setPatch(config, "back", "OUTLET");
    setPatch(config, "front", "OUTLET");
    VolumeNavierStokesSolver solver(config);
    solver.initialize(boxMesh(steps(5, 1.0), steps(3, 1.0), steps(4, 1.0)));
    for (int k = 0; k < 3000 && !solver.isConverged(); ++k)
        solver.iterate();
    ASSERT_TRUE(solver.isConverged());
    for (int c = 0; c < solver.mesh().numCells(); ++c)
    {
        const double x = solver.mesh().cell(CellId{c}).centre.x();
        EXPECT_NEAR((solver.velocity()[CellId{c}] - Eigen::Vector3d(0, 0, x)).norm(), 0.0, 1e-7);
    }
    for (const auto& force : solver.wallForces())
        EXPECT_NEAR(std::abs(force.viscous.z()), 0.1, 1e-7) << force.wall;
}

// Not to round-off: the gradient of a cell at a symmetry side has neighbours on one side only,
// so that curvature in the plane gives a small slope across it. That must vanish on finer meshes.
TEST(VolumeSolver, Cavity_SymmetrySides_ApproachesTheFlatSolver)
{
    std::vector<double> difference;
    for (const int n : {8, 16})
    {
        Config config = steadyConfig(0.01);
        for (const std::string side : {"left", "right", "bottom"})
            setPatch(config, side, "WALL");
        setPatch(config, "top", "WALL", 1.0);
        setPatch(config, "back", "SYMMETRY");
        setPatch(config, "front", "SYMMETRY");
        UnstructuredNavierStokesSolver flat(config);
        flat.initialize(testmesh::rectangle(n, n, 1.0, 1.0, Cells::QUADS));
        converge(flat);
        VolumeNavierStokesSolver solver(config);
        solver.initialize(boxMesh(steps(n, 1.0), steps(n, 1.0), steps(3, 3.0 / n)));
        for (int k = 0; k < 3000 && !solver.isConverged(); ++k)
            solver.iterate();
        ASSERT_TRUE(solver.isConverged());
        double sum = 0.0;
        for (int c = 0; c < solver.mesh().numCells(); ++c)
        {
            // The box is numbered along x first, the flat mesh along y.
            const CellId below{(c % n) * n + (c / n) % n};
            const auto   x = solver.mesh().cell(CellId{c}).centre;
            ASSERT_NEAR((flat.mesh().cell(below).centre - x.head<2>()).norm(), 0.0, 1e-12);
            const Eigen::Vector3d u = solver.velocity()[CellId{c}];
            sum += (u.head<2>() - flat.velocity()[below]).squaredNorm() + u.z() * u.z();
        }
        difference.push_back(std::sqrt(sum / solver.mesh().numCells()));
    }
    EXPECT_LT(difference[1], 0.003);  // measured 0.0027 of the lid speed
    EXPECT_LT(difference[1], difference[0] / 3.0);
}

TEST(VolumeSolver, UnsupportedPhysics_Throws)
{
    Config inlet = steadyConfig(0.01);
    for (const std::string side : {"left", "right", "bottom", "top", "back", "front"})
        setPatch(inlet, side, "WALL");
    setPatch(inlet, "left", "PARABOLIC_INLET", 1.0);
    VolumeNavierStokesSolver solver(inlet);
    EXPECT_THROW(solver.initialize(boxMesh(steps(3, 1.0), steps(3, 1.0), steps(3, 1.0))), std::invalid_argument);
}

TEST(VolumeSolver, Initialize_BoxFromTheConfig_HasItsSizeAndPatches)
{
    Config config = steadyConfig(0.01);
    config.set("mesh.dimensions", 3);
    EXPECT_TRUE(VolumeNavierStokesSolver::isNeeded(config));
    EXPECT_FALSE(UnstructuredNavierStokesSolver::isNeeded(config));
    config.set("mesh.Nx", 2);
    config.set("mesh.Ny", 3);
    for (const std::string side : {"left", "right", "bottom", "top", "back", "front"})
        setPatch(config, side, "WALL");
    config.set("mesh.Nz", 0);
    VolumeNavierStokesSolver empty(config);
    EXPECT_THROW(empty.initialize(), std::invalid_argument);
    config.set("mesh.Nz", 4);
    config.set("mesh.Lz", 0.5);
    VolumeNavierStokesSolver solver(config);
    solver.initialize();
    EXPECT_EQ(solver.mesh().numCells(), 24);
    EXPECT_EQ(solver.mesh().patchFaces("front").size(), 6u);
    EXPECT_NEAR(solver.mesh().cell(CellId{0}).volume, 0.5 / 24.0, 1e-15);
}

TEST(UnstructuredSolver, PressureInlet_WallsWithoutFriction_GivesTheSpeedOfBernoulli)
{
    const UnstructuredMesh mesh   = testmesh::rectangle(8, 4, 2.0, 1.0, Cells::TRIANGLES, 0.2);
    Config                 config = steadyConfig(0.01);
    config.set("solver.rho", 2.0);
    for (const char* side : {"bottom", "top"})
        setPatch(config, side, "SYMMETRY");
    setPatch(config, "left", "PRESSURE_INLET");
    setPatch(config, "right", "OUTLET");
    config.set("bc.left.pressure", 12.0);
    config.set("bc.right.pressure", 3.0);
    UnstructuredNavierStokesSolver solver(config);
    solver.initialize(mesh);
    converge(solver);
    const double speed = std::sqrt(2.0 * (12.0 - 3.0) / 2.0);
    for (int c = 0; c < mesh.numCells(); ++c)
    {
        EXPECT_NEAR((solver.velocity()[CellId{c}] - Eigen::Vector2d(speed, 0.0)).norm(), 0.0, 1e-6);
        EXPECT_NEAR(solver.pressure()[CellId{c}], 3.0, 1e-5);
    }
}

TEST(UnstructuredSolver, PressureInlet_FlowIntoAnArc_KeepsTheTotalPressure)
{
    // Flow towards the axis between two symmetry lines. Q/r is an exact solution, and without
    // friction the total pressure is the same everywhere. The flow leaves at a given speed, because
    // an outlet would assume that it no longer accelerates.
    constexpr double INNER = 0.5, OUTER = 1.0, TOTAL = 2.0, SOURCE = 0.8;
    const auto       error = [&](int n) {
        testmesh::Builder                b;
        std::vector<std::vector<NodeId>> nodes(static_cast<std::size_t>(n + 1));
        for (int k = 0; k <= n; ++k)
            for (int j = 0; j <= n; ++j)
            {
                const double angle = 0.5 * std::numbers::pi * k / n;
                const double r     = INNER + (OUTER - INNER) * j / n;
                nodes[static_cast<std::size_t>(k)].push_back(
                    b.node(r * std::cos(angle), r * std::sin(angle)));
            }
        const auto at = [&](int k, int j) {
            return nodes[static_cast<std::size_t>(k)][static_cast<std::size_t>(j)];
        };
        for (int k = 0; k < n; ++k)
        {
            for (int j = 0; j < n; ++j)
                b.quad({at(k, j), at(k, j + 1), at(k + 1, j + 1), at(k + 1, j)}, Cells::QUADS, false);
            b.edge(at(k, 0), at(k + 1, 0), ("inner" + std::to_string(k)).c_str());
            b.edge(at(k, n), at(k + 1, n), "outer");
            b.edge(at(0, k), at(0, k + 1), "low");
            b.edge(at(n, k), at(n, k + 1), "high");
        }
        const UnstructuredMesh mesh   = b.build();
        Config                 config = steadyConfig(1e-5);
        config.set("solver.tolerance", 1e-7);  // almost no friction, so it settles slowly
        setPatch(config, "low", "SYMMETRY");
        setPatch(config, "high", "SYMMETRY");
        setPatch(config, "outer", "PRESSURE_INLET");
        for (int k = 0; k < n; ++k)
        {
            const std::string     name = "inner" + std::to_string(k);
            const double          angle = 0.5 * std::numbers::pi * (k + 0.5) / n;
            const Eigen::Vector2d u =
                -SOURCE / INNER * Eigen::Vector2d(std::cos(angle), std::sin(angle));
            setPatch(config, name, "INLET", u.x());
            config.set("bc." + name + ".value_y", u.y());
        }
        config.set("bc.outer.pressure", TOTAL);
        UnstructuredNavierStokesSolver solver(config);
        solver.initialize(mesh);
        converge(solver);
        double       largest = 0.0;
        for (int c = 0; c < mesh.numCells(); ++c)
        {
            const double speed = SOURCE / mesh.cell(CellId{c}).centre.norm();
            largest = std::max(largest, std::abs(solver.pressure()[CellId{c}] + 0.5 * speed * speed
                                                 - TOTAL));
        }
        return largest / TOTAL;
    };
    const double coarse = error(8), fine = error(16);
    std::cout << "arc: " << coarse << ' ' << fine << '\n';
    EXPECT_LT(fine, 0.02);
    EXPECT_GT(std::log2(coarse / fine), 1.6);
}

TEST(UnstructuredSolver, IsNeeded_PressureGivenAtASide_IsTrue)
{
    Config config;
    setPatch(config, "left", "INLET", 1.0);
    setPatch(config, "right", "OUTLET");
    EXPECT_FALSE(UnstructuredNavierStokesSolver::isNeeded(config));
    config.set("bc.right.pressure", 5.0);
    EXPECT_TRUE(UnstructuredNavierStokesSolver::isNeeded(config));
    config.set("bc.right.pressure", 0.0);
    setPatch(config, "left", "PRESSURE_INLET");
    EXPECT_TRUE(UnstructuredNavierStokesSolver::isNeeded(config));
}

TEST(UnstructuredSolver, Adapt_CylinderInAChannel_ReachesTheDragOfTheBenchmark)
{
    // Schaefer & Turek (1996), case 2D-1: a drag coefficient of 5.5795, so 0.011159 N/m here.
    Config c;
    c.set("mesh.Lx", 2.2);
    c.set("mesh.Ly", 0.41);
    c.set("mesh.Nx", 28);
    c.set("mesh.Ny", 5);
    c.set<std::string>("shape.type", "circle");
    c.set("shape.x", 0.2);
    c.set("shape.y", 0.2);
    c.set("shape.width", 0.1);
    c.set("shape.refinement", 6);
    c.set("solver.nu", 0.001);
    c.set("solver.tolerance", 1e-5);
    c.set<std::string>("mesh.adapt", "true");
    c.set<std::string>("bc.left.type", "PARABOLIC_INLET");
    c.set("bc.left.value_x", 0.2);
    c.set<std::string>("bc.right.type", "OUTLET");
    for (const char* wall : {"top", "bottom", "shape"})
        c.set<std::string>(std::string("bc.") + wall + ".type", "WALL");
    ASSERT_TRUE(UnstructuredNavierStokesSolver::isNeeded(c));
    UnstructuredNavierStokesSolver solver(c);
    solver.initialize();
    const int first = solver.mesh().numCells();
    for (int k = 0; k < 2000 && !solver.isConverged(); ++k)
        solver.iterate();
    EXPECT_TRUE(solver.isConverged());
    EXPECT_GE(solver.adaptions(), 2);
    EXPECT_GT(solver.mesh().numCells(), first);
    EXPECT_LT(solver.mesh().numCells(), 4 * first);
    for (const WallForce& force : solver.wallForces())
        if (force.wall == "shape")
        {
            EXPECT_NEAR(force.total().x(), 0.011159, 0.005 * 0.011159);
        }
    EXPECT_NEAR(solver.flowOut("left") + solver.flowOut("right"), 0.0, 1e-8);
}

TEST(UnstructuredSolver, Adapt_EveryTurbulenceModel_KeepsItsState)
{
    for (const char* model : {"SA", "SST", "KE"})
    {
        Config c;
        c.set("mesh.Lx", 1.0);
        c.set("mesh.Ly", 0.1);
        c.set("mesh.Nx", 20);
        c.set("mesh.Ny", 8);
        c.set("solver.nu", 1e-5);
        c.set<std::string>("solver.turbulence", model);
        c.set<std::string>("mesh.adapt", "true");
        c.set("mesh.adapt_every", 30);
        c.set<std::string>("bc.left.type", "INLET");
        c.set("bc.left.value_x", 1.0);
        c.set<std::string>("bc.right.type", "OUTLET");
        c.set<std::string>("bc.top.type", "WALL");
        c.set<std::string>("bc.bottom.type", "WALL");
        UnstructuredNavierStokesSolver solver(c);
        solver.initialize();
        const auto mean = [&] {
            double sum = 0.0, area = 0.0;
            for (int k = 0; k < solver.mesh().numCells(); ++k)
            {
                const double size = solver.mesh().cell(CellId{k}).volume;
                sum += size * solver.turbulence()->inCell(CellId{k});
                area += size;
            }
            return sum / area;
        };
        for (int k = 0; k < 30; ++k)
            solver.iterate();
        const double before = mean();
        solver.iterate();  // on the new mesh
        EXPECT_EQ(solver.adaptions(), 1) << model;
        EXPECT_NEAR(mean(), before, 0.15 * before) << model;
    }
}

TEST(UnstructuredSolver, Adapt_WhereItDoesNotWork_Throws)
{
    Config c;
    c.set<std::string>("mesh.adapt", "true");
    EXPECT_NO_THROW(UnstructuredNavierStokesSolver{c});
    c.set<std::string>("mesh.adapt_by", "temperature");
    EXPECT_THROW(UnstructuredNavierStokesSolver{c}, std::invalid_argument);
    c.set<std::string>("mesh.adapt_by", "velocity");
    EXPECT_THROW(VolumeNavierStokesSolver{c}, std::invalid_argument);
    c.set<std::string>("solver.time_scheme", "bdf2");
    EXPECT_THROW(UnstructuredNavierStokesSolver{c}, std::invalid_argument);
}
