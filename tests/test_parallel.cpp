#include "solver/TransportSolver.hpp"
#include "utils/Parallel.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace
{
/// Convection and diffusion on a square of n x n points, with rows as the solver builds them.
TransportSolver::Matrix transport(int n)
{
    std::vector<Eigen::Triplet<double>> entries;
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j)
        {
            const int row = i * n + j;
            entries.emplace_back(row, row, 5.6);
            if (i > 0)
                entries.emplace_back(row, row - n, -2.0);
            if (i + 1 < n)
                entries.emplace_back(row, row + n, -1.0);
            if (j > 0)
                entries.emplace_back(row, row - 1, -1.5);
            if (j + 1 < n)
                entries.emplace_back(row, row + 1, -1.0);
        }
    TransportSolver::Matrix matrix(n * n, n * n);
    matrix.setFromTriplets(entries.begin(), entries.end());
    return matrix;
}

Eigen::VectorXd wave(Eigen::Index size)
{
    Eigen::VectorXd b(size);
    for (Eigen::Index i = 0; i < size; ++i)
        b[i] = std::sin(0.37 * static_cast<double>(i));
    return b;
}
}  // namespace

TEST(Parallel, ForRange_AnyNumberOfThreads_VisitsEveryIndexOnce)
{
    for (const int threads : {1, 2, 5})
    {
        Parallel::setThreads(threads);
        for (const int size : {0, 1, 1999, 2000, 100003})
        {
            std::vector<int> visits(static_cast<std::size_t>(size), 0);
            Parallel::forRange(size, [&](int first, int last) {
                for (int i = first; i < last; ++i)
                    ++visits[static_cast<std::size_t>(i)];
            });
            EXPECT_TRUE(std::all_of(visits.begin(), visits.end(), [](int v) { return v == 1; }));
        }
    }
    Parallel::setThreads(0);
}

TEST(Parallel, Run_ATaskThrows_RethrowsAndStaysUsable)
{
    Parallel::setThreads(4);
    EXPECT_THROW(Parallel::run(20, [](int k) {
                     if (k == 7)
                         throw std::runtime_error("seven");
                 }),
                 std::runtime_error);
    std::atomic<int> sum{0};
    Parallel::run(20, [&](int k) { sum += k; });
    EXPECT_EQ(sum, 190);
    Parallel::setThreads(0);
}

TEST(Parallel, Run_InsideATask_StillDoesTheWork)
{
    Parallel::setThreads(4);
    std::atomic<int> sum{0};
    Parallel::run(8, [&](int) { Parallel::run(10, [&](int k) { sum += k; }); });
    EXPECT_EQ(sum, 8 * 45);
    Parallel::setThreads(0);
}

TEST(Parallel, SetThreads_OutOfRange_Throws)
{
    EXPECT_THROW(Parallel::setThreads(-1), std::invalid_argument);
    EXPECT_THROW(Parallel::setThreads(1000), std::invalid_argument);
    EXPECT_GE(Parallel::threads(), 1);
}

TEST(TransportSolver, Solve_BothPreconditioners_ReachTheReduction)
{
    const TransportSolver::Matrix matrix = transport(60);
    const Eigen::VectorXd         b      = 1e-9 * wave(matrix.rows());  // the target is relative
    for (const auto kind : {TransportSolver::Preconditioner::DIAGONAL,
                            TransportSolver::Preconditioner::INCOMPLETE_LU})
    {
        const Eigen::VectorXd x = TransportSolver(matrix, kind).solve(b, 1e-8, 500);
        EXPECT_LT((b - matrix * x).norm(), 2e-8 * b.norm());
    }
}

TEST(TransportSolver, Solve_ZeroRightHandSide_IsZero)
{
    const TransportSolver::Matrix matrix = transport(5);
    const TransportSolver solver(matrix, TransportSolver::Preconditioner::DIAGONAL);
    EXPECT_EQ(solver.solve(Eigen::VectorXd::Zero(25), 1e-8, 100).norm(), 0.0);
}

// Runs can be compared only if the number of cores does not matter.
TEST(TransportSolver, Solve_AnyNumberOfThreads_GivesTheSameBits)
{
    const TransportSolver::Matrix matrix = transport(120);
    const Eigen::VectorXd         b      = wave(matrix.rows());
    for (const auto kind : {TransportSolver::Preconditioner::DIAGONAL,
                            TransportSolver::Preconditioner::INCOMPLETE_LU})
    {
        const auto solve = [&](int threads) {
            Parallel::setThreads(threads);
            return TransportSolver(matrix, kind).solve(b, 1e-6, 200);
        };
        const Eigen::VectorXd one = solve(1);
        EXPECT_TRUE((solve(2).array() == one.array()).all());
        EXPECT_TRUE((solve(7).array() == one.array()).all());
    }
    Parallel::setThreads(0);
}
