#pragma once

#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/** @brief Tables of numbers in text files. */
namespace Table
{
using Columns = std::map<std::string, std::vector<double>>;

/**
 * @brief Reads a line with the names of the columns, then a line per row, with commas or spaces in
 *        between and # before a remark.
 * @param names The columns there may be.
 * @throws std::invalid_argument for another name, a name that comes twice, or a line that does not fit.
 */
[[nodiscard]] Columns read(const std::string& text, std::span<const std::string_view> names);

/** @brief The number that a word is. @throws std::invalid_argument if it is none, or not finite. */
[[nodiscard]] double number(const std::string& word);
}  // namespace Table
