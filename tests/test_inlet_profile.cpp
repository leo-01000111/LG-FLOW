#include "solver/InletProfile.hpp"
#include "solver/UnstructuredNavierStokesSolver.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace
{
InletProfile profileOf(const std::string& text)
{
    std::istringstream in(text);
    return InletProfile::read(in);
}

const Eigen::Vector2d RIGHT(1.0, 0.0);
}  // namespace

TEST(InletProfile, At_Table_IsLinearBetweenItsPoints)
{
    const InletProfile p = profileOf("# a remark\ny, speed, k, epsilon\n1, 4, 0.2, 3\n"
                                     "0 2 0.1 1  # the other order\n");
    const auto middle = p.at({7.0, 0.25}, RIGHT);
    EXPECT_NEAR(middle.velocity.x(), 2.5, 1e-12);
    EXPECT_NEAR(middle.velocity.y(), 0.0, 1e-12);
    EXPECT_NEAR(middle.k.value_or(0.0), 0.125, 1e-12);
    EXPECT_NEAR(middle.epsilon.value_or(0.0), 1.5, 1e-12);
    EXPECT_NEAR(p.at({0.0, -1.0}, RIGHT).velocity.x(), 2.0, 1e-12);
    EXPECT_NEAR(p.at({0.0, 9.0}, RIGHT).velocity.x(), 4.0, 1e-12);
    EXPECT_NEAR(p.largestSpeed(), 4.0, 1e-12);
}

TEST(InletProfile, At_Components_KeepTheirDirection)
{
    const auto values = profileOf("x u v\n0 1 -1\n2 3 -5\n").at({1.0, 0.0}, RIGHT);
    EXPECT_NEAR(values.velocity.x(), 2.0, 1e-12);
    EXPECT_NEAR(values.velocity.y(), -3.0, 1e-12);
    EXPECT_FALSE(values.k.has_value());
}

TEST(InletProfile, Read_FluentProfile_IsUnderstood)
{
    const InletProfile p = profileOf("((inlet line 2)\n(x\n-1\n-1\n)\n(y\n0\n2\n)\n"
                                     "(velocity-magnitude\n1\n3)\n(turb-kinetic-energy 1 2)\n"
                                     "(turb-diss-rate 4 6)(something-else 1 1))\n");
    const auto values = p.at({0.0, 1.0}, RIGHT);
    EXPECT_NEAR(values.velocity.x(), 2.0, 1e-12);
    EXPECT_NEAR(values.k.value_or(0.0), 1.5, 1e-12);
    EXPECT_NEAR(values.epsilon.value_or(0.0), 5.0, 1e-12);
}

TEST(InletProfile, Read_BadFiles_AreRefused)
{
    for (const char* text :
         {"", "y speed\n0 1\n", "y speed\n0 1\n0 2\n", "speed\n1\n2\n", "y k epsilon\n0 1 1\n1 1 1\n",
          "y speed k\n0 1 1\n1 1 1\n", "y speed\n0 1\n1\n", "y speed\n0 1\n1 fast\n",
          "y velocity\n0 1\n1 1\n", "y speed u\n0 1 1\n1 1 1\n", "((a line 2)(y 0 1)(x 0 0",
          "((a line 2)(y 0 1)(velocity-magnitude 1))", "y speed k epsilon\n0 1 0 1\n1 1 1 1\n"})
        EXPECT_THROW((void)profileOf(text), std::invalid_argument) << text;
}

TEST(InletProfile, Solver_ProfileOnASide_FlowsIn)
{
    const auto file = std::filesystem::temp_directory_path() / "lgflow_test_profile.txt";
    std::ofstream(file) << "y speed\n0 0\n1 2\n";
    Config c;
    c.set("mesh.Nx", 4);
    c.set("mesh.Ny", 4);
    c.set("bc.left.type", std::string("INLET"));
    c.set("bc.left.profile", file.generic_string());
    c.set("bc.right.type", std::string("OUTLET"));
    c.set("bc.bottom.type", std::string("WALL"));
    c.set("bc.top.type", std::string("WALL"));
    ASSERT_TRUE(UnstructuredNavierStokesSolver::isNeeded(c));
    UnstructuredNavierStokesSolver solver(c);
    solver.initialize();
    EXPECT_NEAR(solver.flowOut("left"), -1.0, 1e-12);
    std::filesystem::remove(file);
}
