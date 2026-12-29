// Flow around an axis (mesh.axis = x): pipes instead of channels.
#include "solver/UnstructuredNavierStokesSolver.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
constexpr double RADIUS = 0.5, LENGTH = 2.0, NU = 0.05, RHO = 2.0;

Config pipe(int ny)
{
    Config c;
    c.set("mesh.axis", std::string("x"));
    c.set("mesh.Lx", LENGTH);
    c.set("mesh.Ly", RADIUS);
    c.set("mesh.Nx", 2 * ny);
    c.set("mesh.Ny", ny);
    c.set("solver.nu", NU);
    c.set("solver.rho", RHO);
    c.set("solver.convection_scheme", std::string("linear_upwind"));
    c.set("solver.tolerance", 1e-9);
    c.set("solver.tolerance_continuity", 1e-7);
    c.set("bc.left.type", std::string("PARABOLIC_INLET"));
    c.set("bc.left.value_x", 1.0);
    c.set("bc.right.type", std::string("OUTLET"));
    c.set("bc.top.type", std::string("WALL"));
    c.set("bc.bottom.type", std::string("SYMMETRY"));
    return c;
}

/// Largest error of the velocity in a developed pipe flow, whose mean speed is 1.
double profileError(int ny)
{
    UnstructuredNavierStokesSolver solver(pipe(ny));
    solver.initialize();
    for (int k = 0; k < 3000 && !solver.isConverged(); ++k)
        solver.iterate();
    EXPECT_TRUE(solver.isConverged());
    double error = 0.0;
    for (int c = 0; c < solver.mesh().numCells(); ++c)
    {
        const double s = solver.mesh().cell(CellId{c}).centre.y() / RADIUS;
        error = std::max(error, std::abs(solver.velocity()[CellId{c}].x() - 2.0 * (1.0 - s * s)));
    }
    // Hagen-Poiseuille: a shear stress of 4 mu U / R on the wall.
    const double friction = 8.0 * std::numbers::pi * RHO * NU * LENGTH;
    EXPECT_NEAR(solver.wallForces().front().viscous.x(), friction, 0.02 * friction);
    EXPECT_NEAR(solver.flowOut("right"), std::numbers::pi * RADIUS * RADIUS, 1e-6);
    return error;
}
}  // namespace

TEST(Axisymmetric, Revolved_Rectangle_HasTheVolumeOfACylinder)
{
    UnstructuredNavierStokesSolver solver(pipe(4));
    solver.initialize();
    double volume = 0.0, wall = 0.0;
    for (int c = 0; c < solver.mesh().numCells(); ++c)
        volume += 2.0 * std::numbers::pi * solver.mesh().cell(CellId{c}).volume;
    for (const FaceId f : solver.mesh().patchFaces("top"))
        wall += 2.0 * std::numbers::pi * solver.mesh().face(f).area;
    EXPECT_NEAR(volume, std::numbers::pi * RADIUS * RADIUS * LENGTH, 1e-12);
    EXPECT_NEAR(wall, 2.0 * std::numbers::pi * RADIUS * LENGTH, 1e-12);
    for (const FaceId f : solver.mesh().patchFaces("bottom"))
        EXPECT_EQ(solver.mesh().face(f).area, 0.0);
}

TEST(Axisymmetric, Pipe_DevelopedFlow_IsSecondOrder)
{
    const double coarse = profileError(8), fine = profileError(16);
    RecordProperty("error", std::to_string(fine));
    EXPECT_LT(fine, 0.01);
    EXPECT_GT(std::log2(coarse / fine), 1.7) << coarse << " " << fine;
}

TEST(Axisymmetric, Initialize_BadCases_AreRefused)
{
    Config wall = pipe(4);
    wall.set("bc.bottom.type", std::string("WALL"));
    UnstructuredNavierStokesSolver solver(wall);
    EXPECT_THROW(solver.initialize(), std::invalid_argument);

    Config wrong = pipe(4);
    wrong.set("mesh.axis", std::string("y"));
    EXPECT_THROW(UnstructuredNavierStokesSolver{wrong}, std::invalid_argument);
    EXPECT_TRUE(UnstructuredNavierStokesSolver::isNeeded(pipe(4)));
}
