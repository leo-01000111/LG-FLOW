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

/** @brief Appearance, colour set and updates, applied as soon as they are picked. */
class PreferencesDialog : public QDialog
{
    Q_OBJECT

public:
    /** @brief Shows the current choices. */
    PreferencesDialog(Appearance appearance, PaletteId palette, bool findUpdates,
                      QWidget* parent = nullptr);

signals:
    void appearanceChosen(Appearance appearance);
    void paletteChosen(PaletteId palette);
    /** @brief Whether to look for a new version every day. */
    void findUpdatesChosen(bool on);
    /** @brief Look for a new version now. */
    void updateWanted();
};
