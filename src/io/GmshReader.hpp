#pragma once

#include "mesh/UnstructuredMesh.hpp"
#include "mesh/VolumeMesh.hpp"

#include <istream>
#include <map>
#include <string>
#include <unordered_map>
#include <utility>

/**
 * @brief Reads Gmsh .msh format 2 (ASCII) files into a 2D or a 3D mesh.
 *
 * In 2D the cells are triangles and quadrilaterals, and named physical lines become patches.
 * In 3D they are tetrahedra, pyramids, prisms and hexahedra, and named physical surfaces
 * become patches. Points, and lines in 3D, are ignored.
 *
 * Usage:
 * @code
 *   UnstructuredMesh mesh;
 *   GmshReader reader;
 *   reader.read("channel.msh", mesh);
 * @endcode
 */
class GmshReader
{
public:
    GmshReader() = default;

    /**
     * @brief Reads a file into an empty mesh and builds its faces.
     * @param filepath Path to the .msh file.
     * @param mesh     Output mesh to populate.
     * @throws std::runtime_error on file-not-found, bad format, or unsupported version.
     */
    void read(const std::string& filepath, UnstructuredMesh& mesh);
    /** @brief The same for a 3D mesh. */
    void read(const std::string& filepath, VolumeMesh& mesh);

private:
    template <typename Mesh, typename FaceMap>
    static void readInto(const std::string& filepath, Mesh& mesh);

    /** @brief Validates the MeshFormat section; throws on non-v2 or binary format. */
    static void parseFormat(std::istream& in);

    /**
     * @brief Parses PhysicalNames section.
     * @return Map from Gmsh physical-group tag to {dimension, name}.
     */
    [[nodiscard]] static std::unordered_map<int, std::pair<int, std::string>>
    parsePhysicalNames(std::istream& in);

    /** @brief Adds the nodes; gmshIdToNode maps Gmsh's numbers to them. */
    template <typename Mesh>
    static void parseNodes(std::istream& in, Mesh& mesh,
                           std::unordered_map<int, NodeId>& gmshIdToNode);

    /** @brief Adds the cells, and the patches with the faces that belong to them. */
    template <typename Mesh, typename FaceMap>
    static void parseElements(
        std::istream& in, Mesh& mesh,
        const std::unordered_map<int, std::pair<int, std::string>>& physGroups,
        std::unordered_map<int, NodeId>& gmshIdToNode, FaceMap& patchOfFace);
};
