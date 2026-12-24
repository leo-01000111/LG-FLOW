#pragma once

#include "core/CaseDocument.hpp"

#include <QScrollArea>
#include <QSet>

#include <vector>

class QComboBox;
class QFrame;
class QLabel;
class QLineEdit;
class QPushButton;

/** @brief Form for the settings of the selected object, drawn from the settings table. */
class SettingsForm : public QScrollArea
{
    Q_OBJECT

public:
    /** @brief @param document Case to edit; must outlive the form. */
    explicit SettingsForm(CaseDocument& document, QWidget* parent = nullptr);

    /** @brief Shows the settings of one object. */
    void setObject(const QString& objectId);

    /** @brief Rebuilds or updates the fields from the document. */
    void refresh();

    /** @brief Shows the case-file key under every field. */
    void setShowKeys(bool on);

signals:
    /** @brief The user changed or reset a value. */
    void edited();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct Row
    {
        const Setting* setting{nullptr};
        QLabel*        label{nullptr};
        QPushButton*   reset{nullptr};
        QLineEdit*     edit{nullptr};
        QFrame*        frame{nullptr};  ///< Box around the line edit and its unit.
        QComboBox*     combo{nullptr};
        QLabel*        message{nullptr};
        QLabel*        key{nullptr};
    };

    void rebuild();
    void update(Row& row);
    void commit(const QString& key, const QString& value);
    [[nodiscard]] QString shownKeys() const;

    CaseDocument&    m_document;
    QString          m_object;
    QString          m_built;  ///< Keys of the rows on screen.
    std::vector<Row> m_rows;
    QSet<QString>    m_closed;  ///< Collapsed sections.
    bool             m_showKeys{false};
};
