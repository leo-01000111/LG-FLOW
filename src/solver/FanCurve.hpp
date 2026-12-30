#pragma once

#include <filesystem>
#include <iosfwd>
#include <utility>
#include <vector>

/**
 * @brief How much a fan raises the pressure at each flow through it, from a file (`bc.NAME.curve`).
 *
 * The file is a table: a line with the names of the columns, `flow` [m³/s] and `pressure` [Pa], then
 * a line per point, with commas or spaces in between and # before a remark.
 */
class FanCurve
{
public:
    /** @throws std::invalid_argument if the text is not a curve. */
    [[nodiscard]] static FanCurve read(std::istream& in);
    /** @throws std::invalid_argument if the file is missing or not a curve. */
    [[nodiscard]] static FanCurve read(const std::filesystem::path& file);

    /** @brief The rise at a flow [Pa]: linear between the points, and constant past the ends. */
    [[nodiscard]] double at(double flow) const;
    /** @brief The largest rise or drop of all points [Pa]. */
    [[nodiscard]] double largest() const;

private:
    std::vector<std::pair<double, double>> m_points;  ///< Flow and pressure, in order of flow.
};
