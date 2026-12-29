/**
 * Flow around a sphere at Re = 100 as a 2D problem around an axis: half a circle on the line y = 0.
 *
 * Reference: Clift, Grace and Weber (1978), Bubbles, Drops, and Particles, table 5.2: the drag
 * coefficient is 1.09 at Re = 100. Johnson and Patel (1999), J. Fluid Mech. 378, 19-70: the eddy
 * behind the sphere is 0.87 diameters long.
 */
#include "mesh/DrawingMesher.hpp"
#include "mesh/ShapeMesher.hpp"
#include "solver/UnstructuredNavierStokesSolver.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <numbers>
#include <sstream>

TEST(AxisymmetricSphere, Drag_Re100_MatchesReference)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    std::istringstream drawing("outline\n"
                               "from -10 0\n"
                               "line -0.5 0 axis\n"
                               "arc 0 0 -180 sphere\n"
                               "line 20 0 axis\n"
                               "line 20 10 outlet\n"
                               "line -10 10 side\n"
                               "line -10 0 inlet\n");
    Config c;
    c.set("mesh.axis", std::string("x"));
    c.set("mesh.cell", 0.7);
    c.set("mesh.cell.sphere", 0.025);
    c.set("mesh.region.1.shape", std::string("box"));
    c.set("mesh.region.1.x", 0.9);
    c.set("mesh.region.1.y", 0.0);
    c.set("mesh.region.1.width", 2.4);
    c.set("mesh.region.1.height", 1.6);
    c.set("mesh.region.1.cell", 0.05);
    c.set("solver.nu", 0.01);
    c.set("bc.axis.type", std::string("SYMMETRY"));
    c.set("bc.side.type", std::string("SYMMETRY"));
    c.set("bc.sphere.type", std::string("WALL"));
    c.set("bc.outlet.type", std::string("OUTLET"));
    c.set("bc.inlet.type", std::string("INLET"));
    c.set("bc.inlet.value_x", 1.0);
    UnstructuredNavierStokesSolver solver(c);
    solver.initialize(drawingMesh(Drawing::read(drawing), c));
    int k = 0;
    while (k < 2000 && !solver.isConverged())
    {
        solver.iterate();
        ++k;
    }
    ASSERT_TRUE(solver.isConverged());

    const double drag = solver.wallForces().front().total().x() / (0.125 * std::numbers::pi);
    double       eddy = 0.0;  // where the flow on the axis turns
    for (const FaceId f : solver.mesh().patchFaces("axis"))
    {
        const CellId cell = solver.mesh().face(f).owner;
        if (solver.velocity()[cell].x() < 0.0)
            eddy = std::max(eddy, solver.mesh().face(f).centre.x() - 0.5);
    }
    std::printf("%d cells, %d iterations: Cd %.4f (1.09), eddy %.3f (0.87)\n",
                solver.mesh().numCells(), k, drag, eddy);
    EXPECT_NEAR(drag, 1.09, 0.02);
    EXPECT_NEAR(eddy, 0.87, 0.04);
}
