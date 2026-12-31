#pragma once

#include "mesh/MeshTraits.hpp"

#include <Eigen/Dense>
#include <functional>
#include <span>
#include <vector>

/**
 * @brief Cell gradients by weighted least squares, exact for linear fields on any mesh.
 *
 * For each cell P, minimises Σ_j (φ_j − φ_P − g·d_j)² / |d_j|² over all cells that share a
 * node with P and over its boundary faces with a known value. Cells across a wall without
 * thickness do not count, though they share the nodes at its free edge. The weights depend on the
 * mesh only and are computed once.
 * Reference: Ferziger, Perić & Street (2020) Ch. 9 (gradients on unstructured grids).
 */
template <int Dim>
class LeastSquaresGradientIn
{
public:
    using Mesh   = typename MeshTraits<Dim>::Mesh;
    using Vector = typename MeshTraits<Dim>::Vector;
    using Tensor = typename MeshTraits<Dim>::Tensor;
    template <typename T>
    using Field = typename MeshTraits<Dim>::template Field<T>;

    /**
     * @brief Prepares the weights.
     * @param mesh       Mesh with connectivity (must outlive this object).
     * @param knownFaces For every face, whether a boundary value is given there.
     * @throws std::runtime_error if a cell has too few neighbours for a gradient.
     */
    LeastSquaresGradientIn(const Mesh& mesh, const std::vector<bool>& knownFaces);

    /**
     * @brief Gradient of a scalar field.
     * @param field      Cell values.
     * @param faceValues Value at every face; only the known boundary faces are read.
     * @return Gradient per cell.
     */
    [[nodiscard]] Field<Vector>
    compute(const Field<double>& field, std::span<const double> faceValues) const;

    /**
     * @brief Gradient of a vector field.
     * @return Matrix G per cell with G(i, j) = ∂u_i/∂x_j.
     */
    [[nodiscard]] Field<Tensor>
    compute(const Field<Vector>& field,
            std::span<const Vector>          faceValues) const;

    /**
     * @brief Part of the step gradient·offset that is safe to use when extrapolating from a
     *        cell, in (0, 1].
     *
     * It is 1 unless the step would change by more than the neighbour values do. That happens
     * in thin cells along a curved wall, where the offset crosses several layers.
     */
    [[nodiscard]] double safeShare(CellId cell, const Vector& offset) const;

    /**
     * @brief Gradient of a field given by its changes from a cell to the others around it.
     * @param change Value in the other cell minus that in this one. Boundary faces count as 0.
     */
    [[nodiscard]] Vector fromChanges(CellId                                cell,
                                     const std::function<double(CellId)>& change) const;

private:
    /// One term c (φ_j − φ_P) of a cell's gradient.
    struct Entry
    {
        int             index{0};         ///< Cell, or face when onFace.
        bool            onFace{false};
        Vector weight{Vector::Zero()};
    };

    const Mesh*  m_mesh;
    std::vector<Entry>       m_entries;
    std::vector<std::size_t> m_start;  ///< First entry of each cell, plus the end.
};

using LeastSquaresGradient = LeastSquaresGradientIn<2>;
