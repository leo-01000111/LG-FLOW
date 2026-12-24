/**
 * Developed channel flow on unstructured meshes against the analytical parabola.
 */
#include "../TestMeshes.hpp"

#include "solver/UnstructuredNavierStokesSolver.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

using testmesh::Cells;

namespace
{
struct MeshCase
{
    const char* name;
    Cells       cells;
    double      distortion;
};
constexpr std::array<MeshCase, 3> MESHES{{{"quads", Cells::QUADS, 0.0},
                                          {"distorted quads", Cells::QUADS, 0.25},
                                          {"triangles", Cells::TRIANGLES, 0.2}}};

Config steadyConfig(double nu)
{
    Config config;
    config.set("solver.nu", nu);
    config.set("solver.tolerance", 1e-10);
    config.set("solver.tolerance_continuity", 1e-9);
    return config;
}

void setPatch(Config& config, const std::string& name, const std::string& type, double x = 0.0)
{
    config.set<std::string>("bc." + name + ".type", type);
    config.set("bc." + name + ".value_x", x);
}

void converge(UnstructuredNavierStokesSolver& solver, int maxIterations = 3000)
{
    for (int k = 0; k < maxIterations && !solver.isConverged(); ++k)
        solver.iterate();
    ASSERT_TRUE(solver.isConverged()) << solver.velocityResidual() << ' '
                                      << solver.continuityResidual();
}

const WallForce& named(const std::vector<WallForce>& forces, std::string_view wall)
{
    for (const WallForce& f : forces)
        if (f.wall == wall)
            return f;
    throw std::out_of_range("no such wall");
}
}  // namespace

// Developed channel flow against the parabola, with the error falling at second order.
TEST(UnstructuredChannel, Poiseuille_Refined_IsSecondOrder)
{
    for (const MeshCase& m : MESHES)
    {
        SCOPED_TRACE(m.name);
        std::vector<double> errors;
        for (const int n : {8, 16, 32})
        {
            Config config = steadyConfig(0.05);
            setPatch(config, "bottom", "WALL");
            setPatch(config, "top", "WALL");
            setPatch(config, "left", "PARABOLIC_INLET", 1.0);
            setPatch(config, "right", "OUTLET");
            UnstructuredNavierStokesSolver solver(config);
            solver.initialize(testmesh::rectangle(2 * n, n, 2.0, 1.0, m.cells, m.distortion));
            converge(solver);
            double sum = 0.0;
            for (int c = 0; c < solver.mesh().numCells(); ++c)
            {
                const MeshCell& cell = solver.mesh().cell(CellId{c});
                const double    y    = cell.centre.y();
                sum += cell.volume
                       * (solver.velocity()[CellId{c}] - Eigen::Vector2d(6.0 * y * (1.0 - y), 0.0))
                             .squaredNorm();
            }
            errors.push_back(std::sqrt(sum / 2.0));
            if (n == 32)
            {
                const double friction = named(solver.wallForces(), "bottom").viscous.x();
                EXPECT_NEAR(friction / (6.0 * 0.05 * 2.0), 1.0, 0.02);
            }
        }
        const double order = std::log2(errors[1] / errors[2]);
        std::cout << m.name << ": L2(u) " << errors[0] << ' ' << errors[1] << ' ' << errors[2]
                  << ", order " << order << '\n';
        EXPECT_GT(order, 1.7);
        EXPECT_LT(errors[2], 3e-3);
    }
}
