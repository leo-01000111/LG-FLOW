#include "solver/FaceSystem.hpp"

#include <algorithm>
#include <stdexcept>

FaceSystem::FaceSystem(int cells, std::span<const std::array<int, 2>> links)
    : m_matrix(cells, cells)
    , m_diagonal(at(cells))
    , m_start(at(cells) + 1, 0)
    , m_numFaces(links.size())
{
    std::vector<Eigen::Triplet<double>> entries;
    entries.reserve(at(cells) + 2 * links.size());
    for (int c = 0; c < cells; ++c)
        entries.emplace_back(c, c, 0.0);
    for (const auto& [owner, neighbour] : links)
    {
        if (owner < 0 || owner >= cells || neighbour < -1 || neighbour >= cells)
            throw std::invalid_argument("FaceSystem: a face belongs to a cell that does not exist");
        ++m_start[at(owner) + 1];
        if (neighbour < 0)
            continue;
        ++m_start[at(neighbour) + 1];
        entries.emplace_back(owner, neighbour, 0.0);
        entries.emplace_back(neighbour, owner, 0.0);
    }
    m_matrix.setFromTriplets(entries.begin(), entries.end());
    m_matrix.makeCompressed();

    const auto place = [&](int row, int column) {
        const int* begin = m_matrix.innerIndexPtr() + m_matrix.outerIndexPtr()[row];
        const int* end   = m_matrix.innerIndexPtr() + m_matrix.outerIndexPtr()[row + 1];
        return static_cast<int>(std::lower_bound(begin, end, column) - m_matrix.innerIndexPtr());
    };
    for (int c = 0; c < cells; ++c)
    {
        m_diagonal[at(c)] = place(c, c);
        m_start[at(c) + 1] += m_start[at(c)];
    }
    m_sides.resize(at(m_start.back()));
    std::vector<int> next(m_start.begin(), m_start.end() - 1);
    for (std::size_t f = 0; f < links.size(); ++f)
    {
        const auto [owner, neighbour] = links[f];
        const int face                = static_cast<int>(f);
        m_sides[at(next[at(owner)]++)] =
            Side{face, neighbour < 0 ? -1 : place(owner, neighbour), true};
        if (neighbour >= 0)
            m_sides[at(next[at(neighbour)]++)] = Side{face, place(neighbour, owner), false};
    }
}

void FaceSystem::checkShares(std::size_t count) const
{
    if (count != m_numFaces)
        throw std::invalid_argument("FaceSystem::assemble: one share per face is needed");
}

template <int Dim>
std::vector<std::array<int, 2>> faceLinks(const typename MeshTraits<Dim>::Mesh& mesh)
{
    std::vector<std::array<int, 2>> links(static_cast<std::size_t>(mesh.numFaces()));
    for (int f = 0; f < mesh.numFaces(); ++f)
    {
        const auto& face                   = mesh.face(FaceId{f});
        links[static_cast<std::size_t>(f)] = {toInt(face.owner), toInt(face.neighbour)};
    }
    return links;
}

template std::vector<std::array<int, 2>> faceLinks<2>(const MeshTraits<2>::Mesh&);
template std::vector<std::array<int, 2>> faceLinks<3>(const MeshTraits<3>::Mesh&);
