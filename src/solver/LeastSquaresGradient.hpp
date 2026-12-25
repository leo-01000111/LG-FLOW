#pragma once

#include "mesh/UnstructuredField.hpp"
#include "mesh/UnstructuredMesh.hpp"

#include <Eigen/Dense>
#include <span>
#include <vector>

/**
 * @brief Cell gradients by weighted least squares, exact for linear fields on any mesh.
 *
 * For each cell P, minimises Σ_j (φ_j − φ_P − g·d_j)² / |d_j|² over all cells that share a
 * node with P and over its boundary faces with a known value. The weights depend on the
 * mesh only and are computed once.
 * Reference: Ferziger, Perić & Street (2020) Ch. 9 (gradients on unstructured grids).
 */
class LeastSquaresGradient
{
public:
    /**
     * @brief Prepares the weights.
     * @param mesh       Mesh with connectivity (must outlive this object).
     * @param knownFaces For every face, whether a boundary value is given there.
     * @throws std::runtime_error if a cell has too few neighbours for a gradient.
     */
    LeastSquaresGradient(const UnstructuredMesh& mesh, const std::vector<bool>& knownFaces);

    /**
     * @brief Gradient of a scalar field.
     * @param field      Cell values.
     * @param faceValues Value at every face; only the known boundary faces are read.
     * @return Gradient per cell.
     */
    [[nodiscard]] UnstructuredField<Eigen::Vector2d>
    compute(const UnstructuredField<double>& field, std::span<const double> faceValues) const;

    /**
     * @brief Gradient of a vector field.
     * @return Matrix G per cell with G(i, j) = ∂u_i/∂x_j.
     */
    [[nodiscard]] UnstructuredField<Eigen::Matrix2d>
    compute(const UnstructuredField<Eigen::Vector2d>& field,
            std::span<const Eigen::Vector2d>          faceValues) const;

    /**
     * @brief Part of the step gradient·offset that is safe to use when extrapolating from a
     *        cell, in (0, 1].
     *
     * It is 1 unless the step would change by more than the neighbour values do. That happens
     * in thin cells along a curved wall, where the offset crosses several layers.
     */
    [[nodiscard]] double safeShare(CellId cell, const Eigen::Vector2d& offset) const;

private:
    /// One term c (φ_j − φ_P) of a cell's gradient.
    struct Entry
    {
        int             index{0};         ///< Cell, or face when onFace.
        bool            onFace{false};
        Eigen::Vector2d weight{Eigen::Vector2d::Zero()};
    };

    const UnstructuredMesh*  m_mesh;
    std::vector<Entry>       m_entries;
    std::vector<std::size_t> m_start;  ///< First entry of each cell, plus the end.
};
