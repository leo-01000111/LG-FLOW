#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>

/** @brief Gives the value of a name in an expression. It throws if there is no such name. */
using NameLookup = std::function<double(const std::string&)>;

/**
 * @brief Works out an expression such as `2 * (blade_in + 0.01)`.
 *
 * Numbers, names, + - * / ^, brackets, `pi`, and sqrt, sin, cos, tan and abs, with angles in
 * degrees.
 *
 * @param text   The expression.
 * @param lookup Asked for the value of every other name.
 * @throws std::invalid_argument if it is not one, or if the result is not finite.
 */
[[nodiscard]] double evaluate(std::string_view text, const NameLookup& lookup);

/**
 * @brief Reads the number without a sign that a text begins with, with a point in every language.
 * @param length Set to the number of characters it takes, 0 if there is none.
 */
[[nodiscard]] double leadingNumber(std::string_view text, std::size_t& length);

/** @brief True for a word that can be a name: letters, digits and _, not starting with a digit. */
[[nodiscard]] bool isName(std::string_view text);

/** @brief The expression with every use of one name replaced by another. */
[[nodiscard]] std::string renamed(std::string_view text, std::string_view from,
                                  std::string_view to);
