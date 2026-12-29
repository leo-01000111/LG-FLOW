#pragma once

#include "mesh/UnstructuredMesh.hpp"

#include <QLineF>
#include <QPolygonF>
#include <QString>

#include <array>
#include <vector>

/**
 * @brief What the app draws and measures of a 2D mesh file.
 *
 * The flow view starts at (0, 0), so all lengths here count from the lower left corner of the
 * rectangle around the mesh.
 */
class PlaneMesh
{
public:
    /** @brief A named part of the boundary. */
    struct Patch
    {
        QString             name;
        std::vector<QLineF> edges;
    };

    /** @brief Takes the outline, the patches and the edges of a mesh. */
    explicit PlaneMesh(const UnstructuredMesh& mesh);

    /** @brief Width of the rectangle around the mesh [m]. */
    [[nodiscard]] double lx() const;
    /** @brief Height of the rectangle around the mesh [m]. */
    [[nodiscard]] double ly() const;
    /** @brief Lower left corner of that rectangle in the coordinates of the mesh [m]. */
    [[nodiscard]] const Eigen::Vector2d& origin() const { return m_origin; }
    /** @brief Number of cells. */
    [[nodiscard]] int cells() const;
    /** @brief The patches that have edges. */
    [[nodiscard]] const std::vector<Patch>& patches() const;
    /** @brief The boundary as closed lines: the outside, and one for each hole. */
    [[nodiscard]] const std::vector<QPolygonF>& loops() const;
    /** @brief All edges of the cells. */
    [[nodiscard]] const std::vector<QLineF>& edges() const;

    /** @brief The cells with the sharpest corners, the worst one first; at most ten. */
    [[nodiscard]] const std::vector<QPolygonF>& worstCells() const;
    /** @brief The sharpest corner of all cells [degrees]. */
    [[nodiscard]] double smallestAngle() const;

    /** @brief What lies along a side of the rectangle around the mesh. */
    struct SidePatch
    {
        QString name;          ///< The only patch there; empty with none or several.
        bool    whole{false};  ///< It covers all of the side.
    };

    /** @brief The patches along the sides of the rectangle, in the order of Side. */
    [[nodiscard]] const std::array<SidePatch, 4>& sides() const;

    /** @brief Length in the Reynolds number [m]: the longest side of the holes together, or the
     *         height of the domain without holes. */
    [[nodiscard]] double characteristicSize() const;

    /** @brief Lower left corner of the rectangle around a mesh. */
    [[nodiscard]] static Eigen::Vector2d corner(const UnstructuredMesh& mesh);

private:
    void findLoops(const UnstructuredMesh& mesh, const Eigen::Vector2d& corner);
    void findSides();
    void findWorst(const UnstructuredMesh& mesh, const Eigen::Vector2d& corner);

    double                 m_lx{0.0};
    double                 m_ly{0.0};
    Eigen::Vector2d        m_origin{0.0, 0.0};
    int                    m_cells{0};
    std::vector<Patch>     m_patches;
    std::vector<QPolygonF> m_loops;
    std::vector<QLineF>    m_edges;
    std::vector<QPolygonF> m_worst;
    double                 m_smallestAngle{0.0};
    std::array<SidePatch, 4> m_sides;
};
