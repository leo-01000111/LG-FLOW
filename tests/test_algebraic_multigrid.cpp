#include "solver/AlgebraicMultigrid.hpp"
#include "utils/Parallel.hpp"

#include <gtest/gtest.h>

#include <limits>
#include <stdexcept>
#include <vector>

namespace
{
using Matrix = AlgebraicMultigrid::Matrix;

/// Seven-point Laplacian on n x n x layers cells, fixed at one side; `stretch` scales the
/// coupling in the second direction.
Matrix laplacian(int n, int layers, double stretch)
{
    std::vector<Eigen::Triplet<double>> entries;
    const auto cell = [&](int i, int j, int k) { return (k * n + j) * n + i; };
    const auto link = [&](int a, int b, double c) {
        entries.emplace_back(a, a, c);
        entries.emplace_back(b, b, c);
        entries.emplace_back(a, b, -c);
        entries.emplace_back(b, a, -c);
    };
    for (int k = 0; k < layers; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i)
            {
                if (i == 0)
                    entries.emplace_back(cell(i, j, k), cell(i, j, k), 2.0);
                if (i + 1 < n)
                    link(cell(i, j, k), cell(i + 1, j, k), 1.0);
                if (j + 1 < n)
                    link(cell(i, j, k), cell(i, j + 1, k), stretch);
                if (k + 1 < layers)
                    link(cell(i, j, k), cell(i, j, k + 1), 1.0);
            }
    const int size = n * n * layers;
    Matrix    a(size, size);
    a.setFromTriplets(entries.begin(), entries.end());
    return a;
}

/// Iterations to reduce the residual by 1e8, after checking the solution.
int iterations(const Matrix& a)
{
    AlgebraicMultigrid solver;
    solver.compute(a);
    const Eigen::VectorXd exact = Eigen::VectorXd::LinSpaced(a.rows(), -1.0, 2.0);
    const Eigen::VectorXd rhs   = a * exact;
    const auto            found = solver.solve(rhs, 1e-8, 100);
    if (!found)
        return 1000;
    EXPECT_LE((rhs - a * found->x).norm(), 1.01e-8 * rhs.norm());
    EXPECT_LE((found->x - exact).norm(), 1e-4 * exact.norm());
    return found->iterations;
}
}  // namespace

TEST(AlgebraicMultigrid, Solve_FinerMesh_NeedsFewMoreIterations)
{
    EXPECT_LE(iterations(laplacian(20, 1, 1.0)), 15);
    EXPECT_LE(iterations(laplacian(80, 1, 1.0)), 20);
}

TEST(AlgebraicMultigrid, Solve_ThreeDimensions_NeedsFewIterations)
{
    EXPECT_LE(iterations(laplacian(16, 16, 1.0)), 20);
}

TEST(AlgebraicMultigrid, Solve_ThinCells_NeedsFewIterations)
{
    EXPECT_LE(iterations(laplacian(60, 1, 1e6)), 20);
}

TEST(AlgebraicMultigrid, Compute_NewCoefficients_KeepsTheGroupsAndSolves)
{
    AlgebraicMultigrid solver;
    solver.compute(laplacian(40, 1, 1.0));
    const int levels = solver.numLevels();
    EXPECT_GE(levels, 2);
    const Matrix changed = laplacian(40, 1, 1.5);
    solver.compute(changed);
    EXPECT_EQ(solver.numLevels(), levels);
    const Eigen::VectorXd rhs   = Eigen::VectorXd::Ones(changed.rows());
    const auto            found = solver.solve(rhs, 1e-8, 40);
    ASSERT_TRUE(found);
    EXPECT_LE((rhs - changed * found->x).norm(), 1.01e-8 * rhs.norm());
}

TEST(AlgebraicMultigrid, Update_NewCoefficients_SolvesTheNewMatrix)
{
    AlgebraicMultigrid solver;
    solver.compute(laplacian(40, 1, 1.0));
    const Matrix changed = laplacian(40, 1, 1.5);
    solver.update(changed);
    const Eigen::VectorXd exact = Eigen::VectorXd::LinSpaced(changed.rows(), -1.0, 2.0);
    const auto            found = solver.solve(changed * exact, 1e-10, 40);
    ASSERT_TRUE(found);
    EXPECT_LE((found->x - exact).norm(), 1e-7 * exact.norm());
    solver.update(laplacian(20, 1, 1.0));  // another size starts over
    EXPECT_TRUE(solver.solve(Eigen::VectorXd::Ones(400), 1e-8, 30));
}

// 14 400 unknowns are several blocks of rows, each swept on its own.
TEST(AlgebraicMultigrid, Solve_AnyNumberOfThreads_GivesTheSameBits)
{
    const Matrix a = laplacian(120, 1, 1.0);
    EXPECT_LE(iterations(a), 22);
    const auto solve = [&](int threads) {
        Parallel::setThreads(threads);
        AlgebraicMultigrid solver;
        solver.compute(a);
        return solver.solve(Eigen::VectorXd::Ones(a.rows()), 1e-8, 40).value().x;
    };
    const Eigen::VectorXd one = solve(1);
    EXPECT_TRUE((solve(2).array() == one.array()).all());
    EXPECT_TRUE((solve(7).array() == one.array()).all());
    Parallel::setThreads(0);
}

TEST(AlgebraicMultigrid, Solve_TooFewIterations_ReturnsNothing)
{
    AlgebraicMultigrid solver;
    const Matrix       a = laplacian(40, 1, 1.0);
    solver.compute(a);
    EXPECT_FALSE(solver.solve(Eigen::VectorXd::Ones(a.rows()), 1e-12, 1));
}

TEST(AlgebraicMultigrid, WrongUse_Throws)
{
    AlgebraicMultigrid solver;
    EXPECT_THROW((void)solver.solve(Eigen::VectorXd::Ones(3), 1e-8, 10), std::logic_error);
    Matrix a = laplacian(5, 1, 1.0);
    EXPECT_THROW(solver.compute(Matrix(3, 4)), std::invalid_argument);
    solver.compute(a);
    EXPECT_THROW((void)solver.solve(Eigen::VectorXd::Ones(3), 1e-8, 10), std::invalid_argument);
    a.coeffRef(2, 2) = std::numeric_limits<double>::quiet_NaN();
    EXPECT_THROW(solver.compute(a), std::invalid_argument);
}
