#pragma once

#include "mesh/UnstructuredMesh.hpp"

#include <Eigen/Dense>
#include <array>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

/** @brief A face of a 3D mesh: a triangle or a quadrilateral. */
struct VolumeFace
{
    std::vector<NodeId> nodes;      ///< In order around the face, outwards from the owner.
    CellId              owner;
    CellId              neighbour;  ///< CellId{-1} on a boundary.
    Eigen::Vector3d     normal;     ///< Unit normal, out of the owner.
    double              area;       ///< [m²]
    Eigen::Vector3d     centre;
    int                 patchId;    ///< −1 inside, or without a patch; faces that were asked to
                                    ///< let the flow through keep theirs.
};

/** @brief A cell of a 3D mesh; the number of nodes gives its shape. */
struct VolumeCell
{
    std::vector<NodeId> nodes;  ///< In the order of Gmsh.
    std::vector<FaceId> faces;
    Eigen::Vector3d     centre;
    double              volume;  ///< [m³]
};

/**
 * @brief Unstructured 3D mesh of tetrahedra, pyramids, prisms and hexahedra.
 *
 * The counterpart of UnstructuredMesh, with the same way of asking for nodes, faces, cells and
 * patches. Interior faces come before boundary faces, which are sorted by patch. A face with
 * four corners need not be flat: it is split into triangles around the mean of its corners,
 * the same way for both cells, so that cells fill the domain without gaps (Ferziger, Perić &
 * Street 2020, sec. 9.6.4).
 *
 * Add nodes, cells and patches, then call buildConnectivity().
 */
class VolumeMesh
{
public:
    /// Sorted nodes of a face; the last is −1 for a triangle.
    using FaceKey = std::array<int, 4>;

    /**
     * @brief Key of the face with these nodes, in any order.
     * @throws std::invalid_argument unless there are 3 or 4 nodes.
     */
    [[nodiscard]] static FaceKey keyOf(std::span<const NodeId> nodes);
    /// Faces that are divided into smaller ones, each as its nodes, in the direction of the cell with the whole face.
    using DividedFaces = std::map<FaceKey, std::vector<std::vector<NodeId>>>;
    /**
     * @brief Faces of a cell shape as positions in its node list, seen from outside.
     * @throws std::invalid_argument unless there are 4, 5, 6 or 8 nodes.
     */
    [[nodiscard]] static const std::vector<std::vector<int>>& facesOfShape(std::size_t numNodes);

    /** @brief Total number of nodes. */
    [[nodiscard]] int numNodes() const;
    /** @brief Total number of faces. */
    [[nodiscard]] int numFaces() const;
    /** @brief Total number of cells. */
    [[nodiscard]] int numCells() const;
    /** @brief Number of faces between two cells; these come first. */
    [[nodiscard]] int numInteriorFaces() const;
    /** @brief Number of patches. */
    [[nodiscard]] int numPatches() const;

    /** @brief Position of a node [m]. */
    [[nodiscard]] const Eigen::Vector3d& position(NodeId id) const;
    /** @brief A face. */
    [[nodiscard]] const VolumeFace& face(FaceId id) const;
    /** @brief A cell. */
    [[nodiscard]] const VolumeCell& cell(CellId id) const;
    /** @brief True for a face without a neighbour. */
    [[nodiscard]] bool isBoundaryFace(FaceId id) const;

    /** @brief Name of a patch. */
    [[nodiscard]] const std::string& patchName(int patchIndex) const;
    /** @brief Faces of a patch. */
    [[nodiscard]] const std::vector<FaceId>& patchFaces(int patchIndex) const;
    /**
     * @brief Faces of a patch.
     * @throws std::out_of_range for an unknown name.
     */
    [[nodiscard]] const std::vector<FaceId>& patchFaces(const std::string& name) const;

    /** @brief Adds a node and returns its ID. */
    NodeId addNode(const Eigen::Vector3d& position);

    /**
     * @brief Adds a cell: 4 nodes for a tetrahedron, 5 pyramid, 6 prism, 8 hexahedron.
     * @param nodes In the order of Gmsh; a mirrored cell is accepted.
     * @throws std::invalid_argument for another number of nodes.
     */
    CellId addCell(std::span<const NodeId> nodes);

    /** @brief Registers a patch, or finds the one with this name; returns its index. */
    int addPatch(const std::string& name);

    /**
     * @brief Finds the faces and computes the geometry of faces and cells.
     *
     * Faces inside the fluid can be in a patch too. In a patch of `sheets` they become walls
     * without thickness: each turns into two boundary faces, one per side, and the nodes between
     * them are doubled, so that no cell has a node in common with one across the sheet. In any
     * other patch they stay ordinary faces.
     *
     * @param patchOfFace Patch index of the boundary faces.
     * @param sheets      Patches that divide the fluid.
     * @param passages    Patches that keep their faces inside the fluid as those of a patch, see
     *                    passage(), and the direction in which the flow goes through them.
     * @param divided     Faces that a cell has in common with several smaller cells. It gets a face for each.
     * @throws std::runtime_error if three cells share a face, or a cell has no volume.
     */
    void buildConnectivity(const std::map<FaceKey, int>&         patchOfFace,
                           const std::set<int>&                  sheets   = {},
                           const std::map<int, Eigen::Vector3d>& passages = {},
                           const DividedFaces&                   divided  = {});

    /** @brief Unit vector through a patch inside the fluid; nothing for any other patch. */
    [[nodiscard]] std::optional<Eigen::Vector3d> passage(int patchIndex) const;

private:
    /// Doubles the nodes of faces of `sheets` for the cells that only meet across them.
    void splitNodes(std::vector<VolumeFace>& faces, const std::set<int>& sheets);
    void computeFace(VolumeFace& face) const;
    /// @param faces Nodes of its faces, seen from outside.
    void computeCell(VolumeCell& cell, int index, std::span<const std::vector<NodeId>> faces) const;

    std::vector<Eigen::Vector3d>         m_nodes;
    std::vector<VolumeFace>              m_faces;
    std::vector<VolumeCell>              m_cells;
    std::vector<std::string>             m_patchNames;
    std::vector<std::vector<FaceId>>     m_patchFaces;
    std::unordered_map<std::string, int> m_patchIndex;
    std::map<int, Eigen::Vector3d>       m_passages;
    int                                  m_numInteriorFaces{0};
};
