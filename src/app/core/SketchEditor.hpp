#pragma once

#include "sketch/Sketch.hpp"

#include <QObject>
#include <QString>

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

/**
 * @brief A sketch while it is being edited: what is selected, undo, and what is still missing.
 *
 * It holds no widgets. The drawing and the lists beside it both change the sketch through it.
 */
class SketchEditor : public QObject
{
    Q_OBJECT

public:
    /// What is selected, in the order in which it was picked.
    struct Selection
    {
        std::vector<PointId> points{};
        std::vector<CurveId> curves{};
        std::vector<RuleId>  rules{};

        [[nodiscard]] bool isEmpty() const
        {
            return points.empty() && curves.empty() && rules.empty();
        }
    };

    using QObject::QObject;

    /** @brief Begins with a sketch, without undo. */
    void start(Sketch sketch);

    [[nodiscard]] const Sketch& sketch() const { return m_now.sketch; }

    /** @brief True if anything was changed since start(). */
    [[nodiscard]] bool isChanged() const { return !m_done.empty(); }

    /** @name Changes. Each is one step of undo. */
    ///@{
    /**
     * @brief Changes the sketch. If that is not possible it stays as it was and failed() says why.
     * @param action What to do; it may throw std::invalid_argument.
     * @return True if the sketch was changed.
     */
    bool change(const std::function<SketchChange(Sketch&)>& action);

    /** @brief Begins a drag: what dragTo() does until endDrag() is one step. */
    void beginDrag();
    /** @brief Moves things from where they were when the drag began. */
    void dragTo(const std::function<void(Sketch&)>& action);
    void endDrag();

    /** @brief Removes everything selected. */
    void removeSelected();

    /** @brief Gives the selected things a rule, once for each line where one line is enough. */
    bool addRule(SketchRule::Kind kind);

    /** @brief Gives a size a new value, or a name as well: `width = 0.4`. */
    bool setSize(RuleId id, const QString& text);

    /** @brief Renames a side. The conditions that were set for it can follow, see renamedSides(). */
    bool renameSide(const QString& from, const QString& to);

    void undo();
    void redo();
    [[nodiscard]] bool canUndo() const { return !m_done.empty(); }
    [[nodiscard]] bool canRedo() const { return !m_undone.empty(); }
    ///@}

    /** @name Selection */
    ///@{
    [[nodiscard]] const Selection& selection() const { return m_selection; }
    void select(const Selection& selection);
    /** @brief Selects one thing. @param more Adds it to the rest, or takes it out again. */
    void pick(PointId id, bool more);
    void pick(CurveId id, bool more);
    void pick(RuleId id, bool more);
    [[nodiscard]] bool isSelected(PointId id) const;
    [[nodiscard]] bool isSelected(CurveId id) const;
    [[nodiscard]] bool isSelected(RuleId id) const;
    /** @brief Constraints that the selected things could get. */
    [[nodiscard]] std::vector<SketchRule::Kind> offeredRules() const;
    /** @brief Rules about anything that is selected, and the selected ones. */
    [[nodiscard]] std::vector<RuleId> rulesOfSelection() const;
    ///@}

    /** @name How far it is */
    ///@{
    /** @brief What stops it from being the outline of a flow; empty if nothing does. */
    [[nodiscard]] const QString& problem() const { return m_problem; }
    /** @brief In how many ways it can still move. */
    [[nodiscard]] int freedom() const { return m_freedom; }
    [[nodiscard]] bool isFree(PointId id) const;
    [[nodiscard]] bool isFree(CurveId id) const;
    /** @brief Points in which an outline ends. */
    [[nodiscard]] const std::vector<PointId>& openEnds() const { return m_openEnds; }
    /** @brief Names of the sides with the number of their curves, without construction lines. */
    [[nodiscard]] std::vector<std::pair<QString, int>> sides() const;
    /** @brief The names of all sides that were there at the start: before and now. */
    [[nodiscard]] std::vector<std::pair<QString, QString>> sideNames() const;
    /** @brief Sides whose name is another one than at the start: before and now. */
    [[nodiscard]] std::vector<std::pair<QString, QString>> renamedSides() const;
    ///@}

    /** @brief Name of a rule, such as "Parallel". */
    [[nodiscard]] static QString ruleName(SketchRule::Kind kind);
    /** @brief Icon of a rule for Style::paintIcon(). */
    [[nodiscard]] static QString ruleIcon(SketchRule::Kind kind);

signals:
    /** @brief The sketch is another one. */
    void changed();
    void selectionChanged();
    /** @brief A change was refused. */
    void failed(const QString& why);

private:
    struct State
    {
        Sketch                             sketch;
        std::map<std::string, std::string> names;  ///< Of the sides: at the start and now.
    };

    void push(State before);
    /** @brief Works out what depends on the sketch, and drops what is gone from the selection. */
    void refresh();

    State                m_now;
    std::vector<State>   m_done;
    std::vector<State>   m_undone;
    std::optional<State> m_dragged;  ///< As it was before the drag.
    Selection            m_selection;
    QString              m_problem;
    int                  m_freedom{0};
    std::vector<PointId> m_freePoints;
    std::vector<CurveId> m_freeCurves;
    std::vector<PointId> m_openEnds;
};
