#include "solver/NavierStokesSolver.hpp"
#include "solver/WallForces.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
WallForce named(const std::vector<WallForce>& forces, const std::string& wall)
{
    for (const WallForce& f : forces)
        if (f.wall == wall)
            return f;
    throw std::out_of_range("no wall called " + wall);
}

/// Steps without run(), which would write files.
void converge(NavierStokesSolver& solver, double dt, int maxSteps)
{
    solver.initialize();
    for (int k = 0; k < maxSteps && !solver.isConverged(); ++k)
        solver.step(dt);
    ASSERT_TRUE(solver.isConverged());
}
}  // namespace

// u = y, p = 3 between a wall at rest and a lid at speed 1: friction mu*Lx on
// the floor, -mu*Lx on the lid, pressure 3*Lx outwards on both.
TEST(WallForces, Compute_CouetteField_MatchesExactForces)
{
    constexpr double LX = 2.0, RHO = 1.5, NU = 0.2;
    Mesh mesh;
    mesh.load(6, 4, LX, 1.0);
    BoundaryCondition bc;
    bc.addPatch("bottom", {BoundaryType::WALL, Eigen::Vector2d::Zero()});
    bc.addPatch("top", {BoundaryType::WALL, Eigen::Vector2d(1.0, 0.0)});
    bc.addPatch("left", {BoundaryType::INLET, Eigen::Vector2d(0.5, 0.0)});
    bc.addPatch("right", {BoundaryType::OUTLET, Eigen::Vector2d::Zero()});
    Field<Eigen::Vector2d> velocity(mesh, Eigen::Vector2d::Zero());
    const Field<double>    pressure(mesh, 3.0);
    for (int i = 0; i < mesh.Nx(); ++i)
        for (int j = 0; j < mesh.Ny(); ++j)
            velocity(i, j).x() = mesh.getCellCenter(i, j).y();

    const std::vector<WallForce> forces = computeWallForces(
        bc.buildVelocityFaces(mesh), bc.buildPressureFaces(mesh), velocity, pressure, RHO, NU);

    ASSERT_EQ(forces.size(), 2u);  // inlet and outlet are not walls
    const WallForce floor = named(forces, "bottom");
    const WallForce lid   = named(forces, "top");
    EXPECT_NEAR(floor.viscous.x(), RHO * NU * LX, 1e-12);
    EXPECT_NEAR(lid.viscous.x(), -RHO * NU * LX, 1e-12);
    EXPECT_NEAR(floor.pressure.y(), -3.0 * LX, 1e-12);
    EXPECT_NEAR(lid.pressure.y(), 3.0 * LX, 1e-12);
    EXPECT_NEAR(floor.viscous.y(), 0.0, 1e-12);
    EXPECT_NEAR(sumWallForces(forces).total().norm(), 0.0, 1e-12);
}

TEST(WallForces, Compute_FaceListsDiffer_Throws)
{
    Mesh mesh;
    mesh.load(2, 2, 1.0, 1.0);
    const BoundaryCondition      bc;
    const Field<Eigen::Vector2d> velocity(mesh, Eigen::Vector2d::Zero());
    const Field<double>          pressure(mesh, 0.0);
    auto                         faces = bc.buildPressureFaces(mesh);
    faces.pop_back();
    EXPECT_THROW(static_cast<void>(computeWallForces(bc.buildVelocityFaces(mesh), faces, velocity,
                                                     pressure, 1.0, 1.0)),
                 std::invalid_argument);
}

TEST(WallForces, Solver_BeforeInitialize_Throws)
{
    const NavierStokesSolver solver{Config{}};
    EXPECT_THROW(static_cast<void>(solver.wallForces()), std::logic_error);
}

// Steady flow in a closed box carries no momentum out, so the forces on its four
// walls cancel on any mesh if the scheme conserves momentum.
TEST(WallForces, Solver_SteadyCavity_ForcesBalanceWithEveryScheme)
{
    for (const std::string scheme : {"upwind", "van_leer", "central"})
    {
        SCOPED_TRACE(scheme);
        Config config;
        config.set("mesh.Nx", 16);
        config.set("mesh.Ny", 16);
        config.set("solver.nu", 0.01);
        config.set<std::string>("solver.convection_scheme", scheme);
        config.set("solver.max_cfl_diff", 10.0);
        config.set("solver.tolerance", 1e-10);
        config.set("solver.tolerance_continuity", 1e-8);
        for (const std::string side : {"left", "right", "bottom", "top"})
            config.set<std::string>("bc." + side + ".type", "WALL");
        config.set("bc.top.value_x", 1.0);
        NavierStokesSolver solver(config);
        converge(solver, 0.05, 20000);

        const std::vector<WallForce> forces = solver.wallForces();
        ASSERT_EQ(forces.size(), 4u);
        const double lid = named(forces, "top").viscous.x();
        EXPECT_LT(lid, 0.0);  // the fluid holds the lid back
        EXPECT_NEAR(sumWallForces(forces).total().x() / lid, 0.0, 1e-6);
        EXPECT_NEAR(sumWallForces(forces).total().y() / lid, 0.0, 1e-6);
    }
}

// Developed channel flow: friction 6*mu*U*L/H on each wall (White 2006, 6-2).
TEST(WallForces, Solver_PoiseuilleChannel_MatchesExactFriction)
{
    constexpr double LX = 4.0, NU = 0.1, RHO = 2.0, U = 1.0;
    Config config;
    config.set("mesh.Nx", 32);
    config.set("mesh.Ny", 32);
    config.set("mesh.Lx", LX);
    config.set("solver.nu", NU);
    config.set("solver.rho", RHO);
    config.set("solver.max_cfl_diff", 10.0);
    config.set("solver.tolerance", 1e-9);
    config.set("solver.tolerance_continuity", 1e-6);
    config.set<std::string>("bc.left.type", "PARABOLIC_INLET");
    config.set("bc.left.value_x", U);
    config.set<std::string>("bc.right.type", "OUTLET");
    config.set<std::string>("bc.bottom.type", "WALL");
    config.set<std::string>("bc.top.type", "WALL");
    NavierStokesSolver solver(config);
    converge(solver, 0.05, 20000);

    const double exact = 6.0 * RHO * NU * U * LX;
    const std::vector<WallForce> forces = solver.wallForces();
    ASSERT_EQ(forces.size(), 2u);
    EXPECT_NEAR(named(forces, "bottom").viscous.x() / exact, 1.0, 0.01);
    EXPECT_NEAR(named(forces, "top").viscous.x() / exact, 1.0, 0.01);
    // Pressure falls linearly to 0, so its mean is half the drop 12*mu*U*L/H^2.
    EXPECT_NEAR(named(forces, "top").pressure.y() / (6.0 * RHO * NU * U * LX * LX), 1.0, 0.01);
    RecordProperty("friction_ratio", std::to_string(named(forces, "bottom").viscous.x() / exact));
    std::cout << "friction / exact = " << named(forces, "bottom").viscous.x() / exact
              << ", pressure / exact = "
              << named(forces, "top").pressure.y() / (6.0 * RHO * NU * U * LX * LX) << '\n';
}

TEST(WallForces, Write_TwoWalls_AddsTheirSum)
{
    WallForce a;
    a.wall     = "bottom";
    a.viscous  = {0.5, 0.0};
    a.pressure = {0.0, -2.0};
    WallForce b = a;
    b.wall      = "top";
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "lgflow_test_forces.csv";
    writeWallForces(path, std::vector<WallForce>{a, b});

    std::ifstream in(path);
    std::string   line, last;
    int           lines = 0;
    while (std::getline(in, line))
    {
        last = line;
        ++lines;
    }
    in.close();
    std::filesystem::remove(path);
    EXPECT_EQ(lines, 4);
    EXPECT_EQ(last.rfind("all,", 0), 0u);
    EXPECT_NE(last.find("1.00000000e+00,-4.00000000e+00"), std::string::npos) << last;
}
