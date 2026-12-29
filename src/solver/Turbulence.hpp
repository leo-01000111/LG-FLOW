#pragma once

#include "utils/Config.hpp"

#include <algorithm>
#include <cctype>
#include <stdexcept>
#include <string>

/** @brief The models `solver.turbulence` can ask for. */
enum class TurbulenceKind
{
    LAMINAR,
    SPALART_ALLMARAS,
    SST,
    K_EPSILON
};

/**
 * @brief Reads `solver.turbulence`: "laminar", "SA" or "Spalart-Allmaras", "SST", or
 *        "KE" or "k-epsilon", in any letter case.
 * @throws std::invalid_argument for anything else, so that a typo does not run as laminar.
 */
[[nodiscard]] inline TurbulenceKind turbulenceKind(const Config& config)
{
    std::string name = config.get<std::string>("solver.turbulence", std::string("LAMINAR"));
    std::transform(name.begin(), name.end(), name.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    if (name == "SA" || name == "SPALART-ALLMARAS")
        return TurbulenceKind::SPALART_ALLMARAS;
    if (name == "SST")
        return TurbulenceKind::SST;
    if (name == "KE" || name == "K-EPSILON")
        return TurbulenceKind::K_EPSILON;
    if (name == "LAMINAR")
        return TurbulenceKind::LAMINAR;
    throw std::invalid_argument("solver.turbulence must be 'laminar', 'SA', 'SST' or 'KE' (got '"
                                + config.get<std::string>("solver.turbulence") + "')");
}
