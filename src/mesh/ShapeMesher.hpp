#pragma once

#include "mesh/UnstructuredMesh.hpp"
#include "utils/Config.hpp"

#include <Eigen/Dense>
#include <filesystem>
#include <vector>

/**
 * @brief A solid shape in the rectangular domain, and the triangle mesh around it.
 *
 * Config keys:
 * - `shape.type`: `circle`, `rectangle` or `outline`; absent or `none` means no shape.
 * - `shape.x`, `shape.y`: centre [m]. For an outline, where its origin goes.
 * - `shape.width`: diameter of a circle, or width of a rectangle [m].
 * - `shape.height`: height of a rectangle [m].
 * - `shape.angle`: rotation, counter-clockwise [degrees].
 * - `shape.file`, `shape.scale`: outline as a text file with one `x y` point per line
 *   (comma or space, `#` comments, no repeated end point needed), and its scale factor.
 * - `shape.refinement`: how many times smaller the cells at the shape are (default 4).
 *
 * The domain is `mesh.Lx` by `mesh.Ly`; `mesh.Nx` and `mesh.Ny` give the cell size away from
 * the shape. The patches are `left`, `right`, `bottom`, `top` and `shape`.
 */
class ShapeMesher
{
public:
    /** @brief True when the config asks for a shape. */
    [[nodiscard]] static bool hasShape(const Config& config);

    /**
     * @brief Points of a `shape.file`, as they are in it.
     * @throws std::invalid_argument if it cannot be read or has fewer than 3 points.
     */
    [[nodiscard]] static std::vector<Eigen::Vector2d> readOutline(const std::filesystem::path& path);

    /** @brief True when the program was built with Gmsh. */
    [[nodiscard]] static bool isAvailable();

    /**
     * @brief True for a rectangle at 0 degrees that reaches an edge of the domain, such as a step
     *        in a channel.
     *
     * It is cut off there. The mesh around it is a regular grid and needs no Gmsh, and
     * `shape.refinement` has no effect.
     */
    [[nodiscard]] static bool touchesEdge(const Config& config);

    /**
     * @brief Outline of the shape, counter-clockwise; a circle becomes a polygon.
     * @throws std::invalid_argument if the shape is invalid, crosses itself, or does not lie
     *         inside the domain. Only a rectangle may touch its edges, see touchesEdge().
     */
    [[nodiscard]] static std::vector<Eigen::Vector2d> outline(const Config& config);

    /**
     * @brief Meshes the domain around the shape with Gmsh.
     * @throws std::invalid_argument for an invalid shape, std::runtime_error if Gmsh fails or
     *         the program was built without it.
     */
    [[nodiscard]] static UnstructuredMesh mesh(const Config& config);

    /** @brief The domain around the shape, and the inside of the shape. */
    struct Meshes
    {
        UnstructuredMesh fluid;
        UnstructuredMesh solid;  ///< Empty unless asked for. Its only patch is `shape`.
    };

    /**
     * @brief Like mesh(), and also meshes the inside of the shape if @p withSolid.
     *
     * The two meshes have the same edges along the shape.
     */
    [[nodiscard]] static Meshes meshes(const Config& config, bool withSolid);
};
