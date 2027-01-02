#include "ui/MainWindow.hpp"
#include "ui/NewCaseDialog.hpp"

#include "io/CaseCatalog.hpp"
#include "ui/BottomPane.hpp"
#include "ui/CentrePane.hpp"
#include "ui/CommandPalette.hpp"
#include "ui/FlowView.hpp"
#include "ui/ProgramFolder.hpp"
#include "ui/ResidualPlot.hpp"
#include "ui/SettingsForm.hpp"
#include "ui/SketchPane.hpp"
#include "ui/SketchPanel.hpp"
#include "ui/SketchView.hpp"
#include "ui/StageBar.hpp"
#include "ui/Style.hpp"
#include "ui/Updater.hpp"
#include "ui/Widgets.hpp"

#include "utils/KnownKeys.hpp"
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QDir>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMimeData>
#include <QMessageBox>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QShortcut>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStyleHints>
#include <QUrl>
#include <QVBoxLayout>

#include <tuple>
#include <algorithm>
#include <cmath>
#include <exception>
#include <filesystem>
#include <string_view>

using Widgets::button;
using Widgets::column;
using Widgets::iconButton;
using Widgets::label;
using Widgets::strip;

namespace
{
constexpr int PANEL_WIDTH  = 320;
constexpr int PANEL_MIN_WIDTH = 290;
constexpr int BAR_HEIGHT   = 52;
constexpr int NARROW       = 1300;  ///< Below this the title bar shortens its texts [px].
constexpr double LONG_CASE = 2.0;   ///< Width over height from which plots go below.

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
    split->addWidget(buildPanel());
    split->addWidget(buildWork());
    split->setStretchFactor(1, 1);
    split->setSizes({PANEL_WIDTH, 1040});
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
    connect(m_worker, &SolverWorker::stateReady, this, &MainWindow::onState);
    connect(m_worker, &SolverWorker::finished, this, &MainWindow::onFinished);
    connect(m_worker, &SolverWorker::meshReady, this, &MainWindow::onMesh);
    m_thread.start();

    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this] {
        if (m_appearance == Appearance::SYSTEM)
            applyTheme();
    });
    setAppearance(m_appearance);

    scanCases();
    setStage(m_stage);
    m_centre->flow()->setFocus();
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
    QWidget* bar = strip("bar", BAR_HEIGHT, &layout);
    layout->setContentsMargins(0, 0, 10, 0);
    layout->setSpacing(4);

    m_who = makeOwned<QWidget>();
    m_who->setFixedWidth(PANEL_WIDTH);
    m_who->setProperty("movesWindow", true);
    auto* who = makeOwned<QHBoxLayout>(m_who);
    who->setContentsMargins(12, 0, 8, 0);
    who->setSpacing(6);
    who->addWidget(makeOwned<LogoMark>());
    m_caseButton = button(QString(), "Open or save a case");
    m_caseButton->setObjectName("case");
    m_caseButton->setProperty("kind", "quiet");
    m_caseMenu = makeOwned<QMenu>(m_caseButton);
    connect(m_caseButton, &QPushButton::clicked, m_caseMenu, [this] {
        m_caseMenu->popup(m_caseButton->mapToGlobal(QPoint(0, m_caseButton->height() + 2)));
    });
    who->addWidget(m_caseButton);
    m_edited = label("●", "secondary");
    m_edited->setObjectName("edited");
    m_edited->setAccessibleName("Edited");
    m_edited->setToolTip("The case has changes that are not saved");
    m_edited->hide();
    who->addWidget(m_edited);
    who->addStretch(1);
    layout->addWidget(m_who);

    m_stages = makeOwned<StageBar>();
    connect(m_stages, &StageBar::chosen, this, &MainWindow::setStage);
    layout->addWidget(m_stages, 8);
    layout->addStretch(1);

    m_findButton = button(QString(), "Find a setting, side or command (Ctrl+K)");
    m_findButton->setObjectName("find");
    m_findButton->setAccessibleName("Find a setting, side or command");
    m_findButton->setMinimumWidth(64);
    m_findButton->setMaximumWidth(360);
    connect(m_findButton, &QPushButton::clicked, this, &MainWindow::openSearch);
    layout->addWidget(m_findButton, 4);
    layout->addSpacing(2);
    m_undoButton = iconButton("undo", "Undo", "Take back the last change (Ctrl+Z)");
    m_redoButton = iconButton("redo", "Redo", "Repeat the change just undone (Ctrl+Y)");
    connect(m_undoButton, &QPushButton::clicked, this, &MainWindow::undo);
    connect(m_redoButton, &QPushButton::clicked, this, &MainWindow::redo);
    layout->addWidget(m_undoButton);
    layout->addWidget(m_redoButton);
    auto* preferences =
        iconButton("preferences", "Preferences", "Appearance and colours (Ctrl+,)");
    connect(preferences, &QPushButton::clicked, this, &MainWindow::choosePreferences);
    layout->addWidget(preferences);
    layout->addSpacing(2);
    m_continueButton = button("Continue", "Go on with the last run (F6)");
    connect(m_continueButton, &QPushButton::clicked, this, &MainWindow::continueRun);
    m_continueButton->setObjectName("continue");
    m_continueButton->hide();
    layout->addWidget(m_continueButton);
    m_runButton = button("Run", "Run (F5)");
    m_runButton->setProperty("kind", "main");
    connect(m_runButton, &QPushButton::clicked, this,
            [this] { isRunning() ? stopRun() : startRun(); });
    layout->addWidget(m_runButton);
    addWindowButtons(*bar, *layout);
    return bar;
}

QWidget* MainWindow::buildPanel()
{
    QVBoxLayout* layout = nullptr;
    m_lists = makeOwned<QStackedWidget>();
    m_panel = m_lists;
    m_panel->setMinimumWidth(PANEL_MIN_WIDTH);
    m_panel->installEventFilter(this);
    m_lists->addWidget(column("panel", &layout));

    m_form = makeOwned<SettingsForm>(m_document);
    layout->addWidget(m_form, 1);
    connect(m_form, &SettingsForm::objectOpened, this, [this](const QString& id) {
        seal();
        m_open[indexOf(m_stage)] = id;
        m_object                 = id;
        m_form->showStage(m_stage, id);
        updateSelection();
    });
    connect(m_form, &SettingsForm::changeRequested, this, &MainWindow::change);
    connect(m_form, &SettingsForm::committed, this, &MainWindow::seal);
    connect(m_form, &SettingsForm::exportRequested, this, &MainWindow::chooseExport);
    connect(m_form, &SettingsForm::reportRequested, this, &MainWindow::chooseReport);

    QHBoxLayout* foot = nullptr;
    QWidget* bar = strip("panel", 40, &foot);
    m_nextButton = button(QString(), "Go to the next stage");
    m_nextButton->setObjectName("next");
    m_nextButton->setProperty("kind", "small");
    connect(m_nextButton, &QPushButton::clicked, this, [this] {
        const std::size_t next = indexOf(m_stage) + 1;
        if (next < STAGES.size())
            setStage(STAGES[next]);
    });
    foot->addWidget(m_nextButton);
    foot->addStretch(1);
    auto* keys = button("Show keys", "Show the case-file key under each setting");
    keys->setProperty("kind", "small");
    keys->setObjectName("showKeys");
    keys->setCheckable(true);
    connect(keys, &QPushButton::toggled, m_form, &SettingsForm::setShowKeys);
    foot->addWidget(keys);
    layout->addWidget(bar);

    m_sketchPane  = makeOwned<SketchPane>(m_sketch);
    m_sketchPanel = makeOwned<SketchPanel>(m_sketch, *m_sketchPane->view());
    m_lists->addWidget(m_sketchPanel);
    connect(m_sketchPanel, &SketchPanel::finished, this, [this] { finishSketch(); });
    connect(m_sketchPanel, &SketchPanel::discarded, this, &MainWindow::discardSketch);
    connect(&m_sketch, &SketchEditor::changed, this, &MainWindow::updateUndo);
    return m_panel;
}

QWidget* MainWindow::buildWork()
{
    m_centre = makeOwned<CentrePane>();
    connect(m_centre, &CentrePane::sideClicked, this, &MainWindow::selectSide);
    connect(m_centre, &CentrePane::sectionPressed, this, [this] { selectObject("section"); });
    connect(m_centre, &CentrePane::sectionMoved, this, &MainWindow::moveSection);
    connect(m_centre, &CentrePane::sectionReleased, this, &MainWindow::seal);
    connect(m_centre, &CentrePane::sectionToggled, this, &MainWindow::arrangePlots);
    connect(m_centre, &CentrePane::runRequested, this, &MainWindow::startRun);
    m_tablesAction = m_centre->showMenu()->addAction("Residual, forces and runs");
    m_tablesAction->setObjectName("tables");
    m_tablesAction->setCheckable(true);
    m_tablesAction->setShortcut(Qt::CTRL | Qt::Key_J);
    addAction(m_tablesAction);  // so that the keys work without the menu
    connect(m_tablesAction, &QAction::triggered, this, &MainWindow::showTables);
    QMenu* places = m_centre->showMenu()->addMenu("Place of the plots");
    auto*  group  = makeOwned<QActionGroup>(places);
    for (const auto& [place, text, id] :
         {std::tuple{PlotPlace::AUTOMATIC, "Automatic", "plots:auto"},
          std::tuple{PlotPlace::BESIDE, "Beside the picture", "plots:beside"},
          std::tuple{PlotPlace::BELOW, "Below the picture", "plots:below"}})
    {
        QAction* action = places->addAction(text);
        action->setObjectName(id);
        action->setCheckable(true);
        action->setChecked(place == m_plotPlace);
        group->addAction(action);
        m_placeActions[static_cast<std::size_t>(place)] = action;
        connect(action, &QAction::triggered, this, [this, place = place] { setPlotPlace(place); });
    }

    m_dock = makeOwned<BottomPane>();
    connect(m_dock, &BottomPane::commandEntered, this, &MainWindow::command);
    connect(m_dock, &BottomPane::runChosen, this, &MainWindow::showRun);
    connect(m_dock, &BottomPane::compareChosen, this, &MainWindow::compareRun);
    connect(m_dock, &BottomPane::problemChosen, this, &MainWindow::showSetting);
    connect(m_dock, &QTabWidget::currentChanged, this, [this](int tab) {
        m_tables[indexOf(m_stage)].tab = tab;
        m_consoleToggle->setChecked(m_dock->isVisibleTo(this) && tab == BottomPane::CONSOLE);
    });

    m_plots = makeOwned<QSplitter>(Qt::Vertical);
    m_plots->addWidget(m_centre->sectionPane());
    m_plots->addWidget(m_dock);
    m_work = makeOwned<QSplitter>(Qt::Horizontal);
    m_middle = makeOwned<QStackedWidget>();
    m_middle->addWidget(m_centre);
    m_middle->addWidget(m_sketchPane);
    m_work->addWidget(m_middle);
    connect(m_centre, &CentrePane::sketchRequested, this, &MainWindow::editSketch);
    connect(m_centre, &CentrePane::meshRequested, this, &MainWindow::makeMesh);
    connect(m_centre, &CentrePane::frameChosen, this, &MainWindow::showFrame);
    connect(m_centre, &CentrePane::framesExportRequested, this, &MainWindow::chooseFramesExport);
    connect(m_centre, &CentrePane::rangeRequested, this, [this] { selectObject("colours"); });
    connect(m_centre, &CentrePane::fieldShown, this, [this](FieldKind field) {
        m_document.showField(field);
        m_form->refresh();
    });
    m_work->addWidget(m_plots);
    m_work->setStretchFactor(0, 1);
    m_middle->setMinimumSize(300, 220);
    m_work->installEventFilter(this);
    for (QSplitter* split : {m_plots, m_work})
    {
        split->setHandleWidth(1);
        split->setChildrenCollapsible(false);
    }
    connect(m_work, &QSplitter::splitterMoved, this, [this] {
        const QList<int> sizes = m_work->sizes();
        if (const int all = sizes[0] + sizes[1]; all > 0)
            m_plotShare[plotsBelow() ? 1 : 0] = static_cast<double>(sizes[1]) / all;
    });
    return m_work;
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
    m_consoleToggle = button("Console", "Show or hide the console");
    m_consoleToggle->setObjectName("console:toggle");
    m_consoleToggle->setCheckable(true);
    connect(m_consoleToggle, &QPushButton::clicked, this, &MainWindow::toggleConsole);
    m_panelToggle = button("Settings", "Show or hide the settings (Ctrl+B)");
    m_panelToggle->setObjectName("toggle:panel");
    m_panelToggle->setCheckable(true);
    m_panelToggle->setChecked(true);
    connect(m_panelToggle, &QPushButton::toggled, m_panel, &QWidget::setVisible);
    auto* toggles = makeOwned<QHBoxLayout>();
    toggles->setSpacing(2);
    for (QPushButton* b : {m_consoleToggle, m_panelToggle})
    {
        b->setProperty("kind", "quiet");
        b->setStyleSheet("font-size: 13px; min-height: 20px; padding: 0 8px;");
        toggles->addWidget(b);
    }
    layout->addLayout(toggles);
    layout->setContentsMargins(12, 0, 4, 0);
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
    add(QKeySequence(Qt::Key_F6), [this] { continueRun(); });
    add(QKeySequence(Qt::SHIFT | Qt::Key_F5), [this] { stopRun(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_Period), [this] { stopRun(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_O), [this] { openFile(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_N), [this] { newCase(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_S), [this] { saveCase(); });
    add(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S), [this] { saveAs(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_Comma), [this] { choosePreferences(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_K), [this] { openSearch(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_B), [this] { m_panelToggle->toggle(); });
    add(QKeySequence(Qt::Key_F11), [this] { toggleOnlyPicture(); });
    for (const Stage stage : STAGES)
        add(QKeySequence(Qt::CTRL | static_cast<Qt::Key>(Qt::Key_1 + indexOf(stage))),
            [this, stage] { setStage(stage); });
    add(QKeySequence(Qt::CTRL | Qt::Key_Z), [this] { undo(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_Y), [this] { redo(); });
    add(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Z), [this] { redo(); });
}

void MainWindow::addCase(const QString& title, const QString& path)
{
    const auto taken = std::ranges::any_of(m_cases, [&](const auto& c) { return c.first == title; });
    // Two of the same name, for example a saved copy.
    m_cases.emplace_back(taken ? title + " (" + QFileInfo(path).fileName() + ")" : title, path);
}

QString MainWindow::caseTitle() const
{
    for (const auto& [title, path] : m_cases)
        if (path == m_document.path())
            return title;
    return m_document.path().isEmpty() ? QString("No case")
                                       : QFileInfo(m_document.path()).fileName();
}

void MainWindow::nameCase()
{
    const QString title = caseTitle();
    // The mark, the arrow and the ring need some of the width.
    m_caseButton->setText(m_caseButton->fontMetrics()
                              .elidedText(title, Qt::ElideRight, m_who->width() - 104)
                              .replace('&', "&&")
                          + "  ▾");
    m_caseButton->setAccessibleName("Case: " + title);
}

void MainWindow::buildCaseMenu()
{
    m_caseMenu->clear();
    qDeleteAll(m_caseMenu->findChildren<QActionGroup*>());
    m_caseMenu->addAction("New…\tCtrl+N", this, &MainWindow::newCase);
    m_caseMenu->addAction("Open…\tCtrl+O", this, &MainWindow::openFile);
    m_caseMenu->addAction("Save\tCtrl+S", this, &MainWindow::saveCase);
    m_caseMenu->addAction("Save as…\tCtrl+Shift+S", this, &MainWindow::saveAs);
    m_caseMenu->addSeparator();
    auto* open = makeOwned<QActionGroup>(m_caseMenu);
    for (const auto& [title, path] : m_cases)
    {
        QString text = title;
        QAction* action = m_caseMenu->addAction(text.replace('&', "&&"));
        action->setCheckable(true);
        open->addAction(action);
        action->setChecked(path == m_document.path());
        connect(action, &QAction::triggered, this, [this, path = path] {
            // Opening makes the menu anew, which must not happen inside its own signal.
            if (path != m_document.path())
                QMetaObject::invokeMethod(this, [this, path] {
                    if (!confirmDiscard() || !openCase(path))
                        buildCaseMenu();
                }, Qt::QueuedConnection);
        });
    }
}

void MainWindow::scanCases()
{
    m_cases.clear();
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
        addCase(QString::fromStdString(entry.title), path);
        if (path == m_lastCase
            || (path.endsWith("lid_driven_cavity/case.cfg") && preferred != m_lastCase)
            || preferred.isEmpty())
            preferred = path;
    }
    if (!m_document.path().isEmpty())
    {
        if (std::ranges::none_of(m_cases,
                                 [&](const auto& c) { return c.second == m_document.path(); }))
            addCase(QFileInfo(m_document.path()).fileName(), m_document.path());
        buildCaseMenu();
    }
    else if (!m_cases.empty())
        openCase(preferred);
    else
    {
        buildCaseMenu();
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
    if (m_sketching)
        closeSketch();
    m_snapshot.reset();
    m_step  = 0;
    m_state = "Ready";
    m_runText.clear();
    m_shownRun = 0;
    m_dock->residuals()->clear();
    m_dock->say("Case " + QFileInfo(clean).fileName() + " opened from "
                + QDir::toNativeSeparators(QFileInfo(clean).absolutePath()));
    m_centre->setFrames(nullptr);
    m_centre->setSnapshot(nullptr);
    m_dock->setForces(nullptr);
    if (std::ranges::none_of(m_cases, [&](const auto& c) { return c.second == clean; }))
        addCase(QFileInfo(clean).fileName(), clean);
    buildCaseMenu();
    // Nothing is computed yet, so the work starts again at the front.
    if (m_stage == Stage::SOLVE || m_stage == Stage::RESULTS)
        setStage(Stage::GEOMETRY);
    m_form->showStage(m_stage, m_object);
    documentChanged();
    QStringList unknown;
    for (const UnknownKey& key : unknownKeys(m_document.toConfig()))
        unknown << QString::fromStdString(describe(key));
    if (!unknown.isEmpty())
        showError(unknown.join('\n'));
    return true;
}

void MainWindow::documentChanged()
{
    // An open side may not exist in this case.
    const auto objects = m_document.objects();
    for (QString& open : m_open)
        if (std::ranges::none_of(objects, [&](const SettingObject& object) {
                return object.id == open && m_document.isShown(object);
            }))
            open.clear();
    if (m_object != m_open[indexOf(m_stage)])
    {
        m_object.clear();
        m_form->showStage(m_stage, m_object);
    }
    m_form->refresh();
    const bool edits = m_document.hasEdits();
    m_edited->setVisible(edits);
    nameCase();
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
    m_centre->setHeat(m_document.hasHeat() || m_document.isCompressible());
    m_centre->setGas(m_document.isCompressible());
    m_centre->setTurbulent(m_document.isTurbulent(), m_document.hasTurbulentEnergy());
    m_document.showField(m_centre->field());
    m_centre->setColourRanges(m_document.colourRanges());
    m_form->refresh();
    m_dock->residuals()->setTolerances(m_document.value("solver.tolerance").toDouble(),
                          m_document.value("solver.tolerance_continuity").toDouble());
    arrangePlots();
    updateSelection();
    updateStatus();
    m_dock->setProblems(m_document);
    m_centre->setSketchable(!m_document.is3D(), m_document.usesMeshFile());
    m_centre->setMeshState(!m_document.usesDrawing()  ? CentrePane::MeshState::NONE
                           : m_meshing                ? CentrePane::MeshState::MAKING
                           : m_document.hasRunMesh() ? CentrePane::MeshState::MADE
                                                     : CentrePane::MeshState::PREVIEW);
    updateUndo();
}

void MainWindow::updateUndo()
{
    m_undoButton->setEnabled(showsSketch() ? m_sketch.canUndo() : m_history.canUndo());
    m_redoButton->setEnabled(showsSketch() ? m_sketch.canRedo() : m_history.canRedo());
}

void MainWindow::moveSection(double position)
{
    change("section.position", QString::number(position, 'g', 10));
    // The form leaves a focused field alone; the drag has made its text stale.
    m_form->reload("section.position");
}

void MainWindow::updateSelection()
{
    // In Physics each side says what it is.
    std::vector<std::pair<QString, QString>> names;
    if (m_stage == Stage::PHYSICS && !m_document.is3D())
        for (const SettingObject& object : m_document.objects())
            if (!object.side.isEmpty() && m_document.isShown(object))
                names.emplace_back(object.side, m_document.objectName(object));
    m_centre->flow()->setSideNames(std::move(names));
    m_centre->flow()->setGuides(m_document.guides(m_object));
    m_centre->setSection(m_document.section(), m_object == "section");
    if (m_object.isEmpty())
        m_centre->setSelection({}, {});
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
            m_centre->setSelection(object.id == "shape" ? object.id
                                   : object.id.startsWith("sheet:") ? m_document.objectName(object)
                                   : object.id == "mesh" ? m_cellSide : QString(),
                                   object.id == "mesh" ? m_cellSide : QString());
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

    const bool stale = !running && m_snapshot && !m_runText.empty()
                       && m_document.fingerprint() != m_runText;
    // A settled run with the same settings has nothing left to do.
    m_continueButton->setVisible(canContinue() && problems == 0 && (stale || m_state != "Converged"));
    QString state = m_state;
    if (!running && problems > 0)
        state = QString("%1 problem%2 to fix").arg(problems).arg(problems > 1 ? "s" : "");
    else if (stale)
        state = "Settings changed, run again";
    m_stateLabel->setText(state);

    m_stepLabel->setText(QString("Step %1").arg(QLocale(QLocale::English).toString(m_step)));
    const double residual = m_snapshot ? m_snapshot->velocityResidual : 0.0;
    m_residualLabel->setText(m_snapshot && m_snapshot->step > 0
                                 ? QString("Residual %1").arg(residual, 0, 'e', 1)
                                 : QString("Residual –"));
    const qint64 seconds = (running ? m_earlier + m_clock.elapsed() : m_milliseconds) / 1000;
    m_timeLabel->setVisible(m_snapshot && m_snapshot->step > 0);
    m_timeLabel->setText(seconds < 3600
                             ? QString("Time %1:%2").arg(seconds / 60)
                                   .arg(seconds % 60, 2, 10, QChar('0'))
                             : QString("Time %1:%2:%3").arg(seconds / 3600)
                                   .arg(seconds / 60 % 60, 2, 10, QChar('0'))
                                   .arg(seconds % 60, 2, 10, QChar('0')));
    const bool meshOk = m_document.value("=cells") != "–";
    QString mesh = m_document.value("mesh.Nx") + " × " + m_document.value("mesh.Ny");
    if (m_document.hasFreeMesh())
        mesh = m_document.value("=cells");
    else if (m_document.is3D())
        mesh += " × " + m_document.value("mesh.Nz");
    mesh += " cells";
    // The mesh around a shape is known once the solver has made it, and one that refines itself keeps changing.
    if (m_snapshot && m_snapshot->meshCells > 0
        && (m_document.adapts()
            || ((m_snapshot->meshEdges || m_document.hasShape())
                && (m_document.usesDrawing() || !m_document.usesMeshFile()))))
        mesh = QString("%1 cells shown").arg(m_snapshot->meshCells);
    else if (m_document.hasShape())
        mesh += " before refining";
    else if (m_document.usesDrawing() && !m_document.hasRunMesh() && m_document.value("mesh.wall_cell").toDouble() > 0.0)
        mesh += " before thin ones at walls";
    if (!meshOk)
        mesh = "Mesh –";
    m_meshLabel->setText(mesh);
    m_centre->setStale(stale);
    updateStages(stale);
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
    m_progress->setVisible(running);
    m_progress->setValue(static_cast<int>(progress * 1000));
}

void MainWindow::showError(const QString& message)
{
    m_centre->showError(message);
    m_dock->warn(message);
}

void MainWindow::updateStages(bool stale)
{
    QString mesh = m_document.value("mesh.Nx") + " × " + m_document.value("mesh.Ny");
    if (m_document.is3D())
        mesh += " × " + m_document.value("mesh.Nz");
    if (m_snapshot && m_snapshot->meshCells > 0 && !stale
        && (m_snapshot->meshEdges || m_document.hasShape() || m_document.adapts()))
        mesh = QLocale(QLocale::English).toString(m_snapshot->meshCells) + " cells";
    else if (m_document.hasFreeMesh())
        mesh = m_document.value("=cells") + " cells";
    std::array<int, STAGES.size()> toFix{};
    for (const Problem& problem : m_document.problems())
        for (const SettingObject& object : m_document.objects())
            if (object.id == problem.setting->objectId)
                ++toFix[indexOf(stageOf(object))];

    const bool heat = m_document.hasHeat();
    std::array<QString, STAGES.size()> states{
        mesh, heat ? "Ra " + m_document.value("=ra") : "Re " + m_document.value("=re"),
        isRunning() ? "Step " + QLocale(QLocale::English).toString(m_step)
        : stale     ? QString("Settings changed")
        : m_state == STEP_LIMIT ? QString("Out of steps")
                                : m_state,
        isRunning()   ? QString("Running")
        : m_snapshot  ? QString("Run %1").arg(m_shownRun) + (stale ? ", old settings" : "")
                      : QString("Nothing yet")};
    if (m_sketching)
        states[indexOf(Stage::GEOMETRY)] = "Sketch open";
    for (const Stage stage : STAGES)
    {
        const std::size_t k = indexOf(stage);
        if (toFix[k] > 0)
            states[k] = QString("%1 to fix").arg(toFix[k]);
        m_stages->setState(stage, states[k], toFix[k] > 0);
    }
}

void MainWindow::setStage(Stage stage)
{
    seal();
    m_stage  = stage;
    m_object = m_open[indexOf(stage)];
    m_stages->setCurrent(stage);
    const std::size_t next = indexOf(stage) + 1;
    m_nextButton->setVisible(next < STAGES.size());
    if (next < STAGES.size())
        m_nextButton->setText("Next: " + stageName(STAGES[next]).toLower());
    m_form->showStage(stage, m_object);
    m_centre->setStage(stage);
    m_middle->setCurrentIndex(showsSketch() ? 1 : 0);
    m_lists->setCurrentIndex(showsSketch() ? 1 : 0);
    updateUndo();
    arrangePlots();
    updateSelection();
}

void MainWindow::showTables(bool on)
{
    m_tables[indexOf(m_stage)].shown = on;
    arrangePlots();
}

void MainWindow::showTab(int tab)
{
    m_onlyPicture = false;
    m_tables[indexOf(m_stage)] = {true, tab};
    arrangePlots();
}

void MainWindow::toggleConsole()
{
    const Tables& tables = m_tables[indexOf(m_stage)];
    if (tables.shown && tables.tab == BottomPane::CONSOLE)
        showTables(false);
    else
        showTab(BottomPane::CONSOLE);
}

void MainWindow::toggleOnlyPicture()
{
    m_onlyPicture = !m_onlyPicture;
    m_panelToggle->setChecked(!m_onlyPicture);
    arrangePlots();
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_work && event->type() == QEvent::Resize)
        setPlotShare(m_plotShare[plotsBelow() ? 1 : 0]);
    // The stages start where the panel ends.
    if (watched == m_panel && event->type() == QEvent::Resize && m_panel->isVisible())
    {
        m_who->setFixedWidth(std::clamp(m_panel->width(), PANEL_MIN_WIDTH, PANEL_WIDTH + 40));
        nameCase();
    }
    return QMainWindow::eventFilter(watched, event);
}

bool MainWindow::plotsBelow() const
{
    if (m_plotPlace != PlotPlace::AUTOMATIC)
        return m_plotPlace == PlotPlace::BELOW;
    return !m_document.is3D() && m_document.width() > LONG_CASE * m_document.height();
}

void MainWindow::setPlotPlace(PlotPlace place)
{
    m_plotPlace = place;
    m_placeActions[static_cast<std::size_t>(place)]->setChecked(true);
    arrangePlots();
}

void MainWindow::arrangePlots()
{
    const Tables tables  = m_tables[indexOf(m_stage)];
    const bool   section = m_centre->showsSection() && !m_onlyPicture;
    const bool   shown   = tables.shown && !m_onlyPicture;
    m_dock->setCurrentIndex(tables.tab);
    m_tablesAction->setChecked(shown);
    m_consoleToggle->setChecked(shown && tables.tab == BottomPane::CONSOLE);

    const Qt::Orientation wanted = plotsBelow() ? Qt::Vertical : Qt::Horizontal;
    const bool same = m_work->orientation() == wanted && m_dock->isHidden() == !shown
                      && m_centre->sectionPane()->isHidden() == !section
                      && m_plots->isHidden() == !(section || shown);
    if (same)
        return;
    m_work->setOrientation(wanted);
    m_plots->setOrientation(wanted == Qt::Vertical ? Qt::Horizontal : Qt::Vertical);
    m_centre->sectionPane()->setVisible(section);
    m_dock->setVisible(shown);
    m_plots->setVisible(section || shown);
    setPlotShare(m_plotShare[plotsBelow() ? 1 : 0]);
    m_plots->setSizes({500, 500});
}

void MainWindow::setPlotShare(double share)
{
    m_plotShare[plotsBelow() ? 1 : 0] = share;
    const int whole = plotsBelow() ? m_work->height() : m_work->width();
    const int plots = static_cast<int>(share * whole);
    m_work->setSizes({whole - plots, plots});
}

void MainWindow::selectObject(const QString& objectId)
{
    for (const SettingObject& object : m_document.objects())
    {
        if (object.id != objectId || !m_document.isShown(object))
            continue;
        m_open[indexOf(stageOf(object))] = objectId;
        m_cellSide.clear();
        setStage(stageOf(object));
        return;
    }
}

void MainWindow::selectSide(const QString& side)
{
    // While the mesh is made, a side is a place with cells.
    if (m_stage == Stage::GEOMETRY && m_document.usesDrawing() && !side.isEmpty())
    {
        m_panelToggle->setChecked(true);
        selectObject("mesh");
        m_cellSide = side;
        updateSelection();
        m_form->focusSetting("mesh.cell." + side);
        return;
    }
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
    saveTo(path);
}

void MainWindow::saveCase()
{
    if (m_document.path().isEmpty())
        return;
    if (m_sketching && m_sketch.isChanged() && !finishSketch())
        return;
    // The cases that come with the program stay as they are.
    if (m_document.path().startsWith(m_casesRoot + '/'))
        saveAs();
    else
        saveTo(m_document.path());
}

bool MainWindow::saveTo(const QString& path)
{
    seal();
    try
    {
        // A mesh file that is named by its place beside the case would be lost in another folder.
        std::vector<QString> keys = m_document.fileKeys();
        keys.push_back("section.file");
        for (const QString& key : keys)
            if (const QString file = m_document.fileOf(key);
                !file.isEmpty() && file != m_document.value(key)
                && QFileInfo(path).absolutePath() != QFileInfo(m_document.path()).absolutePath())
                m_document.setValue(key, file);
        m_document.save(QDir::cleanPath(path));
    }
    catch (const std::exception& e)
    {
        showError("The case was not saved. Choose a folder you can write to. "
                  + QString::fromStdString(e.what()));
        return false;
    }
    // The saved file holds what the shown result was computed from, if nothing changed.
    if (!m_runText.empty())
        m_runText = m_document.fingerprint();
    scanCases();
    documentChanged();
    m_dock->say("Case saved in " + QDir::toNativeSeparators(m_document.path()));
    return true;
}

QString MainWindow::ownFolder() const
{
    return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/LG-Flow";
}

void MainWindow::newCase()
{
    if (!confirmDiscard())
        return;
    NewCaseDialog* dialog = makeOwned<NewCaseDialog>(ownFolder(), this);
    if (dialog->exec() == QDialog::Accepted)
        createCase(dialog->wanted(), dialog->folder());
    dialog->deleteLater();
}

bool MainWindow::createCase(const NewCase& wanted, const QString& folder)
{
    QString path;
    try
    {
        path = wanted.create(folder);
    }
    catch (const std::exception& e)
    {
        showError("The case was not made. Choose a folder you can write to. "
                  + QString::fromStdString(e.what()));
        return false;
    }
    if (!openCase(path))
        return false;
    scanCases();
    if (wanted.shape != NewCase::Shape::DRAWN)
        return true;
    m_sketch.start(Sketch{});
    m_sketchPane->view()->setSheet(wanted.width, wanted.height);
    showSketch();
    m_sketchPane->view()->setTool(SketchTool::LINE);
    return true;
}

bool MainWindow::confirmDiscard()
{
    const bool drawn = m_sketching && m_sketch.isChanged();
    if (!m_persistent || (!m_document.hasEdits() && !drawn))
        return true;
    return QMessageBox::question(this, "Discard changes?",
                                 drawn ? "The sketch that is open has unsaved changes. Discard them?"
                                       : "The case has unsaved changes. Discard them?",
                                 QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Cancel)
           == QMessageBox::Discard;
}

void MainWindow::resizeEvent(QResizeEvent* event)
{
    QMainWindow::resizeEvent(event);
    const bool narrow = width() < NARROW;
    m_findButton->setText(width() < 1450 ? (narrow ? "Find…" : "Find…   Ctrl K")
                                         : "Find a setting, side or command   Ctrl K");
    nameCase();
}

QString MainWindow::unsavedRuns(qint64 longRun) const
{
    if (isRunning() && m_clock.elapsed() >= longRun)
        return "The run is still going. Closing stops it and its results are lost.";
    const auto lost = std::ranges::count_if(m_runs, [&](const RunRecord& run) {
        return !run.exported && run.snapshot && run.snapshot->step > 0 && run.milliseconds >= longRun;
    });
    if (lost == 0)
        return {};
    return lost == 1 ? QString("The results of a run have not been exported and will be lost.")
                     : QString("The results of %1 runs have not been exported and will be lost.").arg(lost);
}

bool MainWindow::confirmClose()
{
    const QString lost = unsavedRuns();
    return !m_persistent || lost.isEmpty()
           || QMessageBox::question(this, "Close LG-Flow?", lost, QMessageBox::Close | QMessageBox::Cancel,
                                    QMessageBox::Cancel)
                  == QMessageBox::Close;
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    if (!confirmDiscard() || !confirmClose())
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
    layout.setContentsMargins(0, 0, 0, 0);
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
    // Another name than before 0.10, whose window had three columns.
    m_columns->restoreState(settings.value("window/panelWidth").toByteArray());
    m_panelToggle->setChecked(settings.value("window/panel", true).toBool());
    setPlotPlace(static_cast<PlotPlace>(
        std::clamp(settings.value("window/plots/place", 0).toInt(), 0, 2)));
    for (const char* place : {"beside", "below"})
    {
        double& share = m_plotShare[place == std::string_view("below") ? 1 : 0];
        share = std::clamp(settings.value(QString("window/plots/") + place, share).toDouble(),
                           0.1, 0.8);
    }
}

void MainWindow::saveLayout() const
{
    QSettings settings;
    settings.setValue("window/placement", m_frame.saveState());
    settings.setValue("window/panelWidth", m_columns->saveState());
    settings.setValue("window/panel", m_panelToggle->isChecked() || m_onlyPicture);
    settings.setValue("window/plots/place", static_cast<int>(m_plotPlace));
    settings.setValue("window/plots/beside", m_plotShare[0]);
    settings.setValue("window/plots/below", m_plotShare[1]);
    settings.setValue("case", m_document.path());
}

QString MainWindow::userFolder() const
{
    if (QFileInfo(m_casesRoot).absolutePath() != programFolder())
        return {};
    return ownFolder();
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
