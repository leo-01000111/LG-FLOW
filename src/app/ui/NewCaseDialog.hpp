#pragma once

#include "core/NewCase.hpp"

#include <QDialog>

class QLabel;
class QLineEdit;
class QPushButton;
class QWidget;

/** @brief Asks what a new case is about, and where to keep it. */
class NewCaseDialog : public QDialog
{
    Q_OBJECT

public:
    /** @brief @param folder The case gets a folder of its own in here, unless another is chosen. */
    explicit NewCaseDialog(const QString& folder, QWidget* parent = nullptr);

    [[nodiscard]] const NewCase& wanted() const { return m_wanted; }
    [[nodiscard]] const QString& folder() const { return m_folder; }

private:
    /** @brief Reads the fields and says what is missing. */
    void refresh();
    void chooseFile();
    void chooseFolder();

    NewCase      m_wanted;
    QString      m_folder;
    QLineEdit*   m_name{nullptr};
    QLineEdit*   m_file{nullptr};
    QLineEdit*   m_width{nullptr};
    QLineEdit*   m_height{nullptr};
    QLineEdit*   m_depth{nullptr};
    QWidget*     m_sizes{nullptr};
    QWidget*     m_deep{nullptr};
    QWidget*     m_files{nullptr};
    QLabel*      m_note{nullptr};
    QLabel*      m_place{nullptr};
    QPushButton* m_create{nullptr};
};
