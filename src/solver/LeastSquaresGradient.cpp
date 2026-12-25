#include "solver/LeastSquaresGradient.hpp"

#include <algorithm>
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

    m_start.push_back(0);
    for (int c = 0; c < mesh.numCells(); ++c)
    {
        const auto&      cell = mesh.cell(CellId{c});
        std::vector<int> near;
        for (NodeId n : cell.nodes)
            for (int other : cellsOfNode[static_cast<std::size_t>(toInt(n))])
                if (other != c)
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
    for (int c = 0; c < m_mesh->numCells(); ++c)
        for (std::size_t k = m_start[static_cast<std::size_t>(c)];
             k < m_start[static_cast<std::size_t>(c) + 1]; ++k)
        {
            const Entry& e     = m_entries[k];
            const double value = e.onFace ? faceValues[static_cast<std::size_t>(e.index)]
                                          : field[CellId{e.index}];
            result[CellId{c}] += (value - field[CellId{c}]) * e.weight;
        }
    return result;
}

template <int Dim>
auto LeastSquaresGradientIn<Dim>::compute(const Field<Vector>&    field,
                                          std::span<const Vector> faceValues) const
    -> Field<Tensor>
{
    Field<Tensor> result(*m_mesh, Tensor::Zero());
    for (int c = 0; c < m_mesh->numCells(); ++c)
        for (std::size_t k = m_start[static_cast<std::size_t>(c)];
             k < m_start[static_cast<std::size_t>(c) + 1]; ++k)
        {
            const Entry&           e     = m_entries[k];
            const Vector& value = e.onFace
                                               ? faceValues[static_cast<std::size_t>(e.index)]
                                               : field[CellId{e.index}];
            result[CellId{c}] += (value - field[CellId{c}]) * e.weight.transpose();
        }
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

template class LeastSquaresGradientIn<2>;
template class LeastSquaresGradientIn<3>;
