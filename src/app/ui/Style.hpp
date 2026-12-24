#pragma once

#include "core/Palette.hpp"

#include <QFont>
#include <QIcon>
#include <QRectF>
#include <QString>

#include <memory>
#include <utility>

class QPainter;

/**
 * @brief Creates a Qt object whose lifetime a parent or layout takes over.
 *
 * Qt frees children with their parent, so the pointer returned here does not own.
 */
template <typename T, typename... Args>
[[nodiscard]] T* makeOwned(Args&&... args)
{
    return std::make_unique<T>(std::forward<Args>(args)...).release();
}

/** @brief Fonts, stylesheet and small drawings shared by the widgets. */
namespace Style
{
/** @brief Registers the embedded fonts and selects the Fusion style. Call once. */
void initialize();

/** @brief Applies palette and stylesheet to the whole application. */
void apply(const Theme& theme);

/** @brief Theme last applied. */
[[nodiscard]] const Theme& theme();

/** @brief Interface face. @param pixels Size. @param bold Bold weight. */
[[nodiscard]] QFont uiFont(int pixels = 14, bool bold = false);

/** @brief Face for numbers. @param pixels Size. @param bold Bold weight. */
[[nodiscard]] QFont monoFont(int pixels = 13, bool bold = false);

/** @brief Draws the LG-Flow mark into a square. */
void paintLogo(QPainter& painter, const QRectF& square);

/** @brief Draws one of the 16 px tree icons. @param name SettingObject::icon. */
void paintIcon(QPainter& painter, const QString& name, const QRectF& square);

/** @brief Application icon made from the mark. */
[[nodiscard]] QIcon logoIcon();
}  // namespace Style
