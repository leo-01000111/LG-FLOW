#include "TestMeshes.hpp"
#include "mesh/BoxMesher.hpp"
#include "mesh/RectangleMesher.hpp"
#include "mesh/ShapeMesher.hpp"
#include "solver/HeatTransfer.hpp"
#include "solver/UnstructuredNavierStokesSolver.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <map>
#include <numbers>
#include <stdexcept>
#include <string>
#include <vector>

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

template <int Dim>
std::map<std::string, double> heatOf(const SimpleSolver<Dim>& solver)
{
    std::map<std::string, double> result;
    for (const WallHeat& w : solver.heat()->wallHeat())
        result[w.wall] = w.heat;
    return result;
}

template <int Dim>
int iterateToConvergence(SimpleSolver<Dim>& solver, int most)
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

// Uneven cells of a 2 m x 1 m x 0.5 m box, with the heat crossing its shortest side.
TEST(VolumeHeatTransfer, Solve_SlabAcrossZ_IsExact)
{
    Config c = insulatedBox();
    c.set("bc.back.type", "WALL");
    c.set("bc.front.type", "WALL");
    c.set("bc.back.temperature", 310.0);
    c.set("bc.front.heat_flux", -4.0);
    VolumeNavierStokesSolver solver(c);
    solver.initialize(boxMesh(std::vector{0.0, 0.5, 2.0}, std::vector{0.0, 0.3, 1.0},
                              std::vector{0.0, 0.05, 0.2, 0.3, 0.5}));
    ASSERT_LT(iterateToConvergence(solver, 200), 200);
    for (int k = 0; k < solver.mesh().numCells(); ++k)  // dT/dz = q/k = -20 K/m
        EXPECT_NEAR(solver.heat()->temperature()[CellId{k}],
                    310.0 - 20.0 * solver.mesh().cell(CellId{k}).centre.z(), 1e-5);
    const auto heat = heatOf(solver);
    EXPECT_NEAR(heat.at("back"), 4.0 * 2.0, 1e-5);  // on 2 m²
    EXPECT_NEAR(heat.at("front"), -4.0 * 2.0, 1e-12);
    EXPECT_NEAR(heat.at("top"), 0.0, 1e-12);
}

// The same cube turned so that gravity points along each axis gives the same flow.
TEST(VolumeHeatTransfer, Buoyancy_AnyDirectionOfGravity_GivesTheSameHeat)
{
    const std::array<std::array<const char*, 3>, 3> ways{{{"gravity_y", "left", "right"},
                                                          {"gravity_z", "bottom", "top"},
                                                          {"gravity_x", "back", "front"}}};
    std::array<double, 3> heat{};
    for (std::size_t k = 0; k < 3; ++k)
    {
        Config c = insulatedBox();
        c.set("bc.back.type", "WALL");
        c.set("bc.front.type", "WALL");
        c.set("solver.nu", 0.00842);  // Ra = 10 000, Pr = 0.71
        c.set("heat.conductivity", 0.01187);
        c.set("heat.specific_heat", 1.0);
        c.set("heat.expansion", 0.1);
        c.set(std::string("heat.") + ways[k][0], -1.0);
        c.set(std::string("bc.") + ways[k][1] + ".temperature", 305.0);
        c.set(std::string("bc.") + ways[k][2] + ".temperature", 295.0);
        c.set("solver.tolerance", 1e-7);
        c.set("mesh.dimensions", 3);
        for (const char* n : {"mesh.Nx", "mesh.Ny", "mesh.Nz"})
            c.set(n, 10);
        VolumeNavierStokesSolver solver(c);
        solver.initialize();
        ASSERT_LT(iterateToConvergence(solver, 1000), 1000);
        const auto walls = heatOf(solver);
        heat[k]          = walls.at(ways[k][1]) / (0.01187 * 10.0);
        EXPECT_NEAR(walls.at(ways[k][1]), -walls.at(ways[k][2]), 1e-4);
    }
    EXPECT_NEAR(heat[0], 2.05, 0.25);  // too coarse for more; HeatedCube compares properly
    EXPECT_NEAR(heat[1], heat[0], 1e-4);
    EXPECT_NEAR(heat[2], heat[0], 1e-4);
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

namespace
{
/// Rectangle from x0 to x0 + 1 and one high, whose left and right patches have these names.
UnstructuredMesh slab(double x0, int n, Cells cells, const char* left, const char* right)
{
    testmesh::Builder                b;
    std::vector<std::vector<NodeId>> node(static_cast<std::size_t>(n + 1));
    for (int i = 0; i <= n; ++i)
        for (int j = 0; j <= n; ++j)
        {
            const bool inner = i > 0 && i < n && j > 0 && j < n;
            node[static_cast<std::size_t>(i)].push_back(
                b.node(x0 + (i + (inner ? 0.2 * std::sin(12.9 * i + 78.2 * j) : 0.0)) / n,
                       (j + (inner ? 0.2 * std::cos(39.3 * i + 11.1 * j) : 0.0)) / n));
        }
    const auto at = [&](int i, int j) {
        return node[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)];
    };
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j)
            b.quad({at(i, j), at(i + 1, j), at(i + 1, j + 1), at(i, j + 1)}, cells, (i + j) % 2 == 1);
    for (int k = 0; k < n; ++k)
    {
        b.edge(at(k, 0), at(k + 1, 0), "bottom");
        b.edge(at(k, n), at(k + 1, n), "top");
        b.edge(at(0, k), at(0, k + 1), left);
        b.edge(at(n, k), at(n, k + 1), right);
    }
    return b.build();
}

/// Fluid from 0 to 1 at rest with k = 0.2, against a solid from 1 to 2.
Config slabs(double solidConductivity)
{
    Config c = insulatedBox();
    c.set("bc.shape.type", "WALL");
    c.set("bc.shape.thermal", "solid");
    c.set("solid.conductivity", solidConductivity);
    c.set("bc.left.temperature", 310.0);
    return c;
}
}  // namespace

// Two materials in series: T is linear in each and the joint follows from equal heat flux.
TEST(HeatTransfer, Solid_TwoSlabs_IsExact)
{
    for (const Cells cells : {Cells::QUADS, Cells::TRIANGLES})
        for (const double k : {0.01, 1.0, 100.0})
        {
            Config c = slabs(k);
            c.set("bc.outer.temperature", 290.0);
            UnstructuredNavierStokesSolver solver(c);
            const UnstructuredMesh solid = slab(1.0, 6, cells, "shape", "outer");
            solver.initialize(slab(0.0, 6, cells, "left", "shape"), &solid);
            ASSERT_LT(iterateToConvergence(solver, 500), 500);
            const double q     = 20.0 / (1.0 / 0.2 + 1.0 / k);
            const double joint = 310.0 - q / 0.2;
            for (int i = 0; i < solid.numCells(); ++i)
                EXPECT_NEAR(solver.heat()->solidTemperature()[CellId{i}],
                            joint - q / k * (solid.cell(CellId{i}).centre.x() - 1.0), 1e-4);
            EXPECT_NEAR(heatOf(solver).at("left"), q, 1e-4 * q);
            EXPECT_NEAR(heatOf(solver).at("shape"), -q, 1e-4 * q);
        }
}

// A heat source in the solid, insulated behind: T = T_joint + s/k (ξ − ξ²/2).
TEST(HeatTransfer, Solid_HeatSource_IsSecondOrder)
{
    std::array<double, 2> error{};
    for (int level = 0; level < 2; ++level)
    {
        Config c = slabs(0.5);
        c.set("solid.heat_source", 10.0);
        UnstructuredNavierStokesSolver solver(c);
        const int              n     = 8 << level;
        const UnstructuredMesh solid = slab(1.0, n, Cells::QUADS, "shape", "outer");
        solver.initialize(slab(0.0, n, Cells::QUADS, "left", "shape"), &solid);
        ASSERT_LT(iterateToConvergence(solver, 500), 500);
        EXPECT_NEAR(heatOf(solver).at("shape"), 10.0, 1e-4);
        const double joint = 310.0 + 10.0 / 0.2;
        double       sum   = 0.0;
        for (int i = 0; i < solid.numCells(); ++i)
        {
            const double xi = solid.cell(CellId{i}).centre.x() - 1.0;
            const double e  = solver.heat()->solidTemperature()[CellId{i}] - joint
                             - 10.0 / 0.5 * (xi - 0.5 * xi * xi);
            sum += e * e * solid.cell(CellId{i}).volume;
        }
        error[static_cast<std::size_t>(level)] = std::sqrt(sum);
    }
    EXPECT_GT(error[0] / error[1], 3.0);
}

// T + s r²/(4k) is harmonic in the disc, so its centre is s R²/(4k) above the mean of its rim.
TEST(HeatTransfer, Solid_DiscWithHeatSource_MatchesTheMeanValueProperty)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    Config c = insulatedBox();
    c.set("mesh.Nx", 12);
    c.set("mesh.Ny", 12);
    c.set("shape.type", "circle");
    c.set("shape.width", 0.4);
    c.set("shape.x", 0.4);
    c.set("bc.right.temperature", 300.0);
    c.set("bc.top.temperature", 320.0);
    c.set("bc.shape.thermal", "solid");
    c.set("solid.conductivity", 0.5);
    c.set("solid.heat_source", 100.0);
    UnstructuredNavierStokesSolver solver(c);
    solver.initialize();
    ASSERT_LT(iterateToConvergence(solver, 1000), 1000);
    const HeatTransfer&     heat  = *solver.heat();
    const UnstructuredMesh& solid = *heat.solidMesh();
    double area = 0.0, rim = 0.0, length = 0.0, centre = 0.0, nearest = 1.0;
    for (int i = 0; i < solid.numCells(); ++i)
    {
        const MeshCell& cell = solid.cell(CellId{i});
        area += cell.volume;
        const Eigen::Vector2d middle(0.4, 0.5);
        if ((cell.centre - middle).norm() < nearest)
        {
            nearest = (cell.centre - middle).norm();
            centre  = heat.solidTemperatureAt(CellId{i}, middle);
        }
    }
    for (FaceId f : solid.patchFaces("shape"))
    {
        const MeshFace& face = solid.face(f);
        rim += face.area * heat.solidTemperatureAt(face.owner, face.centre);
        length += face.area;
    }
    EXPECT_NEAR(area, std::numbers::pi * 0.04, 1e-3);
    EXPECT_NEAR(heatOf(solver).at("shape"), 100.0 * area, 1e-4);
    EXPECT_NEAR(centre - rim / length, 100.0 * 0.04 / (4.0 * 0.5), 0.02);
}

// Insulated all around, the two regions together keep all the heat made in the solid.
TEST(HeatTransfer, Solid_TimeAccurate_KeepsTheHeat)
{
    Config c = insulatedBox();
    c.set("bc.shape.type", "WALL");
    c.set("bc.shape.thermal", "solid");
    c.set("solid.conductivity", 5.0);
    c.set("solid.density", 3.0);
    c.set("solid.specific_heat", 4.0);
    c.set("solid.heat_source", 10.0);
    c.set("solver.time_scheme", "bdf2");
    c.set("solver.dt", 0.1);
    UnstructuredNavierStokesSolver solver(c);
    const UnstructuredMesh solid = slab(1.0, 6, Cells::TRIANGLES, "shape", "outer");
    solver.initialize(slab(0.0, 6, Cells::TRIANGLES, "left", "shape"), &solid);
    for (int s = 0; s < 10; ++s)
        solver.advance();
    double stored = 0.0;
    for (int i = 0; i < solid.numCells(); ++i)
        stored += 12.0 * solid.cell(CellId{i}).volume
                  * (solver.heat()->solidTemperature()[CellId{i}] - 300.0);
    const double inSolid = stored;
    for (int i = 0; i < solver.mesh().numCells(); ++i)
        stored += 2.0 * solver.mesh().cell(CellId{i}).volume
                  * (solver.heat()->temperature()[CellId{i}] - 300.0);
    EXPECT_NEAR(stored, 10.0, 1e-3);
    EXPECT_LT(inSolid, 9.9);  // some of it has reached the fluid
}

TEST(RectangleMesher, RectangleMesh_WallCell_IsThinAtWallsOnly)
{
    Config c;
    c.set("mesh.Nx", 4);
    c.set("mesh.Ny", 20);
    c.set("mesh.Lx", 2.0);
    c.set("mesh.wall_cell", 1e-3);
    c.set("bc.left.type", "INLET");
    c.set("bc.right.type", "OUTLET");
    c.set("bc.bottom.type", "WALL");
    c.set("bc.top.type", "SYMMETRY");
    const UnstructuredMesh mesh = rectangleMesh(c);
    double area = 0.0;
    for (int k = 0; k < mesh.numCells(); ++k)
        area += mesh.cell(CellId{k}).volume;
    EXPECT_NEAR(area, 2.0, 1e-12);
    for (FaceId f : mesh.patchFaces("bottom"))
        EXPECT_NEAR(mesh.cell(mesh.face(f).owner).volume, 0.5 * 1e-3, 1e-12);
    for (FaceId f : mesh.patchFaces("top"))
        EXPECT_NEAR(mesh.cell(mesh.face(f).owner).volume, 0.5 * 0.05, 5e-3);

    c.set("mesh.Ny", 3);  // the layers are thicker than the domain is high
    c.set("bc.top.type", "WALL");
    EXPECT_THROW((void)rectangleMesh(c), std::invalid_argument);
}
