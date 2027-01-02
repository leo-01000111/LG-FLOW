#include "core/SolverWorker.hpp"

#include "core/LogTap.hpp"

#include "core/ShapeRaster.hpp"
#include "io/RunFiles.hpp"
#include "mesh/DrawingMesher.hpp"
#include "mesh/ShapeMesher.hpp"
#include "utils/Logger.hpp"
#include "sketch/Sketch.hpp"
#include "solver/NavierStokesSolver.hpp"
#include "solver/CompressibleSolver.hpp"
#include "solver/UnstructuredNavierStokesSolver.hpp"

#include <QElapsedTimer>

#include <algorithm>
#include <array>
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

/// Gets a solver ready, for a new run or from the state in the request.
template <typename Solver>
void start(Solver& solver, const RunRequest& request)
{
    if (request.start)
        solver.resume(*request.start);
    else
        solver.initialize();
}

/**
 * Steps a solver to the end of the run and sends snapshots, from the state in the request if it has one.
 * @param step       Counts the steps, also for the caller if a step throws.
 * @param fillFields Writes the size, the fields and the wall forces into a snapshot.
 * @param advance    Takes one step and returns the three residuals.
 * @param finished   Whether the run has converged.
 */
template <typename Solver, typename Fill, typename Advance, typename Finished>
void runLoop(SolverWorker& worker, const RunRequest& request, Solver& solver, int& step,
             LogTap& log, const Fill& fillFields, const Advance& advance,
             const Finished& finished)
{
    int last = request.maxIterations;
    if (request.start)
    {
        step = solver.steps();
        last = lastStep(step, request.maxIterations);
    }
    StreamFunction stream;
    const double nu = request.config.get<double>("solver.nu", 0.01);
    bool         inTime = false;
    if constexpr (requires { solver.isTransient(); })
        inTime = solver.isTransient();
    int every = std::max(1, request.snapshotSteps);  // steps between snapshots of a run in time
    std::vector<std::array<double, 3>> residuals;
    const auto send = [&] {
        auto snapshot = std::make_shared<FlowSnapshot>();
        snapshot->run                = request.run;
        snapshot->step               = step;
        snapshot->frameSteps         = every;
        if constexpr (requires { solver.time(); })
            if (inTime)
                snapshot->time = solver.time();
        if constexpr (requires { solver.velocityResidual(); })
        {
            snapshot->velocityResidual   = solver.velocityResidual();
            snapshot->continuityResidual = solver.continuityResidual();
        }
        else
            snapshot->velocityResidual = snapshot->continuityResidual = solver.residual();
        snapshot->nu = nu;  // that of a gas is up to fillFields
        snapshot->boundaries         = request.boundaries;
        fillFields(*snapshot);
        snapshot->newResiduals = std::move(residuals);
        residuals.clear();
        snapshot->warnings = log.take();
        snapshot->speed  = request.speed;
        if (!snapshot->volume)
            snapshot->grid = std::make_shared<const FlowGrid>(*snapshot);
        if (step > 0 && snapshot->grid)
        {
            FlowGrid flux = snapshot->density.empty() ? *snapshot->grid
                                                      : snapshot->grid->timesDensity();
            if (snapshot->axisDistance)
                flux = flux.timesRadius(*snapshot->axisDistance);
            snapshot->streamlines = streamlines(stream, flux, snapshot->boundaries);
        }
        emit worker.snapshotReady(std::move(snapshot));
    };

    // Preparing a snapshot takes at most about a fifth of the run.
    QElapsedTimer sinceSnapshot;
    qint64        interval  = SNAPSHOT_INTERVAL_MS;
    const auto    sendTimed = [&] {
        sinceSnapshot.start();
        send();
        interval = std::max(SNAPSHOT_INTERVAL_MS, 4 * sinceSnapshot.elapsed());
        sinceSnapshot.start();
    };
    sendTimed();
    // In time the snapshots are the frames of a film, so they come every so many steps. That number doubles while
    // they come too fast, and a slow step sends one in between.
    const auto frameIsDue = [&] {
        if (step % every != 0)
            return sinceSnapshot.elapsed() >= 4 * interval;
        if (sinceSnapshot.elapsed() >= interval * 2 / 3)
            return true;
        every *= 2;
        return false;
    };

    RunOutcome outcome = RunOutcome::STEP_LIMIT;
    while (step < last)
    {
        if (request.cancel && request.cancel->load())
        {
            outcome = RunOutcome::STOPPED;
            break;
        }
        const std::array<double, 3> now = advance();
        ++step;
        residuals.push_back(now);
        if (finished())
        {
            outcome = RunOutcome::CONVERGED;
            break;
        }
        const bool due = request.snapshotSteps > 0 ? step % request.snapshotSteps == 0
                         : inTime                  ? frameIsDue()
                                                   : sinceSnapshot.elapsed() >= interval;
        if (due && step < last)
            sendTimed();
    }
    send();
    if (solver.canContinue())
        try
        {
            emit worker.stateReady(request.run, std::make_shared<const Checkpoint>(solver.save()));
        }
        catch (const std::bad_alloc&)
        {
            Logger::get().warn("There is not enough memory to keep the state, so the run cannot be continued");
        }
    emit worker.finished(request.run, outcome, step, {});
}
}  // namespace

SolverWorker::SolverWorker(QObject* parent) : QObject(parent)
{
    qRegisterMetaType<PlaneMeshPtr>();
    qRegisterMetaType<SnapshotPtr>("SnapshotPtr");
    qRegisterMetaType<CheckpointPtr>("CheckpointPtr");
    qRegisterMetaType<RunOutcome>("RunOutcome");
    LogTap::install();  // on the creating thread, before this one starts
}

void SolverWorker::makeMesh(const Config& config, const QString& key)
{
    PlaneMeshPtr mesh;
    QString      problem;
    try
    {
        const std::string file = config.get<std::string>("mesh.file", std::string());
        mesh = std::make_shared<const PlaneMesh>(drawingMesh(readShape(file), config));
    }
    catch (const std::bad_alloc&)
    {
        problem = "There is not enough memory for this mesh. Use larger cells.";
    }
    catch (const std::exception& e)
    {
        problem = "The drawing could not be meshed. " + QString::fromStdString(e.what());
    }
    emit meshReady(key, std::move(mesh), problem);
}

void SolverWorker::run(const RunRequest& request)
{
    int step = 0;
    LogTap log;
    try
    {
        if (VolumeCompressibleSolver::isNeeded(request.config))
        {
            VolumeCompressibleSolver solver(request.config);
            start(solver, request);
            std::shared_ptr<const VolumeMesh>    mesh;
            std::shared_ptr<const VolumeSurface> surface;
            int                                  adaptions = -1;
            const bool transient = solver.isTransient();
            runLoop(
                *this, request, solver, step, log,
                [&](FlowSnapshot& snapshot) {
                    if (std::exchange(adaptions, solver.adaptions()) != solver.adaptions())
                    {
                        mesh    = std::make_shared<const VolumeMesh>(solver.mesh());
                        surface = std::make_shared<const VolumeSurface>(*mesh);
                    }
                    auto result     = std::make_shared<VolumeResult>();
                    result->mesh    = mesh;
                    result->surface = surface;
                    for (int c = 0; c < mesh->numCells(); ++c)
                    {
                        const GasIn<3>::State& state = solver.state(CellId{c});
                        for (std::size_t axis = 0; axis < 3; ++axis)
                            result->velocity[axis].push_back(state.velocity[static_cast<Eigen::Index>(axis)]);
                        result->pressure.push_back(state.pressure);
                        result->temperature.push_back(state.temperature);
                        result->mach.push_back(solver.gas().mach(state));
                        result->density.push_back(solver.gas().density(state));
                        if (const TurbulenceModelIn<3>* model = solver.turbulence())
                            result->eddy.push_back(model->inCell(CellId{c}) / model->molecular());
                    }
                    result->forces    = solver.wallForces();
                    snapshot.heat     = solver.wallHeat();
                    snapshot.volume   = std::move(result);
                    snapshot.lx       = request.lx;
                    snapshot.ly       = request.ly;
                    snapshot.size     = request.size;
                    snapshot.nu       = request.viscosity;
                    snapshot.meshCells = mesh->numCells();
                    snapshot.massFlow = true;
                    for (int p = 0; p < mesh->numPatches(); ++p)
                        if (const std::string& side = mesh->patchName(p); solver.isOpen(side))
                            snapshot.inflow.emplace_back(side, -solver.massFlowOut(side));
                    if (solver.turbulence())
                        snapshot.yPlus = solver.largestYPlus();
                },
                [&] {
                    if (transient)
                        solver.advance();
                    else
                        solver.iterate();
                    return std::array{solver.residual(), solver.residual(), 0.0};
                },
                [&] { return !transient && solver.isConverged(); });
            return;
        }
        if (VolumeNavierStokesSolver::isNeeded(request.config))
        {
            VolumeNavierStokesSolver solver(request.config);
            start(solver, request);
            const auto mesh      = std::make_shared<const VolumeMesh>(solver.mesh());
            const auto surface   = std::make_shared<const VolumeSurface>(*mesh);
            const bool transient = solver.isTransient();
            runLoop(
                *this, request, solver, step, log,
                [&](FlowSnapshot& snapshot) {
                    auto result  = std::make_shared<VolumeResult>();
                    result->mesh = mesh;
                    result->surface = surface;
                    for (int c = 0; c < solver.mesh().numCells(); ++c)
                    {
                        const Eigen::Vector3d& velocity = solver.velocity()[CellId{c}];
                        for (std::size_t axis = 0; axis < 3; ++axis)
                            result->velocity[axis].push_back(
                                velocity[static_cast<Eigen::Index>(axis)]);
                        result->pressure.push_back(solver.pressure()[CellId{c}]);
                        if (solver.heat())
                            result->temperature.push_back(
                                solver.heat()->temperature()[CellId{c}]);
                        if (const TurbulenceModelIn<3>* model = solver.turbulence())
                            result->eddy.push_back(model->inCell(CellId{c}) / model->molecular());
                    }
                    result->forces  = solver.wallForces();
                    for (const FanResult& fan : solver.fans())
                    {
                        snapshot.inflow.emplace_back(fan.name, fan.flow);
                        snapshot.fanRise[fan.name] = fan.jump;
                    }
                    if (solver.heat())
                        snapshot.heat = solver.heat()->wallHeat();
                    if (solver.turbulence())
                        snapshot.yPlus = solver.largestYPlus();
                    snapshot.volume = std::move(result);
                    snapshot.lx     = request.lx;
                    snapshot.ly     = request.ly;
                    snapshot.size   = request.size;
                    snapshot.rayleigh  = request.rayleigh;
                    snapshot.meshCells = solver.mesh().numCells();
                },
                [&] {
                    if (transient)
                        solver.advance();
                    else
                        solver.iterate();
                    return std::array{solver.velocityResidual(), solver.continuityResidual(), 0.0};
                },
                [&] { return !transient && solver.isConverged(); });
            return;
        }
        if (CompressibleSolver::isNeeded(request.config))
        {
            CompressibleSolver solver(request.config);
            start(solver, request);
            std::optional<ShapeRaster>                 raster;
            std::shared_ptr<const std::vector<QLineF>> edges;
            int                                        adaptions = -1;
            const bool                                 transient = solver.isTransient();
            runLoop(
                *this, request, solver, step, log,
                [&](FlowSnapshot& snapshot) {
                    if (std::exchange(adaptions, solver.adaptions()) != solver.adaptions())
                    {
                        raster.emplace(solver, request.lx, request.ly);
                        edges = std::make_shared<const std::vector<QLineF>>(
                            ShapeRaster::edges(solver.mesh()));
                    }
                    raster->fill(solver, snapshot);
                    snapshot.forces    = solver.wallForces();
                    snapshot.heat      = solver.wallHeat();
                    snapshot.walls     = ShapeRaster::walls(solver);
                    snapshot.meshEdges = edges;
                    snapshot.size      = request.size;
                    snapshot.nu        = request.viscosity;
                    snapshot.meshCells = solver.mesh().numCells();
                    snapshot.massFlow  = true;
                    if (UnstructuredNavierStokesSolver::isAxisymmetric(request.config))
                        snapshot.axisDistance = raster->corner().y();
                    for (int p = 0; p < solver.mesh().numPatches(); ++p)
                    {
                        const std::string& side = solver.mesh().patchName(p);
                        if (const double out = solver.massFlowOut(side); std::abs(out) > 0.0)
                            snapshot.inflow.emplace_back(side, -out);
                    }
                    if (solver.turbulence())
                        snapshot.yPlus = solver.largestYPlus();
                },
                [&] {
                    if (transient)
                        solver.advance();
                    else
                        solver.iterate();
                    return std::array{solver.residual(), solver.residual(), 0.0};
                },
                [&] { return !transient && solver.isConverged(); });
            return;
        }
        if (UnstructuredNavierStokesSolver::isNeeded(request.config))
        {
            UnstructuredNavierStokesSolver solver(request.config);
            start(solver, request);
            std::optional<ShapeRaster>                 raster;
            std::shared_ptr<const std::vector<QLineF>> edges;
            int                                        adaptions = -1;
            const bool transient = solver.isTransient();
            const std::vector<std::string> openSides = solver.pressureSides();
            runLoop(
                *this, request, solver, step, log,
                [&](FlowSnapshot& snapshot) {
                    if (std::exchange(adaptions, solver.adaptions()) != solver.adaptions())
                    {
                        raster.emplace(solver, request.lx, request.ly);
                        edges = std::make_shared<const std::vector<QLineF>>(
                            ShapeRaster::edges(solver.mesh()));
                    }
                    raster->fill(solver, snapshot);
                    snapshot.forces    = solver.wallForces();
                    snapshot.torque    = solver.rotorTorque();
                    for (const std::string& side : openSides)
                        snapshot.inflow.emplace_back(side, -solver.flowOut(side));
                    for (const FanResult& fan : solver.fans())
                    {
                        snapshot.inflow.emplace_back(fan.name, fan.flow);
                        snapshot.fanRise[fan.name] = fan.jump;
                    }
                    snapshot.walls     = ShapeRaster::walls(solver);
                    snapshot.meshEdges = edges;
                    snapshot.size      = request.size;
                    if (UnstructuredNavierStokesSolver::isAxisymmetric(request.config))
                        snapshot.axisDistance = raster->corner().y();
                    snapshot.meshCells = solver.mesh().numCells();
                    snapshot.rayleigh  = request.rayleigh;
                    if (solver.turbulence())
                        snapshot.yPlus = solver.largestYPlus();
                    if (solver.heat())
                    {
                        snapshot.heat  = solver.heat()->wallHeat();
                        snapshot.solid = solver.heat()->solidMesh() != nullptr;
                    }
                },
                [&] {
                    if (transient)
                        solver.advance();
                    else
                        solver.iterate();
                    // The pressure is solved directly, so it has no residual of its own.
                    return std::array{solver.velocityResidual(), solver.continuityResidual(), 0.0};
                },
                [&] { return !transient && solver.isConverged(); });
            return;
        }
        NavierStokesSolver solver(request.config);
        start(solver, request);
        const double viscosity = request.config.get<double>("solver.nu", 0.01)
                                 * request.config.get<double>("solver.rho", 1.0);
        runLoop(
            *this, request, solver, step, log,
            [&](FlowSnapshot& snapshot) {
                snapshot.nx     = request.nx;
                snapshot.ny     = request.ny;
                snapshot.lx     = request.lx;
                snapshot.ly     = request.ly;
                snapshot.size   = request.ly;
                snapshot.meshCells = static_cast<long long>(request.nx) * request.ny;
                snapshot.forces = solver.wallForces();
                const int cells = request.nx * request.ny;
                snapshot.u.reserve(static_cast<std::size_t>(cells));
                snapshot.v.reserve(static_cast<std::size_t>(cells));
                snapshot.p.reserve(static_cast<std::size_t>(cells));
                for (int c = 0; c < cells; ++c)
                {
                    snapshot.u.push_back(solver.velocity()[c].x());
                    snapshot.v.push_back(solver.velocity()[c].y());
                    snapshot.p.push_back(solver.pressure()[c]);
                }
                snapshot.walls = wallPieces(snapshot, viscosity);
            },
            [&] {
                solver.step(request.timeStep);
                return std::array{solver.velocityResidual(), solver.continuityResidual(),
                                  solver.pressureResidual()};
            },
            [&] { return solver.isConverged(); });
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
