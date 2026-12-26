#include "TestMeshes.hpp"
#include "core/RotatingZone.hpp"
#include "solver/UnstructuredNavierStokesSolver.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <numbers>
#include <string>
#include <vector>

namespace
{
constexpr double INNER = 0.5, OUTER = 1.0;

/// Ring between two circles with n cells across and 6 n around. Every edge of the inner and of the
/// outer circle is a patch of its own, i0, i1, ... and o0, o1, ...
UnstructuredMesh ring(int n, testmesh::Cells cells)
{
    testmesh::Builder b;
    const int         around = 6 * n;
    std::vector<NodeId> nodes;
    for (int k = 0; k < around; ++k)
        for (int j = 0; j <= n; ++j)
        {
            const double angle = 2.0 * std::numbers::pi * k / around;
            const double r     = INNER + (OUTER - INNER) * j / n;
            nodes.push_back(b.node(r * std::cos(angle), r * std::sin(angle)));
        }
    const auto at = [&](int k, int j) {
        return nodes[static_cast<std::size_t>((k % around) * (n + 1) + j)];
    };
    for (int k = 0; k < around; ++k)
    {
        for (int j = 0; j < n; ++j)
            b.quad({at(k, j), at(k, j + 1), at(k + 1, j + 1), at(k + 1, j)}, cells,
                   (k + j) % 2 == 1);
        b.edge(at(k, 0), at(k + 1, 0), ("i" + std::to_string(k)).c_str());
        b.edge(at(k, n), at(k + 1, n), ("o" + std::to_string(k)).c_str());
    }
    return b.build();
}

/// Swirl between a porous rotor and a porous housing at rest, with Q/(2 pi nu) = suction:
/// u_theta = a r^(suction + 1) + b / r. Without flow through the walls this is Couette flow.
struct Swirl
{
    double speed, suction, nu;
    double a{}, b{};

    Swirl(double w, double s, double viscosity) : speed(w), suction(s), nu(viscosity)
    {
        // u(INNER) = speed INNER, u(OUTER) = 0
        const double p = suction + 1.0;
        a = speed * INNER / (std::pow(INNER, p) - std::pow(OUTER, p + 1.0) / INNER);
        b = -a * std::pow(OUTER, p + 1.0);
    }
    [[nodiscard]] Eigen::Vector2d at(const Eigen::Vector2d& x) const
    {
        const double          r = x.norm();
        const Eigen::Vector2d outwards = x / r, around(-outwards.y(), outwards.x());
        return suction * nu / r * outwards
               + (a * std::pow(r, suction + 1.0) + b / r) * around;
    }
};

/// Largest error of the velocity, over the speed of the rotor surface.
double error(int n, testmesh::Cells cells, double suction)
{
    constexpr double       SPEED = 2.0, NU = 0.02;
    const Swirl            exact(SPEED, suction, NU);
    const UnstructuredMesh mesh = ring(n, cells);
    Config                 c;
    c.set("solver.nu", NU);
    c.set("solver.tolerance", 1e-6);
    // The inlet values lose digits in the config, so they only balance to about 1e-6.
    c.set("solver.tolerance_continuity", 1e-4);
    c.set("rotor.speed", SPEED);
    c.set("rotor.radius", 0.5 * (INNER + OUTER));
    for (int p = 0; p < mesh.numPatches(); ++p)
    {
        const std::string     name  = mesh.patchName(p);
        const bool            solid = suction <= 0.0;
        const Eigen::Vector2d u     = exact.at(mesh.face(mesh.patchFaces(p).front()).centre);
        // The solver turns walls in the zone by itself; an inlet needs its full velocity.
        c.set("bc." + name + ".type", solid ? "WALL" : "INLET");
        c.set("bc." + name + ".value_x", solid ? 0.0 : u.x());
        c.set("bc." + name + ".value_y", solid ? 0.0 : u.y());
    }
    UnstructuredNavierStokesSolver solver(c);
    solver.initialize(mesh);
    int k = 0;
    do
        solver.iterate();
    while (++k < 5000 && !solver.isConverged());
    EXPECT_TRUE(solver.isConverged());
    double largest = 0.0;
    for (int i = 0; i < mesh.numCells(); ++i)
        largest = std::max(largest, (solver.velocity()[CellId{i}]
                                     - exact.at(mesh.cell(CellId{i}).centre)).norm());
    return largest / (SPEED * INNER);
}
}  // namespace

TEST(RotatingZone, Read_SpeedZeroOrBadRadius_IsNothingOrThrows)
{
    Config c;
    EXPECT_FALSE(RotatingZone::read(c).has_value());
    c.set("rotor.speed", 0.0);
    EXPECT_FALSE(RotatingZone::read(c).has_value());
    c.set("rotor.speed", 3.0);
    c.set("rotor.radius", 0.0);
    EXPECT_THROW((void)RotatingZone::read(c), std::invalid_argument);
    c.set("rotor.radius", 0.2);
    EXPECT_TRUE(RotatingZone::read(c).has_value());
}

TEST(RotatingZone, VelocityAt_PointsInTheZone_TurnsCounterClockwise)
{
    const RotatingZone zone(3.0, {1.0, 2.0}, 0.5);
    EXPECT_TRUE(zone.contains({1.3, 2.3}));
    EXPECT_FALSE(zone.contains({1.4, 2.4}));
    EXPECT_NEAR((zone.velocityAt({1.2, 2.0}) - Eigen::Vector2d(0.0, 0.6)).norm(), 0.0, 1e-12);
    EXPECT_NEAR((zone.turning({0.0, 1.0}) - Eigen::Vector2d(-3.0, 0.0)).norm(), 0.0, 1e-12);
}

TEST(RotatingZone, Solver_RotorInAHousing_MatchesTheExactSwirl)
{
    for (const testmesh::Cells cells : {testmesh::Cells::QUADS, testmesh::Cells::TRIANGLES})
        for (const double suction : {0.0, 3.0})
        {
            const double coarse = error(4, cells, suction), fine = error(8, cells, suction);
            std::printf("suction %.0f: %.5f, %.5f, order %.2f\n", suction, coarse, fine,
                        std::log2(coarse / fine));
            EXPECT_LT(fine, 0.025);
            EXPECT_GT(std::log2(coarse / fine), 1.6);
        }
}

TEST(RotatingZone, Solver_TimeAccurateRun_Throws)
{
    Config c;
    c.set("rotor.speed", 1.0);
    c.set("rotor.radius", 1.0);
    c.set("solver.time_scheme", "bdf2");
    EXPECT_THROW(UnstructuredNavierStokesSolver{c}, std::invalid_argument);
}
