#pragma once

#include "core/CaseDocument.hpp"
#include "core/SolverWorker.hpp"
#include "ui/PreferencesDialog.hpp"

#include <QMainWindow>
#include <QThread>

#include <optional>

class CaseTree;
class FlowView;
class QComboBox;
class QLabel;
class QProgressBar;
class QPushButton;
class ResidualPlot;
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

    /** @brief Changes a value as if typed. */
    void setSetting(const QString& key, const QString& value);

    /** @brief Changes the step limit of the next run only; 0 uses the case value. */
    void limitSteps(int steps);

    void setAppearance(Appearance appearance);
    void setColours(PaletteId palette);

    /** @brief Preferences dialog set to the current choices, owned by the window. */
    [[nodiscard]] PreferencesDialog* createPreferences();

signals:
    /** @brief The active run has ended. */
    void runEnded();

protected:
    void closeEvent(QCloseEvent* event) override;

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
    void updateStatus();
    void onSnapshot(SnapshotPtr snapshot);
    void onFinished(int run, RunOutcome outcome, int step, const QString& message);
    void showError(const QString& message);
    void openFile();
    void saveAs();
    [[nodiscard]] bool confirmDiscard();

    CaseDocument m_document;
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
    CaseTree*     m_tree{nullptr};
    SettingsForm* m_form{nullptr};
    FlowView*     m_flow{nullptr};
    ResidualPlot* m_plot{nullptr};
    QWidget*      m_banner{nullptr};
    QLabel*       m_bannerText{nullptr};
    QLabel*       m_fieldTitle{nullptr};
    QLabel*       m_probe{nullptr};
    QLabel*       m_stateLabel{nullptr};
    QLabel*       m_stepLabel{nullptr};
    QLabel*       m_residualLabel{nullptr};
    QLabel*       m_meshLabel{nullptr};
    QLabel*       m_reLabel{nullptr};
    QProgressBar* m_progress{nullptr};
};
