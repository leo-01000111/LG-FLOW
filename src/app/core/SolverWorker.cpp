#include "core/SolverWorker.hpp"

#include "core/LogTap.hpp"

#include "solver/NavierStokesSolver.hpp"

#include <QElapsedTimer>

#include <exception>
#include <new>
#include <string>

namespace
{
constexpr qint64 SNAPSHOT_INTERVAL_MS = 50;  ///< At most 20 snapshots a second.

QString explain(const std::string& what, int step)
{
    if (what.find("non-finite") != std::string::npos)
        return QString("The flow diverged at step %1: the values grew without limit. Lower the "
                       "time step, the CFL limits or the relaxation factors, use upwind "
                       "convection, or refine the mesh.")
            .arg(step + 1);
    return QString("The solver could not run this case. Check the setting it names, then run "
                   "again. Solver message: %1")
        .arg(QString::fromStdString(what));
}
}  // namespace

SolverWorker::SolverWorker(QObject* parent) : QObject(parent)
{
    qRegisterMetaType<SnapshotPtr>("SnapshotPtr");
    qRegisterMetaType<RunOutcome>("RunOutcome");
    LogTap::install();  // on the creating thread, before this one starts
}

void SolverWorker::run(const RunRequest& request)
{
    int step = 0;
    LogTap log;
    try
    {
        NavierStokesSolver solver(request.config);
        solver.initialize();

        StreamFunction stream;
        const double nu = request.config.get<double>("solver.nu", 0.01);
        std::vector<std::array<double, 3>> residuals;
        const auto send = [&] {
            auto snapshot = std::make_shared<FlowSnapshot>();
            snapshot->run                = request.run;
            snapshot->step               = step;
            snapshot->velocityResidual   = solver.velocityResidual();
            snapshot->continuityResidual = solver.continuityResidual();
            snapshot->nx                 = request.nx;
            snapshot->ny                 = request.ny;
            snapshot->lx                 = request.lx;
            snapshot->ly                 = request.ly;
            snapshot->boundaries         = request.boundaries;
            const int cells = request.nx * request.ny;
            snapshot->u.reserve(static_cast<std::size_t>(cells));
            snapshot->v.reserve(static_cast<std::size_t>(cells));
            snapshot->p.reserve(static_cast<std::size_t>(cells));
            for (int c = 0; c < cells; ++c)
            {
                snapshot->u.push_back(solver.velocity()[c].x());
                snapshot->v.push_back(solver.velocity()[c].y());
                snapshot->p.push_back(solver.pressure()[c]);
            }
            snapshot->newResiduals = std::move(residuals);
            residuals.clear();
            snapshot->warnings = log.take();
            snapshot->nu     = nu;
            snapshot->forces = solver.wallForces();
            snapshot->grid = std::make_shared<const FlowGrid>(*snapshot);
            if (step > 0)
                snapshot->streamlines =
                    streamlines(stream, *snapshot->grid, snapshot->boundaries);
            emit snapshotReady(std::move(snapshot));
        };

        send();
        QElapsedTimer sinceSnapshot;
        sinceSnapshot.start();

        RunOutcome outcome = RunOutcome::STEP_LIMIT;
        while (step < request.maxIterations)
        {
            if (request.cancel && request.cancel->load())
            {
                outcome = RunOutcome::STOPPED;
                break;
            }
            solver.step(request.timeStep);
            ++step;
            residuals.push_back({solver.velocityResidual(), solver.continuityResidual(),
                                 solver.pressureResidual()});
            if (solver.isConverged())
            {
                outcome = RunOutcome::CONVERGED;
                break;
            }
            if (sinceSnapshot.elapsed() >= SNAPSHOT_INTERVAL_MS && step < request.maxIterations)
            {
                send();
                sinceSnapshot.restart();
            }
        }
        send();
        emit finished(request.run, outcome, step, {});
    }
    catch (const std::bad_alloc&)
    {
        emit finished(request.run, RunOutcome::FAILED, step,
                      "There is not enough memory for this mesh. Use fewer cells.");
    }
    catch (const std::exception& e)
    {
        emit finished(request.run, RunOutcome::FAILED, step, explain(e.what(), step));
    }
}
