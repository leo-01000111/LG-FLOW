#pragma once

#include <QString>
#include <vector>

/** @brief Kind of value a setting holds. */
enum class SettingType
{
    REAL,
    INTEGER,
    CHOICE,
    TEXT,
    DERIVED  ///< Worked out from other settings; read only, never saved.
};

/** @brief One allowed value of a CHOICE setting. */
struct Choice
{
    QString value;  ///< Text written to the case file.
    QString label;  ///< Text shown to the user.
};

/** @brief One row of the settings table. */
struct Setting
{
    QString             key;           ///< Case-file key; derived rows start with '='.
    QString             objectId;      ///< Owning SettingObject::id.
    QString             section;       ///< Heading inside the settings form.
    QString             label;         ///< Name shown beside the field.
    SettingType         type{SettingType::TEXT};
    QString             unit;          ///< SI unit, empty when dimensionless.
    QString             defaultValue;  ///< Value the solver uses when the key is absent.
    double              minimum{0.0};
    double              maximum{0.0};
    bool                minimumExclusive{false};
    std::vector<Choice> choices;
    QString             help;
    bool                view{false};  ///< Changes only what is shown; never saved or run.
    bool                more{false};  ///< Seldom needed: shown on request, or once it is changed.
};

/** @brief One row of the settings panel, which opens to show its settings. */
struct SettingObject
{
    QString id;
    QString group;        ///< Decides the stage, see stageOf().
    QString name;
    QString description;
    QString side;         ///< Boundary patch name or empty.
    QString icon;         ///< Icon name understood by the UI.
};

/**
 * @brief The single description of every case setting the app knows.
 *
 * The settings panel, the search, validation and the "Fix" marks are all drawn from
 * this table. Keys, defaults and allowed values mirror NavierStokesSolver,
 * VTKWriter::parseFormat() and lgflow's main().
 */
class SettingsTable
{
public:
    /** @brief Objects in display order. */
    [[nodiscard]] static const std::vector<SettingObject>& objects();

    /** @brief All settings in display order. */
    [[nodiscard]] static const std::vector<Setting>& settings();

    /**
     * @brief Looks up a setting by key.
     * @param key Case-file key.
     * @return The row, or nullptr when the table has no such key.
     */
    [[nodiscard]] static const Setting* find(const QString& key);

    /** @brief A side of a mesh file: its object and its settings. */
    struct Patch
    {
        SettingObject        object;
        std::vector<Setting> settings;
    };

    /**
     * @brief The rows of a side that only a mesh file has. For the thread of the window.
     * @param name Name of the patch, not one of the sides in objects().
     * @return Rows that stay where they are until the program ends.
     */
    [[nodiscard]] static const Patch& patch(const QString& name);

    /**
     * @brief Checks one value against the type, range and choices of a setting.
     * @param setting Table row.
     * @param text    Value as it would stand in the case file.
     * @return Empty when valid, else a message saying what to do.
     */
    [[nodiscard]] static QString validate(const Setting& setting, const QString& text);
};
