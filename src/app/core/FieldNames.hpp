#pragma once

#include "core/FlowGrid.hpp"

#include <array>
#include <map>
#include <utility>

/** @brief What a quantity is called in menus, settings and next to the colour bar. */
struct FieldName
{
    FieldKind   kind;
    const char* id;  ///< In keys of settings and names of actions.
    const char* title;
    const char* unit;
};

/** @brief All quantities, in the order of the menu. */
inline constexpr std::array<FieldName, 11> FIELD_NAMES{{
    {FieldKind::SPEED, "speed", "Speed", "m/s"},
    {FieldKind::U, "u", "Horizontal velocity, u", "m/s"},
    {FieldKind::V, "v", "Vertical velocity, v", "m/s"},
    {FieldKind::W, "w", "Velocity to the front, w", "m/s"},
    {FieldKind::PRESSURE, "pressure", "Pressure", "Pa"},
    {FieldKind::VORTICITY, "vorticity", "Vorticity", "1/s"},
    {FieldKind::TEMPERATURE, "temperature", "Temperature", "K"},
    {FieldKind::EDDY_VISCOSITY, "eddy", "Eddy viscosity", ""},
    {FieldKind::TURBULENT_ENERGY, "k", "Turbulent energy, k", "m²/s²"},
    {FieldKind::MACH, "mach", "Mach number", ""},
    {FieldKind::DENSITY, "density", "Density", "kg/m³"},
}};

/** @brief The names of one quantity. */
[[nodiscard]] constexpr const FieldName& nameOf(FieldKind kind)
{
    for (const FieldName& name : FIELD_NAMES)
        if (name.kind == kind)
            return name;
    return FIELD_NAMES[0];
}

/** @brief Values at the ends of the colour bar, for the quantities that have them set by hand. */
using ColourRanges = std::map<FieldKind, std::pair<double, double>>;
