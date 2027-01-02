#include "mesh/VolumeRefinement.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace
{
constexpr NodeId NONE{-1};

std::size_t at(int index) { return static_cast<std::size_t>(index); }

/// Of an edge or a face.
VolumeMesh::FaceKey keyOfAny(const std::vector<NodeId>& nodes)
{
    if (nodes.size() > 2)
        return VolumeMesh::keyOf(nodes);
    const int a = toInt(nodes[0]), b = toInt(nodes[1]);
    return {std::min(a, b), std::max(a, b), -1, -1};
}
}  // namespace

std::size_t VolumeRefinement::KeyHash::operator()(const Key& key) const
{
    std::size_t hash = 0;
    for (const int node : key)
        hash = hash * 1000003u + static_cast<std::size_t>(node + 1);
    return hash ^ (hash >> 17);
}

VolumeRefinement::VolumeRefinement(const VolumeMesh& mesh, int deepest) : m_deepest(deepest)
{
    if (deepest < 0)
        throw std::invalid_argument("VolumeRefinement: cells cannot be split less than 0 times");
    for (int n = 0; n < mesh.numNodes(); ++n)
        m_position.push_back(mesh.position(NodeId{n}));
    m_roots = mesh.numCells();
    for (int c = 0; c < m_roots; ++c)
    {
        Piece piece;
        piece.nodes = mesh.cell(CellId{c}).nodes;
        piece.used  = true;
        m_pieces.push_back(std::move(piece));
    }
    for (int p = 0; p < mesh.numPatches(); ++p)
    {
        m_patchNames.push_back(mesh.patchName(p));
        if (const auto through = mesh.passage(p))
            m_passages.emplace(p, *through);
    }
    for (int f = 0; f < mesh.numFaces(); ++f)
        if (const VolumeFace& face = mesh.face(FaceId{f}); face.patchId >= 0)
            m_patch.emplace(VolumeMesh::keyOf(face.nodes), face.patchId);
    build();
}

int VolumeRefinement::level(CellId cell) const { return m_pieces[at(m_cells[at(toInt(cell))])].level; }

NodeId VolumeRefinement::findMiddle(const Nodes& ends) const
{
    const auto found = m_middle.find(keyOfAny(ends));
    return found == m_middle.end() ? NONE : found->second;
}

NodeId VolumeRefinement::middle(const Nodes& ends)
{
    const auto [entry, isNew] = m_middle.emplace(keyOfAny(ends), NodeId{static_cast<int>(m_position.size())});
    if (isNew)
    {
        Eigen::Vector3d sum = Eigen::Vector3d::Zero();
        for (const NodeId n : ends)
            sum += m_position[at(toInt(n))];
        m_position.emplace_back(sum / static_cast<double>(ends.size()));
    }
    return entry->second;
}

std::vector<VolumeRefinement::Nodes> VolumeRefinement::facesOf(const Piece& piece)
{
    std::vector<Nodes> faces;
    for (const std::vector<int>& corners : VolumeMesh::facesOfShape(piece.nodes.size()))
    {
        Nodes& face = faces.emplace_back();
        for (const int k : corners)
            face.push_back(piece.nodes[at(k)]);
    }
    return faces;
}

std::vector<VolumeRefinement::Nodes> VolumeRefinement::partsOf(const Nodes& face) const
{
    const std::size_t count = face.size();
    Nodes             half;  // half[k] follows face[k]
    for (std::size_t k = 0; k < count; ++k)
        if (half.push_back(findMiddle({face[k], face[(k + 1) % count]})); half.back() == NONE)
            return {};
    const NodeId centre = count == 4 ? findMiddle(face) : NONE;
    if (count == 4 && centre == NONE)
        return {};
    std::vector<Nodes> parts;
    for (std::size_t k = 0; k < count; ++k)
    {
        parts.push_back({face[k], half[k]});
        if (count == 4)
            parts.back().push_back(centre);
        parts.back().push_back(half[(k + count - 1) % count]);
    }
    if (count == 3)
        parts.push_back(half);
    return parts;
}

std::vector<VolumeRefinement::Nodes> VolumeRefinement::childrenOf(const Nodes& c)
{
    const auto half = [&](std::size_t a, std::size_t b) { return middle({c[a], c[b]}); };
    switch (c.size())
    {
        case 4:
        {
            const NodeId m01 = half(0, 1), m02 = half(0, 2), m03 = half(0, 3);
            const NodeId m12 = half(1, 2), m13 = half(1, 3), m23 = half(2, 3);
            std::vector<Nodes> parts{{c[0], m01, m02, m03}, {m01, c[1], m12, m13}, {m02, m12, c[2], m23},
                                     {m03, m13, m23, c[3]}};
            // The two ends of each diagonal of the octahedron, and the ring around it.
            const std::array<std::array<NodeId, 6>, 3> cuts{{{m01, m23, m02, m03, m13, m12},
                                                             {m02, m13, m01, m12, m23, m03},
                                                             {m03, m12, m01, m13, m23, m02}}};
            const auto& cut = *std::ranges::min_element(cuts, {}, [&](const std::array<NodeId, 6>& d) {
                return (m_position[at(toInt(d[0]))] - m_position[at(toInt(d[1]))]).norm();
            });
            for (std::size_t k = 0; k < 4; ++k)
                parts.push_back({cut[0], cut[1], cut[2 + k], cut[2 + (k + 1) % 4]});
            return parts;
        }
        case 5:
        {
            const NodeId       centre = middle({c[0], c[1], c[2], c[3]});
            Nodes              side, up;
            std::vector<Nodes> parts;
            for (std::size_t k = 0; k < 4; ++k)
            {
                side.push_back(half(k, (k + 1) % 4));
                up.push_back(half(k, 4));
            }
            for (std::size_t k = 0; k < 4; ++k)
            {
                parts.push_back({c[k], side[k], centre, side[(k + 3) % 4], up[k]});
                parts.push_back({side[k], centre, up[k], up[(k + 1) % 4]});
            }
            parts.push_back({up[0], up[1], up[2], up[3], c[4]});
            parts.push_back({up[3], up[2], up[1], up[0], centre});
            return parts;
        }
        case 6:
        {
            // Three layers of nodes: corners, then the middles behind them.
            std::array<Nodes, 3> layer;
            for (std::size_t k = 0; k < 3; ++k)
            {
                layer[0].push_back(c[k]);
                layer[1].push_back(half(k, k + 3));
                layer[2].push_back(c[k + 3]);
            }
            for (std::size_t k = 0; k < 3; ++k)
            {
                const std::size_t next = (k + 1) % 3;
                layer[0].push_back(half(k, next));
                layer[1].push_back(middle({c[k], c[next], c[next + 3], c[k + 3]}));
                layer[2].push_back(half(k + 3, next + 3));
            }
            constexpr std::array<std::array<std::size_t, 3>, 4> TRIANGLES{{{0, 3, 5}, {3, 1, 4}, {5, 4, 2}, {3, 4, 5}}};
            std::vector<Nodes> parts;
            for (std::size_t k = 0; k < 2; ++k)
                for (const auto& [i, j, l] : TRIANGLES)
                    parts.push_back({layer[k][i], layer[k][j], layer[k][l], layer[k + 1][i], layer[k + 1][j],
                                     layer[k + 1][l]});
            return parts;
        }
        default:
        {
            // Nodes on a grid of 3 x 3 x 3, each in the middle of 1, 2, 4 or 8 corners.
            constexpr std::array<std::array<int, 3>, 8> CORNER{
                {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}, {0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1}}};
            std::array<NodeId, 27> grid{};
            for (int n = 0; n < 27; ++n)
            {
                const std::array<int, 3> place{n % 3, n / 3 % 3, n / 9};
                Nodes                    around;
                for (std::size_t k = 0; k < 8; ++k)
                    if (std::ranges::all_of(std::array<std::size_t, 3>{0, 1, 2}, [&](std::size_t i) {
                            return place[i] == 1 || place[i] == 2 * CORNER[k][i];
                        }))
                        around.push_back(c[k]);
                if (around.size() == 8)
                {
                    Eigen::Vector3d sum = Eigen::Vector3d::Zero();
                    for (const NodeId corner : around)
                        sum += m_position[at(toInt(corner))];
                    grid[at(n)] = NodeId{static_cast<int>(m_position.size())};
                    m_position.emplace_back(sum / 8.0);
                }
                else
                    grid[at(n)] = around.size() == 1 ? around.front() : middle(around);
            }
            std::vector<Nodes> parts;
            for (const auto& [x, y, z] : CORNER)
            {
                Nodes& part = parts.emplace_back();
                for (const auto& [i, j, k] : CORNER)
                    part.push_back(grid[at(x + i + 3 * (y + j) + 9 * (z + k))]);
            }
            return parts;
        }
    }
}

bool VolumeRefinement::isBroad(const Piece& piece, const Nodes& face) const
{
    if (piece.nodes.size() < 6)
        return false;
    Eigen::Vector3d here = Eigen::Vector3d::Zero(), there = here, area = here;
    for (const NodeId n : piece.nodes)
        (std::ranges::find(face, n) != face.end() ? here : there) += m_position[at(toInt(n))];
    here /= static_cast<double>(face.size());
    there /= static_cast<double>(piece.nodes.size() - face.size());
    for (std::size_t k = 0; k < face.size(); ++k)
        area += 0.5 * (m_position[at(toInt(face[k]))] - here)
                          .cross(m_position[at(toInt(face[(k + 1) % face.size()]))] - here);
    const double size = area.norm();
    return STRETCHED * std::abs((there - here).dot(area)) < size * std::sqrt(size);
}

int VolumeRefinement::depth(const Nodes& face) const
{
    int deepest = 0;
    for (const Nodes& part : partsOf(face))
    {
        const int below = depth(part);
        if (below > 0 || m_present.contains(VolumeMesh::keyOf(part)))
            deepest = std::max(deepest, 1 + below);
    }
    return deepest;
}

void VolumeRefinement::split(int piece)
{
    m_pieces[at(piece)].used = false;
    if (m_pieces[at(piece)].children.empty())
    {
        const std::vector<Nodes> faces = facesOf(m_pieces[at(piece)]);
        for (Nodes& nodes : childrenOf(Nodes(m_pieces[at(piece)].nodes)))
        {
            Piece child;
            child.nodes  = std::move(nodes);
            child.parent = piece;
            child.level  = m_pieces[at(piece)].level + 1;
            m_pieces[at(piece)].children.push_back(static_cast<int>(m_pieces.size()));
            m_pieces.push_back(std::move(child));
        }
        for (const Nodes& face : faces)
            if (const auto patch = m_patch.find(VolumeMesh::keyOf(face)); patch != m_patch.end())
            {
                const int index = patch->second;  // the map may grow
                for (const Nodes& part : partsOf(face))
                    m_patch.emplace(VolumeMesh::keyOf(part), index);
            }
    }
    // Known at once: balance() asks for them before it looks for all faces again.
    for (const int child : m_pieces[at(piece)].children)
    {
        m_pieces[at(child)].used = true;
        for (const Nodes& face : facesOf(m_pieces[at(child)]))
            m_present.insert(VolumeMesh::keyOf(face));
    }
}

void VolumeRefinement::findFaces()
{
    m_present.clear();
    for (const Piece& piece : m_pieces)
        if (piece.used)
            for (const Nodes& face : facesOf(piece))
                m_present.insert(VolumeMesh::keyOf(face));
}

void VolumeRefinement::balance()
{
    for (bool changed = true; changed;)
    {
        changed = false;
        findFaces();
        const int count = static_cast<int>(m_pieces.size());
        for (int k = 0; k < count; ++k)
        {
            if (!m_pieces[at(k)].used)
                continue;
            for (const Nodes& face : facesOf(m_pieces[at(k)]))
                if (const int times = depth(face); times > 1 || (times == 1 && isBroad(m_pieces[at(k)], face)))
                {
                    split(k);
                    changed = true;
                    break;
                }
        }
    }
}

std::vector<std::vector<CellId>> VolumeRefinement::change(std::span<const CellChange> wanted)
{
    if (wanted.size() != m_cells.size())
        throw std::invalid_argument("VolumeRefinement: one wish per cell is needed");
    std::unordered_map<int, CellId> before;
    std::vector<int>                votes(m_pieces.size(), 0);
    for (std::size_t c = 0; c < m_cells.size(); ++c)
    {
        before.emplace(m_cells[c], CellId{static_cast<int>(c)});
        if (const int parent = m_pieces[at(m_cells[c])].parent; parent >= 0 && wanted[c] == CellChange::COARSEN)
            ++votes[at(parent)];
    }
    for (std::size_t p = 0; p < votes.size(); ++p)
        if (votes[p] > 0 && votes[p] == static_cast<int>(m_pieces[p].children.size()))
        {
            m_pieces[p].used = true;
            for (const int child : m_pieces[p].children)
                m_pieces[at(child)].used = false;
        }
    const std::vector<int> cells = m_cells;
    for (std::size_t c = 0; c < cells.size(); ++c)
        if (wanted[c] == CellChange::REFINE && m_pieces[at(cells[c])].level < m_deepest)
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
                below.insert(below.end(), m_pieces[at(piece)].children.begin(), m_pieces[at(piece)].children.end());
        }
    }
    return origin;
}

void VolumeRefinement::build()
{
    findFaces();
    // Parts of a cell stay next to each other, as the solver works faster when neighbours have close numbers.
    m_cells.clear();
    std::vector<int> open;
    for (int root = m_roots - 1; root >= 0; --root)
        open.push_back(root);
    while (!open.empty())
    {
        const int piece = open.back();
        open.pop_back();
        if (m_pieces[at(piece)].used)
            m_cells.push_back(piece);
        else
            open.insert(open.end(), m_pieces[at(piece)].children.rbegin(), m_pieces[at(piece)].children.rend());
    }

    m_mesh = VolumeMesh();
    std::vector<NodeId> number(m_position.size(), NONE);
    std::vector<bool>   isCorner(m_position.size(), false);
    for (const int piece : m_cells)
        for (const NodeId n : m_pieces[at(piece)].nodes)
            isCorner[at(toInt(n))] = true;
    for (std::size_t n = 0; n < m_position.size(); ++n)
        if (isCorner[n])
            number[n] = m_mesh.addNode(m_position[n]);
    const auto renumbered = [&](Nodes nodes) {
        for (NodeId& n : nodes)
            n = number[at(toInt(n))];
        return nodes;
    };
    for (const std::string& name : m_patchNames)
        (void)m_mesh.addPatch(name);
    std::map<Key, int>       patches;
    VolumeMesh::DividedFaces divided;
    for (const int piece : m_cells)
    {
        (void)m_mesh.addCell(renumbered(m_pieces[at(piece)].nodes));
        for (const Nodes& face : facesOf(m_pieces[at(piece)]))
        {
            if (const auto patch = m_patch.find(VolumeMesh::keyOf(face)); patch != m_patch.end())
                patches.emplace(VolumeMesh::keyOf(renumbered(face)), patch->second);
            if (depth(face) == 0)
                continue;
            std::vector<Nodes>& parts = divided[VolumeMesh::keyOf(renumbered(face))];
            for (const Nodes& part : partsOf(face))
                parts.push_back(renumbered(part));
        }
    }
    m_mesh.buildConnectivity(patches, {}, m_passages, divided);
}
