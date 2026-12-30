#pragma once

#include "mesh/UnstructuredMesh.hpp"

#include <array>
#include <map>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

/** @brief What a cell of a mesh is to become. */
enum class CellChange
{
    KEEP,
    REFINE,
    COARSEN
};

/**
 * @brief A mesh whose cells can be split, and put together again.
 *
 * A triangle becomes four, and a quadrilateral too. A stretched quadrilateral, as in the layers at a
 * wall, becomes two that are half as long and just as thick. Where a split cell meets one that is not,
 * the neighbour gets a corner in the middle of its side (a hanging node), which a finite volume
 * method takes as a polygon.
 *
 * Neighbours are split too where a side would otherwise get more than one such corner, or where the
 * long side of a stretched cell would get one: the line between the centres would then run along the
 * side instead of across it. So a layer is always split through its whole thickness.
 *
 * New nodes at a boundary lie on a curve through the nodes of the given mesh, not on the straight sides
 * between them, so a circle becomes rounder. The curvature of a side is the smaller one of those at its two
 * ends, which keeps straight sides straight right up to where a curve begins. The layers at a wall bend
 * with it.
 */
class MeshRefinement
{
public:
    /// Where a boundary turns by more than this [rad] it has a corner. 30 degrees.
    static constexpr double CORNER = 0.5236;
    /// A quadrilateral is stretched when it is more than this many times as long as wide.
    static constexpr double STRETCHED = 3.0;

    /**
     * @brief Starts from a mesh.
     * @param mesh    Cells with more than four corners are never split.
     * @param deepest How often a cell of @p mesh can be split.
     * @throws std::invalid_argument if @p deepest is negative.
     */
    MeshRefinement(const UnstructuredMesh& mesh, int deepest);

    /** @brief The mesh as it is now. */
    [[nodiscard]] const UnstructuredMesh& mesh() const { return m_mesh; }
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
    using Edge = std::pair<int, int>;

    /// A cell that is in the mesh, or was before it was split.
    struct Piece
    {
        std::vector<int> corners;
        int              parent{-1};
        int              level{0};
        std::vector<int> children;     ///< Empty until it is split for the first time.
        bool             used{false};  ///< In the present mesh.
    };

    [[nodiscard]] static Edge edge(int a, int b);
    [[nodiscard]] double      length(int a, int b) const;
    /// First corner of a long side of a stretched quadrilateral, 0 or 1; -1 for all other cells.
    [[nodiscard]] int longSide(const Piece& piece) const;
    /// Finds how far the middles of the boundary sides, and of the layers on them, lie off the sides.
    void bend(const UnstructuredMesh& mesh);
    /// Node in the middle of a side.
    [[nodiscard]] int middle(int a, int b);
    void              split(int piece);
    /// Splits cells until no side has more corners in it than allowed.
    void balance();
    /// How often the side a-b is halved, by nodes that are the corner of a cell.
    [[nodiscard]] int  halvings(int a, int b) const;
    void               addCorners(int a, int b, std::vector<NodeId>& corners,
                                  const std::vector<int>& number) const;
    void               countCorners();
    void               build();

    int                                     m_deepest;
    std::vector<Eigen::Vector2d>            m_position;
    std::vector<Piece>                      m_pieces;
    std::unordered_map<Edge, int, PairHash> m_middle;
    std::unordered_map<Edge, int, PairHash> m_patch;    ///< Of boundary sides.
    /// From the middle of a side to the curve; no entry for straight ones.
    std::unordered_map<Edge, Eigen::Vector2d, PairHash> m_bulge;
    std::map<int, Eigen::Vector2d>          m_passages;  ///< Patches inside the fluid.
    std::vector<bool>                       m_isCorner;  ///< Per node, of a cell in the mesh.
    std::vector<int>                        m_cells;     ///< Piece per cell of the present mesh.
    std::vector<std::string>                m_patchNames;
    UnstructuredMesh                        m_mesh;
};
