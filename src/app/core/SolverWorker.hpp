#pragma once

#include "core/FlowGrid.hpp"
#include "core/PlaneMesh.hpp"
#include "io/Checkpoint.hpp"
#include "utils/Config.hpp"

#include <QMetaType>
#include <QObject>
#include <QString>

#include <atomic>
#include <memory>

/** @brief State of a run handed across threads; never modified after it is sent. */
using CheckpointPtr = std::shared_ptr<const Checkpoint>;

/** @brief Everything one run needs, copied to the solver thread. */
struct RunRequest
{
    int         run{0};  ///< Echoed in every signal of this run.
    Config      config;
    int         maxIterations{0};
    int         snapshotSteps{0};  ///< Steps between snapshots; 0 sends them by time.
    double      timeStep{0.0};
    int         nx{0};
    int         ny{0};
    double      lx{1.0};
    double      ly{1.0};
    double      size{1.0};      ///< Length in the Reynolds number, except in plain 2D boxes [m].
    double      speed{0.0};     ///< Largest speed on a boundary [m/s].
    double      viscosity{0.0};  ///< Kinematic viscosity of a gas, for the Reynolds number [m²/s].
    BoundarySet boundaries{};
    double      rayleigh{0.0};  ///< Shown with the results; 0 without heat.
    CheckpointPtr start;  ///< State to go on from; null for a new run. See lastStep() for the end.
    std::shared_ptr<std::atomic_bool> cancel;  ///< Set by the UI to stop between steps.
};

/** @brief How a run ended. */
enum class RunOutcome
{
    CONVERGED,
    STEP_LIMIT,
    STOPPED,
    FAILED
};

/** @brief Snapshot handed across threads; never modified after it is sent. */
using SnapshotPtr = std::shared_ptr<const FlowSnapshot>;

/** @brief Mesh handed across threads; never modified after it is sent. */
using PlaneMeshPtr = std::shared_ptr<const PlaneMesh>;

/**
 * @brief Runs NavierStokesSolver on whichever thread the object lives on.
 *
 * The loop follows NavierStokesSolver::run(): step(solver.dt) until
 * isConverged() or solver.max_iter steps. It writes no files.
 */
class SolverWorker : public QObject
{
    Q_OBJECT

public:
    /** @brief Registers the signal argument types. */
    explicit SolverWorker(QObject* parent = nullptr);

    /** @brief Runs to the end; blocks the calling thread. @param request The case. */
    void run(const RunRequest& request);

    /**
     * @brief Meshes the drawing of a case as run() would, and sends meshReady().
     * @param config The case.
     * @param key    Sent back with the mesh.
     */
    void makeMesh(const Config& config, const QString& key);

signals:
    /**
     * @brief Answer to makeMesh().
     * @param key     As given.
     * @param mesh    The mesh; nullptr if it failed.
     * @param problem Why it failed, else empty.
     */
    void meshReady(QString key, PlaneMeshPtr mesh, QString problem);

    /** @brief State after initialize, then at most ~20 times a second, and at the end. */
    void snapshotReady(SnapshotPtr snapshot);

    /** @brief The state at the end of a run, before finished(). Not sent if the run cannot be continued. */
    void stateReady(int run, CheckpointPtr state);

    /**
     * @brief Sent once per run, after the last snapshot.
     * @param run     RunRequest::run.
     * @param outcome How it ended.
     * @param step    Steps completed.
     * @param message Plain-words explanation when FAILED, else empty.
     */
    void finished(int run, RunOutcome outcome, int step, QString message);
};

Q_DECLARE_METATYPE(SnapshotPtr)
Q_DECLARE_METATYPE(PlaneMeshPtr)
Q_DECLARE_METATYPE(CheckpointPtr)
Q_DECLARE_METATYPE(RunOutcome)
