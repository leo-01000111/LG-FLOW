#pragma once

#include "core/CaseDocument.hpp"

#include <QTreeWidget>

/** @brief The case as a tree of objects, with "Fix" and edited marks. */
class CaseTree : public QTreeWidget
{
    Q_OBJECT

public:
    /** @brief Builds the tree of an empty case. */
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
    /** @brief Makes the rows, if the case has other objects than the tree. */
    void build(const CaseDocument& document);

    QStringList m_ids;  ///< Objects in the tree.
    QString m_filter;
    bool    m_editedOnly{false};
};
