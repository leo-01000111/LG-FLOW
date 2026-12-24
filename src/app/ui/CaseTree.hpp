#pragma once

#include "core/CaseDocument.hpp"

#include <QTreeWidget>

/** @brief The case as a tree of objects, with "Fix" and edited marks. */
class CaseTree : public QTreeWidget
{
    Q_OBJECT

public:
    /** @brief Builds the tree from the settings table. */
    explicit CaseTree(QWidget* parent = nullptr);

    /** @brief Updates names, tags and marks from the document. */
    void refresh(const CaseDocument& document);

    /** @brief Shows only objects matching the text, or only edited ones. */
    void setFilter(const QString& text, bool editedOnly);

    /** @brief Selects an object by id. */
    void select(const QString& objectId);

signals:
    void objectSelected(const QString& objectId);

protected:
    /** @brief Says so when the filter leaves nothing. */
    void paintEvent(QPaintEvent* event) override;

private:
    void applyFilter();

    QString m_filter;
    bool    m_editedOnly{false};
};
