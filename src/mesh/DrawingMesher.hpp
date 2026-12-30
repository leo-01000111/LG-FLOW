#pragma once

#include "mesh/UnstructuredMesh.hpp"
#include "utils/Config.hpp"

#include <Eigen/Dense>
#include <filesystem>
#include <istream>
#include <string>
#include <utility>
#include <vector>

/** @brief A straight line or an arc of a drawing, and the patch it belongs to. */
struct DrawnCurve
{
    Eigen::Vector2d start;
    Eigen::Vector2d end;
    Eigen::Vector2d centre;      ///< Of an arc.
    double          angle{0.0};  ///< Of an arc [rad], counter-clockwise; 0 for a line.
    std::string     patch;
};

/** @brief The point of a curve at a share of its length. */
[[nodiscard]] Eigen::Vector2d along(const DrawnCurve& curve, double share);

/** @brief Share of the length at which a curve is nearest to a point, and the distance there. */
[[nodiscard]] std::pair<double, double> nearest(const DrawnCurve& curve, const Eigen::Vector2d& point);

/**
 * @brief A 2D flow domain as a text file: an outline, any number of holes in it, and thin lines.
 *
 * One statement per line, `#` starts a comment:
 *
 *     unit 0.01                    # lengths in the file times this are metres
 *     outline                      # what follows is the outside of the domain
 *     from 0 0
 *     line 4 0 floor               # to the point (4, 0); this side is the patch `floor`
 *     arc 4 1 180 wall             # around (4, 1) by 180 degrees, counter-clockwise
 *     line 0 2 top
 *     line 0 0 inlet               # the last one ends where the first began
 *     hole                         # a hole with an outline of its own
 *     from ...
 *     circle 1 1 0.2 pipe          # or a round one: centre, radius, patch
 *     repeat 5 1 1                 # the last hole 5 times in all, evenly around (1, 1)
 *     thin                         # a line in the fluid, without thickness: a wall or a fan
 *     from 3 0
 *     line 3 1 baffle
 *
 * A thin line has fluid on both sides. Its ends may touch the outline, a hole or another thin line;
 * apart from that it crosses nothing. `repeat` works for it too.
 *
 * It holds no commands, so a drawing from someone else is safe to open.
 */
class Drawing
{
public:
    using Loop = std::vector<DrawnCurve>;

    /** @brief From closed loops, the outside and the holes in it, and the lines of thin things. */
    explicit Drawing(Loop outline, std::vector<Loop> holes = {}, std::vector<Loop> thin = {});

    /** @brief A circle as a loop of four arcs. */
    [[nodiscard]] static Loop circle(const Eigen::Vector2d& centre, double radius,
                                     const std::string& patch);

    /** @brief A loop turned around a point. @param angle Counter-clockwise [rad]. */
    [[nodiscard]] static Loop turned(Loop loop, const Eigen::Vector2d& centre, double angle);

    /** @brief Area within a loop [m²], positive if it runs counter-clockwise. */
    [[nodiscard]] static double area(const Loop& loop);

    /**
     * @brief Says what stops it from being a flow domain: sides that cross, or holes that lie
     *        outside the outline or in one another. Empty if nothing does.
     */
    [[nodiscard]] std::string problem() const;

    /** @brief True for the name of a drawing: it ends in `.draw`. */
    [[nodiscard]] static bool isDrawing(const std::filesystem::path& file);

    /**
     * @brief Reads a drawing.
     * @throws std::invalid_argument with the number of the line that is wrong.
     */
    [[nodiscard]] static Drawing read(std::istream& in);

    /** @brief The same from a file. @throws std::invalid_argument also if it cannot be opened. */
    [[nodiscard]] static Drawing read(const std::filesystem::path& file);

    /** @brief The outside of the domain [m]. */
    [[nodiscard]] const Loop& outline() const { return m_outline; }

    /** @brief The holes [m]. */
    [[nodiscard]] const std::vector<Loop>& holes() const { return m_holes; }

    /** @brief The thin lines [m]. They are open. */
    [[nodiscard]] const std::vector<Loop>& thin() const { return m_thin; }

private:
    Drawing() = default;

    Loop              m_outline;
    std::vector<Loop> m_holes;
    std::vector<Loop> m_thin;
};

/**
 * @brief Meshes a drawing with triangles.
 *
 * Config keys:
 * - `mesh.cell`: size of the cells [m]; by default a 40th of the longer side of the drawing.
 * - `mesh.cell.NAME`: size of the cells along the side NAME [m]. They grow by a fifth of the
 *   distance until they have the normal size. It has no effect if it is not the smaller one.
 * - `mesh.region.K.*`: boxes and circles with cells of their own, see FineRegion. The cells grow
 *   around them in the same way.
 * - `mesh.wall_cell`: thickness of the first cell at the walls [m]; 0, the default, for none.
 * - `rotor.*`: edges follow the circles of the turning zone, see RotatingZone, and
 *   `rotor.cell` is the size of the cells in it [m]; `mesh.cell` by default.
 *
 * Thin lines are walls, or fans if `bc.NAME.type` = FAN. A fan blows to the right, or straight up.
 *
 * @throws std::invalid_argument for bad values, thin walls that close off a part, a hole across the edge of the rotor zone, or more
 *         than 3 million cells; std::runtime_error if Gmsh fails or was left out of the build.
 */
[[nodiscard]] UnstructuredMesh drawingMesh(const Drawing& drawing, const Config& config);

/** @brief About how many cells drawingMesh() makes, not counting thin cells at walls. */
[[nodiscard]] double expectedCells(const Drawing& drawing, const Config& config);
