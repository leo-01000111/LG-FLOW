#pragma once

#include "utils/Parallel.hpp"

#include <Eigen/SparseCore>

#include <algorithm>
#include <array>
#include <cstddef>
#include <vector>

/**
 * @brief Vector and matrix operations shared between the threads of Parallel.
 *
 * Rows are taken in blocks of a fixed size, so that sums, and preconditioners that treat each
 * block on its own, give the same result for any number of threads.
 */
namespace BlockAlgebra
{
using Matrix = Eigen::SparseMatrix<double, Eigen::RowMajor>;

constexpr int BLOCK = 4096;

/** @brief Calls body(first, last) for every block of rows. */
template <typename Body>
void forBlocks(int size, const Body& body)
{
    const int blocks = (size + BLOCK - 1) / BLOCK;
    Parallel::run(blocks,
                  [&](int k) { body(k * BLOCK, std::min(size, (k + 1) * BLOCK)); });
}

/** @brief Calls body(first, last) for every block and adds up what each returns, in order. */
template <std::size_t Sums, typename Body>
[[nodiscard]] std::array<double, Sums> sumOver(int size, const Body& body)
{
    std::vector<std::array<double, Sums>> part(static_cast<std::size_t>((size + BLOCK - 1) / BLOCK));
    forBlocks(size, [&](int first, int last) {
        part[static_cast<std::size_t>(first / BLOCK)] = body(first, last);
    });
    std::array<double, Sums> total{};
    for (const auto& p : part)
        for (std::size_t s = 0; s < Sums; ++s)
            total[s] += p[s];
    return total;
}

/** @brief a · b */
[[nodiscard]] double dot(const Eigen::VectorXd& a, const Eigen::VectorXd& b);

/** @brief out = A x. @param out Resized to the rows of A; must not be x. */
void multiply(const Matrix& a, const Eigen::VectorXd& x, Eigen::VectorXd& out);
}  // namespace BlockAlgebra
