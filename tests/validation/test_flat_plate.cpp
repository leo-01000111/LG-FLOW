/**
 * Turbulent boundary layer on a flat plate with the Spalart-Allmaras model, Re = 5 million per
 * unit length. The plate goes from x = 0 to 2; the flow starts at x = -1/3.
 *
 * Reference: NASA Turbulence Modeling Resource, https://tmbwg.github.io/turbmodels/
 * flatplate_sa.html: skin friction coefficient at x = 0.97 on the finest grid 0.0027056 with
 * CFL3D and 0.0027054 with FUN3D, at Mach 0.2.
 */
#include "../TestMeshes.hpp"
#include "solver/UnstructuredNavierStokesSolver.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string_view>
#include <vector>

namespace
{
/// Position k of n, growing geometrically from a first step that is `first` of the length.
std::vector<double> graded(int n, double first)
{
    double low = 1.0, high = 3.0;
    for (int i = 0; i < 100; ++i)
    {
        const double r = 0.5 * (low + high);
        (first * (std::pow(r, n) - 1.0) / (r - 1.0) < 1.0 ? low : high) = r;
    }
    std::vector<double> x;
    for (int k = 0; k <= n; ++k)
        x.push_back((std::pow(low, k) - 1.0) / (std::pow(low, n) - 1.0));
    return x;
}

/// 7 n x 6 n cells, finer at the wall and at the leading edge.
UnstructuredMesh plate(int n, double firstCell)
{
    const std::vector<double> before = graded(2 * n, 0.03 / n), along = graded(5 * n, 0.01 / n),
                              up = graded(6 * n, firstCell);
    std::vector<double> x;
    for (std::size_t k = before.size(); k-- > 1;)
        x.push_back(-before[k] / 3.0);
    for (const double s : along)
        x.push_back(2.0 * s);

    testmesh::Builder                b;
    std::vector<std::vector<NodeId>> node;
    for (const double xi : x)
    {
        node.emplace_back();
        for (const double y : up)
            node.back().push_back(b.node(xi, y));
    }
    for (std::size_t i = 0; i + 1 < x.size(); ++i)
    {
        for (std::size_t j = 0; j + 1 < up.size(); ++j)
            b.quad({node[i][j], node[i + 1][j], node[i + 1][j + 1], node[i][j + 1]},
                   testmesh::Cells::QUADS, false);
        b.edge(node[i].front(), node[i + 1].front(), x[i] < -1e-12 ? "upstream" : "plate");
        b.edge(node[i].back(), node[i + 1].back(), "far");
    }
    for (std::size_t j = 0; j + 1 < up.size(); ++j)
    {
        b.edge(node.front()[j], node.front()[j + 1], "inlet");
        b.edge(node.back()[j], node.back()[j + 1], "outlet");
    }
    return b.build();
}

double skinFriction(const char* model, int n, double firstCell)
{
    constexpr double NU = 2e-7;
    Config           c;
    c.set("solver.nu", NU);
    c.set("solver.turbulence", model);
    // The incoming flow of the SST reference.
    c.set("turbulence.intensity", 3.9e-4);
    if (std::string_view(model) == "SST")
        c.set("turbulence.inlet_ratio", 0.009);
    c.set("solver.tolerance", 1e-6);
    c.set("solver.tolerance_continuity", 1e-5);
    c.set("bc.inlet.type", "INLET");
    c.set("bc.inlet.value_x", 1.0);
    c.set("bc.outlet.type", "OUTLET");
    c.set("bc.far.type", "OUTLET");
    c.set("bc.upstream.type", "SYMMETRY");
    c.set("bc.plate.type", "WALL");
    UnstructuredNavierStokesSolver solver(c);
    solver.initialize(plate(n, firstCell));
    solver.setVelocity(
        UnstructuredField<Eigen::Vector2d>(solver.mesh(), Eigen::Vector2d(1.0, 0.0)));

    int k = 0;
    do
        solver.iterate();
    while (++k < 5000 && !solver.isConverged());
    EXPECT_TRUE(solver.isConverged());

    // Between the two faces around x = 0.97.
    const UnstructuredMesh& mesh = solver.mesh();
    double x0 = -1.0, x1 = 3.0, cf0 = 0.0, cf1 = 0.0, yPlus = 0.0;
    for (FaceId f : mesh.patchFaces("plate"))
    {
        const MeshFace& face = mesh.face(f);
        const double    y    = mesh.cell(face.owner).centre.y();
        const double    cf   = 2.0 * NU * solver.velocity()[face.owner].x() / y;
        const double    x    = face.centre.x();
        if (x <= 0.97 && x > x0)
        {
            x0    = x;
            cf0   = cf;
            yPlus = y * std::sqrt(0.5 * cf) / NU;
        }
        if (x > 0.97 && x < x1)
        {
            x1  = x;
            cf1 = cf;
        }
    }
    const double cf = cf0 + (cf1 - cf0) * (0.97 - x0) / (x1 - x0);
    std::printf("%d cells: cf %.6f at x = 0.97, y+ %.2f, %d iterations\n", mesh.numCells(), cf,
                yPlus, k);
    return cf;
}
}  // namespace

TEST(FlatPlate, SpalartAllmaras_SkinFriction)
{
    constexpr double REFERENCE = 0.002706;
    const double     coarse    = skinFriction("SA", 8, 4e-6);
    const double     fine      = skinFriction("SA", 16, 2e-6);
    // Measured: 0.8 % above the reference on both meshes.
    EXPECT_NEAR(coarse / REFERENCE, 1.0, 0.012);
    EXPECT_NEAR(fine / REFERENCE, 1.0, 0.012);
}

// Reference: flatplate_sst.html of the same site, 0.0026909 with CFL3D and 0.0026905 with FUN3D.
TEST(FlatPlate, Sst_SkinFriction)
{
    constexpr double REFERENCE = 0.002691;
    const double     coarse    = skinFriction("SST", 8, 4e-6);
    const double     fine      = skinFriction("SST", 16, 2e-6);
    EXPECT_NEAR(coarse / REFERENCE, 1.0, 0.03);
    EXPECT_NEAR(fine / REFERENCE, 1.0, 0.03);
}
