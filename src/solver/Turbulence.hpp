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
    SST
};

/**
 * @brief Reads `solver.turbulence`: "laminar", "SA" or "Spalart-Allmaras", or "SST", in any
 *        letter case.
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
    if (name == "LAMINAR")
        return TurbulenceKind::LAMINAR;
    throw std::invalid_argument("solver.turbulence must be 'laminar', 'SA' or 'SST' (got '"
                                + config.get<std::string>("solver.turbulence") + "')");
}

/**
 * @brief True when `solver.turbulence` asks for the Spalart-Allmaras model, for the structured
 *        solver.
 * @throws std::invalid_argument for a model that solver does not have.
 */
[[nodiscard]] inline bool requestsSpalartAllmaras(const Config& config)
{
    const TurbulenceKind kind = turbulenceKind(config);
    if (kind == TurbulenceKind::SST)
        throw std::invalid_argument("solver.turbulence = SST needs the unstructured solver");
    return kind == TurbulenceKind::SPALART_ALLMARAS;
}
