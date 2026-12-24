#include "ui/BottomPane.hpp"

#include "ui/ConsoleView.hpp"
#include "ui/ResidualPlot.hpp"
#include "ui/Style.hpp"

#include <QHeaderView>
#include <QKeyEvent>
#include <QListWidget>
#include <QTabBar>
#include <QSignalBlocker>
#include <QTreeWidget>

namespace
{
enum Column
{
    NUMBER,  ///< Also carries the tick for comparison.
    SCHEME,
    MESH,
    STEPS,
    RESIDUAL_VALUE,
    ERROR,
    STATE,
    CHANGES,
    CASE,
    COLUMNS
};
}

BottomPane::BottomPane(QWidget* parent) : QTabWidget(parent)
{
    setObjectName("dock");
    setDocumentMode(true);
    tabBar()->setDrawBase(false);
    setAttribute(Qt::WA_StyledBackground);
    setMinimumHeight(122);

    m_plot    = makeOwned<ResidualPlot>();
    m_console = makeOwned<ConsoleView>();
    addTab(m_plot, "Residual");
    addTab(m_console, "Console");
    addTab(buildRuns(), "Runs");

    m_problems = makeOwned<QListWidget>();
    m_problems->setObjectName("problems");
    m_problems->setAccessibleName("Problems");
    m_problems->setWordWrap(true);
    addTab(m_problems, "Problems");

    connect(m_console, &ConsoleView::entered, this, &BottomPane::commandEntered);
    const auto open = [this](QListWidgetItem* item) {
        if (const QString key = item->data(Qt::UserRole).toString(); !key.isEmpty())
            emit problemChosen(key);
    };
    connect(m_problems, &QListWidget::itemClicked, this, open);
    connect(m_problems, &QListWidget::itemActivated, this, open);
}

QWidget* BottomPane::buildRuns()
{
    m_runs = makeOwned<QTreeWidget>();
    m_runs->setObjectName("runs");
    m_runs->setAccessibleName("Runs of this session");
    m_runs->setRootIsDecorated(false);
    m_runs->setIndentation(0);
    m_runs->setColumnCount(COLUMNS);
    m_runs->setHeaderLabels({"Run", "Scheme", "Mesh", "Steps", "Residual", "Reference RMS",
                             "State", "Changes", "Case"});
    m_runs->headerItem()->setToolTip(NUMBER,
                                     "Tick a run to draw it on the section plot too (Space).");
    m_runs->headerItem()->setToolTip(
        ERROR, "Difference from Ghia et al. 1982 on the cavity centrelines, or from Poiseuille "
               "flow at three quarters of a channel's length.");
    m_runs->header()->setStretchLastSection(false);
    m_runs->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_runs->installEventFilter(this);

    connect(m_runs, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* item) {
        if (item)
        emit runChosen(item->data(NUMBER, Qt::UserRole).toInt());
    });
    // Clicking the current row again, say after a new run, shows it again.
    connect(m_runs, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item) {
            emit runChosen(item->data(NUMBER, Qt::UserRole).toInt());
    });
    connect(m_runs, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* item, int column) {
        if (column != NUMBER)
            return;
        const int number = item->data(NUMBER, Qt::UserRole).toInt();
        const bool on    = item->checkState(NUMBER) == Qt::Checked;
        m_compare        = on ? number : m_compare == number ? 0 : m_compare;
        const QSignalBlocker blocker(m_runs);
        for (int k = 0; k < m_runs->topLevelItemCount(); ++k)
        {
            QTreeWidgetItem* other = m_runs->topLevelItem(k);
            if (other->data(NUMBER, Qt::UserRole).toInt() != m_compare)
                other->setCheckState(NUMBER, Qt::Unchecked);
        }
        emit compareChosen(m_compare);
    });
    return m_runs;
}

ResidualPlot* BottomPane::residuals() const { return m_plot; }

void BottomPane::say(const QString& text) { m_console->add(text, ConsoleView::Line::PLAIN); }

void BottomPane::echo(const QString& text) { m_console->add(text, ConsoleView::Line::COMMAND); }

void BottomPane::warn(const QString& text) { m_console->add(text, ConsoleView::Line::PROBLEM); }

QString BottomPane::consoleText() const { return m_console->text(); }

void BottomPane::setRuns(const std::deque<RunRecord>& runs)
{
    const QSignalBlocker blocker(m_runs);
    const int current = m_runs->currentItem()
                            ? m_runs->currentItem()->data(NUMBER, Qt::UserRole).toInt()
                            : 0;
    m_runs->clear();
    for (const RunRecord& run : runs)
    {
        const QString changes = run.changes.isEmpty() ? QString("none") : run.changes.join(", ");
        auto* item = makeOwned<QTreeWidgetItem>(
            m_runs, QStringList{QString::number(run.number), run.scheme, run.mesh,
                                QString::number(run.steps),
                                QString::number(run.residual, 'e', 1),
                                run.error.isEmpty() ? QString("–") : run.error, run.state,
                                changes, run.caseName});
        item->setData(NUMBER, Qt::UserRole, run.number);
        item->setToolTip(CHANGES, changes);
        item->setCheckState(NUMBER, run.number == m_compare ? Qt::Checked : Qt::Unchecked);
        if (run.number == current)
            m_runs->setCurrentItem(item);
    }
}

void BottomPane::setProblems(const CaseDocument& document)
{
    const std::vector<Problem> problems = document.problems();
    setTabText(PROBLEMS, problems.empty()
                             ? QString("Problems")
                             : QString("Problems (%1)").arg(problems.size()));
    m_problems->clear();
    for (const Problem& problem : problems)
    {
        QString owner;
        for (const SettingObject& object : SettingsTable::objects())
            if (object.id == problem.setting->objectId)
                owner = document.objectName(object);
        auto* item = makeOwned<QListWidgetItem>(
            QString("%1, %2: %3").arg(owner, document.label(*problem.setting), problem.message),
            m_problems);
        item->setData(Qt::UserRole, problem.setting->key);
    }
    if (problems.empty())
        makeOwned<QListWidgetItem>("No problems. The case is ready to run.", m_problems)
            ->setFlags(Qt::NoItemFlags);
}

void BottomPane::toggleCompare()
{
    if (QTreeWidgetItem* item = m_runs->currentItem())
        item->setCheckState(NUMBER, item->checkState(NUMBER) == Qt::Checked ? Qt::Unchecked
                                                                              : Qt::Checked);
}

bool BottomPane::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_runs && event->type() == QEvent::KeyPress
        && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Space)
    {
        toggleCompare();
        return true;
    }
    return QTabWidget::eventFilter(watched, event);
}

void BottomPane::refresh()
{
    m_console->refresh();
    m_plot->update();
}
