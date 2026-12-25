/**
 * Turbulent flow in a long square duct, a quarter of which is computed. Far from the inlet the
 * pressure falls evenly, at a rate that gives the friction factor
 * f = (−dp/dz) D / (ρ U²/2).
 *
 * Reference: Jones (1976), "An improvement in the calculation of turbulent friction in
 * rectangular ducts", J. Fluids Eng. 98, 173-181. The law for smooth pipes,
 * 1/√f = 2 log10(Re* √f) − 0.8, holds with the Re* that makes laminar flow follow f = 64/Re*.
 * That is 1.125 Re in a square, where laminar flow has f = 56.9/Re. Measurements lie within
 * about 5 % of it.
 */
#include "mesh/BoxMesher.hpp"
#include "solver/UnstructuredNavierStokesSolver.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>
#include <vector>

namespace
{
constexpr double REYNOLDS = 40000.0;

double referenceFriction()
{
    double f = 0.02;
    for (int k = 0; k < 50; ++k)
        f = std::pow(2.0 * std::log10(1.125 * REYNOLDS * std::sqrt(f)) - 0.8, -2.0);
    return f;
}

/// From 0 to `length`, starting with cells of `first` that grow by `growth` up to `most`.
std::vector<double> planes(double length, double first, double growth, double most)
{
    std::vector<double> x{0.0};
    for (double h = first; x.back() < length; h = std::min(h * growth, most))
        x.push_back(x.back() + h);
    const double scale = length / x.back();
    for (double& value : x)
        value *= scale;
    return x;
}

double frictionFactor(const char* model, double first, double growth)
{
    constexpr double LENGTH = 100.0;
    Config           c;
    c.set("mesh.dimensions", 3);
    c.set("solver.nu", 1.0 / REYNOLDS);
    c.set("solver.turbulence", model);
    c.set("solver.tolerance", 1e-6);
    c.set("solver.tolerance_continuity", 1e-5);
    c.set("bc.left.type", "WALL");
    c.set("bc.bottom.type", "WALL");
    c.set("bc.right.type", "SYMMETRY");
    c.set("bc.top.type", "SYMMETRY");
    c.set("bc.back.type", "INLET");
    c.set("bc.back.value_z", 1.0);
    c.set("bc.front.type", "OUTLET");
    VolumeNavierStokesSolver  solver(c);
    const std::vector<double> across = planes(0.5, first, growth, 0.04);
    solver.initialize(boxMesh(across, across, planes(LENGTH, 0.1, 1.15, 2.5)));
    int k = 0;
    do
        solver.iterate();
    while (++k < 3000 && !solver.isConverged());
    EXPECT_TRUE(solver.isConverged());

    // Mean pressure of the two cross-sections nearest to 70 and 90 diameters.
    const VolumeMesh& mesh = solver.mesh();
    const auto section = [&](double wanted) {
        double z = 0.0, sum = 0.0, area = 0.0;
        for (int i = 0; i < mesh.numCells(); ++i)
            if (std::abs(mesh.cell(CellId{i}).centre.z() - wanted) < std::abs(z - wanted))
                z = mesh.cell(CellId{i}).centre.z();
        for (int i = 0; i < mesh.numCells(); ++i)
            if (const VolumeCell& cell = mesh.cell(CellId{i}); std::abs(cell.centre.z() - z) < 1e-6)
            {
                sum += cell.volume * solver.pressure()[CellId{i}];
                area += cell.volume;
            }
        return std::pair{z, sum / area};
    };
    double f = 0.0;
    for (const auto& [from, to] : {std::pair{30.0, 50.0}, std::pair{50.0, 70.0}, std::pair{70.0, 90.0}})
    {
        const auto [z0, p0] = section(from);
        const auto [z1, p1] = section(to);
        f                   = 2.0 * (p0 - p1) / (z1 - z0);
        std::printf("  f from %.0f to %.0f: %.5f\n", from, to, f);
    }
    std::printf("%s, %d cells: f %.5f, reference %.5f, ratio %.3f, y+ %.2f, %d iterations\n", model,
                mesh.numCells(), f, referenceFriction(), f / referenceFriction(),
                solver.largestYPlus(), k);
    return f;
}
}  // namespace

// Measured: 2 % below the reference.
TEST(SquareDuct, SpalartAllmaras_FrictionFactor)
{
    EXPECT_NEAR(frictionFactor("SA", 5e-4, 1.3) / referenceFriction(), 1.0, 0.05);
}

// Measured: 4 % below the reference. SST needs thinner cells at the walls: with a first cell of
// 5e-4 it is 8 % below, with 2.5e-4 6 %.
TEST(SquareDuct, Sst_FrictionFactor)
{
    EXPECT_NEAR(frictionFactor("SST", 1.25e-4, 1.3) / referenceFriction(), 1.0, 0.05);
}
