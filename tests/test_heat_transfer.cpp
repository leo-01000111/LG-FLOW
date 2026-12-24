#include "TestMeshes.hpp"
#include "mesh/RectangleMesher.hpp"
#include "solver/HeatTransfer.hpp"
#include "solver/UnstructuredNavierStokesSolver.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <map>
#include <numbers>
#include <stdexcept>
#include <string>

using testmesh::Cells;

namespace
{
/// Insulated walls at rest around a fluid with a = 0.1 m²/s and k = 0.2 W/(m K), no gravity.
Config insulatedBox()
{
    Config c;
    for (const char* side : {"left", "right", "bottom", "top"})
        c.set(std::string("bc.") + side + ".type", "WALL");
    c.set("heat.enabled", "true");
    c.set("heat.conductivity", 0.2);
    c.set("heat.specific_heat", 2.0);
    c.set("heat.reference_temperature", 300.0);
    c.set("heat.gravity_y", 0.0);
    c.set("solver.tolerance", 1e-10);
    c.set("solver.tolerance_continuity", 1e-6);
    return c;
}

std::map<std::string, double> heatOf(const UnstructuredNavierStokesSolver& solver)
{
    std::map<std::string, double> result;
    for (const WallHeat& w : solver.heat()->wallHeat())
        result[w.wall] = w.heat;
    return result;
}

int iterateToConvergence(UnstructuredNavierStokesSolver& solver, int most)
{
    int count = 0;
    while (count < most && (count == 0 || !solver.isConverged()))
    {
        solver.iterate();
        ++count;
    }
    return count;
}
}  // namespace

// Heat through a slab at rest: T is linear and q = k ΔT/L on any mesh.
TEST(HeatTransfer, Solve_SlabOnAnyMesh_IsExact)
{
    for (const auto& [cells, distortion] :
         {std::pair{Cells::QUADS, 0.0}, std::pair{Cells::QUADS, 0.25}, std::pair{Cells::TRIANGLES, 0.2}})
    {
        Config c = insulatedBox();
        c.set("bc.left.temperature", 310.0);
        c.set("bc.right.temperature", 290.0);
        UnstructuredNavierStokesSolver solver(c);
        solver.initialize(testmesh::rectangle(8, 6, 2.0, 1.0, cells, distortion));
        ASSERT_LT(iterateToConvergence(solver, 200), 200);
        for (int k = 0; k < solver.mesh().numCells(); ++k)
            EXPECT_NEAR(solver.heat()->temperature()[CellId{k}],
                        310.0 - 10.0 * solver.mesh().cell(CellId{k}).centre.x(), 1e-5);
        const auto heat = heatOf(solver);
        EXPECT_NEAR(heat.at("left"), 0.2 * 10.0, 1e-6);  // k ΔT/L times a height of 1 m
        EXPECT_NEAR(heat.at("right"), -0.2 * 10.0, 1e-6);
        EXPECT_NEAR(heat.at("top"), 0.0, 1e-12);
    }
}

TEST(HeatTransfer, Solve_HeatFluxWall_SetsTheGradient)
{
    Config c = insulatedBox();
    c.set("bc.left.heat_flux", 4.0);
    c.set("bc.right.temperature", 300.0);
    UnstructuredNavierStokesSolver solver(c);
    solver.initialize(rectangleMesh(10, 4, 2.0, 1.0));
    ASSERT_LT(iterateToConvergence(solver, 200), 200);
    // dT/dx = −q/k = −20 K/m
    EXPECT_NEAR(solver.heat()->temperatureAt(CellId{0}, {0.0, 0.1}), 340.0, 1e-4);
    EXPECT_NEAR(heatOf(solver).at("left"), 4.0, 1e-12);
    EXPECT_NEAR(heatOf(solver).at("right"), -4.0, 1e-5);
}

// cos(πx) in an insulated box decays as exp(−a π² t); BDF2 makes the error fall fourfold
// when the step is halved. The space error is removed by using the discrete decay rate.
TEST(HeatTransfer, Solve_DecayInInsulatedBox_IsSecondOrderInTime)
{
    constexpr double    PI = std::numbers::pi;
    constexpr int       N  = 16;
    const double        rate = 0.1 * 2.0 * N * N * (1.0 - std::cos(PI / N));
    std::array<double, 2> error{};
    for (int level = 0; level < 2; ++level)
    {
        const int steps = 10 << level;
        Config    c     = insulatedBox();
        c.set("solver.time_scheme", "bdf2");
        c.set("solver.dt", 1.0 / steps);
        UnstructuredNavierStokesSolver solver(c);
        solver.initialize(rectangleMesh(N, 2, 1.0, 1.0));
        UnstructuredField<double> start(solver.mesh(), 300.0);
        for (int k = 0; k < 2 * N; ++k)
            start[CellId{k}] += std::cos(PI * solver.mesh().cell(CellId{k}).centre.x());
        solver.setTemperature(start);
        for (int s = 0; s < steps; ++s)
            solver.advance();
        const double x = solver.mesh().cell(CellId{0}).centre.x();
        error[static_cast<std::size_t>(level)] =
            std::abs(solver.heat()->temperature()[CellId{0}] - 300.0
                     - std::exp(-rate) * std::cos(PI * x));
    }
    EXPECT_GT(error[0] / error[1], 3.4);
    EXPECT_LT(error[0] / error[1], 4.6);
}

// Channel with a hot floor: what the wall gives, less what it conducts back into the inlet,
// leaves with the flow.
TEST(HeatTransfer, Solve_HotFloorInChannel_HeatLeavesWithTheFlow)
{
    Config c = insulatedBox();
    c.set("solver.nu", 0.1);
    c.set("bc.left.type", "INLET");
    c.set("bc.left.value_x", 1.0);
    c.set("bc.right.type", "OUTLET");
    c.set("bc.bottom.temperature", 350.0);
    UnstructuredNavierStokesSolver solver(c);
    solver.initialize(rectangleMesh(20, 10, 4.0, 1.0));
    ASSERT_LT(iterateToConvergence(solver, 1000), 1000);

    const UnstructuredMesh& mesh = solver.mesh();
    const auto&             T    = solver.heat()->temperature();
    double                  out  = 0.0;
    for (FaceId f : mesh.patchFaces("right"))
        out += 2.0 * solver.faceFluxes()[static_cast<std::size_t>(toInt(f))]  // ρ c_p = 2
               * (T[mesh.face(f).owner] - 300.0);
    for (FaceId f : mesh.patchFaces("left"))
        out += 0.2 * (T[mesh.face(f).owner] - 300.0) / 0.1 * mesh.face(f).area;
    EXPECT_GT(out, 1.0);
    EXPECT_NEAR(heatOf(solver).at("bottom"), out, 1e-5 * out);
}

// Fluid heated on the left rises there, and the heat balance closes.
TEST(HeatTransfer, Buoyancy_HeatedCavity_TurnsClockwise)
{
    Config c = insulatedBox();
    c.set("solver.nu", 0.0266);  // Ra = 1000, Pr = 0.71
    c.set("heat.conductivity", 0.0375);
    c.set("heat.specific_heat", 1.0);
    c.set("heat.expansion", 0.1);
    c.set("heat.gravity_y", -1.0);
    c.set("bc.left.temperature", 305.0);
    c.set("bc.right.temperature", 295.0);
    c.set("solver.tolerance", 1e-6);
    UnstructuredNavierStokesSolver solver(c);
    solver.initialize(rectangleMesh(12, 12, 1.0, 1.0));
    ASSERT_LT(iterateToConvergence(solver, 500), 500);
    EXPECT_GT(solver.velocityAt(CellId{12 * 1 + 6}, {0.125, 0.54}).y(), 0.05);
    EXPECT_LT(solver.velocityAt(CellId{12 * 10 + 6}, {0.875, 0.54}).y(), -0.05);
    const auto heat = heatOf(solver);
    EXPECT_NEAR(heat.at("left") / (0.0375 * 10.0), 1.12, 0.02);  // more than conduction
    EXPECT_NEAR(heat.at("left"), -heat.at("right"), 1e-4);
}

TEST(HeatTransfer, Initialize_BadConditions_Throws)
{
    const auto start = [](const Config& c) {
        UnstructuredNavierStokesSolver solver(c);
        solver.initialize(rectangleMesh(3, 3, 1.0, 1.0));
    };
    EXPECT_THROW(start(insulatedBox()), std::invalid_argument);  // no temperature anywhere
    Config both = insulatedBox();
    both.set("bc.left.temperature", 310.0);
    both.set("bc.left.heat_flux", 1.0);
    EXPECT_THROW(start(both), std::invalid_argument);
    Config negative = insulatedBox();
    negative.set("heat.conductivity", -1.0);
    EXPECT_THROW(start(negative), std::invalid_argument);
    Config unclear = insulatedBox();
    unclear.set("heat.enabled", "maybe");
    EXPECT_THROW((void)HeatTransfer::isEnabled(unclear), std::invalid_argument);
}

TEST(RectangleMesher, RectangleMesh_ThreeByTwo_CoversTheDomain)
{
    const UnstructuredMesh mesh = rectangleMesh(3, 2, 3.0, 1.0);
    ASSERT_EQ(mesh.numCells(), 6);
    double area = 0.0;
    for (int c = 0; c < mesh.numCells(); ++c)
        area += mesh.cell(CellId{c}).volume;
    EXPECT_NEAR(area, 3.0, 1e-12);
    EXPECT_EQ(mesh.patchFaces("left").size(), 2u);
    EXPECT_EQ(mesh.patchFaces("top").size(), 3u);
    EXPECT_THROW((void)rectangleMesh(0, 2, 1.0, 1.0), std::invalid_argument);
}
