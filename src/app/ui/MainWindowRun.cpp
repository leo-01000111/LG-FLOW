// Runs of the solver, what they leave behind and the lines of the console.
#include "core/ConsoleCommand.hpp"
#include "core/ResultExport.hpp"
#include "ui/BottomPane.hpp"
#include "ui/CentrePane.hpp"
#include "ui/MainWindow.hpp"
#include "ui/ResidualPlot.hpp"

#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>

#include <algorithm>

namespace
{
constexpr std::size_t KEPT_RUNS = 30;
constexpr long long   KEPT_CELLS = 2000000;  ///< Fields of older runs would fill the memory.
}

bool MainWindow::isRunning() const { return m_cancel != nullptr; }

void MainWindow::limitSteps(int steps) { m_stepLimit = steps; }

void MainWindow::startRun()
{
    if (isRunning() || m_document.path().isEmpty())
        return;
    seal();
    if (!m_document.blockingProblems().empty())
    {
        showTab(BottomPane::PROBLEMS);
        return;
    }

    m_cancel = std::make_shared<std::atomic_bool>(false);
    RunRequest request;
    request.run           = ++m_run;
    request.config        = m_document.toConfig();
    request.maxIterations = m_stepLimit > 0 ? std::min(m_stepLimit, m_document.maxIterations())
                                            : m_document.maxIterations();
    request.snapshotSteps = m_snapshotSteps;
    request.timeStep      = m_document.timeStep();
    request.nx            = m_document.value("mesh.Nx").toInt();
    request.ny            = m_document.value("mesh.Ny").toInt();
    request.lx            = m_document.value("mesh.Lx").toDouble();
    request.ly            = m_document.value("mesh.Ly").toDouble();
    request.size          = m_document.characteristicSize();
    request.speed         = m_document.largestBoundarySpeed();
    request.boundaries    = m_document.boundaries();
    request.rayleigh      = m_document.hasHeat() ? m_document.value("=ra").toDouble() : 0.0;
    request.cancel        = m_cancel;

    m_pending          = {};
    m_pending.caseName = m_cases->currentText();
    for (const Setting& s : m_document.settings())
        if (!s.view && m_document.isEdited(s.key))
            m_pending.changes << s.key + " = " + m_document.value(s.key);
    m_pending.mesh = QString("%1 × %2").arg(request.nx).arg(request.ny);
    if (m_document.usesMeshFile())
        m_pending.mesh = m_document.value("=cells") + " cells";
    else if (m_document.is3D())
        m_pending.mesh += " × " + m_document.value("mesh.Nz");
    const QString scheme = m_document.value("solver.convection_scheme");
    for (const Choice& c : m_document.find("solver.convection_scheme")->choices)
        if (c.value.compare(scheme, Qt::CaseInsensitive) == 0)
            m_pending.scheme = c.label;
    m_pending.runText = m_document.toText();

    m_runText = m_pending.runText;
    m_snapshot.reset();
    m_step  = 0;
    m_state = "Solving";
    m_clock.start();
    m_centre->hideError();
    m_dock->residuals()->clear();
    m_centre->setSnapshot(nullptr);
    m_centre->setGeometryPreview(request.lx, request.ly, request.nx, request.ny);
    m_dock->say("Run started, Re " + m_document.value("=re"));
    updateStatus();

    SolverWorker* worker = m_worker;
    QMetaObject::invokeMethod(worker, [worker, request] { worker->run(request); },
                              Qt::QueuedConnection);
}

void MainWindow::stopRun()
{
    if (m_cancel)
        m_cancel->store(true);
}

void MainWindow::onSnapshot(SnapshotPtr snapshot)
{
    if (snapshot->run != m_run)
        return;
    m_snapshot = std::move(snapshot);
    m_step     = m_snapshot->step;
    m_pending.residuals.insert(m_pending.residuals.end(), m_snapshot->newResiduals.begin(),
                               m_snapshot->newResiduals.end());
    for (const std::string& warning : m_snapshot->warnings)
        m_dock->warn(QString::fromStdString(warning));
    m_dock->residuals()->append(m_snapshot->newResiduals);
    m_centre->setSnapshot(m_snapshot);
    m_dock->setForces(m_snapshot.get());
    updateStatus();
    emit stepShown(m_step);
}

void MainWindow::onFinished(int run, RunOutcome outcome, int step, const QString& message)
{
    if (run != m_run)
        return;
    m_cancel.reset();
    m_step = step;
    // Flashes the taskbar button when the user has turned to another window.
    if (m_persistent)
        QApplication::alert(this);
    switch (outcome)
    {
    case RunOutcome::CONVERGED:
        m_state = "Converged";
        break;
    case RunOutcome::STEP_LIMIT:
        m_state = "Stopped at the step limit";
        break;
    case RunOutcome::STOPPED:
        m_state = "Stopped";
        break;
    case RunOutcome::FAILED:
        m_state = "Run failed";
        showError(message);
        break;
    }
    recordRun(outcome == RunOutcome::FAILED);
    updateStatus();
    emit runEnded();
}

void MainWindow::recordRun(bool failed)
{
    RunRecord record = std::move(m_pending);
    m_pending        = {};
    record.number    = ++m_runNumber;
    record.steps     = m_step;
    m_milliseconds   = m_clock.elapsed();
    record.milliseconds = m_milliseconds;
    record.state     = m_state;
    record.snapshot  = m_snapshot;
    if (m_snapshot)
    {
        record.residual = m_snapshot->velocityResidual;
        if (!failed && m_snapshot->grid && m_snapshot->step > 0)
            record.error = referenceSummary(
                *m_snapshot->grid, {m_snapshot->boundaries, m_snapshot->lx, m_snapshot->ly,
                                    m_snapshot->ny, m_snapshot->nu,
                                    m_snapshot->meshEdges != nullptr});
    }
    m_shownRun = record.number;
    m_dock->say(QString("Run %1: %2 after %3 steps, residual %4%5")
                    .arg(record.number)
                    .arg(record.state.toLower())
                    .arg(record.steps)
                    .arg(record.residual, 0, 'e', 1)
                    .arg(record.error.isEmpty() ? QString() : ", reference RMS " + record.error));
    m_runs.push_back(std::move(record));
    long long cells = 0;
    for (const RunRecord& run : m_runs)
        if (run.snapshot)
            cells += run.snapshot->cells();
    // The last two stay whatever their size, so that they can be compared.
    while (m_runs.size() > 2 && (m_runs.size() > KEPT_RUNS || cells > KEPT_CELLS))
    {
        if (const SnapshotPtr& old = m_runs.front().snapshot)
            cells -= old->cells();
        m_runs.pop_front();
    }
    m_dock->setRuns(m_runs);
}

const RunRecord* MainWindow::findRun(int number) const
{
    for (const RunRecord& run : m_runs)
        if (run.number == number)
            return &run;
    return nullptr;
}

void MainWindow::showRun(int number)
{
    const RunRecord* record = findRun(number);
    if (!record || isRunning())
        return;
    m_shownRun = number;
    m_snapshot = record->snapshot;
    m_step     = record->steps;
    m_milliseconds = record->milliseconds;
    // A run of other settings says so instead of asking to run again.
    const bool current = record->runText == m_document.toText();
    m_runText = current ? record->runText : std::string();
    m_state   = current ? record->state : QString("Showing run %1").arg(number);
    m_dock->residuals()->clear();
    m_dock->residuals()->append(record->residuals);
    m_centre->setSnapshot(m_snapshot);
    m_dock->setForces(m_snapshot.get());
    updateStatus();
}

void MainWindow::compareRun(int number)
{
    const RunRecord* record = findRun(number);
    m_centre->setCompare(record ? record->snapshot : nullptr,
                         record ? QString("Run %1").arg(number) : QString());
}

bool MainWindow::exportTo(const QString& folder)
{
    if (!m_snapshot || m_snapshot->step == 0)
    {
        showError("There is no result to export. Run the case first.");
        return false;
    }
    const RunRecord* shown = findRun(m_shownRun);
    const auto& residuals  = isRunning() || !shown ? m_pending.residuals : shown->residuals;
    try
    {
        exportResults(folder, *m_snapshot, residuals, m_document.value("output.vtk_format"));
    }
    catch (const std::exception& e)
    {
        showError("The results were not written. Choose a folder you can write to, and check "
                  "the VTK format. " + QString::fromStdString(e.what()));
        return false;
    }
    m_dock->say(QString("Exported %1, history.csv and forces.csv to %2")
                    .arg(m_snapshot->volume ? "result.vtk" : "result.vtu",
                         QDir::toNativeSeparators(folder)));
    return true;
}

void MainWindow::chooseExport()
{
    seal();
    if (!m_snapshot || m_snapshot->step == 0)
    {
        showError("There is no result to export. Run the case first.");
        return;
    }
    // lgflow resolves output.dir from the folder that holds cases/.
    const QDir base(QFileInfo(m_casesRoot).absolutePath());
    const QString offered = QDir::cleanPath(base.absoluteFilePath(m_document.value("output.dir")));
    // The dialog can only start in a folder that exists.
    QString start = offered;
    while (!QFileInfo::exists(start) && start != QFileInfo(start).absolutePath())
        start = QFileInfo(start).absolutePath();

    QFileDialog dialog(this, "Export results", start);
    dialog.setFileMode(QFileDialog::Directory);
    dialog.setOption(QFileDialog::DontUseNativeDialog, !m_persistent);
    if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty())
        return;
    const QString folder = dialog.selectedFiles().first();
    const QDir chosen(folder);
    if ((chosen.exists("result.vtu") || chosen.exists("result.vtk") || chosen.exists("history.csv")
         || chosen.exists("forces.csv"))
        && QMessageBox::warning(this, "Replace files?",
                                QDir::toNativeSeparators(folder)
                                    + " already holds results. Replace them?",
                                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel)
               != QMessageBox::Yes)
        return;
    exportTo(folder);
}

void MainWindow::command(const QString& line)
{
    using Kind = ConsoleRequest::Kind;
    seal();
    const ConsoleRequest request = parseConsoleLine(line, m_document);
    switch (request.kind)
    {
    case Kind::SET:
        // The echo of the change is the record of the line.
        if (m_document.value(request.key) == request.value)
            m_dock->echo(request.key + " = " + request.value);
        setSetting(request.key, request.value);
        if (const Setting* setting = m_document.find(request.key))
            selectObject(setting->objectId);
        break;
    case Kind::SHOW:
        m_dock->echo(line);
        m_dock->say(request.key + " = " + m_document.value(request.key));
        break;
    case Kind::RUN:
        m_dock->echo("run");
        if (!m_document.blockingProblems().empty())
            m_dock->warn("Fix the problems first. They are listed under Problems.");
        else
            startRun();
        break;
    case Kind::STOP:
        m_dock->echo("stop");
        stopRun();
        break;
    case Kind::UNDO:
        m_dock->echo("undo");
        undo();
        break;
    case Kind::REDO:
        m_dock->echo("redo");
        redo();
        break;
    case Kind::HELP:
        m_dock->echo("help");
        m_dock->say(consoleHelp());
        break;
    case Kind::ERROR:
        m_dock->echo(line);
        m_dock->warn(request.message);
        break;
    }
}
