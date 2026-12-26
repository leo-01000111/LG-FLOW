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

    /** @brief Writes the document value into a field, even the focused one. */
    void reload(const QString& key);

    /** @brief Opens the section holding a key, scrolls to its field and focuses it. */
    void focusSetting(const QString& key);

    /** @brief Shows the case-file key under every field. */
    void setShowKeys(bool on);

signals:
    /** @brief The user picked or typed a value; the document is unchanged so far. */
    void changeRequested(const QString& key, const QString& value);

    /** @brief The button of the Export page was pressed. */
    void exportRequested();
    void reportRequested();

    /** @brief A value is final: a choice was made or a field was left. */
    void committed();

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
    /** @brief Asks for the file of a setting. */
    void chooseFile(const QString& key);
    void update(Row& row);
    [[nodiscard]] QString shownKeys() const;

    CaseDocument&    m_document;
    QString          m_object;
    QString          m_built;  ///< Keys of the rows on screen.
    std::vector<Row> m_rows;
    QSet<QString>    m_closed;  ///< Collapsed sections.
    bool             m_showKeys{false};
};
