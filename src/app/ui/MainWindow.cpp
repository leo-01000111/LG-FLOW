#include "ui/MainWindow.hpp"

#include "io/CaseCatalog.hpp"
#include "ui/CaseTree.hpp"
#include "ui/CentrePane.hpp"
#include "ui/CommandPalette.hpp"
#include "ui/ResidualPlot.hpp"
#include "ui/SettingsForm.hpp"
#include "ui/Style.hpp"
#include "ui/Widgets.hpp"

#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QShortcut>
#include <QSplitter>
#include <QStyleHints>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <exception>

using Widgets::button;
using Widgets::column;
using Widgets::label;
using Widgets::strip;

namespace
{
class LogoMark : public QWidget
{
public:
    LogoMark() { setFixedSize(24, 24); }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        Style::paintLogo(painter, rect());
    }
};
}  // namespace

MainWindow::MainWindow(const QString& casesRoot, bool persistent, QWidget* parent)
    : QMainWindow(parent), m_casesRoot(casesRoot), m_persistent(persistent)
{
    setWindowTitle("LG-Flow");
    setMinimumSize(1100, 700);
    resize(1360, 840);

    if (m_persistent)
    {
        QSettings settings;
        m_appearance = static_cast<Appearance>(
            std::clamp(settings.value("appearance", 0).toInt(), 0, 2));
        m_palette = settings.value("colours").toString() == "warm" ? PaletteId::WARM
                                                                   : PaletteId::COOL;
    }

    auto* root = makeOwned<QWidget>();
    root->setObjectName("root");
    auto* layout = makeOwned<QVBoxLayout>(root);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(1);

    auto* split = makeOwned<QSplitter>(Qt::Horizontal);
    split->setHandleWidth(1);
    split->setChildrenCollapsible(false);
    QWidget* top = buildTopBar();
    split->addWidget(buildTree());
    split->addWidget(buildCentre());
    split->addWidget(buildSettings());
    split->setStretchFactor(1, 1);
    split->setSizes({248, 796, 316});

    layout->addWidget(top);
    layout->addWidget(split, 1);
    layout->addWidget(buildFooter());
    setCentralWidget(root);
    m_search = makeOwned<CommandPalette>(root);
    buildShortcuts();

    m_worker = makeOwned<SolverWorker>();
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(m_worker, &SolverWorker::snapshotReady, this, &MainWindow::onSnapshot);
    connect(m_worker, &SolverWorker::finished, this, &MainWindow::onFinished);
    m_thread.start();

    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this] {
        if (m_appearance == Appearance::SYSTEM)
            applyTheme();
    });
    setAppearance(m_appearance);

    scanCases();
    m_tree->select(m_object);
}

MainWindow::~MainWindow()
{
    // A field with the focus reports "finished" while the widgets are torn down,
    // after the members it would write to are gone.
    m_form->disconnect(this);
    stopRun();
    m_thread.quit();
    m_thread.wait();
}

QWidget* MainWindow::buildTopBar()
{
    QHBoxLayout* layout = nullptr;
    QWidget* bar = strip("bar", 42, &layout);
    layout->addWidget(makeOwned<LogoMark>());
    auto* name = label("LG-Flow", "title");
    name->setStyleSheet("font-size: 16px;");
    layout->addWidget(name);
    layout->addSpacing(14);

    m_cases = makeOwned<QComboBox>();
    m_cases->setMinimumWidth(230);
    m_cases->setAccessibleName("Case");
    m_cases->setToolTip("Case file");
    connect(m_cases, &QComboBox::activated, this, [this](int index) {
        const QString path = m_cases->itemData(index).toString();
        if (path == m_document.path())
            return;
        if (!confirmDiscard() || !openCase(path))
            m_cases->setCurrentIndex(m_cases->findData(m_document.path()));
    });
    layout->addWidget(m_cases);
    auto* open = button("Open…", "Open a case file (Ctrl+O)");
    connect(open, &QPushButton::clicked, this, &MainWindow::openFile);
    layout->addWidget(open);
    auto* save = button("Save as…", "Save the case to a .cfg file (Ctrl+S)");
    connect(save, &QPushButton::clicked, this, &MainWindow::saveAs);
    layout->addWidget(save);
    layout->addStretch(1);

    auto* find = button("Find a setting, object or command   Ctrl K", "Search (Ctrl+K)");
    find->setObjectName("find");
    find->setAccessibleName("Find a setting, object or command");
    find->setMinimumWidth(170);
    find->setMaximumWidth(360);
    connect(find, &QPushButton::clicked, this, &MainWindow::openSearch);
    layout->addWidget(find, 3);
    m_undoButton = button("Undo", "Take back the last change (Ctrl+Z)");
    m_redoButton = button("Redo", "Repeat the change just undone (Ctrl+Y)");
    connect(m_undoButton, &QPushButton::clicked, this, &MainWindow::undo);
    connect(m_redoButton, &QPushButton::clicked, this, &MainWindow::redo);
    layout->addWidget(m_undoButton);
    layout->addWidget(m_redoButton);

    auto* preferences = button("Preferences", "Appearance and colours (Ctrl+,)");
    connect(preferences, &QPushButton::clicked, this, &MainWindow::choosePreferences);
    layout->addWidget(preferences);
    m_runButton = button("Run", "Run (F5)");
    m_runButton->setProperty("kind", "main");
    connect(m_runButton, &QPushButton::clicked, this,
            [this] { isRunning() ? stopRun() : startRun(); });
    layout->addWidget(m_runButton);
    return bar;
}

QWidget* MainWindow::buildTree()
{
    QVBoxLayout* layout = nullptr;
    QWidget* pane = column("panel", &layout);
    pane->setMinimumWidth(190);

    QHBoxLayout* head = nullptr;
    QWidget* bar = strip("bar", 34, &head);
    head->setContentsMargins(8, 0, 8, 0);
    head->setSpacing(6);
    auto* filter = makeOwned<QLineEdit>();
    filter->setPlaceholderText("Filter");
    filter->setAccessibleName("Filter the tree");
    filter->setClearButtonEnabled(true);
    auto* changed = button("Edited", "Show only objects with edited settings");
    changed->setProperty("kind", "small");
    changed->setCheckable(true);
    head->addWidget(filter, 1);
    head->addWidget(changed);
    layout->addWidget(bar);

    m_tree = makeOwned<CaseTree>();
    layout->addWidget(m_tree, 1);
    const auto apply = [this, filter, changed] {
        m_tree->setFilter(filter->text(), changed->isChecked());
    };
    connect(filter, &QLineEdit::textChanged, this, apply);
    connect(changed, &QPushButton::toggled, this, apply);
    connect(m_tree, &CaseTree::objectSelected, this, [this](const QString& id) {
        seal();
        m_object = id;
        m_form->setObject(id);
        updateSelection();
    });
    return pane;
}

QWidget* MainWindow::buildCentre()
{
    m_centre = makeOwned<CentrePane>();
    connect(m_centre, &CentrePane::sideClicked, this, &MainWindow::selectObject);
    connect(m_centre, &CentrePane::sectionPressed, this, [this] { selectObject("section"); });
    connect(m_centre, &CentrePane::sectionMoved, this, &MainWindow::moveSection);
    connect(m_centre, &CentrePane::sectionReleased, this, &MainWindow::seal);

    QVBoxLayout* dockLayout = nullptr;
    QWidget* dock = column("view", &dockLayout);
    QHBoxLayout* head = nullptr;
    QWidget* headBar = strip("bar", 32, &head);
    head->addWidget(label("Residual", "title"));
    head->addStretch(1);
    dockLayout->addWidget(headBar);
    m_plot = makeOwned<ResidualPlot>();
    dockLayout->addWidget(m_plot, 1);

    auto* split = makeOwned<QSplitter>(Qt::Vertical);
    split->setHandleWidth(1);
    split->setChildrenCollapsible(false);
    split->addWidget(m_centre);
    split->addWidget(dock);
    split->setStretchFactor(0, 1);
    split->setSizes({560, 210});
    split->setMinimumWidth(560);
    return split;
}

QWidget* MainWindow::buildSettings()
{
    QVBoxLayout* layout = nullptr;
    QWidget* pane = column("panel", &layout);
    pane->setMinimumWidth(290);

    QHBoxLayout* head = nullptr;
    QWidget* bar = strip("bar", 34, &head);
    head->setContentsMargins(8, 0, 8, 0);
    head->addWidget(label("Settings", "title"));
    head->addStretch(1);
    auto* keys = button("Show keys", "Show the case-file key under each setting");
    keys->setProperty("kind", "small");
    keys->setObjectName("showKeys");
    keys->setCheckable(true);
    head->addWidget(keys);
    layout->addWidget(bar);

    m_form = makeOwned<SettingsForm>(m_document);
    layout->addWidget(m_form, 1);
    connect(keys, &QPushButton::toggled, m_form, &SettingsForm::setShowKeys);
    connect(m_form, &SettingsForm::changeRequested, this, &MainWindow::change);
    connect(m_form, &SettingsForm::committed, this, &MainWindow::seal);
    return pane;
}

QWidget* MainWindow::buildFooter()
{
    QHBoxLayout* layout = nullptr;
    QWidget* bar = strip("bar", 28, &layout);
    layout->setSpacing(18);
    m_progress = makeOwned<QProgressBar>();
    m_progress->setRange(0, 1000);
    m_progress->setTextVisible(false);
    m_progress->setFixedWidth(110);
    m_progress->setAccessibleName("Progress towards convergence");
    m_stateLabel = label(QString(), "title");
    auto* state = makeOwned<QHBoxLayout>();
    state->setSpacing(8);
    state->addWidget(m_progress);
    state->addWidget(m_stateLabel);
    layout->addLayout(state);
    m_stepLabel     = label(QString(), "secondary");
    m_residualLabel = label(QString(), "secondary");
    m_meshLabel     = label(QString(), "secondary");
    m_reLabel       = label(QString(), "secondary");
    layout->addWidget(m_stepLabel);
    layout->addWidget(m_residualLabel);
    layout->addStretch(1);
    layout->addWidget(m_meshLabel);
    layout->addWidget(m_reLabel);
    for (QLabel* l : {m_stateLabel, m_stepLabel, m_residualLabel, m_meshLabel, m_reLabel})
        l->setStyleSheet("font-size: 13px;");
    return bar;
}

void MainWindow::buildShortcuts()
{
    const auto add = [this](const QKeySequence& keys, auto action) {
        connect(makeOwned<QShortcut>(keys, this), &QShortcut::activated, this, action);
    };
    add(QKeySequence(Qt::Key_F5), [this] { startRun(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_Return), [this] { startRun(); });
    add(QKeySequence(Qt::SHIFT | Qt::Key_F5), [this] { stopRun(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_Period), [this] { stopRun(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_O), [this] { openFile(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_S), [this] { saveAs(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_Comma), [this] { choosePreferences(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_K), [this] { openSearch(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_Z), [this] { undo(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_Y), [this] { redo(); });
    add(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Z), [this] { redo(); });
}

void MainWindow::scanCases()
{
    m_cases->clear();
    QString preferred;
    for (const CaseEntry& entry :
         CaseCatalog::scan(std::filesystem::path(m_casesRoot.toStdWString())))
    {
        const QString path = QDir::cleanPath(QString::fromStdString(entry.path));
        QString title = QString::fromStdString(entry.title);
        if (m_cases->findText(title) >= 0)  // for example a saved copy
            title += " (" + QFileInfo(path).fileName() + ")";
        m_cases->addItem(title, path);
        if (path.endsWith("lid_driven_cavity/case.cfg"))
            preferred = path;
    }
    if (!m_document.path().isEmpty())
    {
        if (m_cases->findData(m_document.path()) < 0)
            m_cases->addItem(QFileInfo(m_document.path()).fileName(), m_document.path());
        m_cases->setCurrentIndex(m_cases->findData(m_document.path()));
    }
    else if (m_cases->count() > 0)
    {
        openCase(preferred.isEmpty() ? m_cases->itemData(0).toString() : preferred);
    }
    else
    {
        showError("No cases were found in " + m_casesRoot + ". Use Open to pick a .cfg file.");
        documentChanged();
    }
}

bool MainWindow::openCase(const QString& path)
{
    const QString clean = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    try
    {
        CaseDocument loaded;
        loaded.load(clean);
        stopRun();
        m_cancel.reset();  // later signals of that run are ignored
        ++m_run;
        m_document = std::move(loaded);
        m_history.clear();
    }
    catch (const std::exception& e)
    {
        showError("Could not open the case. Fix the file or choose another one. "
                  + QString::fromStdString(e.what()));
        return false;
    }
    m_centre->hideError();
    m_snapshot.reset();
    m_step  = 0;
    m_state = "Ready";
    m_runText.clear();
    m_plot->clear();
    m_centre->setSnapshot(nullptr);
    if (m_cases->findData(clean) < 0)
        m_cases->addItem(QFileInfo(clean).fileName(), clean);
    m_cases->setCurrentIndex(m_cases->findData(clean));
    m_form->setObject(m_object);
    documentChanged();
    return true;
}

void MainWindow::documentChanged()
{
    m_tree->refresh(m_document);
    m_form->refresh();
    const bool edits = m_document.hasEdits();
    setWindowTitle(QString("%1%2 - LG-Flow")
                       .arg(QFileInfo(m_document.path()).fileName(), edits ? " (edited)" : ""));
    m_centre->setGeometryPreview(m_document.value("mesh.Lx").toDouble(),
                                 m_document.value("mesh.Ly").toDouble(),
                                 m_document.value("mesh.Nx").toInt(),
                                 m_document.value("mesh.Ny").toInt());
    m_plot->setTolerances(m_document.value("solver.tolerance").toDouble(),
                          m_document.value("solver.tolerance_continuity").toDouble());
    updateSelection();
    updateStatus();
    m_undoButton->setEnabled(m_history.canUndo());
    m_redoButton->setEnabled(m_history.canRedo());
}

void MainWindow::moveSection(double position)
{
    change("section.position", QString::number(position, 'g', 10));
    // The form leaves a focused field alone; the drag has made its text stale.
    m_form->reload("section.position");
}

void MainWindow::updateSelection()
{
    m_centre->setSection(m_document.section(), m_object == "section");
    for (const SettingObject& object : SettingsTable::objects())
    {
        if (object.id != m_object)
            continue;
        if (!object.side.isEmpty())
        {
            QString text = m_document.objectName(object);
            const double u = m_document.value("bc." + object.side + ".value_x").toDouble();
            const Setting* vx = SettingsTable::find("bc." + object.side + ".value_x");
            if (vx && m_document.isVisible(*vx) && std::abs(u) > 0.0)
                text += QString(", %1 m/s").arg(u);
            m_centre->setSelection(object.side, text);
        }
        else
        {
            const bool whole = m_object == "domain" || m_object == "mesh" || m_object == "fluid";
            m_centre->setSelection(whole ? "all" : "", {});
        }
    }
}

void MainWindow::updateStatus()
{
    const std::size_t problems = m_document.blockingProblems().size();
    const bool running = isRunning();

    m_runButton->setText(running ? "Stop" : "Run");
    m_runButton->setToolTip(running ? "Stop (Shift+F5)"
                            : problems ? "Fix the marked settings first"
                                       : "Run (F5)");
    m_runButton->setEnabled(running || (problems == 0 && !m_document.path().isEmpty()));

    QString state = m_state;
    if (!running && problems > 0)
        state = QString("%1 problem%2 to fix").arg(problems).arg(problems > 1 ? "s" : "");
    else if (!running && m_snapshot && !m_runText.empty() && m_document.toText() != m_runText)
        state = "Settings changed, run again";
    m_stateLabel->setText(state);

    m_stepLabel->setText(QString("Step %1").arg(QLocale(QLocale::English).toString(m_step)));
    const double residual = m_snapshot ? m_snapshot->velocityResidual : 0.0;
    m_residualLabel->setText(m_snapshot && m_snapshot->step > 0
                                 ? QString("Residual %1").arg(residual, 0, 'e', 1)
                                 : QString("Residual –"));
    const bool meshOk = m_document.value("=cells") != "–";
    m_meshLabel->setText(meshOk ? QString("%1 × %2 cells").arg(m_document.value("mesh.Nx"),
                                                               m_document.value("mesh.Ny"))
                                : QString("Mesh –"));
    m_reLabel->setText("Re " + m_document.value("=re"));

    double progress = 0.0;
    if (m_state == "Converged")
        progress = 1.0;
    else if (running && m_snapshot && m_snapshot->step > 0 && residual > 0.0)
    {
        const double target = m_document.value("solver.tolerance").toDouble();
        if (target > 0.0 && target < 1.0)
            progress = std::clamp(std::log10(residual) / std::log10(target), 0.0, 1.0);
    }
    m_progress->setValue(static_cast<int>(progress * 1000));
}

bool MainWindow::isRunning() const { return m_cancel != nullptr; }

void MainWindow::limitSteps(int steps) { m_stepLimit = steps; }

void MainWindow::startRun()
{
    if (isRunning() || m_document.path().isEmpty() || !m_document.blockingProblems().empty())
        return;

    seal();
    m_cancel = std::make_shared<std::atomic_bool>(false);
    RunRequest request;
    request.run           = ++m_run;
    request.config        = m_document.toConfig();
    request.maxIterations = m_stepLimit > 0 ? std::min(m_stepLimit, m_document.maxIterations())
                                            : m_document.maxIterations();
    request.timeStep      = m_document.timeStep();
    request.nx            = m_document.value("mesh.Nx").toInt();
    request.ny            = m_document.value("mesh.Ny").toInt();
    request.lx            = m_document.value("mesh.Lx").toDouble();
    request.ly            = m_document.value("mesh.Ly").toDouble();
    request.boundaries    = m_document.boundaries();
    request.cancel        = m_cancel;

    m_runText = m_document.toText();
    m_snapshot.reset();
    m_step  = 0;
    m_state = "Solving";
    m_centre->hideError();
    m_plot->clear();
    m_centre->setSnapshot(nullptr);
    m_centre->setGeometryPreview(request.lx, request.ly, request.nx, request.ny);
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
    m_plot->append(m_snapshot->newResiduals);
    m_centre->setSnapshot(m_snapshot);
    updateStatus();
}

void MainWindow::onFinished(int run, RunOutcome outcome, int step, const QString& message)
{
    if (run != m_run)
        return;
    m_cancel.reset();
    m_step = step;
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
    updateStatus();
    emit runEnded();
}

void MainWindow::showError(const QString& message)
{
    m_centre->showError(message);
}

void MainWindow::selectObject(const QString& objectId) { m_tree->select(objectId); }

void MainWindow::openFile()
{
    if (!confirmDiscard())
        return;
    const QString path = QFileDialog::getOpenFileName(
        this, "Open case", QFileInfo(m_document.path()).absolutePath(), "Case files (*.cfg)");
    if (!path.isEmpty())
        openCase(path);
}

void MainWindow::saveAs()
{
    if (m_document.path().isEmpty())
        return;
    if (!m_document.blockingProblems().empty())
    {
        showError("Fix the marked settings before saving, so that the file can be run.");
        return;
    }
    QString path = QFileDialog::getSaveFileName(this, "Save case as", m_document.path(),
                                                "Case files (*.cfg)", nullptr,
                                                QFileDialog::DontConfirmOverwrite);
    if (path.isEmpty())
        return;
    if (!path.endsWith(".cfg", Qt::CaseInsensitive))
        path += ".cfg";
    if (QFileInfo::exists(path)
        && QMessageBox::warning(this, "Replace file?",
                                QDir::toNativeSeparators(path)
                                    + " already exists. Replace it?",
                                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel)
               != QMessageBox::Yes)
        return;
    try
    {
        m_document.save(QDir::cleanPath(path));
    }
    catch (const std::exception& e)
    {
        showError("The case was not saved. Choose a folder you can write to. "
                  + QString::fromStdString(e.what()));
        return;
    }
    // The saved file holds what the shown result was computed from, if nothing changed.
    if (!m_runText.empty())
        m_runText = m_document.toText();
    scanCases();
    documentChanged();
}

bool MainWindow::confirmDiscard()
{
    if (!m_persistent || !m_document.hasEdits())
        return true;
    return QMessageBox::question(this, "Discard changes?",
                                 "The case has unsaved changes. Discard them?",
                                 QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Cancel)
           == QMessageBox::Discard;
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    if (!confirmDiscard())
    {
        event->ignore();
        return;
    }
    stopRun();
    event->accept();
}

PreferencesDialog* MainWindow::createPreferences()
{
    auto* dialog = makeOwned<PreferencesDialog>(m_appearance, m_palette, this);
    connect(dialog, &PreferencesDialog::appearanceChosen, this, &MainWindow::setAppearance);
    connect(dialog, &PreferencesDialog::paletteChosen, this, &MainWindow::setColours);
    return dialog;
}

void MainWindow::setAppearance(Appearance appearance)
{
    m_appearance = appearance;
    if (m_persistent)
        QSettings().setValue("appearance", static_cast<int>(appearance));
    // Also darkens or lightens the native title bar.
    QStyleHints* hints = QGuiApplication::styleHints();
    if (appearance == Appearance::SYSTEM)
        hints->unsetColorScheme();
    else
        hints->setColorScheme(appearance == Appearance::DARK ? Qt::ColorScheme::Dark
                                                             : Qt::ColorScheme::Light);
    applyTheme();
}

void MainWindow::setColours(PaletteId palette)
{
    m_palette = palette;
    if (m_persistent)
        QSettings().setValue("colours", palette == PaletteId::WARM ? "warm" : "cool");
    applyTheme();
}

void MainWindow::applyTheme()
{
    const bool dark =
        m_appearance == Appearance::DARK
        || (m_appearance == Appearance::SYSTEM
            && QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark);
    Style::apply(makeTheme(m_palette, dark));
    setWindowIcon(Style::logoIcon());
    m_centre->refresh();
    update();
}
