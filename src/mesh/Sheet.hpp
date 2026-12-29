#pragma once

#include "mesh/DrawingMesher.hpp"
#include "utils/Config.hpp"

#include <Eigen/Dense>
#include <string>
#include <vector>

/**
 * @brief A flat surface without thickness in a 3D domain: a thin wall such as a wing, or a fan.
 *
 * Config keys, with K from 1 to MAX_COUNT:
 * - `sheet.K.file`: a drawing or sketch with its shape; without one there is no such sheet.
 * - `sheet.K.name`: the patch it becomes, `sheetK` by default. `bc.NAME.type` is WALL or FAN.
 * - `sheet.K.plane`: `xy`, `xz` or `yz`. The two axes of the drawing run along these.
 * - `sheet.K.x`, `.y`, `.z`: where the origin of the drawing goes [m]; 0 by default.
 * - `sheet.K.angle_x`, `.angle_y`, `.angle`: turned about x, then y, then z around that point
 *   [degrees].
 * - `sheet.K.cell`: size of the cells on it [m]; by default a 20th of its longer side, or the
 *   normal size if that is smaller.
 */
struct Sheet
{
    static constexpr int    MAX_COUNT     = 6;
    static constexpr double DEFAULT_CELLS = 20.0;  ///< Along the longer side.

    std::string     name;
    Drawing         drawing;
    Eigen::Vector3d origin;  ///< [m]
    Eigen::Vector3d right;   ///< Unit vector along the first axis of the drawing.
    Eigen::Vector3d up;      ///< Unit vector along the second one.
    /// Unit vector across it: along the axis that `plane` leaves out, before it is turned.
    Eigen::Vector3d across;
    double          length;  ///< Longer side of the box around the drawing [m].
    double          cell;    ///< [m]
    bool            isFan;

    /** @brief A point of the drawing in the domain. */
    [[nodiscard]] Eigen::Vector3d place(const Eigen::Vector2d& point) const;

    /** @brief Whether a case has any sheets. */
    [[nodiscard]] static bool any(const Config& config);

    /** @brief Whether a case has a sheet with this name. */
    [[nodiscard]] static bool isNamed(const Config& config, const std::string& name);

    /**
     * @brief The sheets of a case.
     * @param coarse Normal size of the cells [m].
     * @throws std::invalid_argument for bad settings, an unusable file or two equal names.
     */
    [[nodiscard]] static std::vector<Sheet> read(const Config& config, double coarse);
};
