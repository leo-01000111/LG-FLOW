#pragma once

#include "utils/Config.hpp"

#include <algorithm>
#include <cctype>
#include <string>

/**
 * @brief True when `solver.turbulence` asks for the Spalart-Allmaras model.
 *
 * Accepts "SA" or "Spalart-Allmaras" in any letter case. The model itself is
 * only built with the CMake option LGFLOW_EXPERIMENTAL.
 *
 * @param config Parsed configuration object.
 */
[[nodiscard]] inline bool requestsSpalartAllmaras(const Config& config)
{
    std::string name = config.get<std::string>("solver.turbulence", std::string("LAMINAR"));
    std::transform(name.begin(), name.end(), name.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return name == "SA" || name == "SPALART-ALLMARAS";
}
