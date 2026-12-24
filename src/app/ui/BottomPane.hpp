#pragma once

#include "core/CaseDocument.hpp"
#include "core/RunRecord.hpp"

#include <QTabWidget>

#include <deque>
#include <vector>

class ConsoleView;
class QListWidget;
class QTreeWidget;
class ResidualPlot;

/** @brief Tabs under the views: residuals, console, runs and problems. */
class BottomPane : public QTabWidget
{
    Q_OBJECT

public:
    enum Tab
    {
        RESIDUAL,
        CONSOLE,
        RUNS,
        PROBLEMS
    };

    explicit BottomPane(QWidget* parent = nullptr);

    [[nodiscard]] ResidualPlot* residuals() const;

    /** @brief Adds a line to the console. */
    void say(const QString& text);
    /** @brief Adds the line a change stands for, typed or echoed. */
    void echo(const QString& text);
    /** @brief Adds an explanation in the error colour. */
    void warn(const QString& text);
    /** @brief The console text, for tests. */
    [[nodiscard]] QString consoleText() const;

    /** @brief Fills the Runs table. */
    void setRuns(const std::deque<RunRecord>& runs);

    /** @brief Fills the Problems list. */
    void setProblems(const CaseDocument& document);

    /** @brief Redraws after a theme change. */
    void refresh();

signals:
    /** @brief The user typed a line in the console. */
    void commandEntered(const QString& line);
    /** @brief A run was clicked or chosen with the keys. */
    void runChosen(int number);
    /** @brief A run was ticked for comparison; 0 when none. */
    void compareChosen(int number);
    /** @brief A problem was opened. */
    void problemChosen(const QString& key);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    [[nodiscard]] QWidget* buildRuns();
    void toggleCompare();

    ResidualPlot* m_plot{nullptr};
    ConsoleView*  m_console{nullptr};
    QTreeWidget*  m_runs{nullptr};
    QListWidget*  m_problems{nullptr};
    int           m_compare{0};
};
