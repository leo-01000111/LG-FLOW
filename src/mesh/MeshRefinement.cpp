#include "mesh/MeshRefinement.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <stdexcept>

namespace
{
std::size_t at(int i) { return static_cast<std::size_t>(i); }
}  // namespace

MeshRefinement::MeshRefinement(const UnstructuredMesh& mesh, int deepest)
    : m_deepest(deepest)
{
    if (deepest < 0)
        throw std::invalid_argument("MeshRefinement: a cell cannot be split a negative number of times");
    for (int n = 0; n < mesh.numNodes(); ++n)
        m_position.push_back(mesh.position(NodeId{n}));
    for (int c = 0; c < mesh.numCells(); ++c)
    {
        Piece piece;
        for (NodeId n : mesh.cell(CellId{c}).nodes)
            piece.corners.push_back(toInt(n));
        piece.used = true;
        m_pieces.push_back(std::move(piece));
    }
    for (int p = 0; p < mesh.numPatches(); ++p)
    {
        m_patchNames.push_back(mesh.patchName(p));
        for (FaceId f : mesh.patchFaces(p))
            m_patch[edge(toInt(mesh.face(f).nodes[0]), toInt(mesh.face(f).nodes[1]))] = p;
    }
    for (int f = 0; f < mesh.numInteriorFaces(); ++f)
        if (const MeshFace& face = mesh.face(FaceId{f}); face.patchId >= 0)
            m_patch[edge(toInt(face.nodes[0]), toInt(face.nodes[1]))] = face.patchId;
    for (int p = 0; p < mesh.numPatches(); ++p)
        if (const auto across = mesh.passage(p))
            m_passages[p] = *across;
    bend(mesh);
    build();
}

void MeshRefinement::bend(const UnstructuredMesh& mesh)
{
    // Boundary sides run with the fluid on their left, as their cells go round.
    std::vector<std::array<int, 2>> sides;
    std::vector<int>                owner, before(m_position.size(), -1), after = before;
    std::vector<bool>               shared(m_position.size(), false);  // by more than two sides
    for (int f = mesh.numInteriorFaces(); f < mesh.numFaces(); ++f)
    {
        const MeshFace& face = mesh.face(FaceId{f});
        int             a = toInt(face.nodes[0]), b = toInt(face.nodes[1]);
        const Eigen::Vector2d along = m_position[at(b)] - m_position[at(a)];
        if (Eigen::Vector2d(along.y(), -along.x()).dot(face.normal) < 0.0)
            std::swap(a, b);
        const int side = static_cast<int>(sides.size());
        shared[at(a)]  = shared[at(a)] || after[at(a)] >= 0;
        shared[at(b)]  = shared[at(b)] || before[at(b)] >= 0;
        after[at(a)]   = side;
        before[at(b)]  = side;
        sides.push_back({a, b});
        owner.push_back(toInt(face.owner));
    }
    const auto patchOf = [&](int side) {
        const auto found = m_patch.find(edge(sides[at(side)][0], sides[at(side)][1]));
        return found == m_patch.end() ? -1 : found->second;
    };
    // Turn per length, to the left; nothing where the boundary has a corner or changes its name.
    const auto curvature = [&](int node) -> std::optional<double> {
        const int in = before[at(node)], out = after[at(node)];
        if (in < 0 || out < 0 || shared[at(node)] || patchOf(in) != patchOf(out))
            return std::nullopt;
        const Eigen::Vector2d u = m_position[at(node)] - m_position[at(sides[at(in)][0])];
        const Eigen::Vector2d v = m_position[at(sides[at(out)][1])] - m_position[at(node)];
        const double turn = std::atan2(u.x() * v.y() - u.y() * v.x(), u.dot(v));
        if (std::abs(turn) > CORNER)
            return std::nullopt;
        return 2.0 * turn / (u.norm() + v.norm());
    };
    // Cells at an edge, to follow the layers from the wall.
    std::unordered_map<Edge, std::array<int, 2>, PairHash> cellsAt;
    for (std::size_t k = 0; k < m_pieces.size(); ++k)
        for (std::size_t s = 0; s < m_pieces[k].corners.size(); ++s)
        {
            const std::vector<int>& c = m_pieces[k].corners;
            const auto [found, isNew] = cellsAt.try_emplace(edge(c[s], c[(s + 1) % c.size()]),
                                                            std::array{static_cast<int>(k), -1});
            if (!isNew)
                found->second[1] = static_cast<int>(k);
        }
    for (std::size_t s = 0; s < sides.size(); ++s)
    {
        const auto [a, b]  = sides[s];
        const auto first = curvature(a), last = curvature(b);
        if (!first && !last)
            continue;
        const double one = first.value_or(last.value_or(0.0)), two = last.value_or(one);
        if (one * two <= 0.0)
            continue;
        const double          bent  = std::abs(one) < std::abs(two) ? one : two;
        const Eigen::Vector2d along = m_position[at(b)] - m_position[at(a)];
        // Sagitta of an arc: curvature times length squared over 8, to the right of a left turn.
        const Eigen::Vector2d bulge =
            bent * along.norm() / 8.0 * Eigen::Vector2d(along.y(), -along.x());
        Edge here = edge(a, b);
        int  cell = owner[s];
        m_bulge[here] = bulge;
        while (cell >= 0)
        {
            const Piece& piece = m_pieces[at(cell)];
            const int    side  = longSide(piece);
            if (side < 0)
                break;
            const std::vector<int>& c = piece.corners;
            const Edge near = edge(c[at(side)], c[at(side + 1)]);
            const Edge far  = edge(c[at(side + 2)], c[at((side + 3) % 4)]);
            if (here != near && here != far)
                break;
            here = here == near ? far : near;
            if (!m_bulge.emplace(here, bulge).second)
                break;
            const std::array<int, 2>& both = cellsAt.at(here);
            cell                           = both[0] == cell ? both[1] : both[0];
        }
    }
}

int MeshRefinement::level(CellId cell) const
{
    return m_pieces[at(m_cells[at(toInt(cell))])].level;
}

MeshRefinement::Edge MeshRefinement::edge(int a, int b) { return {std::min(a, b), std::max(a, b)}; }

double MeshRefinement::length(int a, int b) const
{
    return (m_position[at(a)] - m_position[at(b)]).norm();
}

int MeshRefinement::longSide(const Piece& piece) const
{
    const std::vector<int>& c = piece.corners;
    if (c.size() != 4)
        return -1;
    const double first  = length(c[0], c[1]) + length(c[2], c[3]);
    const double second = length(c[1], c[2]) + length(c[3], c[0]);
    if (std::max(first, second) <= STRETCHED * std::min(first, second))
        return -1;
    return first > second ? 0 : 1;
}

int MeshRefinement::middle(int a, int b)
{
    const auto [found, isNew] = m_middle.try_emplace(edge(a, b), static_cast<int>(m_position.size()));
    const int node = found->second;
    if (isNew)
    {
        m_position.emplace_back(0.5 * (m_position[at(a)] + m_position[at(b)]));
        if (const auto bulge = m_bulge.find(edge(a, b)); bulge != m_bulge.end())
        {
            const Eigen::Vector2d off = bulge->second;
            m_position.back() += off;
            // Half an arc has a quarter of the height.
            m_bulge[edge(a, node)] = m_bulge[edge(node, b)] = 0.25 * off;
        }
        if (const auto patch = m_patch.find(edge(a, b)); patch != m_patch.end())
        {
            const int side           = patch->second;
            m_patch[edge(a, node)] = side;
            m_patch[edge(node, b)] = side;
        }
    }
    return node;
}

void MeshRefinement::split(int piece)
{
    m_pieces[at(piece)].used = false;
    if (m_pieces[at(piece)].children.empty())
    {
        const std::vector<int>        c    = m_pieces[at(piece)].corners;
        const int                     side = longSide(m_pieces[at(piece)]);
        std::vector<std::vector<int>> parts;
        if (c.size() == 3)
        {
            const int m0 = middle(c[0], c[1]), m1 = middle(c[1], c[2]), m2 = middle(c[2], c[0]);
            parts = {{c[0], m0, m2}, {m0, c[1], m1}, {m2, m1, c[2]}, {m0, m1, m2}};
        }
        else if (side >= 0)
        {
            const int a = c[at(side)], b = c[at(side + 1)], d = c[at(side + 2)], e = c[at((side + 3) % 4)];
            const int low = middle(a, b), high = middle(d, e);
            parts = {{a, low, high, e}, {low, b, d, high}};
        }
        else
        {
            const int m0 = middle(c[0], c[1]), m1 = middle(c[1], c[2]);
            const int m2 = middle(c[2], c[3]), m3 = middle(c[3], c[0]);
            const int centre = static_cast<int>(m_position.size());
            m_position.emplace_back(0.25 * (m_position[at(c[0])] + m_position[at(c[1])]
                                            + m_position[at(c[2])] + m_position[at(c[3])]));
            parts = {{c[0], m0, centre, m3}, {m0, c[1], m1, centre},
                     {centre, m1, c[2], m2}, {m3, centre, m2, c[3]}};
        }
        for (std::vector<int>& corners : parts)
        {
            Piece child;
            child.corners = std::move(corners);
            child.parent  = piece;
            child.level   = m_pieces[at(piece)].level + 1;
            m_pieces[at(piece)].children.push_back(static_cast<int>(m_pieces.size()));
            m_pieces.push_back(std::move(child));
        }
    }
    // Known as corners at once: balance() asks for them before it counts again.
    m_isCorner.resize(m_position.size(), false);
    for (int child : m_pieces[at(piece)].children)
    {
        m_pieces[at(child)].used = true;
        for (int corner : m_pieces[at(child)].corners)
            m_isCorner[at(corner)] = true;
    }
}

void MeshRefinement::countCorners()
{
    m_isCorner.assign(m_position.size(), false);
    for (const Piece& piece : m_pieces)
        if (piece.used)
            for (int corner : piece.corners)
                m_isCorner[at(corner)] = true;
}

int MeshRefinement::halvings(int a, int b) const
{
    const auto found = m_middle.find(edge(a, b));
    if (found == m_middle.end() || !m_isCorner[at(found->second)])
        return 0;
    return 1 + std::max(halvings(a, found->second), halvings(found->second, b));
}

void MeshRefinement::balance()
{
    for (bool changed = true; changed;)
    {
        changed = false;
        countCorners();
        const int count = static_cast<int>(m_pieces.size());
        for (int k = 0; k < count; ++k)
        {
            const Piece& piece = m_pieces[at(k)];
            const int    sides = static_cast<int>(piece.corners.size());
            if (!piece.used || sides > 4)
                continue;
            const int along = longSide(piece);
            for (int s = 0; s < sides; ++s)
            {
                const int allowed = along >= 0 && s % 2 == along ? 0 : 1;
                if (halvings(piece.corners[at(s)], piece.corners[at((s + 1) % sides)]) <= allowed)
                    continue;
                split(k);
                changed = true;
                break;
            }
        }
    }
}

std::vector<std::vector<CellId>> MeshRefinement::change(std::span<const CellChange> wanted)
{
    if (wanted.size() != m_cells.size())
        throw std::invalid_argument("MeshRefinement: one wish per cell is needed");
    std::unordered_map<int, CellId> before;
    std::vector<int>                votes(m_pieces.size(), 0);
    for (std::size_t c = 0; c < m_cells.size(); ++c)
    {
        before.emplace(m_cells[c], CellId{static_cast<int>(c)});
        if (const int parent = m_pieces[at(m_cells[c])].parent;
            parent >= 0 && wanted[c] == CellChange::COARSEN)
            ++votes[at(parent)];
    }
    for (std::size_t p = 0; p < votes.size(); ++p)
        if (votes[p] > 0 && votes[p] == static_cast<int>(m_pieces[p].children.size()))
        {
            m_pieces[p].used = true;
            for (int child : m_pieces[p].children)
                m_pieces[at(child)].used = false;
        }
    const std::vector<int> cells = m_cells;
    for (std::size_t c = 0; c < cells.size(); ++c)
        if (const Piece& piece = m_pieces[at(cells[c])];
            wanted[c] == CellChange::REFINE && piece.level < m_deepest && piece.corners.size() <= 4)
            split(cells[c]);
    balance();
    build();

    std::vector<std::vector<CellId>> origin(m_cells.size());
    for (std::size_t c = 0; c < m_cells.size(); ++c)
    {
        int above = m_cells[c];
        while (above >= 0 && !before.contains(above))
            above = m_pieces[at(above)].parent;
        if (above >= 0)
        {
            origin[c].push_back(before.at(above));
            continue;
        }
        // Joined: everything that was below it.
        std::vector<int> below{m_cells[c]};
        while (!below.empty())
        {
            const int piece = below.back();
            below.pop_back();
            if (const auto found = before.find(piece); found != before.end())
                origin[c].push_back(found->second);
            else
                below.insert(below.end(), m_pieces[at(piece)].children.begin(),
                             m_pieces[at(piece)].children.end());
        }
    }
    return origin;
}

void MeshRefinement::addCorners(int a, int b, std::vector<NodeId>& corners,
                                const std::vector<int>& number) const
{
    const auto found = m_middle.find(edge(a, b));
    if (found == m_middle.end() || !m_isCorner[at(found->second)])
        return;
    addCorners(a, found->second, corners, number);
    corners.push_back(NodeId{number[at(found->second)]});
    addCorners(found->second, b, corners, number);
}

void MeshRefinement::build()
{
    countCorners();
    m_mesh = UnstructuredMesh();
    m_cells.clear();
    std::vector<int> number(m_position.size(), -1);
    for (std::size_t n = 0; n < m_position.size(); ++n)
        if (m_isCorner[n])
            number[n] = toInt(m_mesh.addNode({m_position[n]}));
    std::vector<NodeId> corners;
    for (std::size_t k = 0; k < m_pieces.size(); ++k)
    {
        const Piece& piece = m_pieces[k];
        if (!piece.used)
            continue;
        corners.clear();
        for (std::size_t s = 0; s < piece.corners.size(); ++s)
        {
            const int a = piece.corners[s], b = piece.corners[(s + 1) % piece.corners.size()];
            corners.push_back(NodeId{number[at(a)]});
            addCorners(a, b, corners, number);
        }
        (void)m_mesh.addCell(corners);
        m_cells.push_back(static_cast<int>(k));
    }
    for (const std::string& name : m_patchNames)
        (void)m_mesh.addPatch(name);
    std::unordered_map<Edge, int, PairHash> patches;
    for (const auto& [sides, patch] : m_patch)
        if (m_isCorner[at(sides.first)] && m_isCorner[at(sides.second)])
            patches[edge(number[at(sides.first)], number[at(sides.second)])] = patch;
    m_mesh.buildConnectivity(patches, {}, m_passages);
}
