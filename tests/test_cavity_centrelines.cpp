#include "core/Field.hpp"
#include "core/Mesh.hpp"
#include "validate/CavityCentrelines.hpp"

#include <Eigen/Dense>
#include <cmath>
#include <gtest/gtest.h>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace
{
constexpr double TOLERANCE = 1e-12;

/// Samples u = x + 2y, v = 3x - y on an nx x ny unit square.
CavityCentrelines linearFlow(int nx, int ny)
{
    Mesh mesh;
    mesh.load(nx, ny, 1.0, 1.0);
    Field<Eigen::Vector2d> velocity(mesh);
    for (int i = 0; i < nx; ++i)
        for (int j = 0; j < ny; ++j)
        {
            const Eigen::Vector2d c = mesh.getCellCenter(i, j);
            velocity(i, j) = Eigen::Vector2d(c.x() + 2.0 * c.y(), 3.0 * c.x() - c.y());
        }
    return sampleCavityCentrelines(velocity, 2.5);
}
}  // namespace

TEST(CavityCentrelines, Sample_EvenAndOddMesh_LiesOnTheMidline)
{
    for (const int n : {4, 5})
    {
        const CavityCentrelines lines = linearFlow(n, n + 2);
        ASSERT_EQ(lines.u.size(), static_cast<std::size_t>(n + 4));
        ASSERT_EQ(lines.v.size(), static_cast<std::size_t>(n + 2));
        for (std::size_t k = 1; k + 1 < lines.u.size(); ++k)
            EXPECT_NEAR(lines.u[k].value, 0.5 + 2.0 * lines.u[k].coord, TOLERANCE);
        for (std::size_t k = 1; k + 1 < lines.v.size(); ++k)
            EXPECT_NEAR(lines.v[k].value, 3.0 * lines.v[k].coord - 0.5, TOLERANCE);
    }
}

TEST(CavityCentrelines, Sample_Ends_CarryTheWallVelocity)
{
    const CavityCentrelines lines = linearFlow(4, 4);
    EXPECT_NEAR(lines.u.front().value, 0.0, TOLERANCE);
    EXPECT_NEAR(lines.u.back().value, 2.5, TOLERANCE);
    EXPECT_NEAR(lines.u.back().coord, 1.0, TOLERANCE);
    EXPECT_NEAR(lines.v.front().value, 0.0, TOLERANCE);
    EXPECT_NEAR(lines.v.back().value, 0.0, TOLERANCE);
}

TEST(CavityCentrelines, Error_PointsBetweenSamples_AreInterpolated)
{
    const std::vector<CentrelinePoint> profile{{0.0, 0.0}, {0.5, 1.0}, {1.0, 0.0}};
    // Exact on the profile, including both ends and a sample: no error.
    const std::vector<CavityReferencePoint> exact{
        {"u", 0.0, 0.0}, {"u", 0.2, 0.4}, {"u", 0.5, 1.0}, {"u", 0.9, 0.2}, {"u", 1.0, 0.0}};
    EXPECT_NEAR(centrelineError(profile, exact, "u").linf, 0.0, TOLERANCE);
}

TEST(CavityCentrelines, Error_KnownDifferences_GivesBothNorms)
{
    const std::vector<CentrelinePoint>      profile{{0.0, 0.0}, {1.0, 1.0}};
    const std::vector<CavityReferencePoint> reference{
        {"u", 0.25, 0.25 + 0.3}, {"u", 0.75, 0.75 - 0.4}, {"v", 0.5, 9.0}};
    const CentrelineError error = centrelineError(profile, reference, "u");
    EXPECT_EQ(error.n, 2);
    EXPECT_NEAR(error.l2, 0.5 / std::sqrt(2.0), TOLERANCE);
    EXPECT_NEAR(error.linf, 0.4, TOLERANCE);
}

TEST(CavityCentrelines, Error_ProfileTooShort_Throws)
{
    EXPECT_THROW((void)centrelineError({{0.0, 0.0}}, {}, "u"), std::invalid_argument);
}

TEST(CavityCentrelines, ReadReference_CommentsAndHeader_AreSkipped)
{
    std::istringstream in("# Ghia, U., 1982\naxis,coord,ref_value\nu,0.5,-0.2\n\nv,1.0,0.25\n");
    const auto points = readCavityReference(in);
    ASSERT_EQ(points.size(), 2U);
    EXPECT_EQ(points[0].axis, "u");
    EXPECT_NEAR(points[0].value, -0.2, TOLERANCE);
    EXPECT_NEAR(points[1].coord, 1.0, TOLERANCE);
}
