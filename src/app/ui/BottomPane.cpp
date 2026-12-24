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

#include <algorithm>
#include <array>
#include <cmath>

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

/// Forces below this share of the largest one are rounding, and shown as 0.
constexpr double FORCE_NOISE = 1e-9;
constexpr int    HEAT_COLUMN = 7;  ///< Heat into the fluid, only shown for cases with heat.

/// The names the settings tree gives to the walls.
QString wallName(const std::string& side, const BoundarySet& boundaries)
{
    if (side == "bottom")
        return "Floor";
    if (side == "top")
        return std::abs(boundaries[static_cast<std::size_t>(Side::TOP)].u) > 0.0 ? "Lid"
                                                                                 : "Top wall";
    if (side == "shape")
        return "Shape";
    return side == "left" ? "Left wall" : "Right wall";
}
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
    addTab(buildForces(), "Forces");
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

QWidget* BottomPane::buildForces()
{
    m_forces = makeOwned<QTreeWidget>();
    m_forces->setObjectName("forces");
    m_forces->setAccessibleName("Forces on the walls");
    m_forces->setRootIsDecorated(false);
    m_forces->setIndentation(0);
    m_forces->setHeaderLabels({"Wall", "Force x, N/m", "Force y, N/m", "Friction x", "Friction y",
                               "Pressure x", "Pressure y", "Heat, W/m"});
    m_forces->header()->moveSection(HEAT_COLUMN, 1);  // next to the name
    m_forces->hideColumn(HEAT_COLUMN);
    m_forces->headerItem()->setToolTip(
        0, "Force of the fluid on each wall, per metre of depth. Pressure counts from 0 at the "
           "outlet. In a closed box its level is arbitrary, so only the sum over all walls "
           "has a meaning.");
    m_forces->header()->setStretchLastSection(false);
    m_forces->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    return m_forces;
}

void BottomPane::setForces(const FlowSnapshot* snapshot)
{
    // Rows are kept while the run goes on, so that a selection stays.
    std::vector<WallForce> rows;
    if (snapshot && snapshot->step > 0 && !snapshot->forces.empty())
    {
        rows = snapshot->forces;
        rows.push_back(sumWallForces(snapshot->forces));
    }
    double largest = 0.0;
    for (const WallForce& force : rows)
        largest = std::max({largest, force.pressure.cwiseAbs().maxCoeff(),
                            force.viscous.cwiseAbs().maxCoeff()});
    const int count = static_cast<int>(rows.size());
    while (m_forces->topLevelItemCount() > count)
        delete m_forces->takeTopLevelItem(count);
    while (m_forces->topLevelItemCount() < count)
        m_forces->addTopLevelItem(makeOwned<QTreeWidgetItem>());
    for (int k = 0; k < count; ++k)
    {
        const WallForce&      force = rows[static_cast<std::size_t>(k)];
        const Eigen::Vector2d total = force.total();
        QTreeWidgetItem*      item  = m_forces->topLevelItem(k);
        item->setText(0, k == count - 1 ? QString("All walls")
                                       : wallName(force.wall, snapshot->boundaries));
        const std::array<double, 6> values{total.x(),           total.y(),
                                           force.viscous.x(),   force.viscous.y(),
                                           force.pressure.x(),  force.pressure.y()};
        for (std::size_t c = 0; c < values.size(); ++c)
            item->setText(static_cast<int>(c) + 1,
                          std::abs(values[c]) < FORCE_NOISE * largest
                              ? QString("0")
                              : QString::number(values[c], 'g', 5));
    }

    const bool heated = snapshot && !snapshot->heat.empty() && count > 0;
    m_forces->setColumnHidden(HEAT_COLUMN, !heated);
    if (!heated)
        return;
    double sum = 0.0, most = 0.0;
    for (const WallHeat& w : snapshot->heat)
    {
        sum += w.heat;
        most = std::max(most, std::abs(w.heat));
    }
    for (int k = 0; k < count; ++k)
    {
        // The walls come in the same order as the forces.
        const auto   at   = static_cast<std::size_t>(k);
        const double heat = at < snapshot->heat.size() ? snapshot->heat[at].heat : sum;
        m_forces->topLevelItem(k)->setText(
            HEAT_COLUMN, std::abs(heat) < FORCE_NOISE * most ? QString("0")
                                                             : QString::number(heat, 'g', 5));
    }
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
