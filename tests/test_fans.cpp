#include "mesh/ShapeMesher.hpp"
#include "solver/FanCurve.hpp"
#include "solver/UnstructuredNavierStokesSolver.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace
{
/// A box with slip walls and an inlet on the left, and one sheet across the middle.
/// @param length Of the box [m]. Short ones keep the runs with sanitizers in CI fast.
Config channel(const std::string& drawing, double length = 1.0)
{
    const std::filesystem::path path =
        std::filesystem::temp_directory_path()
        / (std::string("lgflow_fan_")
           + ::testing::UnitTest::GetInstance()->current_test_info()->name() + ".draw");
    std::ofstream(path) << drawing;
    Config c;
    c.set("mesh.dimensions", 3);
    c.set("mesh.Lx", length);
    c.set("mesh.Ly", 1.0);
    c.set("mesh.Lz", 1.0);
    c.set("mesh.Nx", static_cast<int>(3.0 * length));
    c.set("mesh.Ny", 3);
    c.set("mesh.Nz", 3);
    c.set("sheet.1.file", path.string());
    c.set("sheet.1.name", std::string("fan"));
    c.set("sheet.1.plane", std::string("yz"));
    c.set("sheet.1.x", 0.5 * length);
    c.set("sheet.1.cell", 0.25);
    c.set("solver.rho", 1.2);
    c.set("solver.nu", 0.01);
    c.set("solver.tolerance", 1e-9);
    c.set("solver.tolerance_continuity", 1e-7);
    c.set("bc.left.type", std::string("INLET"));
    c.set("bc.left.value_x", 2.0);
    c.set("bc.right.type", std::string("OUTLET"));
    for (const char* side : {"bottom", "top", "back", "front"})
        c.set(std::string("bc.") + side + ".type", std::string("SYMMETRY"));
    c.set("bc.fan.type", std::string("FAN"));
    return c;
}

void iterate(VolumeNavierStokesSolver& solver, int most)
{
    solver.initialize();
    for (int k = 0; k < most && !solver.isConverged(); ++k)
        solver.iterate();
}

/// A drawing of a 2 m by 1 m channel with slip walls and something thin in it.
Config plane(const std::string& thin)
{
    const std::filesystem::path path =
        std::filesystem::temp_directory_path()
        / (std::string("lgflow_fan_")
           + ::testing::UnitTest::GetInstance()->current_test_info()->name() + ".draw");
    std::ofstream(path) << "outline\nfrom 0 0\nline 2 0 bottom\nline 2 1 right\nline 0 1 top\n"
                           "line 0 0 left\n"
                        << thin;
    Config c;
    c.set("mesh.file", path.string());
    c.set("mesh.cell", 0.1);
    c.set("solver.rho", 1.2);
    c.set("solver.nu", 0.01);
    c.set("solver.tolerance", 1e-9);
    c.set("solver.tolerance_continuity", 1e-7);
    c.set("bc.left.type", std::string("INLET"));
    c.set("bc.left.value_x", 2.0);
    c.set("bc.right.type", std::string("OUTLET"));
    for (const char* side : {"bottom", "top"})
        c.set(std::string("bc.") + side + ".type", std::string("SYMMETRY"));
    c.set("bc.fan.type", std::string("FAN"));
    return c;
}

template <class Solver>
void iterateFlow(Solver& solver, int most)
{
    solver.initialize();
    for (int k = 0; k < most && !solver.isConverged(); ++k)
        solver.iterate();
}

constexpr const char* FULL = "outline\nfrom 0 0\nline 1 0 e\nline 1 1 e\nline 0 1 e\nline 0 0 e\n";
}  // namespace

TEST(Fan, Iterate_AcrossAWholeChannel_StepsThePressureAndNothingElse)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    for (const double jump : {30.0, -30.0})
    {
        Config c = channel(FULL);
        c.set("bc.fan.pressure_jump", jump);
        VolumeNavierStokesSolver solver(c);
        iterate(solver, 600);
        ASSERT_TRUE(solver.isConverged());
        for (int k = 0; k < solver.mesh().numCells(); ++k)
        {
            const CellId cell{k};
            const double x = solver.mesh().cell(cell).centre.x();
            ASSERT_NEAR(solver.pressure()[cell], x < 0.5 ? -jump : 0.0, 1e-4) << x;
            ASSERT_NEAR((solver.velocity()[cell] - Eigen::Vector3d(2, 0, 0)).norm(), 0.0, 1e-5) << x;
        }
        const std::vector<FanResult> fans = solver.fans();
        ASSERT_EQ(fans.size(), 1u);
        EXPECT_EQ(fans[0].name, "fan");
        EXPECT_NEAR(fans[0].flow, 2.0, 1e-9);
        EXPECT_NEAR(fans[0].thrust(), jump, 1e-9);
        EXPECT_NEAR(fans[0].power(), 2.0 * jump, 1e-6);
    }
}

TEST(Fan, Iterate_WallAcrossTheChannelWithAHole_CarriesThePressure)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    Config c = channel(std::string(FULL) + "hole\nfrom 0.3 0.3\nline 0.7 0.3 e\nline 0.7 0.7 e\n"
                                           "line 0.3 0.7 e\nline 0.3 0.3 e\n", 2.0);
    c.set("sheet.1.cell", 0.12);
    c.set("bc.fan.type", std::string("WALL"));
    c.set("solver.nu", 0.1);
    c.set("solver.tolerance", 1e-6);
    c.set("solver.tolerance_continuity", 1e-5);
    VolumeNavierStokesSolver solver(c);
    iterate(solver, 800);
    ASSERT_TRUE(solver.isConverged());
    EXPECT_TRUE(solver.fans().empty());
    EXPECT_NEAR(solver.flowOut("right"), 2.0, 1e-4);
    // The force on the plate is what the momentum of the box loses.
    double balance = 0.0;
    for (const char* side : {"left", "right"})
        for (const FaceId f : solver.mesh().patchFaces(side))
        {
            const VolumeFace& face = solver.mesh().face(f);
            const double      flux = solver.faceFluxes()[static_cast<std::size_t>(toInt(f))];
            const double      u    = side[0] == 'l' ? 2.0 : solver.velocity()[face.owner].x();
            balance -= solver.boundaryPressure(f) * face.normal.x() * face.area + 1.2 * flux * u;
        }
    const std::vector<WallForceIn<3>> forces = solver.wallForces();
    ASSERT_EQ(forces.size(), 1u);
    const double drag = forces[0].pressure.x() + forces[0].viscous.x();
    EXPECT_GT(drag, 5.0);
    EXPECT_NEAR(drag, balance, 0.02 * drag);
}

TEST(Fan, Iterate_CurveBetweenOpenEnds_MeetsTheLineOfTheChannel)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    // Air at rest in front, and all of its speed lost behind: the fan has to give rho u^2 / 2.
    // Curves from flat to steep.
    for (const double most : {8.0, 3.2})
    {
        Config c = channel(FULL);
        c.set("bc.left.type", std::string("PRESSURE_INLET"));
        const std::filesystem::path file = std::filesystem::temp_directory_path() / "lgflow_fan_curve.csv";
        std::ofstream(file) << "flow, pressure\n0, 40\n" << most << ", 0\n";
        c.set("bc.fan.curve", file.string());
        c.set("bc.fan.pressure_jump", 1000.0);  // the curve counts
        c.set("solver.tolerance", 1e-6);
        c.set("solver.tolerance_continuity", 1e-5);
        VolumeNavierStokesSolver solver(c);
        iterate(solver, 1500);
        ASSERT_TRUE(solver.isConverged()) << most;
        const double slope = 40.0 / most;
        const double flow  = (std::sqrt(slope * slope + 4.0 * 0.6 * 40.0) - slope) / (2.0 * 0.6);
        const FanResult fan = solver.fans().at(0);
        EXPECT_NEAR(fan.flow, flow, 0.002 * flow) << most;
        EXPECT_NEAR(fan.jump, 40.0 - slope * fan.flow, 0.01) << most;
    }
}

TEST(FanCurve, At_BetweenAndPastThePoints_IsLinearThenConstant)
{
    std::istringstream text("# measured\npressure flow\n0 0.5\n200 0\n150 0.2\n");
    const FanCurve     curve = FanCurve::read(text);
    EXPECT_NEAR(curve.at(-1.0), 200.0, 1e-12);
    EXPECT_NEAR(curve.at(0.1), 175.0, 1e-12);
    EXPECT_NEAR(curve.at(0.35), 75.0, 1e-12);
    EXPECT_NEAR(curve.at(9.0), 0.0, 1e-12);
    EXPECT_NEAR(curve.largest(), 200.0, 1e-12);
}

TEST(FanCurve, Read_NotACurve_Throws)
{
    for (const char* bad : {"", "flow\n0\n1\n", "flow pressure\n0 1\n", "flow pressure\n1 2\n1 3\n",
                            "flow pressure\n0 x\n1 2\n", "flow speed\n0 1\n1 2\n",
                            "flow pressure\n0 1 2\n1 2 3\n"})
    {
        std::istringstream text(bad);
        EXPECT_THROW((void)FanCurve::read(text), std::invalid_argument) << bad;
    }
    EXPECT_THROW((void)FanCurve::read(std::filesystem::path("no_such_curve.csv")), std::invalid_argument);
}

TEST(PlaneFan, Iterate_AcrossAWholeChannel_StepsThePressureAndNothingElse)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    // Straight, then slanted; around the axis it is a disc.
    for (const char* thin : {"thin\nfrom 1 0\nline 1 1 fan\n", "thin\nfrom 0.7 0\nline 1.2 1 fan\n"})
        for (const bool turned : {false, true})
        {
            Config c = plane(thin);
            c.set("bc.fan.pressure_jump", 30.0);
            if (turned)
                c.set("mesh.axis", std::string("x"));
            UnstructuredNavierStokesSolver solver(c);
            iterateFlow(solver, 800);
            ASSERT_TRUE(solver.isConverged()) << thin << turned;
            const bool slanted = thin[10] == '0';
            for (int k = 0; k < solver.mesh().numCells(); ++k)
            {
                const CellId          cell{k};
                const Eigen::Vector2d at     = solver.mesh().cell(cell).centre;
                const bool            before = at.x() < (slanted ? 0.7 + 0.5 * at.y() : 1.0);
                ASSERT_NEAR(solver.pressure()[cell], before ? -30.0 : 0.0, 1e-4) << at.transpose();
                ASSERT_NEAR((solver.velocity()[cell] - Eigen::Vector2d(2, 0)).norm(), 0.0, 1e-5);
            }
            const std::vector<FanResult> fans = solver.fans();
            ASSERT_EQ(fans.size(), 1u);
            EXPECT_NEAR(fans[0].flow, turned ? 2.0 * std::acos(-1.0) : 2.0, turned ? 0.01 : 1e-9);
        }
}

TEST(PlaneFan, Iterate_ThinPlateAcrossTheFlow_CarriesThePressure)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    Config c = plane("thin\nfrom 0.7 0.3\nline 0.7 0.7 plate\n");
    c.set("bc.plate.type", std::string("WALL"));
    c.set("mesh.cell", 0.05);
    c.set("solver.nu", 0.1);
    c.set("solver.tolerance", 1e-7);
    c.set("solver.tolerance_continuity", 1e-6);
    UnstructuredNavierStokesSolver solver(c);
    iterateFlow(solver, 1500);
    ASSERT_TRUE(solver.isConverged());
    EXPECT_TRUE(solver.fans().empty());
    double balance = 0.0;
    for (const char* side : {"left", "right"})
        for (const FaceId f : solver.mesh().patchFaces(side))
        {
            const MeshFace& face = solver.mesh().face(f);
            const double    flux = solver.faceFluxes()[static_cast<std::size_t>(toInt(f))];
            const double    u    = side[0] == 'l' ? 2.0 : solver.velocity()[face.owner].x();
            balance -= solver.boundaryPressure(f) * face.normal.x() * face.area + 1.2 * flux * u;
        }
    const auto forces = solver.wallForces();
    ASSERT_EQ(forces.size(), 1u);
    const double drag = forces[0].pressure.x() + forces[0].viscous.x();
    EXPECT_GT(drag, 1.0);
    EXPECT_NEAR(drag, balance, 0.02 * drag);
}

TEST(PlaneFan, Iterate_ThinPlateAlongTheFlow_HasTheDragOfBlasius)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    const std::filesystem::path path = std::filesystem::temp_directory_path() / "lgflow_thin_plate.draw";
    std::ofstream(path) << "outline\nfrom 0 0\nline 10 0 slip\nline 10 8 outlet\nline 0 8 slip\n"
                           "line 0 0 inlet\nthin\nfrom 4 4\nline 5 4 plate\n";
    Config c;
    c.set("mesh.file", path.string());
    c.set("mesh.cell", 0.3);
    c.set("mesh.cell.plate", 0.02);
    c.set("mesh.wall_cell", 0.002);
    c.set("solver.rho", 1.0);
    c.set("solver.nu", 1e-3);
    c.set("solver.tolerance", 1e-6);
    c.set("solver.tolerance_continuity", 1e-5);
    c.set("bc.inlet.type", std::string("INLET"));
    c.set("bc.inlet.value_x", 1.0);
    c.set("bc.outlet.type", std::string("OUTLET"));
    c.set("bc.slip.type", std::string("SYMMETRY"));
    c.set("bc.plate.type", std::string("WALL"));
    UnstructuredNavierStokesSolver solver(c);
    iterateFlow(solver, 2000);
    ASSERT_TRUE(solver.isConverged());
    // Both sides: 1.328 / Re^(1/2) + 2.668 / Re^(7/8) for each (Messiter 1970, SIAM J. Appl. Math. 18).
    const double theory = 1.328 / std::sqrt(1000.0) + 2.668 / std::pow(1000.0, 7.0 / 8.0);
    const WallForce drag = solver.wallForces().at(0);
    EXPECT_NEAR(drag.pressure.x() + drag.viscous.x(), theory, 0.03 * theory);
}

TEST(PlaneFan, Iterate_CurveOnAMeshThatRefines_MeetsTheLineOfTheChannel)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "lgflow_plane_fan.csv";
    std::ofstream(file) << "flow, pressure\n0, 40\n8, 0\n";
    for (const bool adapts : {false, true})
    {
        Config c = plane("thin\nfrom 1 0\nline 1 1 fan\n");
        c.set("bc.left.type", std::string("PRESSURE_INLET"));
        c.set("bc.fan.curve", file.string());
        c.set("solver.tolerance", 1e-6);
        c.set("solver.tolerance_continuity", 1e-5);
        c.set("mesh.adapt", std::string(adapts ? "true" : "false"));
        c.set("mesh.adapt_by", std::string("pressure"));
        UnstructuredNavierStokesSolver solver(c);
        iterateFlow(solver, 3000);
        ASSERT_TRUE(solver.isConverged()) << adapts;
        const double    flow = (std::sqrt(25.0 + 4.0 * 0.6 * 40.0) - 5.0) / (2.0 * 0.6);
        const FanResult fan  = solver.fans().at(0);
        EXPECT_NEAR(fan.flow, flow, 0.002 * flow) << adapts;
        EXPECT_NEAR(fan.area, 1.0, 1e-9);
    }
}
