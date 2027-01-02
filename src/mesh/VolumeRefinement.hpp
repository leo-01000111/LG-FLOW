#pragma once

#include "mesh/CellChange.hpp"
#include "mesh/VolumeMesh.hpp"

#include <Eigen/Dense>
#include <map>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

/**
 * @brief A 3D mesh whose cells can be split, and put together again. The counterpart of MeshRefinement.
 *
 * A tetrahedron, prism or hexahedron becomes eight, of half the size in every direction, and a pyramid six pyramids
 * and four tetrahedra (Bey 1995, "Tetrahedral grid refinement", for the tetrahedra; the octahedron inside is cut
 * along its shortest diagonal). Where a split cell meets one that is not, the larger one has four faces there.
 *
 * Neighbours are split too where a face would otherwise be divided twice, or where the broad side of a thin cell
 * would be divided: the line between the centres would then run along the face instead of across it.
 *
 * New nodes lie in the middle of the straight edges, so a curved wall stays as coarse as it was.
 */
class VolumeRefinement
{
public:
    /// A cell is thin when it is more than this many times as wide as thick.
    static constexpr double STRETCHED = 3.0;

    /**
     * @brief Starts from a mesh.
     * @param deepest How often a cell of @p mesh can be split.
     * @throws std::invalid_argument if @p deepest is negative.
     */
    VolumeRefinement(const VolumeMesh& mesh, int deepest);

    /** @brief The mesh as it is now. */
    [[nodiscard]] const VolumeMesh& mesh() const { return m_mesh; }
    /** @brief How often a cell of the present mesh was split. */
    [[nodiscard]] int level(CellId cell) const;

    /**
     * @brief Splits and joins cells. Cells are only joined when all that came from one agree, and where
     *        their neighbours allow it.
     * @param wanted Per cell of the present mesh.
     * @return For every cell of the new mesh, the cells of the old one it consists of or lies in.
     * @throws std::invalid_argument if @p wanted has the wrong size.
     */
    [[nodiscard]] std::vector<std::vector<CellId>> change(std::span<const CellChange> wanted);

private:
    using Nodes = std::vector<NodeId>;
    using Key   = VolumeMesh::FaceKey;

    struct KeyHash
    {
        std::size_t operator()(const Key& key) const;
    };

    /// A cell that is in the mesh, or was before it was split.
    struct Piece
    {
        Nodes            nodes;
        int              parent{-1};
        int              level{0};
        std::vector<int> children;     ///< Empty until it is split for the first time.
        bool             used{false};  ///< In the present mesh.
    };

    /// Node in the middle of an edge or of a face with four corners; made if it is new.
    [[nodiscard]] NodeId middle(const Nodes& ends);
    /// The same, if it exists. Otherwise NodeId{-1}.
    [[nodiscard]] NodeId findMiddle(const Nodes& ends) const;
    /// The four parts of a face, in its direction; none if it was never divided.
    [[nodiscard]] std::vector<Nodes> partsOf(const Nodes& face) const;
    /// Nodes of the faces of a piece, seen from outside.
    [[nodiscard]] static std::vector<Nodes> facesOf(const Piece& piece);
    /// Cells that take the place of one.
    [[nodiscard]] std::vector<Nodes> childrenOf(const Nodes& nodes);
    /// True for the broad side of a thin prism or hexahedron.
    [[nodiscard]] bool isBroad(const Piece& piece, const Nodes& face) const;
    /// How often a face of a cell is divided by the cells on its other side.
    [[nodiscard]] int depth(const Nodes& face) const;
    void              split(int piece);
    /// Splits cells until no face is divided more than allowed.
    void balance();
    void findFaces();
    void build();

    int                                   m_deepest;
    int                                   m_roots{0};  ///< Cells of the given mesh; the first pieces.
    std::vector<Eigen::Vector3d>          m_position;
    std::vector<Piece>                    m_pieces;
    std::unordered_map<Key, NodeId, KeyHash> m_middle;
    std::unordered_map<Key, int, KeyHash> m_patch;     ///< Of faces, whole ones and parts.
    std::unordered_set<Key, KeyHash>      m_present;   ///< Faces of the cells in the mesh.
    std::map<int, Eigen::Vector3d>        m_passages;  ///< Patches inside the fluid.
    std::vector<int>                      m_cells;     ///< Piece per cell of the present mesh.
    std::vector<std::string>              m_patchNames;
    VolumeMesh                            m_mesh;
};
