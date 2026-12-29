#pragma once

#include "core/CaseDocument.hpp"
#include "core/Stage.hpp"

#include <QScrollArea>
#include <QSet>

#include <vector>

class QComboBox;
class QFrame;
class QLabel;
class QLineEdit;
class QPushButton;
class QVBoxLayout;

/**
 * @brief The settings of one stage: a row per object that says what it is set to.
 *
 * At most one row is open and shows its fields. All of it is drawn from the settings table.
 */
class SettingsForm : public QScrollArea
{
    Q_OBJECT

public:
    /** @brief @param document Case to edit; must outlive the form. */
    explicit SettingsForm(CaseDocument& document, QWidget* parent = nullptr);

    /** @brief Shows the objects of a stage. @param objectId The open one; empty for none. */
    void showStage(Stage stage, const QString& objectId);

    /** @brief The object whose fields are shown, or empty. */
    [[nodiscard]] QString openObject() const { return m_object; }

    /** @brief Rebuilds or updates the fields from the document. */
    void refresh();

    /** @brief Writes the document value into a field, even the focused one. */
    void reload(const QString& key);

    /** @brief Scrolls to the field of a key in the open object and focuses it. */
    void focusSetting(const QString& key);

    /** @brief Shows the case-file key under every field. */
    void setShowKeys(bool on);

signals:
    /** @brief A row was opened, or the open one closed: then the id is empty. */
    void objectOpened(const QString& objectId);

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

    /// The closed look of an object.
    class ObjectRow;

    void rebuild();
    /** @brief Adds the fields of the open object. */
    void addFields(QVBoxLayout& layout);
    void addField(QVBoxLayout& layout, const Setting& setting);
    void addExportButtons(QVBoxLayout& layout);
    /** @brief True for a seldom needed setting that is not on screen. */
    [[nodiscard]] bool isTuckedAway(const Setting& setting) const;
    [[nodiscard]] std::vector<std::reference_wrapper<const SettingObject>> shownObjects() const;
    /** @brief Asks for the file of a setting. */
    void chooseFile(const QString& key);
    void update(Row& row);
    [[nodiscard]] QString shownKeys() const;

    CaseDocument&    m_document;
    Stage            m_stage{Stage::GEOMETRY};
    QString          m_object;  ///< Open, or empty.
    QString          m_built;  ///< Keys of the rows on screen.
    std::vector<Row> m_rows;
    std::vector<ObjectRow*> m_objects;
    QSet<QString>    m_more;  ///< Objects that show their seldom needed settings.
    bool             m_showKeys{false};
};
