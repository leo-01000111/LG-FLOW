#include "core/EditHistory.hpp"

std::optional<EditStep> EditHistory::record(const QString& key, const QString& before,
                                            const QString& after)
{
    if (before == after)
        return std::nullopt;
    m_undone.clear();
    if (m_open && m_done.back().key == key)
    {
        m_done.back().after = after;
        if (m_done.back().before == after)
        {
            m_done.pop_back();
            m_open = false;
        }
        return std::nullopt;
    }
    std::optional<EditStep> closed = seal();
    m_done.push_back({key, before, after});
    m_open = true;
    return closed;
}

std::optional<EditStep> EditHistory::seal()
{
    if (!m_open)
        return std::nullopt;
    m_open = false;
    return m_done.back();
}

std::optional<EditStep> EditHistory::undo()
{
    if (m_done.empty())
        return std::nullopt;
    m_open = false;
    m_undone.push_back(m_done.back());
    m_done.pop_back();
    return m_undone.back();
}

std::optional<EditStep> EditHistory::redo()
{
    if (m_undone.empty())
        return std::nullopt;
    m_done.push_back(m_undone.back());
    m_undone.pop_back();
    return m_done.back();
}

bool EditHistory::canUndo() const { return !m_done.empty(); }

bool EditHistory::canRedo() const { return !m_undone.empty(); }

void EditHistory::clear()
{
    m_done.clear();
    m_undone.clear();
    m_open = false;
}
