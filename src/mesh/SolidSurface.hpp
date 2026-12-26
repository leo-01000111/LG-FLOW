#pragma once

#include <Eigen/Dense>

#include <array>
#include <filesystem>
#include <vector>

/** @brief The skin of a solid as triangles that share their corners. */
struct SolidSurface
{
    std::vector<Eigen::Vector3d>    points;
    std::vector<std::array<int, 3>> triangles;  ///< Anticlockwise seen from outside.

    /** @brief Lower and upper corner of the box around it. @pre It has points. */
    [[nodiscard]] std::array<Eigen::Vector3d, 2> bounds() const;

    /** @brief Enclosed volume; negative if the triangles face inwards. */
    [[nodiscard]] double volume() const;
};

/**
 * @brief Reads an STL file, text or binary, and joins the corners of its triangles.
 *
 * Corners closer than a millionth of the size of the solid count as one, and triangles that
 * lose their area that way are left out. Triangles that face inwards are turned.
 *
 * @throws std::invalid_argument when the file cannot be read, or when its surface is not closed:
 *         every edge has to belong to exactly two triangles.
 */
[[nodiscard]] SolidSurface readStl(const std::filesystem::path& path);
