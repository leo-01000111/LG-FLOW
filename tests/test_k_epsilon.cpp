#include "solver/KEpsilon.hpp"
#include "solver/UnstructuredNavierStokesSolver.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <stdexcept>
#include <string>

namespace
{
/// Developed flow in a pipe of diameter 0.1 m at a mean speed of 1 m/s and Re = 100 000.
Config pipe(const char* walls, double first)
{
    Config c;
    c.set("mesh.axis", std::string("x"));
    c.set("mesh.Lx", 6.0);
    c.set("mesh.Ly", 0.05);
    c.set("mesh.Nx", 100);
    c.set("mesh.Ny", 16);
    c.set("mesh.wall_cell", first);
    c.set("solver.nu", 1e-6);
    c.set("solver.convection_scheme", std::string("linear_upwind"));
    c.set("solver.tolerance", 1e-6);
    c.set("solver.tolerance_continuity", 1e-4);
    c.set("solver.turbulence", std::string("KE"));
    c.set("turbulence.wall_treatment", std::string(walls));
    c.set("turbulence.intensity", 0.05);
    c.set("turbulence.hydraulic_diameter", 0.1);
    c.set("bc.left.type", std::string("INLET"));
    c.set("bc.left.value_x", 1.0);
    c.set("bc.right.type", std::string("OUTLET"));
    c.set("bc.top.type", std::string("WALL"));
    c.set("bc.bottom.type", std::string("SYMMETRY"));
    return c;
}

/// Friction factor of the last part of the pipe.
double frictionFactor(const Config& config)
{
    UnstructuredNavierStokesSolver solver(config);
    solver.initialize();
    for (int k = 0; k < 2000 && !solver.isConverged(); ++k)
        solver.iterate();
    EXPECT_TRUE(solver.isConverged());
    // The drop of the pressure from x = 4 to x = 5 m.
    double at4 = 0.0, at5 = 0.0;
    for (int c = 0; c < solver.mesh().numCells(); ++c)
    {
        const Eigen::Vector2d& centre = solver.mesh().cell(CellId{c}).centre;
        if (centre.y() > 0.004)
            continue;
        if (std::abs(centre.x() - 4.05) < 0.031)
            at4 = solver.pressure()[CellId{c}];
        if (std::abs(centre.x() - 5.01) < 0.031)
            at5 = solver.pressure()[CellId{c}];
    }
    constexpr double DISTANCE = 0.96;
    return (at4 - at5) * 0.1 / DISTANCE / 0.5;
}

// Prandtl's law of friction for smooth pipes, 1/√f = 2 log10(Re √f) − 0.8, at Re = 100 000.
constexpr double PRANDTL = 0.0180;
}  // namespace

TEST(KEpsilon, WallFunctions_Pipe_HasTheFrictionOfPrandtl)
{
    EXPECT_NEAR(frictionFactor(pipe("wall_functions", 0.0)), PRANDTL, 0.05 * PRANDTL);
}

TEST(KEpsilon, TwoLayer_Pipe_HasTheFrictionOfPrandtl)
{
    EXPECT_NEAR(frictionFactor(pipe("two_layer", 2e-5)), PRANDTL, 0.05 * PRANDTL);
}

TEST(KEpsilon, WallSpeed_BothLaws_MeetAtTheSameSpeed)
{
    EXPECT_NEAR(KEpsilon::wallSpeed(5.0), 5.0, 1e-12);
    EXPECT_NEAR(KEpsilon::wallSpeed(11.224), KEpsilon::wallSpeed(11.226), 0.01);
    EXPECT_NEAR(KEpsilon::wallSpeed(100.0), std::log(979.3) / 0.4187, 1e-9);
}

TEST(KEpsilon, Initialize_InletDiameter_GivesTheEddyViscosity)
{
    Config c = pipe("wall_functions", 0.0);
    UnstructuredNavierStokesSolver solver(c);
    solver.initialize();
    // Cμ^(1/4) √k l with k = 1.5 (5 %)² and l = 7 % of the diameter.
    const double expected = std::pow(0.09, 0.25) * std::sqrt(1.5) * 0.05 * 0.007;
    EXPECT_NEAR(solver.turbulence()->inCell(CellId{0}), expected, 1e-9);
    ASSERT_NE(solver.turbulence()->energy(), nullptr);
    EXPECT_NEAR((*solver.turbulence()->energy())[CellId{0}], 1.5 * 0.0025, 1e-12);
}

TEST(KEpsilon, Construct_BadValues_Throw)
{
    for (const char* key : {"turbulence.inlet_ratio", "turbulence.intensity"})
    {
        Config c = pipe("two_layer", 0.0);
        c.set(key, 0.0);
        EXPECT_THROW(UnstructuredNavierStokesSolver{c}, std::invalid_argument) << key;
    }
    Config c = pipe("sticky", 0.0);
    EXPECT_THROW(UnstructuredNavierStokesSolver{c}, std::invalid_argument);
    c = pipe("two_layer", 0.0);
    c.set("turbulence.hydraulic_diameter", -1.0);
    EXPECT_THROW(UnstructuredNavierStokesSolver{c}, std::invalid_argument);
}
