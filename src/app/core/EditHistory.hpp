#pragma once

#include <QString>

#include <optional>
#include <vector>

/** @brief One change of one setting. */
struct EditStep
{
    QString key;
    QString before;
    QString after;
};

/**
 * @brief Undo and redo of setting changes.
 *
 * The newest step stays open until it is sealed: further changes of the same key,
 * such as the next characters typed in a field, merge into it.
 */
class EditHistory
{
public:
    /**
     * @brief Notes a change. Drops what could be redone.
     * @return The open step of another key that this change closed, if any.
     */
    std::optional<EditStep> record(const QString& key, const QString& before,
                                   const QString& after);

    /** @brief Closes the open step. @return It, the first time only. */
    std::optional<EditStep> seal();

    /** @brief Takes back the newest step. @return The step; restore its `before`. */
    [[nodiscard]] std::optional<EditStep> undo();

    /** @brief Repeats the step last undone. @return The step; restore its `after`. */
    [[nodiscard]] std::optional<EditStep> redo();

    [[nodiscard]] bool canUndo() const;
    [[nodiscard]] bool canRedo() const;
    void clear();

private:
    std::vector<EditStep> m_done;
    std::vector<EditStep> m_undone;
    bool                  m_open{false};  ///< The last done step may still grow.
};
