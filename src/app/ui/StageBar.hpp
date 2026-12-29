#pragma once

#include "core/Stage.hpp"

#include <QWidget>

#include <array>

class QAbstractButton;

/** @brief The four stages in the title bar, each with a line on how it stands. */
class StageBar : public QWidget
{
    Q_OBJECT

public:
    explicit StageBar(QWidget* parent = nullptr);

    /** @brief Marks the stage that is on screen. */
    void setCurrent(Stage stage);

    /**
     * @brief Sets the line under the name of a stage.
     * @param text Such as "64 by 64 cells".
     * @param bad  Something in it has to be fixed.
     */
    void setState(Stage stage, const QString& text, bool bad);

    /** @brief The line under the name of a stage. */
    [[nodiscard]] QString state(Stage stage) const;

signals:
    void chosen(Stage stage);

private:
    std::array<QAbstractButton*, STAGES.size()> m_buttons{};
};
