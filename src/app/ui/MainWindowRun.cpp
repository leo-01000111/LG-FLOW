// Runs of the solver, what they leave behind and the lines of the console.
#include "core/ConsoleCommand.hpp"
#include "core/ResultExport.hpp"
#include "core/RunAdvice.hpp"
#include "core/RunReport.hpp"
#include "ui/BottomPane.hpp"
#include "ui/CentrePane.hpp"
#include "ui/FrameBar.hpp"
#include "ui/MainWindow.hpp"
#include "ui/SketchPane.hpp"
#include "ui/ResidualPlot.hpp"
#include "ui/Style.hpp"

#include <QApplication>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QProgressDialog>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>

namespace
{
constexpr std::size_t KEPT_RUNS = 30;
constexpr long long   KEPT_CELLS = 2000000;  ///< Fields of older runs would fill the memory.
constexpr QSize       REPORT_PLOT{900, 260};  ///< Residuals in a report.
}

bool MainWindow::isRunning() const { return m_cancel != nullptr; }

void MainWindow::limitSteps(int steps) { m_stepLimit = steps; }

void MainWindow::startRun() { launch(false); }

void MainWindow::continueRun()
{
    if (canContinue())
        launch(true);
}

bool MainWindow::canContinue() const
{
    return !isRunning() && m_restart.state && m_restart.path == m_document.path();
}

void MainWindow::launch(bool resume)
{
    if (isRunning() || m_document.path().isEmpty())
        return;
    seal();
    if (m_sketching && m_sketch.isChanged())
    {
        setStage(Stage::GEOMETRY);
        m_sketchPane->showMessage("Save or close the sketch before running the case.");
        return;
    }
    if (m_sketching)
        closeSketch();
    if (!m_document.blockingProblems().empty())
    {
        showTab(BottomPane::PROBLEMS);
        return;
    }
    if (!m_document.isDriven())
    {
        setStage(Stage::PHYSICS);
        showError("Nothing moves the fluid yet. Give a side a speed or a pressure.");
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
    request.lx            = m_document.width();
    request.ly            = m_document.height();
    request.size          = m_document.flowLength();
    request.speed         = m_document.largestBoundarySpeed();
    request.viscosity     = m_document.kinematicViscosity();
    request.boundaries    = m_document.boundaries();
    request.rayleigh      = m_document.hasHeat() ? m_document.value("=ra").toDouble() : 0.0;
    request.cancel        = m_cancel;
    if (resume)
        request.start = m_restart.state;
    else
        m_restart = {};
    m_earlier = resume ? m_restart.milliseconds : 0;
    m_frames  = std::make_shared<FrameStore>(m_restart.frames);

    m_pending          = {};
    m_pending.caseName = caseTitle();
    for (const Setting& s : m_document.settings())
        if (!s.view && m_document.isEdited(s.key))
            m_pending.changes << s.key + " = " + m_document.value(s.key);
    m_pending.mesh = QString("%1 × %2").arg(request.nx).arg(request.ny);
    if (m_document.hasFreeMesh())
        m_pending.mesh = m_document.value("=cells") + " cells";
    else if (m_document.is3D())
        m_pending.mesh += " × " + m_document.value("mesh.Nz");
    const QString scheme = m_document.value("solver.convection_scheme");
    for (const Choice& c : m_document.find("solver.convection_scheme")->choices)
        if (c.value.compare(scheme, Qt::CaseInsensitive) == 0)
            m_pending.scheme = c.label;
    m_pending.runText = m_document.fingerprint();
    if (resume)
        m_pending.residuals = m_restart.residuals;

    m_runText = m_pending.runText;
    m_snapshot.reset();
    m_step  = 0;
    m_state = "Solving";
    m_clock.start();
    m_centre->hideError();
    setStage(Stage::SOLVE);
    m_dock->residuals()->clear();
    if (resume)
        m_dock->residuals()->append(m_pending.residuals);
    m_centre->setWaiting(true);
    m_centre->setFrames(nullptr);
    m_centre->setSnapshot(nullptr);
    m_centre->setGeometryPreview(request.lx, request.ly, request.nx, request.ny);
    m_dock->say((resume ? "Run continued, Re " : "Run started, Re ") + m_document.value("=re"));
    updateStatus();

    SolverWorker* worker = m_worker;
    QMetaObject::invokeMethod(worker, [worker, request] { worker->run(request); },
                              Qt::QueuedConnection);
}

void MainWindow::makeMesh()
{
    if (m_meshing || !m_document.usesDrawing())
        return;
    seal();
    m_meshing = true;
    m_centre->hideError();
    documentChanged();
    SolverWorker* worker = m_worker;
    QMetaObject::invokeMethod(worker,
                              [worker, config = m_document.toConfig(), key = m_document.meshKey()] {
                                  worker->makeMesh(config, key);
                              },
                              Qt::QueuedConnection);
}

void MainWindow::onMesh(const QString& key, PlaneMeshPtr mesh, const QString& problem)
{
    m_meshing = false;
    if (mesh)
        m_document.takeRunMesh(key, std::move(mesh));
    else
        showError(problem);
    documentChanged();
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
    m_frames->add(*m_snapshot);
    m_centre->setWaiting(false);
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

void MainWindow::onState(int run, CheckpointPtr state)
{
    if (run == m_run)
        m_restart = {std::move(state), m_document.path(), m_pending.residuals, m_earlier + m_clock.elapsed(),
                     *m_frames};
}

void MainWindow::onFinished(int run, RunOutcome outcome, int step, const QString& message)
{
    if (run != m_run)
        return;
    m_cancel.reset();
    m_step = step;
    m_centre->setWaiting(false);
    // Flashes the taskbar button when the user has turned to another window.
    if (m_persistent)
        QApplication::alert(this);
    switch (outcome)
    {
    case RunOutcome::CONVERGED:
        m_state = "Converged";
        break;
    case RunOutcome::STEP_LIMIT:
        m_state = STEP_LIMIT;
        if (m_snapshot)
            if (const QString advice = adviceForUnsettled(
                    m_pending.residuals, *m_snapshot,
                    m_document.value("solver.convection_scheme").compare("upwind", Qt::CaseInsensitive) == 0);
                !advice.isEmpty())
                showError(advice);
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
    m_milliseconds   = m_earlier + m_clock.elapsed();
    record.milliseconds = m_milliseconds;
    record.state     = m_state;
    record.snapshot  = m_snapshot;
    if (m_frames && m_frames->size() > 1)
    {
        // Those of older runs go first where the memory is not enough for all.
        std::size_t bytes = m_frames->bytes();
        for (auto run = m_runs.rbegin(); run != m_runs.rend(); ++run)
            if (run->frames && (bytes += run->frames->bytes()) > FrameStore::BUDGET)
                run->frames.reset();
        record.frames = m_frames;
    }
    m_frames.reset();
    m_centre->setFrames(record.frames);
    if (m_snapshot)
    {
        record.residual = m_snapshot->velocityResidual;
        if (!failed && m_snapshot->grid && m_snapshot->step > 0)
            record.error = referenceSummary(
                *m_snapshot->grid, {m_snapshot->boundaries, m_snapshot->lx, m_snapshot->ly,
                                    m_snapshot->ny, m_snapshot->nu,
                                    m_snapshot->meshEdges != nullptr});
    }
    // A mesh around a shape has far more cells than the grid it starts from.
    if (m_snapshot && m_snapshot->meshCells > 0
        && (m_snapshot->volume ? m_document.hasShape() || m_document.adapts() : m_snapshot->meshEdges != nullptr))
        record.mesh = QString("%1 cells").arg(m_snapshot->meshCells);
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
    const bool current = record->runText == m_document.fingerprint();
    m_runText = current ? record->runText : std::string();
    m_state   = current ? record->state : QString("Showing run %1").arg(number);
    m_dock->residuals()->clear();
    m_dock->residuals()->append(record->residuals);
    m_centre->setFrames(record->frames);
    m_centre->setSnapshot(m_snapshot);
    m_dock->setForces(m_snapshot.get());
    updateStatus();
}

void MainWindow::showFrame(int index)
{
    const RunRecord* record = findRun(m_shownRun);
    if (isRunning() || !record || !record->frames || index < 0 || index >= record->frames->size())
        return;
    const FrameStore& frames = *record->frames;
    // The run itself has its end in full precision.
    const bool end = record->snapshot && record->snapshot->step == frames.step(index);
    m_snapshot     = end ? record->snapshot : frames.at(index);
    m_step         = m_snapshot->step;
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
    const RunRecord* shown = isRunning() ? nullptr : findRun(m_shownRun);
    const auto& residuals  = !shown ? m_pending.residuals : shown->residuals;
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
    for (RunRecord& run : m_runs)
        if (shown && run.number == shown->number)
            run.exported = true;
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

bool MainWindow::exportFramesTo(const QString& folder)
{
    const RunRecord* shown = isRunning() ? nullptr : findRun(m_shownRun);
    if (!shown || !shown->frames)
    {
        showError("There are no frames to export. Only a finished run in time has them.");
        return false;
    }
    const std::shared_ptr<const FrameStore> frames = shown->frames;
    m_centre->frameBar()->setPlaying(false);
    QProgressDialog progress("Writing the frames…", "Cancel", 0, frames->size(), this);
    progress.setWindowTitle("Export frames");
    progress.setWindowModality(Qt::WindowModal);
    try
    {
        if (!exportFrames(folder, *frames, m_document.value("output.vtk_format"), [&](int index) {
                progress.setValue(index);
                return !progress.wasCanceled();
            }))
        {
            m_dock->say("Export of the frames cancelled. Those already written are still there.");
            return false;
        }
    }
    catch (const std::exception& e)
    {
        showError("The frames were not written. Choose a folder you can write to, and check "
                  "the VTK format. " + QString::fromStdString(e.what()));
        return false;
    }
    progress.setValue(frames->size());
    m_dock->say(QString("Exported %1 frames to %2. Open %3 in ParaView to play them.")
                    .arg(QString::number(frames->size()), QDir::toNativeSeparators(folder),
                         seriesFile(*m_snapshot)));
    return true;
}

void MainWindow::chooseFramesExport()
{
    seal();
    const RunRecord* shown = isRunning() ? nullptr : findRun(m_shownRun);
    if (!shown || !shown->frames)
    {
        (void)exportFramesTo({});  // says why
        return;
    }
    QFileDialog dialog(this, "Export frames",
                       QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));
    dialog.setFileMode(QFileDialog::Directory);
    dialog.setOption(QFileDialog::DontUseNativeDialog, !m_persistent);
    if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty())
        return;
    const QString folder = dialog.selectedFiles().first();
    if (!QDir(folder).entryList({"frame_*.vtu", "frame_*.vtk"}, QDir::Files).isEmpty()
        && QMessageBox::warning(this, "Replace files?",
                                QDir::toNativeSeparators(folder) + " already holds frames. Replace them?",
                                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel)
               != QMessageBox::Yes)
        return;
    exportFramesTo(folder);
}

bool MainWindow::reportTo(const QString& path)
{
    const RunRecord* shown = isRunning() ? nullptr : findRun(m_shownRun);
    if (!shown || !m_snapshot || m_snapshot->step == 0)
    {
        showError(isRunning() ? "The report needs a finished run. Wait for this one, or stop it."
                              : "There is no result to report on. Run the case first.");
        return false;
    }
    RunReport report;
    report.caseName = shown->caseName;
    report.version  = QCoreApplication::applicationVersion();
    report.when     = QDateTime::currentDateTime();
    report.state    = shown->state;
    report.facts    = reportFacts(*shown);
    report.settings = QString::fromStdString(shown->runText);
    report.forces   = m_dock->forcesTable();

    // Dark pictures would waste ink.
    Style::apply(makeTheme(m_palette, false));
    m_centre->refresh();
    report.pictures = m_centre->pictures();
    ResidualPlot plot;
    plot.resize(REPORT_PLOT);
    plot.append(shown->residuals);
    report.pictures.emplace_back("Residuals", plot.grab().toImage());
    applyTheme();

    QSaveFile file(path);
    const QByteArray page = reportPage(report).toUtf8();
    if (!file.open(QIODevice::WriteOnly) || file.write(page) != page.size() || !file.commit())
    {
        showError("The report was not written. Choose a folder you can write to. "
                  + file.errorString());
        return false;
    }
    m_dock->say("Report of run " + QString::number(shown->number) + " written to "
                + QDir::toNativeSeparators(path));
    return true;
}

void MainWindow::chooseReport()
{
    seal();
    const RunRecord* shown = findRun(m_shownRun);
    if (isRunning() || !shown || !m_snapshot || m_snapshot->step == 0)
    {
        (void)reportTo({});  // says why
        return;
    }
    const QString folder = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    QString       name   = shown->caseName;
    name.replace(QRegularExpression("[^\\w=., -]"), "_");
    QFileDialog dialog(this, "Write a report", folder, "Web page (*.html)");
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setDefaultSuffix("html");
    dialog.selectFile(QString("%1, run %2.html").arg(name).arg(shown->number));
    dialog.setOption(QFileDialog::DontUseNativeDialog, !m_persistent);
    if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty())
        return;
    const QString path = dialog.selectedFiles().first();
    if (reportTo(path) && m_persistent)
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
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
    case Kind::CONTINUE:
        m_dock->echo("continue");
        if (canContinue() && m_document.blockingProblems().empty())
            continueRun();
        else
            m_dock->warn("There is no run to go on with, or the case has problems.");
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
