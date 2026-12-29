#include "mesh/ShapeMesher.hpp"
#include "solver/UnstructuredNavierStokesSolver.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>

namespace
{
/// A box with slip walls and an inlet on the left, and one sheet across the flow.
Config channel(const std::string& drawing)
{
    const std::filesystem::path path =
        std::filesystem::temp_directory_path()
        / (std::string("lgflow_fan_")
           + ::testing::UnitTest::GetInstance()->current_test_info()->name() + ".draw");
    std::ofstream(path) << drawing;
    Config c;
    c.set("mesh.dimensions", 3);
    c.set("mesh.Lx", 2.0);
    c.set("mesh.Ly", 1.0);
    c.set("mesh.Lz", 1.0);
    c.set("mesh.Nx", 8);
    c.set("mesh.Ny", 4);
    c.set("mesh.Nz", 4);
    c.set("sheet.1.file", path.string());
    c.set("sheet.1.name", std::string("fan"));
    c.set("sheet.1.plane", std::string("yz"));
    c.set("sheet.1.x", 1.0);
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
            ASSERT_NEAR(solver.pressure()[cell], x < 1.0 ? -jump : 0.0, 1e-4) << x;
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
                                           "line 0.3 0.7 e\nline 0.3 0.3 e\n");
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
