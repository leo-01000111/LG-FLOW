#pragma once

#include "core/CaseDocument.hpp"
#include "core/EditHistory.hpp"
#include "core/NewCase.hpp"
#include "core/RunRecord.hpp"
#include "core/SketchEditor.hpp"
#include "core/SolverWorker.hpp"
#include "core/Stage.hpp"
#include "ui/PreferencesDialog.hpp"
#include "ui/WindowFrame.hpp"

#include <QElapsedTimer>
#include <QMainWindow>
#include <QThread>

#include <array>
#include <deque>
#include <optional>
#include <utility>

class BottomPane;
class CentrePane;
class CommandPalette;
struct SearchEntry;
class QAction;
class QHBoxLayout;
class QLabel;
class QMenu;
class QProgressBar;
class QPushButton;
class QSplitter;
class QStackedWidget;
class SettingsForm;
class SketchPane;
class SketchPanel;
class StageBar;
class Updater;

/** @brief The workbench: four stages with their settings, the picture, plots and status. */
class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    /**
     * @brief Builds the window and starts the solver thread.
     * @param casesRoot  Directory scanned for case files.
     * @param persistent Read and write preferences, and ask before losing edits.
     */
    MainWindow(const QString& casesRoot, bool persistent, QWidget* parent = nullptr);

    /** @brief Stops a run and joins the solver thread. */
    ~MainWindow() override;

    /** @brief Loads a case; errors are shown in the window. @return True on success. */
    bool openCase(const QString& path);

    /** @brief Starts the solver unless the case has problems or a run is active. */
    void startRun();

    /** @brief Goes on with the last run, with the present settings. Does nothing unless canContinue(). */
    void continueRun();
    /** @brief The last run was of the open case and left a state to go on from. */
    [[nodiscard]] bool canContinue() const;

    /** @brief Asks the solver to stop between steps. */
    void stopRun();

    [[nodiscard]] bool isRunning() const;

    /**
     * @brief What closing the window would throw away, as a sentence. Empty if it is nothing much.
     * @param longRun Shorter runs do not count [ms].
     */
    [[nodiscard]] QString unsavedRuns(qint64 longRun = 60'000) const;

    /** @brief Opens an object in the settings, and the stage it belongs to. */
    void selectObject(const QString& objectId);
    /** @brief The object open in the settings, or empty. */
    [[nodiscard]] QString selectedObject() const { return m_object; }
    /** @brief Goes to a stage, which looks as it was left. */
    void setStage(Stage stage);
    [[nodiscard]] Stage stage() const { return m_stage; }
    /** @brief Shows a tab of the tables, and the tables if they were hidden. */
    void showTab(int tab);
    /** @brief Gives the plots this part of the room beside or below the picture. */
    void setPlotShare(double share);
    /** @brief Selects the boundary with this name, or the shape. */
    void selectSide(const QString& side);

    /**
     * @brief Writes a new case and opens it, in the sketch editor if it is to be drawn.
     * @param folder The case gets a folder of its own in here.
     * @return False if it could not be written or opened; the window says why.
     */
    bool createCase(const NewCase& wanted, const QString& folder);

    /** @brief Opens the shape of a 2D case in the sketch editor. @return True if it is open. */
    bool editSketch();
    /**
     * @brief Saves the sketch and makes it the shape of the case.
     * @param file Where to; asks for it, if need be, when empty.
     * @return False if it is not a closed shape or could not be saved. The editor stays open then.
     */
    bool finishSketch(const QString& file = {});
    /** @brief The sketch being edited, whether or not its editor is open. */
    [[nodiscard]] SketchEditor& sketch() { return m_sketch; }
    [[nodiscard]] bool isSketching() const { return m_sketching; }

    /** @brief Takes back the last change of a setting, or of the sketch while it is on screen. */
    void undo();

    /** @brief Repeats the change last undone. */
    void redo();

    /** @brief Opens the search box. */
    void openSearch();

    /** @brief Changes a value as if typed. */
    void setSetting(const QString& key, const QString& value);

    /** @brief Changes the step limit of the next run only; 0 uses the case value. */
    void limitSteps(int steps);

    /** @brief Shows every so many steps of a run instead of what time allows; 0 undoes it. */
    void showEvery(int steps);

    /** @brief Looks for new versions of the app. */
    [[nodiscard]] Updater& updater() const { return *m_updater; }

    void setAppearance(Appearance appearance);
    void setColours(PaletteId palette);

    /** @brief Obeys a line as if typed in the console. */
    void command(const QString& line);

    /** @brief Shows the fields of a finished run again. */
    void showRun(int number);

    /** @brief Draws a finished run on the section plot too; 0 removes it. */
    void compareRun(int number);

    /** @brief Writes result.vtu, history.csv and forces.csv of the shown result. @return True on success. */
    bool exportTo(const QString& folder);
    /** @brief Writes the frames of the shown run, which was in time. @return True on success. */
    bool exportFramesTo(const QString& folder);
    /** @brief Shows a frame of the shown run. @param index From 0. */
    void showFrame(int index);

    /** @brief Writes the shown run as one HTML page. @return True on success. */
    bool reportTo(const QString& path);

    /** @brief Preferences dialog set to the current choices, owned by the window. */
    [[nodiscard]] PreferencesDialog* createPreferences();

signals:
    /** @brief The fields of this step are on screen. */
    void stepShown(int step);

    /** @brief The active run has ended. */
    void runEnded();

protected:
    void closeEvent(QCloseEvent* event) override;
    void changeEvent(QEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    bool nativeEvent(const QByteArray& type, void* message, qintptr* result) override;
    void showEvent(QShowEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    [[nodiscard]] QWidget* buildTopBar();
    [[nodiscard]] QWidget* buildPanel();
    [[nodiscard]] QWidget* buildWork();
    [[nodiscard]] QWidget* buildFooter();
    void buildShortcuts();
    void addWindowButtons(QWidget& bar, QHBoxLayout& layout);

    /** @brief Restores size and panes of the last session. */
    void restoreLayout();
    void saveLayout() const;
    /** @brief Shows or hides the tables of this stage. */
    void showTables(bool on);
    /** @brief The console, or the tables as they were if it is already there. */
    void toggleConsole();
    /** @brief Hides all but the picture, or brings the rest back. */
    void toggleOnlyPicture();
    /** @brief Puts the plots of the stage beside a square picture and below a long one. */
    void arrangePlots();
    /** @brief Where the plots go, for all cases. */
    enum class PlotPlace
    {
        AUTOMATIC,  ///< Below long, flat cases and beside others.
        BESIDE,
        BELOW
    };
    void setPlotPlace(PlotPlace place);
    /** @brief True if the plots go below the picture. */
    [[nodiscard]] bool plotsBelow() const;
    void updateStages(bool stale);
    /** @brief Folder for the user's own cases, or empty when run from a build. */
    [[nodiscard]] QString userFolder() const;

    void scanCases();
    /** @brief Name of the open case in the list of cases. */
    [[nodiscard]] QString caseTitle() const;
    void addCase(const QString& title, const QString& path);
    void buildCaseMenu();
    /** @brief Writes the title on the case button, as much as fits. */
    void nameCase();
    void applyTheme();
    void documentChanged();
    void updateSelection();
    void moveSection(double position);

    /** @brief Asks for the mesh that a run would use, to look at it. */
    void makeMesh();
    /** @brief Shows that mesh, unless the case has changed since. */
    void onMesh(const QString& key, PlaneMeshPtr mesh, const QString& problem);
    /** @brief Changes a value and notes it for undo; more of the same merges. */
    void change(const QString& key, const QString& value);
    /** @brief Closes the current undo step. */
    void seal();
    /** @brief True if undo and the picture belong to the sketch now. */
    [[nodiscard]] bool showsSketch() const { return m_sketching && m_stage == Stage::GEOMETRY; }
    /** @brief Puts the sketch that was begun on the screen. */
    void showSketch();
    void closeSketch();
    /** @brief Closes the sketch without saving; asks first if something would be lost. */
    void discardSketch();
    /** @brief The file to save the sketch in; asks when there is none of the user's own yet. */
    [[nodiscard]] QString sketchFile();
    /** @brief Enables undo and redo for what they would act on. */
    void updateUndo();
    void chooseExport();
    void chooseFramesExport();
    void chooseReport();
    void recordRun(bool failed);
    [[nodiscard]] const RunRecord* findRun(int number) const;
    void recorded(const EditStep& step);
    void apply(const QString& key, const QString& value);
    void showSetting(const QString& key);
    [[nodiscard]] std::vector<SearchEntry> searchEntries();
    void choosePreferences();
    void updateStatus();
    void onSnapshot(SnapshotPtr snapshot);
    void onState(int run, CheckpointPtr state);
    /// Starts the solver, from m_restart or anew.
    void launch(bool resume);
    void onFinished(int run, RunOutcome outcome, int step, const QString& message);
    void showError(const QString& message);
    void openFile();
    void newCase();
    /** @brief Saves the user's own case in its file, and asks for one for a case of the program. */
    void saveCase();
    void saveAs();
    /** @brief @return False if it was not saved; the window says why. */
    bool saveTo(const QString& path);
    /** @brief The folder for the user's cases, whether or not it exists. */
    [[nodiscard]] QString ownFolder() const;
    [[nodiscard]] bool confirmDiscard();
    /** @brief Asks before results are lost. @return Whether the window may close. */
    [[nodiscard]] bool confirmClose();

    /// State of a run that did not converge in time.
    static constexpr const char* STEP_LIMIT = "Stopped at the step limit";

    CaseDocument m_document;
    EditHistory  m_history;
    SketchEditor m_sketch;
    bool         m_meshing{false};  ///< The solver thread makes a mesh to look at.
    QString      m_cellSide;  ///< Side of a drawing that was clicked in Geometry, for its cells.
    bool         m_sketching{false};
    QString      m_casesRoot;
    bool         m_persistent;
    Appearance   m_appearance{Appearance::SYSTEM};
    PaletteId    m_palette{PaletteId::COOL};
    Stage        m_stage{Stage::GEOMETRY};
    QString      m_object;  ///< Open in this stage, or empty.
    std::array<QString, STAGES.size()> m_open{"mesh", "fluid", "stopping", "section"};

    /// The tables under or beside the picture in a stage.
    struct Tables
    {
        bool shown{false};
        int  tab{0};
    };
    std::array<Tables, STAGES.size()> m_tables{{{false, 0}, {false, 0}, {true, 0}, {true, 2}}};
    PlotPlace m_plotPlace{PlotPlace::AUTOMATIC};
    std::array<QAction*, 3> m_placeActions{};
    std::array<double, 2> m_plotShare{0.33, 0.36};  ///< Beside and below.
    bool         m_onlyPicture{false};

    QThread       m_thread;
    SolverWorker* m_worker{nullptr};  ///< Lives on m_thread, deleted when it finishes.
    std::shared_ptr<std::atomic_bool> m_cancel;  ///< Non-null while a run is active.
    int          m_run{0};
    int          m_stepLimit{0};
    int          m_snapshotSteps{0};
    SnapshotPtr  m_snapshot;
    std::shared_ptr<FrameStore> m_frames;  ///< Of the active run.
    /// Where the last run can go on.
    struct Restart
    {
        CheckpointPtr state;
        QString       path;  ///< Of its case.
        std::vector<std::array<double, 3>> residuals;  ///< Of every step up to it.
        qint64        milliseconds{0};
        FrameStore    frames;
    };
    Restart      m_restart;
    qint64       m_earlier{0};        ///< Time the active run took before it was continued [ms].
    std::string  m_runText;  ///< Case text of the shown result.
    QString      m_state{"Ready"};
    int          m_step{0};
    QElapsedTimer m_clock;          ///< Started with the active run.
    qint64       m_milliseconds{0}; ///< Duration of the shown run.
    QString      m_lastCase;        ///< Case open when the last session ended.

    WindowFrame   m_frame;
    QSplitter*    m_columns{nullptr};
    QSplitter*    m_work{nullptr};
    QSplitter*    m_plots{nullptr};
    StageBar*     m_stages{nullptr};
    QWidget*      m_who{nullptr};
    QWidget*      m_panel{nullptr};
    QPushButton*  m_nextButton{nullptr};
    QPushButton*  m_panelToggle{nullptr};
    QPushButton*  m_consoleToggle{nullptr};
    QAction*      m_tablesAction{nullptr};
    QLabel*       m_edited{nullptr};
    QLabel*       m_timeLabel{nullptr};
    std::vector<std::pair<QString, QString>> m_cases;  ///< Title and path.
    QPushButton*  m_caseButton{nullptr};
    QMenu*        m_caseMenu{nullptr};
    QPushButton*  m_runButton{nullptr};
    QPushButton*  m_continueButton{nullptr};
    QPushButton*  m_undoButton{nullptr};
    QPushButton*  m_redoButton{nullptr};
    CommandPalette* m_search{nullptr};
    QPushButton*  m_findButton{nullptr};
    SettingsForm* m_form{nullptr};
    CentrePane*   m_centre{nullptr};
    SketchPane*   m_sketchPane{nullptr};
    SketchPanel*  m_sketchPanel{nullptr};
    QStackedWidget* m_middle{nullptr};  ///< The picture or the sketch.
    QStackedWidget* m_lists{nullptr};   ///< The settings or the lists of the sketch.
    BottomPane*   m_dock{nullptr};
    std::deque<RunRecord> m_runs;    ///< Finished runs of this session, oldest first.
    RunRecord     m_pending;         ///< The active run.
    int           m_runNumber{0};
    int           m_shownRun{0};
    Updater*      m_updater{nullptr};
    QLabel*       m_updateLabel{nullptr};
    QLabel*       m_stateLabel{nullptr};
    QLabel*       m_stepLabel{nullptr};
    QLabel*       m_residualLabel{nullptr};
    QLabel*       m_meshLabel{nullptr};
    QLabel*       m_reLabel{nullptr};
    QProgressBar* m_progress{nullptr};
};
