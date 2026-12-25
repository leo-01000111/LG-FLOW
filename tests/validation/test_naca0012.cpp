/**
 * Turbulent flow around a NACA 0012 aerofoil at 0 and 10 degrees, Re = 6 million with the
 * chord, with the Spalart-Allmaras model. The mesh is made by ShapeMesher. The domain is
 * 100 x 100 chords, with symmetry above and below.
 *
 * Reference: NASA Turbulence Modeling Resource, https://tmbwg.github.io/turbmodels/
 * naca0012_val_sa.html. Seven codes at Mach 0.15 gave a drag coefficient of 0.00812 to 0.00830
 * at 0 degrees, and at 10 degrees a lift coefficient of 1.0891 to 1.1000 and a drag
 * coefficient of 0.01225 to 0.01245.
 */
#include "mesh/ShapeMesher.hpp"
#include "solver/UnstructuredNavierStokesSolver.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <numbers>
#include <string_view>

namespace
{
/// The profile of the reference, scaled so that its trailing edge closes at x = 1.
double halfThickness(double x)
{
    return 0.594689181
           * (0.298222773 * std::sqrt(x)
              + x * (-0.127125232 + x * (-0.357907906 + x * (0.291984971 - x * 0.105174606))));
}

void writeOutline(const std::string& path)
{
    constexpr int N = 100;
    std::ofstream out(path);
    out << std::fixed << std::setprecision(9);
    // From the trailing edge over the top to the nose and back, denser at both ends.
    for (int k = 0; k < 2 * N; ++k)
    {
        const double x = 0.5 * (1.0 + std::cos(std::numbers::pi * k / N));
        out << x << ' ' << (k == 0 ? 0.0 : (k < N ? 1.0 : -1.0) * halfThickness(x)) << '\n';
    }
}

/// Drag and lift coefficient.
Eigen::Vector2d coefficients(const char* model, double angle)
{
    const std::string outline =
        (std::filesystem::temp_directory_path() / "lgflow_naca0012.txt").string();
    writeOutline(outline);
    Config c;
    c.set("mesh.Nx", 40);
    c.set("mesh.Ny", 40);
    c.set("mesh.Lx", 100.0);
    c.set("mesh.Ly", 100.0);
    c.set("mesh.wall_cell", 3e-6);
    c.set("shape.type", "outline");
    c.set("shape.file", outline);
    c.set("shape.angle", -angle);
    c.set("shape.refinement", 250.0);
    c.set("solver.turbulence", model);
    if (std::string_view(model) == "SST")
    {
        c.set("turbulence.intensity", 5.2e-4);
        c.set("turbulence.inlet_ratio", 0.009);
    }
    c.set("solver.nu", 1.0 / 6e6);
    c.set("bc.left.type", "INLET");
    c.set("bc.left.value_x", 1.0);
    c.set("bc.right.type", "OUTLET");
    c.set("bc.bottom.type", "SYMMETRY");
    c.set("bc.top.type", "SYMMETRY");
    UnstructuredNavierStokesSolver solver(c);
    solver.initialize();

    // Until the force is steady: at 10 degrees the residual stays at 2e-5.
    Eigen::Vector2d force = Eigen::Vector2d::Zero(), before = force;
    int             k     = 0;
    do
    {
        before = force;
        for (int i = 0; i < 100; ++i)
            solver.iterate();
        k += 100;
        force = solver.wallForces().front().total();
    } while (k < 5000 && (k < 300 || (force - before).cwiseAbs().maxCoeff() > 5e-6));
    EXPECT_LT(k, 5000);
    const Eigen::Vector2d result = 2.0 * force;
    std::printf("%s, %.0f degrees: drag %.5f, lift %.4f, y+ %.2f, %d cells, %d iterations\n", model, angle,
                result.x(), result.y(), solver.largestYPlus(), solver.mesh().numCells(), k);
    return result;
}
}  // namespace

TEST(Naca0012, SpalartAllmaras_DragAndLift)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    // Measured: drag 0.00839 at 0 degrees; lift 1.076 and drag 0.01263 at 10 degrees.
    const Eigen::Vector2d level = coefficients("SA", 0.0);
    EXPECT_NEAR(level.x(), 0.0082, 0.0003);
    EXPECT_NEAR(level.y(), 0.0, 0.001);
    const Eigen::Vector2d tilted = coefficients("SA", 10.0);
    EXPECT_NEAR(tilted.x(), 0.01235, 0.0004);
    EXPECT_NEAR(tilted.y(), 1.094, 0.025);
}

// Reference: naca0012_val_sst.html of the same site, three codes: drag 0.00808 to 0.00809 at
// 0 degrees; lift 1.0765 to 1.0840 and drag 0.01236 to 0.01253 at 10 degrees.
TEST(Naca0012, Sst_DragAndLift)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    const Eigen::Vector2d level = coefficients("SST", 0.0);
    EXPECT_NEAR(level.x(), 0.00809, 0.0004);
    const Eigen::Vector2d tilted = coefficients("SST", 10.0);
    EXPECT_NEAR(tilted.x(), 0.01245, 0.0006);
    EXPECT_NEAR(tilted.y(), 1.08, 0.04);
}
