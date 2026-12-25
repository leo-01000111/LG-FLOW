#include "io/GmshReader.hpp"

#include <algorithm>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

// Gmsh .msh format v2 reader.
// Reference: http://gmsh.info/doc/texinfo/gmsh.html#MSH-file-format-version-2

namespace
{
template <typename Mesh>
constexpr const char* DIMENSIONS = "2D";
template <>
constexpr const char* DIMENSIONS<VolumeMesh> = "3D";

NodeId addNode(UnstructuredMesh& mesh, double x, double y, double /*z*/)
{
    return mesh.addNode({Eigen::Vector2d(x, y)});
}

NodeId addNode(VolumeMesh& mesh, double x, double y, double z)
{
    return mesh.addNode(Eigen::Vector3d(x, y, z));
}

/// Dimensions and number of nodes of an element type.
std::pair<int, std::size_t> shapeOf(int elementType)
{
    switch (elementType)
    {
        case 15: return {0, 1};  // point
        case 1:  return {1, 2};  // line
        case 2:  return {2, 3};  // triangle
        case 3:  return {2, 4};  // quadrilateral
        case 4:  return {3, 4};  // tetrahedron
        case 5:  return {3, 8};  // hexahedron
        case 6:  return {3, 6};  // prism
        case 7:  return {3, 5};  // pyramid
        default:
            throw std::runtime_error("GmshReader: unsupported element type "
                                     + std::to_string(elementType)
                                     + " (only first-order elements are supported)");
    }
}

std::pair<int, int> keyOf(const UnstructuredMesh& /*mesh*/, const std::vector<NodeId>& nodes)
{
    return std::minmax(toInt(nodes[0]), toInt(nodes[1]));
}

VolumeMesh::FaceKey keyOf(const VolumeMesh& /*mesh*/, const std::vector<NodeId>& nodes)
{
    return VolumeMesh::keyOf(nodes);
}
}  // namespace

template <typename Mesh, typename FaceMap>
void GmshReader::readInto(const std::string& filepath, Mesh& mesh)
{
    std::ifstream in(filepath);
    if (!in.is_open())
        throw std::runtime_error("GmshReader::read: cannot open file '" + filepath + "'");

    std::unordered_map<int, std::pair<int, std::string>> physGroups;
    std::unordered_map<int, NodeId>                      gmshIdToNode;
    FaceMap                                              patchOfFace;

    std::string line;
    while (std::getline(in, line))
    {
        if (line == "$MeshFormat")
            parseFormat(in);
        else if (line == "$PhysicalNames")
            physGroups = parsePhysicalNames(in);
        else if (line == "$Nodes")
            parseNodes(in, mesh, gmshIdToNode);
        else if (line == "$Elements")
            parseElements(in, mesh, physGroups, gmshIdToNode, patchOfFace);
    }

    if (mesh.numCells() == 0)
        throw std::runtime_error("GmshReader::read: no " + std::string(DIMENSIONS<Mesh>)
                                 + " elements found in '" + filepath + "'");

    mesh.buildConnectivity(patchOfFace);
}

void GmshReader::read(const std::string& filepath, UnstructuredMesh& mesh)
{
    readInto<UnstructuredMesh, std::unordered_map<std::pair<int, int>, int, PairHash>>(filepath,
                                                                                       mesh);
}

void GmshReader::read(const std::string& filepath, VolumeMesh& mesh)
{
    readInto<VolumeMesh, std::map<VolumeMesh::FaceKey, int>>(filepath, mesh);
}

void GmshReader::parseFormat(std::istream& in)
{
    std::string line;
    if (!std::getline(in, line))
        throw std::runtime_error("GmshReader: unexpected EOF reading MeshFormat");

    std::istringstream ss(line);
    double version{};
    int fileType{};
    int dataSize{};
    if (!(ss >> version >> fileType >> dataSize))
        throw std::runtime_error("GmshReader: malformed MeshFormat line: '" + line + "'");

    if (version < 2.0 || version >= 3.0)
        throw std::runtime_error(
            "GmshReader: unsupported Gmsh format version "
            + std::to_string(version) + " (expected 2.x)");

    if (fileType != 0)
        throw std::runtime_error(
            "GmshReader: binary Gmsh files are not supported (file-type=" +
            std::to_string(fileType) + "); use ASCII format");
}

std::unordered_map<int, std::pair<int, std::string>>
GmshReader::parsePhysicalNames(std::istream& in)
{
    std::unordered_map<int, std::pair<int, std::string>> groups;

    std::string line;
    if (!std::getline(in, line))
        throw std::runtime_error("GmshReader: unexpected EOF reading PhysicalNames count");

    std::istringstream countSS(line);
    int count{};
    if (!(countSS >> count))
        throw std::runtime_error("GmshReader: bad PhysicalNames count line: '" + line + "'");

    for (int i = 0; i < count; ++i)
    {
        if (!std::getline(in, line))
            throw std::runtime_error("GmshReader: unexpected EOF in PhysicalNames");

        std::istringstream ss(line);
        int  dim{};
        int  tag{};
        std::string name;
        if (!(ss >> dim >> tag))
            throw std::runtime_error("GmshReader: bad PhysicalNames entry: '" + line + "'");

        // Name is quoted; read the rest of the line and strip quotes.
        if (std::getline(ss >> std::ws, name))
        {
            if (!name.empty() && name.front() == '"')
                name.erase(name.begin());
            if (!name.empty() && name.back() == '"')
                name.pop_back();
        }

        groups[tag] = {dim, name};
    }

    return groups;
}

template <typename Mesh>
void GmshReader::parseNodes(std::istream&                     in,
                             Mesh&                             mesh,
                             std::unordered_map<int, NodeId>&  gmshIdToNode)
{
    std::string line;
    if (!std::getline(in, line))
        throw std::runtime_error("GmshReader: unexpected EOF reading Nodes count");

    std::istringstream countSS(line);
    int count{};
    if (!(countSS >> count))
        throw std::runtime_error("GmshReader: bad Nodes count line: '" + line + "'");

    gmshIdToNode.reserve(static_cast<std::size_t>(count));

    for (int i = 0; i < count; ++i)
    {
        if (!std::getline(in, line))
            throw std::runtime_error("GmshReader: unexpected EOF in Nodes");

        std::istringstream ss(line);
        int    gmshId{};
        double x{};
        double y{};
        double z{};

        if (!(ss >> gmshId >> x >> y >> z))
            throw std::runtime_error("GmshReader: bad node line: '" + line + "'");

        gmshIdToNode[gmshId] = addNode(mesh, x, y, z);
    }
}

template <typename Mesh, typename FaceMap>
void GmshReader::parseElements(
    std::istream&                                                in,
    Mesh&                                                       mesh,
    const std::unordered_map<int, std::pair<int, std::string>>& physGroups,
    std::unordered_map<int, NodeId>&                            gmshIdToNode,
    FaceMap&                                                    patchOfFace)
{
    constexpr int CELLS = std::is_same_v<Mesh, VolumeMesh> ? 3 : 2;

    std::string line;
    if (!std::getline(in, line))
        throw std::runtime_error("GmshReader: unexpected EOF reading Elements count");

    std::istringstream countSS(line);
    int count{};
    if (!(countSS >> count))
        throw std::runtime_error("GmshReader: bad Elements count line: '" + line + "'");

    for (int i = 0; i < count; ++i)
    {
        if (!std::getline(in, line))
            throw std::runtime_error("GmshReader: unexpected EOF in Elements");

        std::istringstream ss(line);
        int elemId{};
        int elemType{};
        int nTags{};

        if (!(ss >> elemId >> elemType >> nTags))
            throw std::runtime_error("GmshReader: bad element header: '" + line + "'");

        // Read tags; first tag is always the physical group ID.
        int physGroupTag = 0;
        for (int t = 0; t < nTags; ++t)
        {
            int tag{};
            if (!(ss >> tag))
                throw std::runtime_error("GmshReader: expected tag in element line: '" + line + "'");
            if (t == 0)
                physGroupTag = tag;
        }

        const auto [dimensions, numNodes] = shapeOf(elemType);
        if (dimensions > CELLS)
            throw std::runtime_error("GmshReader: a 3D element in a mesh that is read as 2D");
        if (dimensions < CELLS - 1)
            continue;  // points, and lines in 3D

        std::vector<NodeId> nodes;
        for (std::size_t k = 0; k < numNodes; ++k)
        {
            int id{};
            if (!(ss >> id))
                throw std::runtime_error("GmshReader: missing node ID in element line: '" + line
                                         + "'");
            nodes.push_back(gmshIdToNode.at(id));
        }
        if (dimensions == CELLS)
        {
            mesh.addCell(nodes);
            continue;
        }
        const auto group = physGroups.find(physGroupTag);
        if (group != physGroups.end() && group->second.first == dimensions)
            patchOfFace[keyOf(mesh, nodes)] = mesh.addPatch(group->second.second);
    }
}
