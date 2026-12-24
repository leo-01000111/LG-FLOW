#pragma once

#include <QColor>
#include <QString>

/** @brief The two colour sets. */
enum class PaletteId
{
    COOL,
    WARM
};

/** @brief Interface colours of one colour set in light or dark. */
struct Theme
{
    PaletteId palette{PaletteId::COOL};
    bool      dark{false};
    QColor    ground, chrome, panel, field, line, soft, hover, ink, ink2;
    QColor    dye, dyeWash, onDye, bad, badWash;
};

/** @brief Builds a theme. @param id Colour set. @param dark Dark appearance. */
[[nodiscard]] Theme makeTheme(PaletteId id, bool dark);

/** @brief "Cool" or "Warm". */
[[nodiscard]] QString paletteName(PaletteId id);

/** @brief One-line description of a colour set. */
[[nodiscard]] QString paletteDescription(PaletteId id);

/**
 * @brief Colour of a flow map.
 * @param id        Colour set.
 * @param diverging True for signed values (pale at the middle), false for slow to fast.
 * @param t         Position in [0, 1]; values outside are clamped.
 */
[[nodiscard]] QRgb mapColour(PaletteId id, bool diverging, double t);
