#include "solver/LeastSquaresGradient.hpp"

#include "solver/FreeEdge.hpp"
#include "utils/Parallel.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <string>

template <int Dim>
LeastSquaresGradientIn<Dim>::LeastSquaresGradientIn(const Mesh&              mesh,
                                           const std::vector<bool>& knownFaces)
    : m_mesh(&mesh)
{
    std::vector<std::vector<int>> cellsOfNode(static_cast<std::size_t>(mesh.numNodes()));
    for (int c = 0; c < mesh.numCells(); ++c)
        for (NodeId n : mesh.cell(CellId{c}).nodes)
            cellsOfNode[static_cast<std::size_t>(toInt(n))].push_back(c);

    const std::vector<FreeEdge<Dim>> freeEdge = freeEdges(mesh);

    m_start.push_back(0);
    for (int c = 0; c < mesh.numCells(); ++c)
    {
        const auto&      cell = mesh.cell(CellId{c});
        std::vector<int> near;
        for (NodeId n : cell.nodes)
            for (int other : cellsOfNode[static_cast<std::size_t>(toInt(n))])
                // Thin cells on the two sides of a wall without thickness are close to each other,
                // but a jump of the pressure between them is no gradient.
                if (other != c
                    && !freeEdge[static_cast<std::size_t>(toInt(n))].isBetween(
                        cell.centre, mesh.cell(CellId{other}).centre))
                    near.push_back(other);
        std::sort(near.begin(), near.end());
        near.erase(std::unique(near.begin(), near.end()), near.end());

        // Entries first hold the distance vectors, then the weights.
        for (int other : near)
            m_entries.push_back({other, false, mesh.cell(CellId{other}).centre - cell.centre});
        for (FaceId f : cell.faces)
            if (mesh.isBoundaryFace(f) && knownFaces[static_cast<std::size_t>(toInt(f))])
                m_entries.push_back({toInt(f), true, mesh.face(f).centre - cell.centre});

        Tensor normal = Tensor::Zero();
        for (std::size_t k = m_start.back(); k < m_entries.size(); ++k)
        {
            const Vector& d = m_entries[k].weight;
            normal += d * d.transpose() / d.squaredNorm();
        }
        // The matrix is dimensionless, so its determinant can be compared with a number.
        constexpr double SMALLEST_DETERMINANT = 1e-8;
        if (normal.determinant() < SMALLEST_DETERMINANT)
            throw std::runtime_error("LeastSquaresGradient: cell " + std::to_string(c)
                                     + " has too few neighbours for a gradient");
        const Tensor inverse = normal.inverse();
        for (std::size_t k = m_start.back(); k < m_entries.size(); ++k)
        {
            const Vector d = m_entries[k].weight;
            m_entries[k].weight     = inverse * d / d.squaredNorm();
        }
        m_start.push_back(m_entries.size());
    }
}

template <int Dim>
auto LeastSquaresGradientIn<Dim>::compute(const Field<double>&    field,
                                          std::span<const double> faceValues) const
    -> Field<Vector>
{
    Field<Vector> result(*m_mesh, Vector::Zero());
    Parallel::forRange(m_mesh->numCells(), [&](int first, int last) {
        for (int c = first; c < last; ++c)
        {
            // Summed in plain local numbers: twice as fast as adding to the field directly.
            const double            own = field[CellId{c}];
            std::array<double, Dim> sum{};
            for (std::size_t k = m_start[static_cast<std::size_t>(c)];
                 k < m_start[static_cast<std::size_t>(c) + 1]; ++k)
            {
                const Entry&  e      = m_entries[k];
                const double  change = (e.onFace ? faceValues[static_cast<std::size_t>(e.index)]
                                                 : field[CellId{e.index}])
                                      - own;
                const double* weight = e.weight.data();
                for (std::size_t j = 0; j < Dim; ++j)
                    sum[j] += change * weight[j];
            }
            result[CellId{c}] = Eigen::Map<const Vector>(sum.data());
        }
    });
    return result;
}

template <int Dim>
auto LeastSquaresGradientIn<Dim>::compute(const Field<Vector>&    field,
                                          std::span<const Vector> faceValues) const
    -> Field<Tensor>
{
    Field<Tensor> result(*m_mesh, Tensor::Zero());
    Parallel::forRange(m_mesh->numCells(), [&](int first, int last) {
        for (int c = first; c < last; ++c)
        {
            const double*                 own = field[CellId{c}].data();
            std::array<double, Dim * Dim> sum{};  // column by column, as in Tensor
            for (std::size_t k = m_start[static_cast<std::size_t>(c)];
                 k < m_start[static_cast<std::size_t>(c) + 1]; ++k)
            {
                const Entry&  e     = m_entries[k];
                const double* value = e.onFace ? faceValues[static_cast<std::size_t>(e.index)].data()
                                               : field[CellId{e.index}].data();
                const double* weight = e.weight.data();
                for (std::size_t j = 0; j < Dim; ++j)
                    for (std::size_t i = 0; i < Dim; ++i)
                        sum[j * Dim + i] += (value[i] - own[i]) * weight[j];
            }
            result[CellId{c}] = Eigen::Map<const Tensor>(sum.data());
        }
    });
    return result;
}

template <int Dim>
double LeastSquaresGradientIn<Dim>::safeShare(CellId cell, const Vector& offset) const
{
    const auto c   = static_cast<std::size_t>(toInt(cell));
    double     sum = 0.0;
    for (std::size_t k = m_start[c]; k < m_start[c + 1]; ++k)
        sum += std::abs(m_entries[k].weight.dot(offset));
    return sum > 1.0 ? 1.0 / sum : 1.0;
}

template <int Dim>
auto LeastSquaresGradientIn<Dim>::fromChanges(
    CellId cell, const std::function<double(CellId)>& change) const -> Vector
{
    const auto c   = static_cast<std::size_t>(toInt(cell));
    Vector     sum = Vector::Zero();
    for (std::size_t k = m_start[c]; k < m_start[c + 1]; ++k)
        if (!m_entries[k].onFace)
            sum += change(CellId{m_entries[k].index}) * m_entries[k].weight;
    return sum;
}

template class LeastSquaresGradientIn<2>;
template class LeastSquaresGradientIn<3>;
