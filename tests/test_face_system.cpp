#include "solver/FaceSystem.hpp"
#include "utils/Parallel.hpp"

#include <gtest/gtest.h>

#include <array>
#include <stdexcept>
#include <vector>

namespace
{
/// Three cells in a row: a boundary face at the first one, then two faces between cells.
const std::vector<std::array<int, 2>> ROW{{0, -1}, {0, 1}, {2, 1}};

FaceSystem::Share<1> share(double owner, double neighbour, double ofOwner, double ofNeighbour)
{
    FaceSystem::Share<1> s;
    s.owner[0]     = owner;
    s.neighbour[0] = neighbour;
    s.ofOwner      = ofOwner;
    s.ofNeighbour  = ofNeighbour;
    return s;
}
}  // namespace

TEST(FaceSystem, Assemble_ThreeCells_CollectsWhatTheFacesGive)
{
    FaceSystem                              system(3, ROW);
    const std::vector<FaceSystem::Share<1>> shares{
        share(1.0, 0.0, 5.0, 0.0), share(2.0, -2.0, 3.0, 4.0), share(7.0, 6.0, 0.5, 0.25)};
    Eigen::VectorXd rhs;
    system.assemble<1>(shares, rhs);
    system.assemble<1>(shares, rhs);  // replaces, does not add

    Eigen::Matrix3d expected;
    expected << 8.0, -3.0, 0.0, -4.0, 4.25, -0.25, 0.0, -0.5, 0.5;
    EXPECT_NEAR((Eigen::Matrix3d(system.matrix()) - expected).norm(), 0.0, 1e-14);
    EXPECT_NEAR((rhs - Eigen::Vector3d(3.0, 4.0, 7.0)).norm(), 0.0, 1e-14);

    system.diagonal(1) *= 2.0;
    EXPECT_NEAR(system.matrix().coeff(1, 1), 8.5, 1e-14);
}

TEST(FaceSystem, Assemble_TwoSides_KeepsThemApart)
{
    FaceSystem                        system(2, std::vector<std::array<int, 2>>{{0, 1}});
    std::vector<FaceSystem::Share<2>> shares(1);
    shares[0].owner     = {1.0, 2.0};
    shares[0].neighbour = {3.0, 4.0};
    Eigen::Matrix<double, Eigen::Dynamic, 2> rhs;
    system.assemble<2>(shares, rhs);
    EXPECT_NEAR(rhs(0, 1), 2.0, 1e-14);
    EXPECT_NEAR(rhs(1, 0), 3.0, 1e-14);
}

TEST(FaceSystem, Constructor_CellThatDoesNotExist_Throws)
{
    EXPECT_THROW(FaceSystem(2, ROW), std::invalid_argument);
}

TEST(FaceSystem, Assemble_WrongNumberOfShares_Throws)
{
    FaceSystem      system(3, ROW);
    Eigen::VectorXd rhs;
    EXPECT_THROW(system.assemble<1>(std::vector<FaceSystem::Share<1>>(2), rhs),
                 std::invalid_argument);
}
