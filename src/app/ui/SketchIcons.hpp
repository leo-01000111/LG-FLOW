#pragma once

#include <QPainterPath>
#include <QString>

/** @brief Icons of the sketch editor, on 16 by 16 units. */
namespace SketchIcons
{
/**
 * @brief The lines of an icon.
 * @param name `sketch:line` and so on for tools, `rule:parallel` and so on for constraints.
 * @return Empty for a name that is not one of them.
 */
[[nodiscard]] QPainterPath path(const QString& name);
}  // namespace SketchIcons
