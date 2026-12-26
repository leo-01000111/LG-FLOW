/**
 * The wheel of a radial fan with 11 straight blades, without a housing.
 *
 * Between the blades the air lags behind, so it leaves with less swirl than the blades have. The
 * ratio is the slip factor. For straight radial blades it hardly depends on the flow rate:
 *   Stanitz (1952), NACA TN 2610:              1 - 0.63 pi / Z  = 0.820
 *   Wiesner (1967), J. Eng. Power 89, 558-566: 1 - 1 / Z^0.7    = 0.813
 * Both hold for a flow without friction, so the blades here are thin and let the air slide. The
 * air comes in with the swirl of the leading edges, which it then meets head on.
 */
#include "mesh/DrawingMesher.hpp"
#include "mesh/ShapeMesher.hpp"
#include "solver/UnstructuredNavierStokesSolver.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <format>
#include <numbers>
#include <sstream>
#include <string>

namespace
{
constexpr double SPEED = 300.0;  ///< [rad/s]
constexpr double HUB = 0.07, LEADING = 0.1, TRAILING = 0.2, ZONE = 0.21;  ///< Radii [m].
constexpr double STANITZ = 0.820, WIESNER = 0.813;

/// Mean of r u_theta of the air that passes a circle, weighted with the flow.
double swirl(const UnstructuredNavierStokesSolver& solver, double radius)
{
    constexpr double ON_CIRCLE = 1e-9;
    double           volume = 0.0, momentum = 0.0;
    const auto&      mesh = solver.mesh();
    for (int f = 0; f < mesh.numInteriorFaces(); ++f)
    {
        const auto& face = mesh.face(FaceId{f});
        bool        on   = true;
        for (const NodeId n : face.nodes)
            on = on && std::abs(mesh.position(n).norm() - radius) < ON_CIRCLE;
        if (!on)
            continue;
        const double          sign = face.normal.dot(face.centre) > 0.0 ? 1.0 : -1.0;
        const double          flux = solver.faceFluxes()[static_cast<std::size_t>(f)];
        const CellId          up   = flux > 0.0 ? face.owner : face.neighbour;
        const Eigen::Vector2d u    = solver.velocityAt(up, face.centre);
        volume += sign * flux;
        momentum += sign * flux * (face.centre.x() * u.y() - face.centre.y() * u.x());
    }
    return momentum / volume;
}

/// @param cell Size of the cells [m]. @param flow Flow rate [m²/s].
double slipFactor(double cell, double flow)
{
    constexpr int INLETS = 48;  // sides of the hub, each with a velocity of its own
    Config        c;
    std::string   text = "outline\ncircle 0 0 0.3 out\nhole\n";
    text += std::format("from {} 0\n", HUB);
    for (int k = 0; k < INLETS; ++k)
    {
        const double end = 2.0 * std::numbers::pi * (k + 1) / INLETS;
        const double mid = 2.0 * std::numbers::pi * (k + 0.5) / INLETS;
        const std::string name = std::format("in{}", k);
        text += std::format("line {:.12f} {:.12f} {}\n", HUB * std::cos(end), HUB * std::sin(end),
                            name);
        const double outwards = flow / (2.0 * std::numbers::pi * HUB);
        const double around   = SPEED * LEADING * LEADING / HUB;
        c.set("bc." + name + ".type", "INLET");
        c.set("bc." + name + ".value_x", outwards * std::cos(mid) - around * std::sin(mid));
        c.set("bc." + name + ".value_y", outwards * std::sin(mid) + around * std::cos(mid));
    }
    text += "hole\nfrom 0 0.1\nline 0.002 0.11 blade\nline 0.002 0.19 blade\nline 0 0.2 blade\n"
            "line -0.002 0.19 blade\nline -0.002 0.11 blade\nline 0 0.1 blade\nrepeat 11 0 0\n";
    c.set("bc.out.type", "OUTLET");
    c.set("bc.blade.type", "SYMMETRY");
    c.set("mesh.cell", cell);
    c.set("rotor.speed", SPEED);
    c.set("rotor.radius", ZONE);
    c.set("rotor.inner_radius", 0.09);
    c.set("solver.nu", 0.01);  // makes no friction here, but wears down the eddies of the start
    c.set("solver.tolerance", 1e-5);
    std::istringstream             in(text);
    UnstructuredNavierStokesSolver solver(c);
    solver.initialize(drawingMesh(Drawing::read(in), c));
    int k = 0;
    do
        solver.iterate();
    while (++k < 1500 && !solver.isConverged());
    EXPECT_TRUE(solver.isConverged());
    EXPECT_NEAR(solver.flowOut("out"), flow, 0.002 * flow);
    return swirl(solver, ZONE) / (SPEED * TRAILING * TRAILING);
}
}  // namespace

TEST(FanWheel, RadialBlades_SlipFactor_MatchesStanitzAndWiesner)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    for (const double cell : {0.01, 0.005})
        for (const double flow : {30.0, 45.0})
        {
            const double slip = slipFactor(cell, flow);
            std::printf("cells of %.3f m, %.0f m2/s: slip factor %.4f\n", cell, flow, slip);
            EXPECT_GT(slip, WIESNER - 0.02);
            EXPECT_LT(slip, STANITZ + 0.02);
        }
}
