#include "TestMeshes.hpp"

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
/// Box of nx x ny x nz hexahedra with the patches left, right, bottom, top, back and front.
VolumeMesh box(int nx, int ny, int nz, double lz)
{
    VolumeMesh mesh;
    const auto id = [=](int i, int j, int k) {
        return NodeId{(k * (ny + 1) + j) * (nx + 1) + i};
    };
    for (int k = 0; k <= nz; ++k)
        for (int j = 0; j <= ny; ++j)
            for (int i = 0; i <= nx; ++i)
                mesh.addNode({double(i) / nx, double(j) / ny, lz * k / nz});
    std::map<VolumeMesh::FaceKey, int> patches;
    const auto patch = [&](const char* name, const std::vector<NodeId>& nodes) {
        patches[VolumeMesh::keyOf(nodes)] = mesh.addPatch(name);
    };
    for (int k = 0; k < nz; ++k)
        for (int j = 0; j < ny; ++j)
            for (int i = 0; i < nx; ++i)
            {
                const std::vector<NodeId> c{id(i, j, k),         id(i + 1, j, k),
                                            id(i + 1, j + 1, k), id(i, j + 1, k),
                                            id(i, j, k + 1),     id(i + 1, j, k + 1),
                                            id(i + 1, j + 1, k + 1), id(i, j + 1, k + 1)};
                mesh.addCell(c);
                if (i == 0)
                    patch("left", {c[0], c[3], c[7], c[4]});
                if (i == nx - 1)
                    patch("right", {c[1], c[2], c[6], c[5]});
                if (j == 0)
                    patch("bottom", {c[0], c[1], c[5], c[4]});
                if (j == ny - 1)
                    patch("top", {c[3], c[2], c[6], c[7]});
                if (k == 0)
                    patch("back", {c[0], c[1], c[2], c[3]});
                if (k == nz - 1)
                    patch("front", {c[4], c[5], c[6], c[7]});
            }
    mesh.buildConnectivity(patches);
    return mesh;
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
    solver.initialize(box(5, 3, 4, 1.0));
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
        solver.initialize(box(n, n, 3, 3.0 / n));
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
    Config heat = steadyConfig(0.01);
    heat.set("heat.enabled", std::string("true"));
    EXPECT_THROW(VolumeNavierStokesSolver{heat}, std::invalid_argument);
    Config turbulent = steadyConfig(0.01);
    turbulent.set("solver.turbulence", std::string("SA"));
    EXPECT_THROW(VolumeNavierStokesSolver{turbulent}, std::invalid_argument);
    Config inlet = steadyConfig(0.01);
    for (const std::string side : {"left", "right", "bottom", "top", "back", "front"})
        setPatch(inlet, side, "WALL");
    setPatch(inlet, "left", "PARABOLIC_INLET", 1.0);
    VolumeNavierStokesSolver solver(inlet);
    EXPECT_THROW(solver.initialize(box(3, 3, 3, 1.0)), std::invalid_argument);
}
