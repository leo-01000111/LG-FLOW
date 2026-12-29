#pragma once

#include <Eigen/Dense>

#include <filesystem>
#include <iosfwd>
#include <optional>
#include <vector>

/**
 * @brief What flows in along a side, from a file (`bc.NAME.profile`).
 *
 * The file is a table: a line with the names of the columns, then a line per point, with commas
 * or spaces in between and # before a remark. The columns are
 * - `x` or `y`: the place on the side [m]. With both, the one that changes most counts.
 * - `speed`: straight into the domain [m/s], or `u` and `v` instead.
 * - `k` [m²/s²] and `epsilon` [m²/s³], together, for the k-ε model. They may be missing.
 *
 * A Fluent profile file (.prof) with one profile works too.
 */
class InletProfile
{
public:
    /// The flow at one place.
    struct Values
    {
        Eigen::Vector2d       velocity{Eigen::Vector2d::Zero()};  ///< [m/s]
        std::optional<double> k{};                                ///< [m²/s²]
        std::optional<double> epsilon{};                          ///< [m²/s³]
    };

    /** @throws std::invalid_argument if the text is not a profile. */
    [[nodiscard]] static InletProfile read(std::istream& in);
    /** @throws std::invalid_argument if the file is missing or not a profile. */
    [[nodiscard]] static InletProfile read(const std::filesystem::path& file);

    /**
     * @brief Linear between the points of the file, and constant past its ends.
     * @param place  On the side.
     * @param inward Unit vector into the domain, for a file with `speed`.
     */
    [[nodiscard]] Values at(const Eigen::Vector2d& place, const Eigen::Vector2d& inward) const;

    /** @brief The largest speed of all points [m/s]. */
    [[nodiscard]] double largestSpeed() const;

private:
    /// One point of the file.
    struct Point
    {
        double place{0.0}, speed{0.0}, u{0.0}, v{0.0}, k{0.0}, epsilon{0.0};
    };

    std::vector<Point> m_points;  ///< In order of place.
    bool               m_alongY{true};
    bool               m_hasSpeed{true};
    bool               m_hasTurbulence{false};
};
