#pragma once

#include <Eigen/Dense>

#include <array>
#include <span>
#include <vector>

/**
 * @brief Linear system of a mesh with 4 or 5 coupled unknowns per cell, one block per pair of cells
 *        that share a face.
 *
 * Solved by BiCGSTAB with an incomplete block factorisation without fill (ILU(0)). The cells are
 * renumbered from front to back, which makes the factorisation a good one in thin cells at walls. Blocks of
 * successive rows are factorised on their own (block Jacobi), for the threads to share. Their size is fixed, so
 * the result does not depend on the number of threads.
 * Reference: Saad (2003), Iterative Methods for Sparse Linear Systems, algorithms 7.7 and 10.4.
 */
template <int Size>
class BlockSystemIn
{
public:
    using Block   = Eigen::Matrix<double, Size, Size>;
    using Unknown = Eigen::Matrix<double, Size, 1>;

    BlockSystemIn() = default;

    /**
     * @brief Looks up which cells are linked.
     * @param cells Number of cells.
     * @param links Owner and neighbour of every face; neighbour −1 at a boundary.
     */
    BlockSystemIn(int cells, std::span<const std::array<int, 2>> links);

    /** @brief Sets every coefficient to 0. */
    void clear();
    /** @brief Coefficients of a cell in its own equations. */
    [[nodiscard]] Block& diagonal(int cell);
    /** @brief Coefficients of the neighbour of an interior face in the equations of its owner. */
    [[nodiscard]] Block& ofNeighbour(int face);
    /** @brief Coefficients of the owner of an interior face in the equations of its neighbour. */
    [[nodiscard]] Block& ofOwner(int face);

    /**
     * @brief Solves for the unknowns, starting from 0.
     * @param reduction The residual falls by this factor.
     * @param maxSteps  At most this many steps.
     * @return The best solution found.
     */
    [[nodiscard]] std::vector<Unknown> solve(std::span<const Unknown> rhs, double reduction,
                                             int maxSteps);

private:
    void factorise();
    /// Solves with the factors in place of the matrix.
    void precondition(std::span<const Unknown> in, std::vector<Unknown>& out) const;
    void multiply(std::span<const Unknown> in, std::vector<Unknown>& out) const;

    std::vector<int>   m_row;       ///< Row of each cell.
    std::vector<int>   m_start;     ///< First block of each row; one more at the end.
    std::vector<int>   m_column;    ///< Of each block, rising within a row.
    std::vector<int>   m_diagonal;  ///< Block on the diagonal of each row.
    std::vector<int>   m_upper;     ///< Of each face: block in the owner's row.
    std::vector<int>   m_lower;     ///< Of each face: block in the neighbour's row.
    std::vector<Block> m_value;
    std::vector<Block> m_factor;    ///< With the inverse on the diagonal.
};

using BlockSystem = BlockSystemIn<4>;
