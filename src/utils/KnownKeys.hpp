#pragma once

#include "utils/Config.hpp"

#include <string>
#include <vector>

/** @brief A key of a case file that no part of the program reads. */
struct UnknownKey
{
    std::string key;
    std::string nearest;  ///< The key that was probably meant; empty if none is close.
};

/**
 * @brief The keys of a case that are read neither by a solver nor by the app, in alphabetical order.
 *
 * A key that exists but does not matter for this case is not among them. Without a mesh file the names of the sides
 * are known too, so bc.tpo.value is found as well.
 */
[[nodiscard]] std::vector<UnknownKey> unknownKeys(const Config& config);

/** @brief A sentence about such a key, for the user. */
[[nodiscard]] std::string describe(const UnknownKey& unknown);
