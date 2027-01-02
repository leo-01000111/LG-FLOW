#include "utils/KnownKeys.hpp"

#include <algorithm>
#include <array>
#include <numeric>
#include <span>
#include <string_view>
#include <utility>

namespace
{
/// Keys with a fixed name. tests/test_known_keys.cpp looks for ones that are read but missing here.
constexpr std::array KEYS = std::to_array<std::string_view>({
    "case.title", "gas.constant", "gas.gamma", "gas.prandtl", "gas.viscosity", "heat.conductivity", "heat.enabled",
    "heat.expansion", "heat.gravity_x", "heat.gravity_y", "heat.gravity_z", "heat.reference_temperature",
    "heat.specific_heat", "mesh.Lx", "mesh.Ly", "mesh.Lz", "mesh.Nx", "mesh.Ny", "mesh.Nz", "mesh.adapt",
    "mesh.adapt_by", "mesh.adapt_coarsen", "mesh.adapt_every", "mesh.adapt_levels", "mesh.adapt_refine", "mesh.axis",
    "mesh.cell", "mesh.dimensions", "mesh.file", "mesh.wall_cell", "output.dir", "output.restart_minutes",
    "output.vtk_format", "output.vtk_interval", "rotor.cell", "rotor.inner_radius", "rotor.radius", "rotor.speed",
    "rotor.x", "rotor.y", "section.axis", "section.file", "section.position", "section.quantity", "section.reference",
    "section.speed", "shape.angle", "shape.angle_x", "shape.angle_y", "shape.file", "shape.height", "shape.refinement",
    "shape.scale", "shape.type", "shape.width", "shape.x", "shape.y", "shape.z", "solid.conductivity", "solid.density",
    "solid.heat_source", "solid.specific_heat", "solver.alpha_p", "solver.alpha_t", "solver.alpha_u", "solver.cfl",
    "solver.compressible", "solver.convection_scheme", "solver.dt", "solver.max_cfl", "solver.max_cfl_conv",
    "solver.max_cfl_diff", "solver.max_inner", "solver.max_iter", "solver.nu", "solver.pressure_corrections_per_step",
    "solver.pressure_solver", "solver.rho", "solver.steady_start", "solver.threads", "solver.time_scheme",
    "solver.tolerance", "solver.tolerance_continuity", "solver.turbulence", "turbulence.alpha",
    "turbulence.hydraulic_diameter", "turbulence.inlet_ratio", "turbulence.intensity", "turbulence.wall_treatment"});

/// Ends of the keys bc.<side>.*
constexpr std::array SIDE = std::to_array<std::string_view>(
    {"type", "value", "value_x", "value_y", "value_z", "temperature", "heat_flux", "thermal", "sound", "pressure",
     "profile", "curve", "pressure_jump"});
constexpr std::array SHEET = std::to_array<std::string_view>(
    {"file", "name", "plane", "x", "y", "z", "angle", "angle_x", "angle_y", "cell"});
constexpr std::array REGION =
    std::to_array<std::string_view>({"shape", "x", "y", "z", "width", "height", "depth", "radius", "cell"});
constexpr std::array COLOURS = std::to_array<std::string_view>({"range", "low", "high"});

/// Single letters that have to be added, dropped or changed to get from one text to the other (Levenshtein).
std::size_t distance(std::string_view a, std::string_view b)
{
    std::vector<std::size_t> row(b.size() + 1);
    std::iota(row.begin(), row.end(), std::size_t{0});
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        std::size_t diagonal = std::exchange(row[0], i + 1);
        for (std::size_t j = 0; j < b.size(); ++j)
        {
            const std::size_t changed = diagonal + (a[i] == b[j] ? 0 : 1);
            diagonal                  = row[j + 1];
            row[j + 1]                = std::min({changed, row[j] + 1, diagonal + 1});
        }
    }
    return row.back();
}

/// The closest of some texts, if it is close enough to be meant. An empty one if not.
template <typename Texts>
std::string nearestOf(std::string_view text, const Texts& texts)
{
    std::string best;
    std::size_t least = std::max<std::size_t>(2, text.size() / 4) + 1;
    for (const auto& candidate : texts)
        if (const std::size_t away = distance(text, candidate); away < least)
        {
            least = away;
            best  = candidate;
        }
    return best;
}

/// The family of a key with a name or number in it, and where its last part begins; no ends for other keys.
struct Family
{
    std::span<const std::string_view> ends;
    std::size_t                       last{0};
};

Family familyOf(const std::string& key)
{
    for (const auto& [start, ends] :
         {std::pair{std::string_view("bc."), std::span<const std::string_view>(SIDE)},
          std::pair{std::string_view("sheet."), std::span<const std::string_view>(SHEET)},
          std::pair{std::string_view("mesh.region."), std::span<const std::string_view>(REGION)},
          std::pair{std::string_view("colours."), std::span<const std::string_view>(COLOURS)}})
        if (const std::size_t dot = key.rfind('.'); key.starts_with(start) && dot >= start.size())
            return {ends, dot + 1};
    return {};
}
}  // namespace

std::vector<UnknownKey> unknownKeys(const Config& config)
{
    // Without a mesh file nobody but the thin walls brings sides of other names.
    std::vector<std::string> sides;
    std::vector<std::string> keys = config.keys();
    std::ranges::sort(keys);
    if (config.get<std::string>("mesh.file", std::string()).empty())
    {
        sides = {"left", "right", "bottom", "top", "back", "front", "shape"};
        for (const std::string& key : keys)
            if (key.starts_with("sheet.") && key.ends_with(".file"))
            {
                const std::string sheet = key.substr(0, key.size() - 5);  // without .file
                sides.push_back(config.get<std::string>(sheet + ".name", "sheet" + sheet.substr(6)));
            }
    }

    std::vector<UnknownKey> unknown;
    for (const std::string& key : keys)
    {
        if (key.starts_with("validation.") || std::ranges::find(KEYS, key) != KEYS.end())  // for the tests of a case
            continue;
        const auto [ends, last] = familyOf(key);
        if (ends.empty())
        {
            unknown.push_back({key, nearestOf(key, KEYS)});
            continue;
        }
        std::string       start = key.substr(0, last), end = key.substr(last);
        const bool        endKnown = std::ranges::find(ends, end) != ends.end();
        const std::string side       = key.starts_with("bc.") ? key.substr(3, last - 4) : std::string();
        const bool        sideKnown = side.empty() || sides.empty() || std::ranges::find(sides, side) != sides.end();
        if (endKnown && sideKnown)
            continue;
        if (!sideKnown)
        {
            const std::string meant = nearestOf(side, sides);
            start                   = meant.empty() ? std::string() : "bc." + meant + ".";
        }
        if (!endKnown)
            end = nearestOf(end, ends);
        unknown.push_back({key, start.empty() || end.empty() ? std::string() : start + end});
    }
    return unknown;
}

std::string describe(const UnknownKey& unknown)
{
    return "Nothing reads the setting '" + unknown.key + "' of this case, so it has no effect."
           + (unknown.nearest.empty() ? "" : " Was '" + unknown.nearest + "' meant?");
}
