#include "mesh/Sheet.hpp"

#include "sketch/Sketch.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <string_view>

namespace
{
std::string prefixOf(int k) { return "sheet." + std::to_string(k) + "."; }
}  // namespace

Eigen::Vector3d Sheet::place(const Eigen::Vector2d& point) const
{
    return origin + point.x() * right + point.y() * up;
}

bool Sheet::any(const Config& config)
{
    for (int k = 1; k <= MAX_COUNT; ++k)
        if (!config.get<std::string>(prefixOf(k) + "file", std::string()).empty())
            return true;
    return false;
}

bool Sheet::isNamed(const Config& config, const std::string& name)
{
    for (int k = 1; k <= MAX_COUNT; ++k)
        if (!config.get<std::string>(prefixOf(k) + "file", std::string()).empty()
            && config.get<std::string>(prefixOf(k) + "name", "sheet" + std::to_string(k)) == name)
            return true;
    return false;
}

std::vector<Sheet> Sheet::read(const Config& config, double coarse)
{
    // The names of the sides of the box, and that of a solid.
    constexpr std::array<std::string_view, 7> TAKEN{"left", "right", "bottom", "top",
                                                    "back", "front", "shape"};
    std::vector<Sheet> sheets;
    for (int k = 1; k <= MAX_COUNT; ++k)
    {
        const std::string prefix = prefixOf(k);
        const std::string file   = config.get<std::string>(prefix + "file", std::string());
        if (file.empty())
            continue;
        const auto fail = [&](const std::string& what) {
            throw std::invalid_argument("Sheet: " + prefix + what);
        };
        const auto number = [&](const char* key, double fallback) {
            const double value = config.get<double>(prefix + key, fallback);
            if (!std::isfinite(value))
                fail(std::string(key) + " must be finite");
            return value;
        };
        const std::string name =
            config.get<std::string>(prefix + "name", "sheet" + std::to_string(k));
        if (name.empty() || std::ranges::find(TAKEN, name) != TAKEN.end()
            || std::ranges::find(sheets, name, &Sheet::name) != sheets.end())
            fail("name: '" + name + "' is empty or already the name of something else");
        if (!isShape(file))
            fail("file must be a drawing (.draw) or a sketch (.sketch)");

        using Eigen::Vector3d;
        const std::string plane = config.get<std::string>(prefix + "plane", std::string("xy"));
        std::array<Vector3d, 3> axes{Vector3d::UnitX(), Vector3d::UnitY(), Vector3d::UnitZ()};
        if (plane == "xz")
            axes = {Vector3d::UnitX(), Vector3d::UnitZ(), Vector3d::UnitY()};
        else if (plane == "yz")
            axes = {Vector3d::UnitY(), Vector3d::UnitZ(), Vector3d::UnitX()};
        else if (plane != "xy")
            fail("plane must be xy, xz or yz");
        const auto turned = [&](const char* key, const Vector3d& axis) {
            return Eigen::AngleAxisd(number(key, 0.0) * std::numbers::pi / 180.0, axis);
        };
        const Eigen::Matrix3d turn =
            (turned("angle", Vector3d::UnitZ()) * turned("angle_y", Vector3d::UnitY())
             * turned("angle_x", Vector3d::UnitX()))
                .toRotationMatrix();

        std::string type = config.get<std::string>("bc." + name + ".type", std::string("WALL"));
        std::ranges::transform(type, type.begin(), [](unsigned char c) {
            return static_cast<char>(std::toupper(c));
        });
        if (type != "WALL" && type != "FAN")
            throw std::invalid_argument("Sheet: bc." + name + ".type must be WALL or FAN");

        Drawing drawing = readShape(file);
        if (const std::string problem = drawing.problem(); !problem.empty())
            fail("file: " + problem);
        if (!drawing.thin().empty())
            fail("file: the drawing of a thin surface cannot have thin lines of its own");
        Eigen::AlignedBox2d around;
        for (const DrawnCurve& curve : drawing.outline())
        {
            around.extend(curve.start);
            // An arc reaches further than its ends, at most by its radius.
            if (std::abs(curve.angle) > 0.0)
                around.extend(curve.centre);
        }
        const double length = around.sizes().maxCoeff();
        const double cell   = number("cell", std::min(coarse, length / DEFAULT_CELLS));
        if (!(cell > 0.0))
            fail("cell must be > 0");
        sheets.push_back({name, std::move(drawing),
                          {number("x", 0.0), number("y", 0.0), number("z", 0.0)},
                          turn * axes[0], turn * axes[1], turn * axes[2], length, std::min(cell, coarse),
                          type == "FAN"});
    }
    return sheets;
}
