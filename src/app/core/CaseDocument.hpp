#pragma once

#include "core/FlowGrid.hpp"
#include "core/Section.hpp"
#include "core/SettingsTable.hpp"
#include "utils/Config.hpp"

#include <QString>
#include <Eigen/Dense>
#include <map>
#include <optional>
#include <string>
#include <vector>

/** @brief A visible setting whose value the solver would not accept. */
struct Problem
{
    const Setting* setting;
    QString        message;
};

/**
 * @brief A case file plus the unsaved edits made to it.
 *
 * The original lines are kept, so saving preserves comments and keys the app does
 * not know. Only keys that are in the file or have been edited reach the solver,
 * exactly as with `lgflow <file>`.
 */
class CaseDocument
{
public:
    CaseDocument() = default;

    /**
     * @brief Reads a case file and drops all edits.
     * @param path Case file.
     * @throws std::runtime_error when the file cannot be read or has a malformed line.
     */
    void load(const QString& path);

    /**
     * @brief Writes the edited case and makes it the loaded one.
     * @param path Destination, replaced atomically.
     * @throws std::runtime_error when the file cannot be written.
     */
    void save(const QString& path);

    /** @brief File last loaded or saved. */
    [[nodiscard]] QString path() const;

    /** @brief Current value: edit, else file, else table default. Derived rows are computed. */
    [[nodiscard]] QString value(const QString& key) const;

    /** @brief Value as loaded from the file, or the table default. */
    [[nodiscard]] QString loadedValue(const QString& key) const;

    /** @brief Changes a value; setting it back to the loaded value removes the edit. */
    void setValue(const QString& key, const QString& text);

    /** @brief Drops the edit of one key. */
    void reset(const QString& key);

    /** @brief True when the key differs from the loaded value. */
    [[nodiscard]] bool isEdited(const QString& key) const;

    /** @brief True when anything is unsaved. View settings never count. */
    [[nodiscard]] bool hasEdits() const;

    /** @brief False for boundary values that the boundary type ignores. */
    [[nodiscard]] bool isVisible(const Setting& setting) const;

    /** @brief False for tree entries that do not exist in 2D, or not yet in 3D. */
    [[nodiscard]] bool isShown(const SettingObject& object) const;

    /** @brief Empty when the value is acceptable, else what to do. */
    [[nodiscard]] QString problem(const Setting& setting) const;

    /** @brief All problems, in table order. */
    [[nodiscard]] std::vector<Problem> problems() const;

    /** @brief Problems that stop a run or a save: all but those of view settings. */
    [[nodiscard]] std::vector<Problem> blockingProblems() const;

    /** @brief The section the view settings describe. */
    [[nodiscard]] SectionSpec section() const;

    /** @brief Field label, which depends on the boundary type for some rows. */
    [[nodiscard]] QString label(const Setting& setting) const;

    /** @brief Tree name; boundaries are named after what they are. */
    [[nodiscard]] QString objectName(const SettingObject& object) const;

    /** @brief Short note shown beside a tree entry. */
    [[nodiscard]] QString objectTag(const SettingObject& object) const;

    /** @brief The case file text with the edits applied. */
    [[nodiscard]] std::string toText() const;

    /** @brief Configuration to construct the solver from. */
    [[nodiscard]] Config toConfig() const;

    /** @brief Outline of the shape in the domain; empty without a valid one. */
    [[nodiscard]] std::vector<Eigen::Vector2d> shapeOutline() const;

    /** @brief solver.max_iter, with the default of lgflow. */
    [[nodiscard]] int maxIterations() const;

    /** @brief solver.dt. */
    [[nodiscard]] double timeStep() const;

    /** @brief Boundary conditions of the current values. */
    [[nodiscard]] BoundarySet boundaries() const;

    /** @brief Largest speed prescribed on a boundary; the mean one of a parabolic inlet [m/s]. */
    [[nodiscard]] double largestBoundarySpeed() const;

    /** @brief True if the case uses a turbulence model. */
    [[nodiscard]] bool isTurbulent() const;

    /** @brief True for a case in three dimensions. */
    [[nodiscard]] bool is3D() const;

    /** @brief True if the case solves for the temperature. */
    [[nodiscard]] bool hasHeat() const;

private:
    [[nodiscard]] double number(const QString& key) const;
    /// Height of the shape, or of the domain without one [m].
    [[nodiscard]] double characteristicSize() const;
    /// The unstructured solver runs this case: it is 3D, or has a shape, heat or turbulence.
    [[nodiscard]] bool usesUnstructured() const;
    /// Given temperature of a side or the shape; none where it is not given.
    [[nodiscard]] std::optional<double> givenTemperature(const QString& object) const;
    [[nodiscard]] QString defaultValue(const Setting& setting) const;
    [[nodiscard]] QString derived(const QString& key) const;
    /** @brief Key under which the file holds a setting (bc.side.value is an alias). */
    [[nodiscard]] std::string fileKey(const std::string& key) const;

    QString                            m_path;
    std::vector<std::string>           m_lines;
    std::map<std::string, std::string> m_entries;  ///< Keys in the file, last one wins.
    std::map<QString, QString>         m_edits;
    std::map<QString, QString>         m_view;  ///< View settings that differ from default.
};
