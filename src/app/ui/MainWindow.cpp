#include "ui/MainWindow.hpp"

#include "io/CaseCatalog.hpp"
#include "ui/BottomPane.hpp"
#include "ui/CaseTree.hpp"
#include "ui/CentrePane.hpp"
#include "ui/CommandPalette.hpp"
#include "ui/ProgramFolder.hpp"
#include "ui/ResidualPlot.hpp"
#include "ui/SettingsForm.hpp"
#include "ui/Style.hpp"
#include "ui/Updater.hpp"
#include "ui/Widgets.hpp"

#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QDir>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMimeData>
#include <QMessageBox>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QShortcut>
#include <QSplitter>
#include <QStandardPaths>
#include <QStyleHints>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <exception>
#include <filesystem>

using Widgets::button;
using Widgets::column;
using Widgets::iconButton;
using Widgets::label;
using Widgets::strip;

namespace
{
class LogoMark : public QWidget
{
public:
    LogoMark()
    {
        setFixedSize(24, 24);
        setProperty("movesWindow", true);
    }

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
    setAcceptDrops(true);

    if (m_persistent)
    {
        QSettings settings;
        m_appearance = static_cast<Appearance>(
            std::clamp(settings.value("appearance", 0).toInt(), 0, 2));
        m_palette = settings.value("colours").toString() == "warm" ? PaletteId::WARM
                                                                   : PaletteId::COOL;
        m_lastCase = settings.value("case").toString();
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
    m_columns = split;

    layout->addWidget(top);
    layout->addWidget(split, 1);
    layout->addWidget(buildFooter());
    setCentralWidget(root);
    m_search = makeOwned<CommandPalette>(root);
    m_updater = makeOwned<Updater>(Updater::Source::github(), this);
    connect(m_updater, &Updater::status, m_updateLabel, &QLabel::setText);
    if (m_persistent)
        m_updater->checkIfDue();
    buildShortcuts();
    restoreLayout();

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
    m_tree->setFocus();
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
    QWidget* bar = strip("bar", 44, &layout);
    layout->addWidget(makeOwned<LogoMark>());
    auto* name = label("LG-Flow", "title");
    name->setStyleSheet("font-size: 16px;");
    layout->addWidget(name);
    layout->addSpacing(14);

    m_cases = makeOwned<ComboBox>();
    m_cases->setMinimumWidth(180);
    m_cases->setMaximumWidth(340);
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
    m_edited = label("Edited", "secondary");
    m_edited->setObjectName("edited");
    m_edited->setToolTip("The case has changes that are not saved");
    m_edited->hide();
    layout->addWidget(m_edited);
    auto* open = button("Open…", "Open a case file (Ctrl+O)");
    connect(open, &QPushButton::clicked, this, &MainWindow::openFile);
    layout->addWidget(open);
    auto* save = button("Save as…", "Save the case to a file (Ctrl+S)");
    connect(save, &QPushButton::clicked, this, &MainWindow::saveAs);
    layout->addWidget(save);
    m_undoButton = iconButton("undo", "Undo", "Take back the last change (Ctrl+Z)");
    m_redoButton = iconButton("redo", "Redo", "Repeat the change just undone (Ctrl+Y)");
    connect(m_undoButton, &QPushButton::clicked, this, &MainWindow::undo);
    connect(m_redoButton, &QPushButton::clicked, this, &MainWindow::redo);
    layout->addWidget(m_undoButton);
    layout->addWidget(m_redoButton);
    layout->addStretch(1);

    auto* find = button(QString(), "Find a setting, object or command (Ctrl+K)");
    m_findButton = find;
    find->setObjectName("find");
    find->setAccessibleName("Find a setting, object or command");
    find->setMinimumWidth(130);
    find->setMaximumWidth(360);
    connect(find, &QPushButton::clicked, this, &MainWindow::openSearch);
    layout->addWidget(find, 3);
    layout->addStretch(1);

    const auto toggle = [layout](const QString& icon, const QString& name, const QString& keys) {
        auto* b = iconButton(icon, name, "Show or hide the " + name.toLower() + " (" + keys + ")");
        b->setObjectName("toggle:" + icon);
        b->setCheckable(true);
        b->setChecked(true);
        layout->addWidget(b);
        return b;
    };
    m_treeToggle = toggle("panel-left", "Case tree", "Ctrl+B");
    m_dockToggle = toggle("panel-bottom", "Lower pane", "Ctrl+J");
    m_formToggle = toggle("panel-right", "Settings pane", "Ctrl+Alt+B");
    auto* preferences =
        iconButton("preferences", "Preferences", "Appearance and colours (Ctrl+,)");
    connect(preferences, &QPushButton::clicked, this, &MainWindow::choosePreferences);
    layout->addWidget(preferences);
    m_runButton = button("Run", "Run (F5)");
    m_runButton->setProperty("kind", "main");
    connect(m_runButton, &QPushButton::clicked, this,
            [this] { isRunning() ? stopRun() : startRun(); });
    layout->addWidget(m_runButton);
    addWindowButtons(*bar, *layout);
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
    connect(m_treeToggle, &QPushButton::toggled, pane, &QWidget::setVisible);
    return pane;
}

QWidget* MainWindow::buildCentre()
{
    m_centre = makeOwned<CentrePane>();
    connect(m_centre, &CentrePane::sideClicked, this, &MainWindow::selectSide);
    connect(m_centre, &CentrePane::sectionPressed, this, [this] { selectObject("section"); });
    connect(m_centre, &CentrePane::sectionMoved, this, &MainWindow::moveSection);
    connect(m_centre, &CentrePane::sectionReleased, this, &MainWindow::seal);

    m_dock = makeOwned<BottomPane>();
    connect(m_dock, &BottomPane::commandEntered, this, &MainWindow::command);
    connect(m_dock, &BottomPane::runChosen, this, &MainWindow::showRun);
    connect(m_dock, &BottomPane::compareChosen, this, &MainWindow::compareRun);
    connect(m_dock, &BottomPane::problemChosen, this, &MainWindow::showSetting);

    auto* split = makeOwned<QSplitter>(Qt::Vertical);
    split->setHandleWidth(1);
    split->setChildrenCollapsible(false);
    split->addWidget(m_centre);
    split->addWidget(m_dock);
    split->setStretchFactor(0, 1);
    split->setSizes({560, 210});
    split->setMinimumWidth(420);
    m_rows = split;
    connect(m_dockToggle, &QPushButton::toggled, m_dock, &QWidget::setVisible);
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
    connect(m_form, &SettingsForm::exportRequested, this, &MainWindow::chooseExport);
    connect(m_form, &SettingsForm::reportRequested, this, &MainWindow::chooseReport);
    connect(m_formToggle, &QPushButton::toggled, pane, &QWidget::setVisible);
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
    m_timeLabel     = label(QString(), "secondary");
    m_meshLabel     = label(QString(), "secondary");
    m_reLabel       = label(QString(), "secondary");
    layout->addWidget(m_stepLabel);
    layout->addWidget(m_residualLabel);
    layout->addWidget(m_timeLabel);
    layout->addStretch(1);
    m_updateLabel = label(QString(), "secondary");
    layout->addWidget(m_updateLabel);
    layout->addWidget(m_meshLabel);
    layout->addWidget(m_reLabel);
    for (QLabel* l : {m_stateLabel, m_stepLabel, m_residualLabel, m_timeLabel, m_meshLabel, m_reLabel,
                      m_updateLabel})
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
    add(QKeySequence(Qt::CTRL | Qt::Key_B), [this] { m_treeToggle->toggle(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_J), [this] { m_dockToggle->toggle(); });
    add(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_B), [this] { m_formToggle->toggle(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_Z), [this] { undo(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_Y), [this] { redo(); });
    add(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Z), [this] { redo(); });
}

void MainWindow::scanCases()
{
    m_cases->clear();
    QString preferred;
    std::vector<CaseEntry> entries =
        CaseCatalog::scan(std::filesystem::path(m_casesRoot.toStdWString()), true);
    if (const QString own = userFolder(); !own.isEmpty() && QFileInfo(own).isDir())
        for (CaseEntry& entry :
             CaseCatalog::scan(std::filesystem::path(own.toStdWString()), true))
            entries.push_back(std::move(entry));
    for (const CaseEntry& entry : entries)
    {
        const QString path = QDir::cleanPath(QString::fromStdString(entry.path));
        QString title = QString::fromStdString(entry.title);
        if (m_cases->findText(title) >= 0)  // for example a saved copy
            title += " (" + QFileInfo(path).fileName() + ")";
        m_cases->addItem(title, path);
        if (path.endsWith("lid_driven_cavity/case.cfg"))
            preferred = path;
    }
    if (m_cases->findData(m_lastCase) >= 0)
        preferred = m_lastCase;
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
        showError("No cases were found in " + m_casesRoot + ". Use Open to pick a case file.");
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
        if (m_cancel)
        {
            m_state = "Stopped";
            recordRun(false);
        }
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
    m_shownRun = 0;
    m_dock->residuals()->clear();
    m_dock->say("Case " + QFileInfo(clean).fileName() + " opened from "
                + QDir::toNativeSeparators(QFileInfo(clean).absolutePath()));
    m_centre->setSnapshot(nullptr);
    m_dock->setForces(nullptr);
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
    // The selected side may not exist in this case.
    const auto objects = m_document.objects();
    if (std::ranges::none_of(objects, [&](const SettingObject& object) {
            return object.id == m_object && m_document.isShown(object);
        }))
        selectObject("domain");
    m_form->refresh();
    const bool edits = m_document.hasEdits();
    m_edited->setVisible(edits);
    setWindowTitle(QString("%1%2 - LG-Flow")
                       .arg(QFileInfo(m_document.path()).fileName(), edits ? " (edited)" : ""));
    m_centre->setVolume(m_document.is3D(), m_document.surface());
    m_centre->setPlaneMesh(m_document.planeMesh());
    m_centre->setGeometryPreview(m_document.width(), m_document.height(),
                                 m_document.value("mesh.Nx").toInt(),
                                 m_document.value("mesh.Ny").toInt());
    QPolygonF outline;
    for (const Eigen::Vector2d& p : m_document.shapeOutline())
        outline << QPointF(p.x(), p.y());
    m_centre->setShape(outline);
    m_centre->setHeat(m_document.hasHeat());
    m_centre->setTurbulent(m_document.isTurbulent());
    m_dock->residuals()->setTolerances(m_document.value("solver.tolerance").toDouble(),
                          m_document.value("solver.tolerance_continuity").toDouble());
    updateSelection();
    updateStatus();
    m_dock->setProblems(m_document);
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
    for (const SettingObject& object : m_document.objects())
    {
        if (object.id != m_object)
            continue;
        if (!object.side.isEmpty())
        {
            QString text = m_document.objectName(object);
            const double u = m_document.value("bc." + object.side + ".value_x").toDouble();
            const Setting* vx = m_document.find("bc." + object.side + ".value_x");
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
    m_runButton->setToolTip(running ? QString("Stop (Shift+F5)")
                            : problems ? QString("Fix %1 problem%2 first")
                                                   .arg(problems)
                                                   .arg(problems > 1 ? "s" : "")
                                       : QString("Run (F5)"));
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
    const qint64 seconds = (running ? m_clock.elapsed() : m_milliseconds) / 1000;
    m_timeLabel->setVisible(m_snapshot && m_snapshot->step > 0);
    m_timeLabel->setText(seconds < 3600
                             ? QString("Time %1:%2").arg(seconds / 60)
                                   .arg(seconds % 60, 2, 10, QChar('0'))
                             : QString("Time %1:%2:%3").arg(seconds / 3600)
                                   .arg(seconds / 60 % 60, 2, 10, QChar('0'))
                                   .arg(seconds % 60, 2, 10, QChar('0')));
    const bool meshOk = m_document.value("=cells") != "–";
    QString mesh = m_document.value("mesh.Nx") + " × " + m_document.value("mesh.Ny");
    if (m_document.usesMeshFile())
        mesh = m_document.value("=cells");
    else if (m_document.is3D())
        mesh += " × " + m_document.value("mesh.Nz");
    mesh += " cells";
    // The mesh around a shape is known once the solver has made it.
    if (m_snapshot && m_snapshot->meshCells > 0
        && (m_snapshot->meshEdges || m_document.hasShape())
        && (m_document.usesDrawing() || !m_document.usesMeshFile()))
        mesh = QString("%1 cells shown").arg(m_snapshot->meshCells);
    else if (m_document.hasShape())
        mesh += " before refining";
    else if (m_document.usesDrawing() && m_document.value("mesh.wall_cell").toDouble() > 0.0)
        mesh += " before thin ones at walls";
    m_meshLabel->setText(meshOk ? mesh : QString("Mesh –"));
    // With a result on screen, the Reynolds number it was computed at.
    QString reynolds = "Re " + m_document.value("=re");
    if (m_snapshot && m_snapshot->nu > 0.0)
    {
        reynolds = QString("Re %1 shown")
                       .arg(m_snapshot->speed * m_snapshot->size / m_snapshot->nu, 0, 'g', 4);
    }
    // A flow that only buoyancy drives has no speed of its own.
    if (m_snapshot && m_snapshot->nu > 0.0 ? m_snapshot->rayleigh > 0.0 : m_document.hasHeat())
        reynolds = m_snapshot && m_snapshot->rayleigh > 0.0
                       ? QString("Ra %1 shown").arg(m_snapshot->rayleigh, 0, 'g', 4)
                       : "Ra " + m_document.value("=ra");
    if (m_snapshot && m_snapshot->yPlus > 0.0)
        reynolds += QString(", y+ up to %1").arg(m_snapshot->yPlus, 0, 'g', 2);
    m_reLabel->setText(reynolds);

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

void MainWindow::showError(const QString& message)
{
    m_centre->showError(message);
    m_dock->warn(message);
}

void MainWindow::selectObject(const QString& objectId) { m_tree->select(objectId); }

void MainWindow::selectSide(const QString& side)
{
    for (const SettingObject& object : m_document.objects())
        if (object.side == side)
        {
            selectObject(object.id);
            return;
        }
    selectObject(side);  // the shape
}

namespace
{
constexpr const char* CASE_FILTER = "Case files (*.lgflow *.cfg)";

bool isCaseFile(const QString& path)
{
    return CaseCatalog::isCaseFile(std::filesystem::path(path.toStdWString()));
}
}  // namespace

void MainWindow::openFile()
{
    if (!confirmDiscard())
        return;
    const QString path = QFileDialog::getOpenFileName(
        this, "Open case", QFileInfo(m_document.path()).absolutePath(), CASE_FILTER);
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
    // The supplied cases of an installed copy are replaced by the next version,
    // so the user's own ones are kept in Documents.
    QString offered = m_document.path();
    if (const QString own = userFolder(); !own.isEmpty() && offered.startsWith(m_casesRoot + '/')
                                          && QDir().mkpath(own))
        offered = own + '/' + QFileInfo(offered).completeBaseName() + ".lgflow";
    QString path = QFileDialog::getSaveFileName(this, "Save case as", offered,
                                                CASE_FILTER, nullptr,
                                                QFileDialog::DontConfirmOverwrite);
    if (path.isEmpty())
        return;
    if (!isCaseFile(path))
        path += ".lgflow";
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

void MainWindow::resizeEvent(QResizeEvent* event)
{
    QMainWindow::resizeEvent(event);
    m_edited->setText(width() < 1250 ? "●" : "Edited");
    m_findButton->setText(width() < 1450 ? "Find…   Ctrl K"
                                         : "Find a setting, object or command   Ctrl K");
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    if (!confirmDiscard())
    {
        event->ignore();
        return;
    }
    stopRun();
    if (m_persistent)
        saveLayout();
    event->accept();
}

void MainWindow::changeEvent(QEvent* event)
{
    QMainWindow::changeEvent(event);
    // The window buttons show whether the window is active and maximised.
    if (event->type() == QEvent::ActivationChange || event->type() == QEvent::WindowStateChange)
        for (WindowButton* b : findChildren<WindowButton*>())
            b->update();
}

void MainWindow::showEvent(QShowEvent* event)
{
    QMainWindow::showEvent(event);
    m_frame.refresh();
}

bool MainWindow::nativeEvent(const QByteArray& type, void* message, qintptr* result)
{
    return m_frame.handle(type, message, result) || QMainWindow::nativeEvent(type, message, result);
}

namespace
{
/// The case file in a drag, or empty.
QString droppedCase(const QMimeData* data)
{
    const QList<QUrl> urls = data->urls();
    const QString path = urls.size() == 1 ? urls.first().toLocalFile() : QString();
    return isCaseFile(path) ? path : QString();
}
}  // namespace

void MainWindow::dragEnterEvent(QDragEnterEvent* event)
{
    if (!droppedCase(event->mimeData()).isEmpty())
        event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent* event)
{
    const QString path = droppedCase(event->mimeData());
    if (path.isEmpty())
        return;
    event->acceptProposedAction();
    if (confirmDiscard())
        openCase(path);
}

void MainWindow::addWindowButtons(QWidget& bar, QHBoxLayout& layout)
{
    if (!WindowFrame::isIntegrated())
    {
        m_frame.attach(*this, bar, nullptr);
        return;
    }
    // Apart from Run, so that neither is pressed for the other.
    layout.addSpacing(8);
    layout.setContentsMargins(10, 0, 0, 0);
    auto* row = makeOwned<QHBoxLayout>();
    row->setSpacing(0);
    auto* minimize = makeOwned<WindowButton>(WindowButton::Kind::MINIMIZE);
    auto* maximize = makeOwned<WindowButton>(WindowButton::Kind::MAXIMIZE);
    auto* close    = makeOwned<WindowButton>(WindowButton::Kind::CLOSE);
    connect(minimize, &QAbstractButton::clicked, this, &QWidget::showMinimized);
    connect(maximize, &QAbstractButton::clicked, this,
            [this] { m_frame.setMaximized(!isMaximized()); });
    connect(close, &QAbstractButton::clicked, this, &QWidget::close);
    for (WindowButton* b : {minimize, maximize, close})
        row->addWidget(b);
    layout.addLayout(row);
    m_frame.attach(*this, bar, maximize);
}

void MainWindow::restoreLayout()
{
    if (!m_persistent)
        return;
    const QSettings settings;
    m_frame.restoreState(settings.value("window/placement").toByteArray());
    m_columns->restoreState(settings.value("window/columns").toByteArray());
    m_rows->restoreState(settings.value("window/rows").toByteArray());
    m_treeToggle->setChecked(settings.value("window/tree", true).toBool());
    m_dockToggle->setChecked(settings.value("window/dock", true).toBool());
    m_formToggle->setChecked(settings.value("window/form", true).toBool());
}

void MainWindow::saveLayout() const
{
    QSettings settings;
    settings.setValue("window/placement", m_frame.saveState());
    settings.setValue("window/columns", m_columns->saveState());
    settings.setValue("window/rows", m_rows->saveState());
    settings.setValue("window/tree", m_treeToggle->isChecked());
    settings.setValue("window/dock", m_dockToggle->isChecked());
    settings.setValue("window/form", m_formToggle->isChecked());
    settings.setValue("case", m_document.path());
}

void MainWindow::showTab(int tab)
{
    m_dockToggle->setChecked(true);
    m_dock->setCurrentIndex(tab);
}

QString MainWindow::userFolder() const
{
    if (QFileInfo(m_casesRoot).absolutePath() != programFolder())
        return {};
    return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/LG-Flow";
}

PreferencesDialog* MainWindow::createPreferences()
{
    auto* dialog = makeOwned<PreferencesDialog>(
        m_appearance, m_palette, !m_persistent || m_updater->automatic(), this);
    connect(dialog, &PreferencesDialog::appearanceChosen, this, &MainWindow::setAppearance);
    connect(dialog, &PreferencesDialog::paletteChosen, this, &MainWindow::setColours);
    connect(dialog, &PreferencesDialog::findUpdatesChosen, this, [this](bool on) {
        if (m_persistent)
            m_updater->setAutomatic(on);
    });
    connect(dialog, &PreferencesDialog::updateWanted, this, [this, dialog] {
        dialog->accept();
        m_updater->check(true);
    });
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

void MainWindow::showEvery(int steps) { m_snapshotSteps = steps; }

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
    m_dock->refresh();
    update();
}
