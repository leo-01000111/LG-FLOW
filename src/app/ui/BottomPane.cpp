#include "ui/BottomPane.hpp"

#include "ui/ConsoleView.hpp"
#include "ui/ResidualPlot.hpp"
#include "ui/Style.hpp"

#include <QHeaderView>
#include <QKeyEvent>
#include <QListWidget>
#include <QScopeGuard>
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
constexpr int    FLOW_COLUMN   = 11;  ///< Only shown where a pressure drives the flow.
constexpr int    TORQUE_COLUMN = 12;  ///< Only shown with a rotor.
constexpr int    RISE_COLUMN   = 13;  ///< Only shown with fans.
/// Force, friction and pressure in x, y and z; those in z are only shown in 3D.
constexpr std::array<std::array<int, 3>, 3> FORCE_COLUMNS{{{1, 2, 8}, {3, 4, 9}, {5, 6, 10}}};

/// Force on one wall, or on all, in 2D [N/m] or 3D [N].
struct ForceRow
{
    QString                        name;
    std::array<Eigen::Vector3d, 3> parts;  ///< Total, friction, pressure.
};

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
    if (side == "back" || side == "front")
        return side == "back" ? "Back wall" : "Front wall";
    if (side == "left" || side == "right")
        return side == "left" ? "Left wall" : "Right wall";
    return QString::fromStdString(side);  // of a mesh file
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
                               "Pressure x", "Pressure y", "Heat, W/m", "Force z, N", "Friction z",
                               "Pressure z", "Flow in, m²/s", "Torque, N",
                               "Pressure rise, Pa"});
    // Each z next to its y, and the heat next to the name.
    m_forces->header()->moveSection(FORCE_COLUMNS[2][2], FORCE_COLUMNS[2][1] + 1);
    m_forces->header()->moveSection(m_forces->header()->visualIndex(FORCE_COLUMNS[1][2]),
                                    FORCE_COLUMNS[1][1] + 1);
    m_forces->header()->moveSection(m_forces->header()->visualIndex(FORCE_COLUMNS[0][2]),
                                    FORCE_COLUMNS[0][1] + 1);
    m_forces->header()->moveSection(m_forces->header()->visualIndex(HEAT_COLUMN), 1);
    // What a fan is judged by comes before the forces.
    m_forces->header()->moveSection(m_forces->header()->visualIndex(RISE_COLUMN), 1);
    m_forces->header()->moveSection(m_forces->header()->visualIndex(FLOW_COLUMN), 1);
    m_forces->header()->moveSection(m_forces->header()->visualIndex(TORQUE_COLUMN), 1);
    for (const auto& columns : FORCE_COLUMNS)
        m_forces->hideColumn(columns[2]);
    for (const int column : {HEAT_COLUMN, FLOW_COLUMN, TORQUE_COLUMN, RISE_COLUMN})
        m_forces->hideColumn(column);
    m_forces->headerItem()->setToolTip(
        TORQUE_COLUMN, "Of the fluid on everything that turns, around the axis and per metre of "
                       "depth. Counter-clockwise is positive.");
    m_forces->headerItem()->setToolTip(
        0, "Force of the fluid on each wall, in 2D per metre of depth. Pressure counts from 0 at the "
           "outlet. In a closed box its level is arbitrary, so only the sum over all walls "
           "has a meaning.");
    m_forces->header()->setStretchLastSection(false);
    m_forces->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    return m_forces;
}

std::vector<QStringList> BottomPane::forcesTable() const
{
    std::vector<QStringList> table(static_cast<std::size_t>(m_forces->topLevelItemCount()) + 1);
    const QHeaderView* header = m_forces->header();
    for (int visual = 0; visual < header->count(); ++visual)
    {
        const int column = header->logicalIndex(visual);
        if (m_forces->isColumnHidden(column))
            continue;
        table.front() << m_forces->headerItem()->text(column);
        for (int k = 0; k < m_forces->topLevelItemCount(); ++k)
            table[static_cast<std::size_t>(k) + 1] << m_forces->topLevelItem(k)->text(column);
    }
    return table;
}

void BottomPane::setForces(const FlowSnapshot* snapshot)
{
    // The columns fit their text again once at the end, not after every cell.
    m_forces->header()->setSectionResizeMode(QHeaderView::Fixed);
    const auto fit = qScopeGuard([this] { m_forces->header()->setSectionResizeMode(QHeaderView::ResizeToContents); });
    // Rows are kept while the run goes on, so that a selection stays.
    std::vector<ForceRow> rows;
    const bool volume = snapshot && snapshot->volume;
    const auto add    = [&rows](const QString& name, const auto& force) {
        ForceRow row{name, {}};
        std::size_t part = 0;
        for (const auto& vector : {force.total(), force.viscous, force.pressure})
        {
            row.parts[part].setZero();
            row.parts[part++].head(vector.size()) = vector;
        }
        rows.push_back(std::move(row));
    };
    if (snapshot && snapshot->step > 0)
    {
        for (const WallForce& force : snapshot->forces)
            add(wallName(force.wall, snapshot->boundaries), force);
        if (volume)
            for (const WallForceIn<3>& force : snapshot->volume->forces)
                add(wallName(force.wall, snapshot->boundaries), force);
    }
    if (!rows.empty())
    {
        ForceRow sum{"All walls", {}};
        for (std::size_t part = 0; part < sum.parts.size(); ++part)
        {
            sum.parts[part].setZero();
            for (const ForceRow& row : rows)
                sum.parts[part] += row.parts[part];
        }
        rows.push_back(std::move(sum));
    }
    double largest = 0.0;
    for (const ForceRow& row : rows)
        for (const Eigen::Vector3d& part : row.parts)
            largest = std::max(largest, part.cwiseAbs().maxCoeff());
    // Below the walls: what turns, and what is open.
    const bool turns = !rows.empty() && snapshot->torque;
    const int  open  = !rows.empty() ? static_cast<int>(snapshot->inflow.size()) : 0;
    const int  count = static_cast<int>(rows.size());
    const int  all   = count + (turns ? 1 : 0) + open;
    while (m_forces->topLevelItemCount() > all)
        delete m_forces->takeTopLevelItem(all);
    while (m_forces->topLevelItemCount() < all)
        m_forces->addTopLevelItem(makeOwned<QTreeWidgetItem>());
    for (int k = 0; k < all; ++k)
        for (int column = 0; column < m_forces->columnCount(); ++column)
            m_forces->topLevelItem(k)->setText(column, {});
    if (turns)
    {
        m_forces->topLevelItem(count)->setText(0, "Rotor");
        m_forces->topLevelItem(count)->setText(TORQUE_COLUMN,
                                               QString::number(*snapshot->torque, 'g', 5));
    }
    for (int k = 0; k < open; ++k)
    {
        const auto& [side, flow] = snapshot->inflow[static_cast<std::size_t>(k)];
        const QString name       = QString::fromStdString(side);
        QTreeWidgetItem* item    = m_forces->topLevelItem(all - open + k);
        item->setText(0, name.left(1).toUpper() + name.mid(1));
        item->setText(FLOW_COLUMN, QString::number(flow, 'g', 5));
        if (const auto rise = snapshot->fanRise.find(side); rise != snapshot->fanRise.end())
            item->setText(RISE_COLUMN, QString::number(rise->second, 'g', 5));
    }
    m_forces->setColumnHidden(FLOW_COLUMN, open == 0);
    m_forces->setColumnHidden(TORQUE_COLUMN, !turns);
    m_forces->setColumnHidden(RISE_COLUMN, open == 0 || snapshot->fanRise.empty());
    for (int k = 0; k < count; ++k)
    {
        const ForceRow&  row  = rows[static_cast<std::size_t>(k)];
        QTreeWidgetItem* item = m_forces->topLevelItem(k);
        item->setText(0, row.name);
        for (std::size_t part = 0; part < row.parts.size(); ++part)
            for (std::size_t axis = 0; axis < 3; ++axis)
            {
                const double value = row.parts[part][static_cast<Eigen::Index>(axis)];
                item->setText(FORCE_COLUMNS[part][axis], std::abs(value) < FORCE_NOISE * largest
                                                             ? QString("0")
                                                             : QString::number(value, 'g', 5));
            }
    }
    for (const auto& columns : FORCE_COLUMNS)
        m_forces->setColumnHidden(columns[2], !volume);
    const bool whole = volume || (snapshot && snapshot->axisDistance);  // not per metre of depth
    m_forces->headerItem()->setText(1, whole ? "Force x, N" : "Force x, N/m");
    m_forces->headerItem()->setText(2, whole ? "Force y, N" : "Force y, N/m");
    m_forces->headerItem()->setText(
        FLOW_COLUMN, snapshot && snapshot->massFlow ? (whole ? "Mass in, kg/s" : "Mass in, kg/(s·m)")
                     : whole                        ? "Flow in, m³/s"
                                                    : "Flow in, m²/s");
    const bool allAround = volume || (snapshot && snapshot->massFlow && whole);
    m_forces->headerItem()->setText(HEAT_COLUMN, allAround ? "Heat, W" : "Heat, W/m");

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
        for (const SettingObject& object : document.objects())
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
