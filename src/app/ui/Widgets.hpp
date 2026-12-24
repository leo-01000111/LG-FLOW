#pragma once

#include <QComboBox>
#include <QString>

class QHBoxLayout;
class QLabel;
class QPushButton;
class QVBoxLayout;
class QWidget;

/** @brief Combo box with a drawn chevron; a stylesheet would otherwise drop the arrow. */
class ComboBox : public QComboBox
{
protected:
    void paintEvent(QPaintEvent* event) override;
};

/** @brief Small building blocks shared by the panes of the window. */
namespace Widgets
{
/** @brief A fixed-height horizontal bar with the background of a stylesheet role. */
[[nodiscard]] QWidget* strip(const char* role, int height, QHBoxLayout** layout);

/** @brief A vertical pane without margins with the background of a role. */
[[nodiscard]] QWidget* column(const char* role, QVBoxLayout** layout);

/** @brief Push button reachable with Tab. */
[[nodiscard]] QPushButton* button(const QString& text, const QString& tip);

/**
 * @brief Button that shows only an icon.
 * @param icon Name understood by Style::paintIcon().
 * @param name Name for screen readers.
 * @param tip  Tooltip.
 */
[[nodiscard]] QPushButton* iconButton(const QString& icon, const QString& name,
                                      const QString& tip);

/** @brief Label with a stylesheet role. */
[[nodiscard]] QLabel* label(const QString& text, const char* role);
}  // namespace Widgets
