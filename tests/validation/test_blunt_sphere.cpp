/**
 * Air at Mach 2 on the front of a sphere, in 3D and without friction.
 *
 * References: the pressure at the nose behind a normal shock, Rayleigh's formula in Anderson, Modern
 * Compressible Flow (2003), eq. 3.79: 5.640 times that of the free stream. The distance of the shock
 * from the nose, a fit to measurements by Billig, "Shock-wave shapes around spherical- and
 * cylindrical-nosed bodies", J. Spacecraft and Rockets 4 (1967): 0.143 exp(3.24 / M^2) = 0.321 radii.
 * Prust and Bildsten, "Flow morphology of a supersonic gravitating sphere" (2023), arXiv:2310.20315,
 * table 1, compute 0.354 radii without friction (and without gravity), above that fit. The test uses theirs.
 *
 * The nose gives 5.40, 5.57 and 5.60 with 24 x 10 x 10, 48 x 20 x 20 and 72 x 30 x 30 cells; the shock
 * stands at 0.349 radii on all of them.
 */
#include "solver/CompressibleSolver.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <numbers>
#include <stdexcept>
#include <string>
#include <utility>

namespace
{
constexpr double RADIUS = 0.5, MACH = 2.0, PRESSURE = 1e5, TEMPERATURE = 300.0;

/// A quarter of the space in front of the sphere: `around` x `around` cells on it, `out` cells away from
/// it. The square of the cells on the sphere becomes a quarter of a circle, so no edge lies on the axis.
VolumeMesh front(int out, int around)
{
    // The outer side is an ellipsoid ahead of the shock.
    constexpr double NOSE = 1.6 * RADIUS, SIDE = 2.9 * RADIUS;
    VolumeMesh       mesh;
    const auto       id = [&](int i, int j, int k) { return NodeId{(k * (around + 1) + j) * (out + 1) + i}; };
    for (int k = 0; k <= around; ++k)
        for (int j = 0; j <= around; ++j)
        {
            const double u = static_cast<double>(j) / around, v = static_cast<double>(k) / around;
            const double y = u * std::sqrt(1.0 - 0.5 * v * v), z = v * std::sqrt(1.0 - 0.5 * u * u);
            const double r = std::min(std::hypot(y, z), 1.0), angle = 0.5 * std::numbers::pi * r;
            const double across = r > 0.0 ? std::sin(angle) / r : 0.0;
            const Eigen::Vector3d way(-std::cos(angle), across * y, across * z);
            const double          far =
                1.0 / std::hypot(way.x() / NOSE, std::hypot(way.y(), way.z()) / SIDE);
            for (int i = 0; i <= out; ++i)
                mesh.addNode((RADIUS + (far - RADIUS) * i / out) * way);
        }
    const int sphere = mesh.addPatch("sphere"), inlet = mesh.addPatch("inlet"),
              symmetry = mesh.addPatch("symmetry"), outlet = mesh.addPatch("outlet");
    std::map<VolumeMesh::FaceKey, int> patches;
    for (int k = 0; k < around; ++k)
        for (int j = 0; j < around; ++j)
            for (int i = 0; i < out; ++i)
            {
                const std::array n{id(i, j, k),         id(i + 1, j, k),
                                   id(i + 1, j + 1, k), id(i, j + 1, k),
                                   id(i, j, k + 1),     id(i + 1, j, k + 1),
                                   id(i + 1, j + 1, k + 1), id(i, j + 1, k + 1)};
                mesh.addCell(n);
                if (i == 0)
                    patches[VolumeMesh::keyOf(std::array{n[0], n[3], n[7], n[4]})] = sphere;
                if (i == out - 1)
                    patches[VolumeMesh::keyOf(std::array{n[1], n[2], n[6], n[5]})] = inlet;
                if (j == 0)
                    patches[VolumeMesh::keyOf(std::array{n[0], n[1], n[5], n[4]})] = symmetry;
                if (k == 0)
                    patches[VolumeMesh::keyOf(std::array{n[0], n[1], n[2], n[3]})] = symmetry;
                if (j == around - 1)
                    patches[VolumeMesh::keyOf(std::array{n[3], n[2], n[6], n[7]})] = outlet;
                if (k == around - 1)
                    patches[VolumeMesh::keyOf(std::array{n[4], n[5], n[6], n[7]})] = outlet;
            }
    mesh.buildConnectivity(patches);
    return mesh;
}

Config airAtMach2()
{
    Config c;
    c.set("gas.viscosity", 0.0);
    c.set("solver.tolerance", 1e-4);
    c.set("bc.sphere.type", std::string("WALL"));
    c.set("bc.symmetry.type", std::string("SYMMETRY"));
    c.set("bc.inlet.type", std::string("INLET"));
    c.set("bc.inlet.value_x", MACH * std::sqrt(1.4 * 287.05 * TEMPERATURE));
    c.set("bc.inlet.pressure", PRESSURE);
    c.set("bc.inlet.temperature", TEMPERATURE);
    c.set("bc.outlet.type", std::string("OUTLET"));
    c.set("bc.outlet.pressure", PRESSURE);
    return c;
}

/// The highest pressure on the sphere.
double atNose(const VolumeCompressibleSolver& solver)
{
    double nose = 0.0;
    for (const FaceId f : solver.mesh().patchFaces("sphere"))
        nose = std::max(nose, solver.stateAt(solver.mesh().face(f).owner, solver.mesh().face(f).centre).pressure);
    return nose;
}
}  // namespace

TEST(BluntSphere, Mach2_NosePressureAndShock_MatchRayleighAndPrust)
{
    constexpr double         COMPUTED = 0.3539;
    constexpr int            OUT = 48, AROUND = 20;
    VolumeCompressibleSolver solver(airAtMach2());
    solver.initialize(front(OUT, AROUND));
    for (int k = 0; k < 800 && !solver.isConverged(); ++k)
        solver.iterate();

    const double nose = atNose(solver);
    // The shock is where the pressure passes the middle of its jump, on the cells next to the axis.
    const double middle = PRESSURE * 0.5 * (1.0 + 4.5);
    double       shock  = 0.0;
    for (int i = 0; i + 1 < OUT; ++i)
    {
        const double a = solver.state(CellId{i}).pressure, b = solver.state(CellId{i + 1}).pressure;
        if (a >= middle && b < middle)
        {
            const double near = solver.mesh().cell(CellId{i}).centre.norm();
            const double far  = solver.mesh().cell(CellId{i + 1}).centre.norm();
            shock             = (near + (far - near) * (a - middle) / (a - b)) / RADIUS - 1.0;
        }
    }
    const double billig = 0.143 * std::exp(3.24 / (MACH * MACH));
    std::printf("steps %d  residual %.1e  nose %.4f (5.640)  shock %.4f radii (computed 0.3539, measured %.4f)\n", solver.iteration(),
                solver.residual(), nose / PRESSURE, shock, billig);
    EXPECT_TRUE(solver.isConverged());
    EXPECT_NEAR(nose / PRESSURE, 5.640, 0.03 * 5.640);
    EXPECT_NEAR(shock, COMPUTED, 0.03 * COMPUTED);
}

TEST(BluntSphere, Mach2_MeshThatAdapts_ComesCloserToRayleigh)
{
    // From 24 x 10 x 10 cells, each split once where the pressure changes much.
    Config config = airAtMach2();
    config.set<std::string>("mesh.adapt", "true");
    config.set("mesh.adapt_levels", 1);
    VolumeCompressibleSolver solver(config);
    solver.initialize(front(24, 10));
    int steps = 0;
    while (!solver.isConverged() && steps < 1000)
    {
        solver.iterate();
        ++steps;
    }
    const double nose = atNose(solver) / PRESSURE;
    std::printf("adapted: %d steps, residual %.1e, %d cells, nose %.4f (5.640)\n", steps, solver.residual(),
                solver.mesh().numCells(), nose);
    EXPECT_TRUE(solver.isConverged());
    EXPECT_LT(solver.mesh().numCells(), 8 * 24 * 10 * 10);
    EXPECT_NEAR(nose, 5.640, 0.02 * 5.640);  // 5.40 without, 4 % off
}

TEST(BluntSphere, Mach2_CellsMuchWiderThanDeep_Settle)
{
    for (const auto& [out, around] : {std::pair{24, 8}, std::pair{48, 10}})
    {
        VolumeCompressibleSolver solver(airAtMach2());
        solver.initialize(front(out, around));
        for (int k = 0; k < 600 && !solver.isConverged(); ++k)
            solver.iterate();
        std::printf("%d x %d x %d: steps %d  residual %.1e\n", out, around, around, solver.iteration(),
                    solver.residual());
        EXPECT_TRUE(solver.isConverged()) << out << " x " << around;
    }
}

TEST(BluntSphere, Mach5_WhereSecondOrderFails_SaysSo)
{
    // The cells behind the shoulder run empty. That must not pass for a result.
    Config c = airAtMach2();
    c.set("bc.inlet.value_x", 5.0 * std::sqrt(1.4 * 287.05 * TEMPERATURE));
    const auto run = [&] {
        VolumeCompressibleSolver solver(c);
        solver.initialize(front(24, 10));
        for (int k = 0; k < 600 && !solver.isConverged(); ++k)
            solver.iterate();
        return solver.isConverged();
    };
    try
    {
        EXPECT_TRUE(run());
    }
    catch (const std::runtime_error& e)
    {
        EXPECT_NE(std::string(e.what()).find("upwind"), std::string::npos) << e.what();
    }
    c.set("solver.convection_scheme", std::string("upwind"));
    EXPECT_TRUE(run());
}
