#include "mesh/VolumeMesh.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace
{
std::size_t at(int index) { return static_cast<std::size_t>(index); }

using Corners = std::vector<int>;

}  // namespace

/// Node order: Gmsh reference manual, "Node ordering".
const std::vector<std::vector<int>>& VolumeMesh::facesOfShape(std::size_t numNodes)
{
    static const std::vector<Corners> tetrahedron{{0, 2, 1}, {0, 1, 3}, {1, 2, 3}, {0, 3, 2}};
    static const std::vector<Corners> pyramid{
        {0, 3, 2, 1}, {0, 1, 4}, {1, 2, 4}, {2, 3, 4}, {3, 0, 4}};
    static const std::vector<Corners> prism{
        {0, 2, 1}, {3, 4, 5}, {0, 1, 4, 3}, {1, 2, 5, 4}, {2, 0, 3, 5}};
    static const std::vector<Corners> hexahedron{{0, 3, 2, 1}, {4, 5, 6, 7}, {0, 1, 5, 4},
                                                 {1, 2, 6, 5}, {2, 3, 7, 6}, {3, 0, 4, 7}};
    switch (numNodes)
    {
        case 4: return tetrahedron;
        case 5: return pyramid;
        case 6: return prism;
        case 8: return hexahedron;
        default:
            throw std::invalid_argument("VolumeMesh: a cell must have 4, 5, 6 or 8 nodes");
    }
}

VolumeMesh::FaceKey VolumeMesh::keyOf(std::span<const NodeId> nodes)
{
    if (nodes.size() != 3 && nodes.size() != 4)
        throw std::invalid_argument("VolumeMesh: a face must have 3 or 4 nodes");
    FaceKey key{-1, -1, -1, -1};
    std::transform(nodes.begin(), nodes.end(), key.begin(), [](NodeId n) { return toInt(n); });
    std::sort(key.begin(), key.begin() + static_cast<std::ptrdiff_t>(nodes.size()));
    return key;
}

int VolumeMesh::numNodes() const { return static_cast<int>(m_nodes.size()); }
int VolumeMesh::numFaces() const { return static_cast<int>(m_faces.size()); }
int VolumeMesh::numCells() const { return static_cast<int>(m_cells.size()); }
int VolumeMesh::numInteriorFaces() const { return m_numInteriorFaces; }
int VolumeMesh::numPatches() const { return static_cast<int>(m_patchNames.size()); }

const Eigen::Vector3d& VolumeMesh::position(NodeId id) const { return m_nodes[at(toInt(id))]; }
const VolumeFace&      VolumeMesh::face(FaceId id) const { return m_faces[at(toInt(id))]; }
const VolumeCell&      VolumeMesh::cell(CellId id) const { return m_cells[at(toInt(id))]; }

bool VolumeMesh::isBoundaryFace(FaceId id) const { return toInt(face(id).neighbour) < 0; }

const std::string& VolumeMesh::patchName(int patchIndex) const
{
    return m_patchNames[at(patchIndex)];
}

const std::vector<FaceId>& VolumeMesh::patchFaces(int patchIndex) const
{
    return m_patchFaces[at(patchIndex)];
}

const std::vector<FaceId>& VolumeMesh::patchFaces(const std::string& name) const
{
    const auto it = m_patchIndex.find(name);
    if (it == m_patchIndex.end())
        throw std::out_of_range("VolumeMesh: unknown patch '" + name + "'");
    return patchFaces(it->second);
}

NodeId VolumeMesh::addNode(const Eigen::Vector3d& position)
{
    m_nodes.push_back(position);
    return NodeId{numNodes() - 1};
}

CellId VolumeMesh::addCell(std::span<const NodeId> nodes)
{
    (void)facesOfShape(nodes.size());  // rejects other shapes
    m_cells.push_back({{nodes.begin(), nodes.end()}, {}, Eigen::Vector3d::Zero(), 0.0});
    return CellId{numCells() - 1};
}

int VolumeMesh::addPatch(const std::string& name)
{
    const auto [it, isNew] = m_patchIndex.emplace(name, numPatches());
    if (isNew)
    {
        m_patchNames.push_back(name);
        m_patchFaces.emplace_back();
    }
    return it->second;
}

void VolumeMesh::computeFace(VolumeFace& face) const
{
    Eigen::Vector3d middle = Eigen::Vector3d::Zero();
    for (NodeId n : face.nodes)
        middle += position(n);
    middle /= static_cast<double>(face.nodes.size());

    Eigen::Vector3d              total = Eigen::Vector3d::Zero();
    std::array<Eigen::Vector3d, 4> triangle, centre;
    for (std::size_t k = 0; k < face.nodes.size(); ++k)
    {
        const Eigen::Vector3d a = position(face.nodes[k]) - middle;
        const Eigen::Vector3d b = position(face.nodes[(k + 1) % face.nodes.size()]) - middle;
        triangle[k]             = 0.5 * a.cross(b);
        centre[k]               = (a + b) / 3.0;
        total += triangle[k];
    }
    face.area = total.norm();
    if (!(face.area > 0.0))
        throw std::runtime_error("VolumeMesh: a face has no area");
    face.normal           = total / face.area;
    Eigen::Vector3d shift = Eigen::Vector3d::Zero();
    for (std::size_t k = 0; k < face.nodes.size(); ++k)
        shift += triangle[k].dot(face.normal) * centre[k];
    face.centre = middle + shift / face.area;
}

void VolumeMesh::computeCell(VolumeCell& cell, int index, std::span<const std::vector<NodeId>> faces) const
{
    // Tetrahedra from a point inside to the triangles of every face.
    const Eigen::Vector3d inside = [&] {
        Eigen::Vector3d sum = Eigen::Vector3d::Zero();
        for (NodeId n : cell.nodes)
            sum += position(n);
        return Eigen::Vector3d(sum / static_cast<double>(cell.nodes.size()));
    }();
    double          volume = 0.0;
    Eigen::Vector3d moment = Eigen::Vector3d::Zero();
    for (const std::vector<NodeId>& corners : faces)
    {
        const auto corner = [&](std::size_t k) -> Eigen::Vector3d {
            return position(corners[k % corners.size()]) - inside;
        };
        Eigen::Vector3d middle = Eigen::Vector3d::Zero();
        for (std::size_t k = 0; k < corners.size(); ++k)
            middle += corner(k);
        middle /= static_cast<double>(corners.size());
        for (std::size_t k = 0; k < corners.size(); ++k)
        {
            const Eigen::Vector3d a = corner(k), b = corner(k + 1);
            const double          part = (a - middle).cross(b - middle).dot(middle) / 6.0;
            volume += part;
            moment += part * (a + b + middle) / 4.0;
        }
    }
    if (volume == 0.0 || !std::isfinite(volume))
        throw std::runtime_error("VolumeMesh: cell " + std::to_string(index) + " has no volume");
    cell.volume = volume;  // negative for a mirrored cell, until its faces are turned
    cell.centre = inside + moment / volume;
}

std::optional<Eigen::Vector3d> VolumeMesh::passage(int patchIndex) const
{
    const auto found = m_passages.find(patchIndex);
    return found == m_passages.end() ? std::nullopt : std::optional(found->second);
}

void VolumeMesh::splitNodes(std::vector<VolumeFace>& faces, const std::set<int>& sheets)
{
    std::set<int> onSheet;
    for (const VolumeFace& face : faces)
        if (toInt(face.neighbour) < 0 && sheets.contains(face.patchId))
            for (const NodeId n : face.nodes)
                onSheet.insert(toInt(n));
    if (onSheet.empty())
        return;
    std::map<int, std::vector<int>> cellsAround;
    for (int c = 0; c < numCells(); ++c)
        for (const NodeId n : m_cells[at(c)].nodes)
            if (onSheet.contains(toInt(n)))
                cellsAround[toInt(n)].push_back(c);
    for (const auto& [n, around] : cellsAround)
    {
        // Cells belong together if one gets from one to the other through faces with this node.
        std::set<int> open(around.begin(), around.end());
        bool          first = true;
        while (!open.empty())
        {
            std::vector<int> group{*open.begin()};
            open.erase(open.begin());
            for (std::size_t k = 0; k < group.size(); ++k)
                for (const FaceId f : m_cells[at(group[k])].faces)
                {
                    const VolumeFace& face = faces[at(toInt(f))];
                    if (toInt(face.neighbour) < 0
                        || std::ranges::find(face.nodes, NodeId{n}) == face.nodes.end())
                        continue;
                    const int other = toInt(face.owner) == group[k] ? toInt(face.neighbour)
                                                                    : toInt(face.owner);
                    if (open.erase(other) > 0)
                        group.push_back(other);
                }
            if (std::exchange(first, false))
                continue;
            const NodeId copy = addNode(Eigen::Vector3d(position(NodeId{n})));
            for (const int c : group)
            {
                std::ranges::replace(m_cells[at(c)].nodes, NodeId{n}, copy);
                for (const FaceId f : m_cells[at(c)].faces)
                    std::ranges::replace(faces[at(toInt(f))].nodes, NodeId{n}, copy);
            }
        }
    }
}

void VolumeMesh::buildConnectivity(const std::map<FaceKey, int>&         patchOfFace,
                                   const std::set<int>&                  sheets,
                                   const std::map<int, Eigen::Vector3d>& passages,
                                   const DividedFaces&                   divided)
{
    m_passages = passages;
    std::vector<VolumeFace> found;
    std::map<FaceKey, int>  indexOf;
    for (int c = 0; c < numCells(); ++c)
    {
        VolumeCell& cell = m_cells[at(c)];
        std::vector<std::vector<NodeId>> outside;
        for (const Corners& corners : facesOfShape(cell.nodes.size()))
        {
            std::vector<NodeId> nodes;
            for (int k : corners)
                nodes.push_back(cell.nodes[at(k)]);
            if (const auto parts = divided.find(keyOf(nodes)); parts != divided.end())
                outside.insert(outside.end(), parts->second.begin(), parts->second.end());
            else
                outside.push_back(std::move(nodes));
        }
        computeCell(cell, c, outside);
        const bool mirrored = cell.volume < 0.0;
        cell.volume         = std::abs(cell.volume);
        cell.faces.clear();
        for (std::vector<NodeId>& nodes : outside)
        {
            if (mirrored)
                std::reverse(nodes.begin(), nodes.end());
            const FaceKey key          = keyOf(nodes);
            const auto [entry, isNew] = indexOf.emplace(key, static_cast<int>(found.size()));
            cell.faces.push_back(FaceId{entry->second});  // renumbered below
            if (isNew)
            {
                const auto patch = patchOfFace.find(key);
                found.push_back({std::move(nodes), CellId{c}, CellId{-1}, Eigen::Vector3d::Zero(),
                                 0.0, Eigen::Vector3d::Zero(),
                                 patch == patchOfFace.end() ? -1 : patch->second});
                continue;
            }
            VolumeFace& face = found[at(entry->second)];
            if (toInt(face.neighbour) >= 0)
                throw std::runtime_error("VolumeMesh: three cells share a face");
            if (sheets.contains(face.patchId))
            {
                const int patch     = face.patchId;
                cell.faces.back()   = FaceId{static_cast<int>(found.size())};
                found.push_back({std::move(nodes), CellId{c}, CellId{-1}, Eigen::Vector3d::Zero(),
                                 0.0, Eigen::Vector3d::Zero(), patch});
                continue;
            }
            face.neighbour = CellId{c};
            if (!passages.contains(face.patchId))
                face.patchId = -1;
        }
    }
    if (!sheets.empty())
        splitNodes(found, sheets);

    std::vector<int> order(found.size());
    for (std::size_t k = 0; k < order.size(); ++k)
        order[k] = static_cast<int>(k);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
        const VolumeFace &fa = found[at(a)], &fb = found[at(b)];
        const bool        ea = toInt(fa.neighbour) < 0, eb = toInt(fb.neighbour) < 0;
        return ea != eb ? eb : fa.patchId < fb.patchId;
    });

    std::vector<FaceId> newId(found.size());
    m_faces.clear();
    m_faces.reserve(found.size());
    m_numInteriorFaces = 0;
    m_patchFaces.assign(m_patchNames.size(), {});
    for (int old : order)
    {
        const FaceId id{numFaces()};
        newId[at(old)] = id;
        m_faces.push_back(std::move(found[at(old)]));
        VolumeFace& face = m_faces.back();
        computeFace(face);
        if (toInt(face.neighbour) >= 0)
            ++m_numInteriorFaces;
        else if (face.patchId >= 0 && face.patchId < numPatches())
            m_patchFaces[at(face.patchId)].push_back(id);
    }
    for (VolumeCell& cell : m_cells)
        for (FaceId& f : cell.faces)
            f = newId[at(toInt(f))];
}
