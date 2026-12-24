#pragma once

#include <QWidget>

#include <array>
#include <vector>

/** @brief Velocity and continuity residuals against steps, on a log scale. */
class ResidualPlot : public QWidget
{
public:
    /** @brief An empty plot. */
    explicit ResidualPlot(QWidget* parent = nullptr);

    /** @brief Forgets the history. */
    void clear();

    /** @brief Adds one (velocity, continuity) pair per step. */
    void append(const std::vector<std::array<double, 3>>& residuals);

    /** @brief Levels both residuals must fall below; non-positive values hide the line. */
    void setTolerances(double velocity, double continuity);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    std::vector<std::array<double, 3>> m_history;
    std::array<double, 2>              m_tolerance{0.0, 0.0};
};
