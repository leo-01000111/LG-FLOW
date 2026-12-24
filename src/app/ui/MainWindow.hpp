#pragma once

#include "core/CaseDocument.hpp"
#include "core/EditHistory.hpp"
#include "core/RunRecord.hpp"
#include "core/SolverWorker.hpp"
#include "ui/PreferencesDialog.hpp"

#include <QMainWindow>
#include <QThread>

#include <deque>
#include <optional>

class BottomPane;
class CaseTree;
class CentrePane;
class CommandPalette;
struct SearchEntry;
class QComboBox;
class QLabel;
class QProgressBar;
class QPushButton;
class SettingsForm;

/** @brief The workbench: case tree, flow view, settings, residuals and status. */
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

    /** @brief Asks the solver to stop between steps. */
    void stopRun();

    [[nodiscard]] bool isRunning() const;

    /** @brief Selects a tree object. */
    void selectObject(const QString& objectId);

    /** @brief Takes back the last change of a setting. */
    void undo();

    /** @brief Repeats the change last undone. */
    void redo();

    /** @brief Opens the search box. */
    void openSearch();

    /** @brief Changes a value as if typed. */
    void setSetting(const QString& key, const QString& value);

    /** @brief Changes the step limit of the next run only; 0 uses the case value. */
    void limitSteps(int steps);

    void setAppearance(Appearance appearance);
    void setColours(PaletteId palette);

    /** @brief Obeys a line as if typed in the console. */
    void command(const QString& line);

    /** @brief Shows the fields of a finished run again. */
    void showRun(int number);

    /** @brief Draws a finished run on the section plot too; 0 removes it. */
    void compareRun(int number);

    /** @brief Writes result.vtu and history.csv of the shown result. @return True on success. */
    bool exportTo(const QString& folder);

    /** @brief Preferences dialog set to the current choices, owned by the window. */
    [[nodiscard]] PreferencesDialog* createPreferences();

signals:
    /** @brief The active run has ended. */
    void runEnded();

protected:
    void closeEvent(QCloseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    [[nodiscard]] QWidget* buildTopBar();
    [[nodiscard]] QWidget* buildTree();
    [[nodiscard]] QWidget* buildCentre();
    [[nodiscard]] QWidget* buildSettings();
    [[nodiscard]] QWidget* buildFooter();
    void buildShortcuts();

    void scanCases();
    void applyTheme();
    void documentChanged();
    void updateSelection();
    void moveSection(double position);

    /** @brief Changes a value and notes it for undo; more of the same merges. */
    void change(const QString& key, const QString& value);
    /** @brief Closes the current undo step. */
    void seal();
    void chooseExport();
    void recordRun(bool failed);
    [[nodiscard]] const RunRecord* findRun(int number) const;
    void recorded(const EditStep& step);
    void apply(const QString& key, const QString& value);
    void showSetting(const QString& key);
    [[nodiscard]] std::vector<SearchEntry> searchEntries();
    void choosePreferences();
    void updateStatus();
    void onSnapshot(SnapshotPtr snapshot);
    void onFinished(int run, RunOutcome outcome, int step, const QString& message);
    void showError(const QString& message);
    void openFile();
    void saveAs();
    [[nodiscard]] bool confirmDiscard();

    CaseDocument m_document;
    EditHistory  m_history;
    QString      m_casesRoot;
    bool         m_persistent;
    Appearance   m_appearance{Appearance::SYSTEM};
    PaletteId    m_palette{PaletteId::COOL};
    QString      m_object{"top"};

    QThread       m_thread;
    SolverWorker* m_worker{nullptr};  ///< Lives on m_thread, deleted when it finishes.
    std::shared_ptr<std::atomic_bool> m_cancel;  ///< Non-null while a run is active.
    int          m_run{0};
    int          m_stepLimit{0};
    SnapshotPtr  m_snapshot;
    std::string  m_runText;  ///< Case text of the shown result.
    QString      m_state{"Ready"};
    int          m_step{0};

    QComboBox*    m_cases{nullptr};
    QPushButton*  m_runButton{nullptr};
    QPushButton*  m_undoButton{nullptr};
    QPushButton*  m_redoButton{nullptr};
    CommandPalette* m_search{nullptr};
    QPushButton*  m_findButton{nullptr};
    CaseTree*     m_tree{nullptr};
    SettingsForm* m_form{nullptr};
    CentrePane*   m_centre{nullptr};
    BottomPane*   m_dock{nullptr};
    std::deque<RunRecord> m_runs;    ///< Finished runs of this session, oldest first.
    RunRecord     m_pending;         ///< The active run.
    int           m_runNumber{0};
    int           m_shownRun{0};
    QLabel*       m_stateLabel{nullptr};
    QLabel*       m_stepLabel{nullptr};
    QLabel*       m_residualLabel{nullptr};
    QLabel*       m_meshLabel{nullptr};
    QLabel*       m_reLabel{nullptr};
    QProgressBar* m_progress{nullptr};
};
