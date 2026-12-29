#pragma once

#include "sketch/Sketch.hpp"

class CaseDocument;

/**
 * @brief The shape of a 2D case without a mesh file, as a sketch to go on from.
 *
 * It has the rectangle with its four sides and the shape in it, with constraints and sizes, so that
 * nothing can move by accident. A rectangle that reaches a side is cut out of the outline.
 *
 * @throws std::invalid_argument if the shape is not complete or has too many points to edit.
 */
[[nodiscard]] Sketch sketchOf(const CaseDocument& document);
