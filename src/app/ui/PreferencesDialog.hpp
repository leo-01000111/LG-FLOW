#pragma once

#include "core/Palette.hpp"

#include <QDialog>

/** @brief Choice of light or dark. */
enum class Appearance
{
    SYSTEM,
    LIGHT,
    DARK
};

/** @brief Appearance and colour set, applied as soon as they are picked. */
class PreferencesDialog : public QDialog
{
    Q_OBJECT

public:
    /** @brief Shows the current choices. */
    PreferencesDialog(Appearance appearance, PaletteId palette, QWidget* parent = nullptr);

signals:
    void appearanceChosen(Appearance appearance);
    void paletteChosen(PaletteId palette);
};
