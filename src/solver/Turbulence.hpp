#pragma once

#include "utils/Config.hpp"

#include <algorithm>
#include <cctype>
#include <stdexcept>
#include <string>

/**
 * @brief True when `solver.turbulence` asks for the Spalart-Allmaras model.
 *
 * Accepts "SA" or "Spalart-Allmaras" in any letter case. The model itself is
 * only built with the CMake option LGFLOW_EXPERIMENTAL.
 *
 * @param config Parsed configuration object.
 * @throws std::invalid_argument when the value names neither that model nor
 *         "laminar", so that a typo does not run as laminar.
 */
[[nodiscard]] inline bool requestsSpalartAllmaras(const Config& config)
{
    std::string name = config.get<std::string>("solver.turbulence", std::string("LAMINAR"));
    std::transform(name.begin(), name.end(), name.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    if (name == "SA" || name == "SPALART-ALLMARAS")
        return true;
    if (name == "LAMINAR")
        return false;
    throw std::invalid_argument("solver.turbulence must be 'laminar' or 'SA' (got '"
                                + config.get<std::string>("solver.turbulence") + "')");
}
