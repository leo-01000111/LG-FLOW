#pragma once

#include "mesh/MeshTraits.hpp"
#include "utils/Parallel.hpp"

#include <Eigen/Dense>
#include <Eigen/SparseCore>

#include <array>
#include <cstddef>
#include <span>
#include <vector>

/**
 * @brief The linear system of a transport or pressure equation, put together from its faces.
 *
 * Which cells are linked never changes, so the places of the coefficients in the matrix are
 * looked up once. Each cell then collects from its own faces, always in the same order. That
 * can be shared between threads and the result does not depend on how many there are.
 */
class FaceSystem
{
public:
    using Matrix = Eigen::SparseMatrix<double, Eigen::RowMajor>;

    /** @brief What a face adds to the equations of its two cells, for Sides right-hand sides. */
    template <int Sides>
    struct Share
    {
        Eigen::Matrix<double, Sides, 1> owner     = Eigen::Matrix<double, Sides, 1>::Zero();
        Eigen::Matrix<double, Sides, 1> neighbour = Eigen::Matrix<double, Sides, 1>::Zero();
        /// Coefficient of the owner's equation: this on the diagonal, minus this at the
        /// neighbour.
        double ofOwner{0.0};
        double ofNeighbour{0.0};
    };

    FaceSystem() = default;

    /**
     * @brief Looks up the places of the coefficients.
     * @param cells Number of rows.
     * @param links Owner and neighbour of every face; neighbour −1 at a boundary.
     * @throws std::invalid_argument for a cell that does not exist.
     */
    FaceSystem(int cells, std::span<const std::array<int, 2>> links);

    /** @brief Number of rows. */
    [[nodiscard]] int size() const { return static_cast<int>(m_diagonal.size()); }

    /**
     * @brief Replaces the matrix and the right-hand side by what the faces give.
     * @param shares One per face.
     * @param rhs    One row per cell; resized.
     */
    template <int Sides>
    void assemble(std::span<const Share<Sides>>                 shares,
                  Eigen::Matrix<double, Eigen::Dynamic, Sides>& rhs)
    {
        checkShares(shares.size());
        rhs.resize(size(), Sides);
        double* value = m_matrix.valuePtr();
        Parallel::forRange(size(), [&](int first, int last) {
            for (int c = first; c < last; ++c)
            {
                for (int k = m_matrix.outerIndexPtr()[c]; k < m_matrix.outerIndexPtr()[c + 1]; ++k)
                    value[k] = 0.0;
                Eigen::Matrix<double, Sides, 1> sum = Eigen::Matrix<double, Sides, 1>::Zero();
                double                          diagonal = 0.0;
                for (int k = m_start[at(c)]; k < m_start[at(c) + 1]; ++k)
                {
                    const Side&         side  = m_sides[at(k)];
                    const Share<Sides>& share = shares[at(side.face)];
                    const double coefficient  = side.isOwner ? share.ofOwner : share.ofNeighbour;
                    sum += side.isOwner ? share.owner : share.neighbour;
                    diagonal += coefficient;
                    if (side.place >= 0)
                        value[side.place] -= coefficient;
                }
                value[m_diagonal[at(c)]] = diagonal;
                rhs.row(c)               = sum.transpose();
            }
        });
    }

    /** @brief Coefficient of a cell in its own equation. */
    [[nodiscard]] double& diagonal(int cell) { return m_matrix.valuePtr()[m_diagonal[at(cell)]]; }

    /** @brief The matrix, with sorted rows. */
    [[nodiscard]] const Matrix& matrix() const { return m_matrix; }

private:
    struct Side
    {
        int  face;
        int  place;  ///< Of the coefficient of the other cell; −1 at a boundary.
        bool isOwner;
    };

    static std::size_t at(int i) { return static_cast<std::size_t>(i); }
    void               checkShares(std::size_t count) const;

    Matrix            m_matrix;
    std::vector<int>  m_diagonal;  ///< Place of the diagonal coefficient of each row.
    std::vector<int>  m_start;     ///< First side of each cell; one more at the end.
    std::vector<Side> m_sides;
    std::size_t       m_numFaces{0};
};

/** @brief Owner and neighbour of every face of a mesh, the neighbour −1 at a boundary. */
template <int Dim>
[[nodiscard]] std::vector<std::array<int, 2>>
faceLinks(const typename MeshTraits<Dim>::Mesh& mesh);
