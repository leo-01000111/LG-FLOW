#pragma once

#include <QString>

/** @brief What a case is begun with. All of it can be changed later in the settings. */
struct NewCase
{
    /// Where the shape of the flow comes from.
    enum class Shape
    {
        DRAWN,      ///< Drawn in the sketch editor.
        RECTANGLE,  ///< The rectangle of width and height.
        BOX,        ///< The box of width, height and depth.
        FILE        ///< A drawing or a mesh.
    };
    enum class Fluid
    {
        AIR,
        WATER
    };

    QString name{"New case"};
    Shape   shape{Shape::DRAWN};
    QString file{};        ///< For Shape::FILE.
    double  width{1.0};    ///< [m]
    double  height{0.5};   ///< [m]
    double  depth{0.5};    ///< [m]
    Fluid   fluid{Fluid::AIR};
    bool    turbulent{false};
    bool    changing{false};  ///< Time-dependent instead of steady.

    /** @brief What is wrong with it, for the user; empty if nothing is. */
    [[nodiscard]] QString problem() const;

    /** @brief The case file. Sides have no condition yet, except those of the rectangle: walls. */
    [[nodiscard]] QString text() const;

    /** @brief A name for its files, without what file systems do not allow. */
    [[nodiscard]] QString fileName() const;

    /**
     * @brief Writes the case into a folder of its own, where its drawings can go as well.
     * @param folder The new folder is made in here; it gets a number if there is one like it.
     * @return Path of the case file.
     * @throws std::runtime_error if it cannot be written.
     */
    [[nodiscard]] QString create(const QString& folder) const;
};
