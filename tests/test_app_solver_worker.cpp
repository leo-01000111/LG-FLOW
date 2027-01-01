#include "core/SolverWorker.hpp"
#include "mesh/ShapeMesher.hpp"
#include "solver/NavierStokesSolver.hpp"

#include <QEventLoop>
#include <QThread>
#include <QTimer>
#include <gtest/gtest.h>

#include <algorithm>

namespace
{
struct Result
{
    std::vector<SnapshotPtr> snapshots;
    RunOutcome               outcome{RunOutcome::FAILED};
    int                      step{-1};
    QString                  message;
    bool                     finished{false};
};

RunRequest smallCavity(int steps)
{
    RunRequest r;
    r.run = 7;
    r.config.set("mesh.Nx", 8);
    r.config.set("mesh.Ny", 8);
    r.config.set<std::string>("bc.top.type", "WALL");
    r.config.set("bc.top.value_x", 1);
    r.maxIterations = steps;
    r.timeStep      = 0.01;
    r.nx            = 8;
    r.ny            = 8;
    r.cancel        = std::make_shared<std::atomic_bool>(false);
    return r;
}

/// Runs the request on a worker thread, as the window does.
Result runOnThread(const RunRequest& request, bool stopAtFirstProgress = false)
{
    Result result;
    QThread thread;
    auto* worker = std::make_unique<SolverWorker>().release();
    worker->moveToThread(&thread);
    QObject::connect(&thread, &QThread::finished, worker, &QObject::deleteLater);
    QEventLoop loop;
    if (stopAtFirstProgress)
        QObject::connect(worker, &SolverWorker::snapshotReady, worker,
                         [&request](const SnapshotPtr& s) {
                             if (s->step > 0)
                                 request.cancel->store(true);
                         },
                         Qt::DirectConnection);
    QObject::connect(worker, &SolverWorker::snapshotReady, &loop,
                     [&result](const SnapshotPtr& s) { result.snapshots.push_back(s); });
    QObject::connect(worker, &SolverWorker::finished, &loop,
                     [&](int, RunOutcome outcome, int step, const QString& message) {
                         result.outcome  = outcome;
                         result.step     = step;
                         result.message  = message;
                         result.finished = true;
                         loop.quit();
                     });
    thread.start();
    QMetaObject::invokeMethod(worker, [worker, request] { worker->run(request); },
                              Qt::QueuedConnection);
    QTimer::singleShot(60000, &loop, &QEventLoop::quit);
    loop.exec();
    thread.quit();
    thread.wait();
    return result;
}
}  // namespace

TEST(SolverWorker, Run_SmallCavity_GivesTheSameFieldsAsSteppingDirectly)
{
    const RunRequest request = smallCavity(30);
    const Result result      = runOnThread(request);
    ASSERT_TRUE(result.finished);
    EXPECT_EQ(result.outcome, RunOutcome::STEP_LIMIT);
    EXPECT_EQ(result.step, 30);

    NavierStokesSolver solver(request.config);
    solver.initialize();
    for (int k = 0; k < 30; ++k)
        solver.step(0.01);

    ASSERT_FALSE(result.snapshots.empty());
    const FlowSnapshot& last = *result.snapshots.back();
    EXPECT_EQ(last.run, 7);
    EXPECT_EQ(last.step, 30);
    for (int c = 0; c < 64; ++c)
    {
        EXPECT_NEAR(last.u[static_cast<std::size_t>(c)], solver.velocity()[c].x(), 0.0);
        EXPECT_NEAR(last.v[static_cast<std::size_t>(c)], solver.velocity()[c].y(), 0.0);
        EXPECT_NEAR(last.p[static_cast<std::size_t>(c)], solver.pressure()[c], 0.0);
    }
    std::size_t residuals = 0;
    for (const SnapshotPtr& s : result.snapshots)
        residuals += s->newResiduals.size();
    EXPECT_EQ(residuals, 30u);
}

TEST(SolverWorker, Run_LooseTolerance_ReportsConvergenceWhereRunWouldStop)
{
    RunRequest request = smallCavity(5000);
    request.config.set<std::string>("solver.tolerance", "1e-3");
    request.config.set<std::string>("solver.tolerance_continuity", "1e-1");
    const Result result = runOnThread(request);
    ASSERT_TRUE(result.finished);
    EXPECT_EQ(result.outcome, RunOutcome::CONVERGED);

    NavierStokesSolver solver(request.config);
    solver.initialize();
    int steps = 0;
    do
    {
        solver.step(0.01);
        ++steps;
    } while (!solver.isConverged() && steps < 5000);
    EXPECT_EQ(result.step, steps);
}

TEST(SolverWorker, Run_Cancelled_StopsBetweenSteps)
{
    const Result result = runOnThread(smallCavity(100000000), true);
    ASSERT_TRUE(result.finished);
    EXPECT_EQ(result.outcome, RunOutcome::STOPPED);
    EXPECT_GT(result.step, 0);
    EXPECT_LT(result.step, 100000000);
}

TEST(SolverWorker, Run_FromTheStateOfAnotherRun_EndsLikeAWholeOne)
{
    CheckpointPtr state;
    SolverWorker  first;
    QObject::connect(&first, &SolverWorker::stateReady, &first, [&](int, CheckpointPtr s) { state = std::move(s); });
    first.run(smallCavity(4));
    ASSERT_NE(state, nullptr);
    RunRequest rest = smallCavity(10);
    rest.start      = state;
    const Result whole = runOnThread(smallCavity(10)), both = runOnThread(rest);
    ASSERT_TRUE(both.finished);
    EXPECT_EQ(both.step, 10);
    EXPECT_EQ(both.snapshots.front()->step, 4);
    const std::vector<double>& a = whole.snapshots.back()->u;
    const std::vector<double>& b = both.snapshots.back()->u;
    ASSERT_EQ(a.size(), b.size());
    for (std::size_t c = 0; c < a.size(); ++c)
        EXPECT_NEAR(a[c], b[c], 1e-10);
}

TEST(SolverWorker, Run_InvalidParameter_ReportsTheSolverError)
{
    RunRequest request = smallCavity(10);
    request.config.set("solver.alpha_u", 2);
    const Result result = runOnThread(request);
    ASSERT_TRUE(result.finished);
    EXPECT_EQ(result.outcome, RunOutcome::FAILED);
    EXPECT_TRUE(result.message.contains("solver.alpha_u"));
    EXPECT_TRUE(result.snapshots.empty());
}

TEST(SolverWorker, Run_CircleInTheFlow_ShowsItOnAUniformGrid)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    RunRequest r = smallCavity(40);
    r.config.set<std::string>("shape.type", "circle");
    r.config.set("shape.width", 0.3);
    r.size = 0.3;
    for (const std::string side : {"left", "right", "bottom"})
        r.config.set<std::string>("bc." + side + ".type", "WALL");
    const Result result = runOnThread(r);
    EXPECT_EQ(result.outcome, RunOutcome::STEP_LIMIT) << result.message.toStdString();
    ASSERT_FALSE(result.snapshots.empty());
    const FlowSnapshot& last = *result.snapshots.back();
    EXPECT_EQ(last.forces.size(), 5u);
    ASSERT_TRUE(last.meshEdges);
    EXPECT_NEAR(last.size, 0.3, 1e-9);
    EXPECT_GT(last.meshCells, 100);
    EXPECT_GT(last.meshEdges->size(), 100u);
    const auto at = [&](double x, double y) {
        return static_cast<std::size_t>(static_cast<int>(x * last.nx) * last.ny
                                        + static_cast<int>(y * last.ny));
    };
    EXPECT_NEAR(last.u.at(at(0.5, 0.5)), 0.0, 1e-12);  // inside the circle
    EXPECT_GT(last.u.at(at(0.5, 0.97)), 0.3);          // under the lid
    EXPECT_LT(last.u.at(at(0.5, 0.2)), 0.0);           // the flow returns below
}

TEST(SolverWorker, Run_HeatedCavity_SendsTemperatureAndHeat)
{
    RunRequest r = smallCavity(300);
    r.config.set("bc.top.value_x", 0.0);
    for (const char* side : {"left", "right", "bottom"})
        r.config.set(std::string("bc.") + side + ".type", "WALL");
    r.config.set("solver.convection_scheme", "linear_upwind");
    r.config.set("heat.enabled", "true");
    r.config.set("bc.left.temperature", 303.15);
    r.config.set("bc.right.temperature", 283.15);
    r.boundaries[0].temperature = 303.15;
    r.boundaries[1].temperature = 283.15;
    const Result result = runOnThread(r);
    ASSERT_EQ(result.outcome, RunOutcome::CONVERGED) << result.message.toStdString();
    const FlowSnapshot& last = *result.snapshots.back();
    ASSERT_EQ(last.t.size(), last.u.size());
    ASSERT_EQ(last.heat.size(), 4u);
    EXPECT_NEAR(last.grid->sample(FieldKind::TEMPERATURE, 0.0, 0.5 * r.ly), 303.15, 1e-9);
    EXPECT_NEAR(last.grid->range(FieldKind::TEMPERATURE).first, 283.15, 0.01);
}

TEST(SolverWorker, Run_Cube_SendsTheFieldsOfTheVolume)
{
    RunRequest r = smallCavity(30);
    r.config.set("mesh.dimensions", 3);
    for (const char* side : {"left", "right", "bottom", "back", "front"})
        r.config.set<std::string>(std::string("bc.") + side + ".type", "WALL");
    r.config.set("mesh.Nx", 6);
    r.config.set("mesh.Ny", 5);
    r.config.set("mesh.Nz", 4);
    const Result result = runOnThread(r);
    EXPECT_EQ(result.outcome, RunOutcome::STEP_LIMIT) << result.message.toStdString();
    ASSERT_FALSE(result.snapshots.empty());
    const FlowSnapshot& last = *result.snapshots.back();
    ASSERT_TRUE(last.volume);
    EXPECT_FALSE(last.grid);
    EXPECT_EQ(last.cells(), 120);
    EXPECT_EQ(last.volume->mesh->numCells(), 120);
    for (const std::vector<double>& component : last.volume->velocity)
        EXPECT_EQ(component.size(), 120u);
    EXPECT_EQ(last.volume->forces.size(), 6u);
    EXPECT_EQ(result.snapshots.front()->volume->mesh, last.volume->mesh);  // shared, not copied
    // The lid drags the fluid along.
    EXPECT_GT(*std::max_element(last.volume->velocity[0].begin(), last.volume->velocity[0].end()),
              0.1);
}

TEST(SolverWorker, Run_TurbulentCube_SendsEddyViscosityAndYPlus)
{
    RunRequest r = smallCavity(20);
    r.config.set("mesh.dimensions", 3);
    r.config.set<std::string>("solver.turbulence", "SA");
    r.config.set<std::string>("solver.convection_scheme", "upwind");
    for (const char* side : {"left", "right", "bottom", "back", "front"})
        r.config.set<std::string>(std::string("bc.") + side + ".type", "WALL");
    for (const char* n : {"mesh.Nx", "mesh.Ny", "mesh.Nz"})
        r.config.set(n, 5);
    const Result result = runOnThread(r);
    EXPECT_EQ(result.outcome, RunOutcome::STEP_LIMIT) << result.message.toStdString();
    ASSERT_FALSE(result.snapshots.empty());
    const FlowSnapshot& last = *result.snapshots.back();
    ASSERT_TRUE(last.volume);
    EXPECT_EQ(last.volume->eddy.size(), 125u);
    EXPECT_GT(last.yPlus, 0.0);
}

TEST(SolverWorker, Run_GasInABox_SendsMachDensityAndMassFlow)
{
    RunRequest r = smallCavity(20);
    r.config.set("mesh.dimensions", 3);
    r.config.set<std::string>("solver.compressible", "true");
    for (const char* n : {"mesh.Nx", "mesh.Ny", "mesh.Nz"})
        r.config.set(n, 5);
    for (const char* side : {"top", "bottom", "back", "front"})
        r.config.set<std::string>(std::string("bc.") + side + ".type", "SYMMETRY");
    r.config.set<std::string>("bc.left.type", "PRESSURE_INLET");
    r.config.set("bc.left.pressure", 1.1e5);
    r.config.set<std::string>("bc.right.type", "OUTLET");
    r.config.set("bc.right.pressure", 1e5);
    const Result result = runOnThread(r);
    ASSERT_NE(result.outcome, RunOutcome::FAILED) << result.message.toStdString();
    const FlowSnapshot& last = *result.snapshots.back();
    ASSERT_TRUE(last.volume);
    ASSERT_EQ(last.volume->mach.size(), 125u);
    ASSERT_EQ(last.volume->density.size(), 125u);
    // Without losses (1.1)^(1/3.5) = 1 + 0.2 M^2, so M = 0.371.
    EXPECT_NEAR(last.volume->mach[62], 0.371, 0.01);
    EXPECT_NEAR(last.volume->density[62], last.volume->pressure[62] / (287.05 * last.volume->temperature[62]), 1e-9);
    EXPECT_TRUE(last.massFlow);
    ASSERT_EQ(last.inflow.size(), 2u);
    EXPECT_GT(last.inflow[0].second, 0.0);
}

TEST(SolverWorker, Run_HeatedCube_SendsTemperatureAndHeat)
{
    RunRequest r = smallCavity(20);
    r.config.set("mesh.dimensions", 3);
    for (const char* side : {"left", "right", "bottom", "back", "front"})
        r.config.set<std::string>(std::string("bc.") + side + ".type", "WALL");
    for (const char* n : {"mesh.Nx", "mesh.Ny", "mesh.Nz"})
        r.config.set(n, 5);
    r.config.set<std::string>("heat.enabled", "true");
    r.config.set("bc.back.temperature", 303.15);
    r.config.set("bc.front.temperature", 283.15);
    r.rayleigh = 1234.0;
    const Result result = runOnThread(r);
    EXPECT_EQ(result.outcome, RunOutcome::STEP_LIMIT) << result.message.toStdString();
    ASSERT_FALSE(result.snapshots.empty());
    const FlowSnapshot& last = *result.snapshots.back();
    ASSERT_TRUE(last.volume);
    ASSERT_EQ(last.volume->temperature.size(), 125u);
    EXPECT_GT(last.volume->temperature.front(), last.volume->temperature.back());  // back to front
    EXPECT_NEAR(last.rayleigh, 1234.0, 1e-9);
    EXPECT_EQ(last.meshCells, 125);
    ASSERT_EQ(last.heat.size(), 6u);
    for (std::size_t k = 0; k < 6; ++k)
        EXPECT_EQ(last.heat[k].wall, last.volume->forces[k].wall);  // the table relies on it
}

TEST(SolverWorker, Run_Gas_SendsMachNumberDensityAndMassFlow)
{
    RunRequest request;
    request.run = 1;
    request.lx  = 0.4;
    request.ly  = 0.1;
    request.maxIterations = 400;
    request.viscosity     = 1.0;
    Config& c = request.config;
    c.set("mesh.Lx", 0.4);
    c.set("mesh.Ly", 0.1);
    c.set("mesh.Nx", 8);
    c.set("mesh.Ny", 4);
    c.set<std::string>("solver.compressible", "true");
    c.set("gas.viscosity", 0.0);
    c.set<std::string>("bc.left.type", "PRESSURE_INLET");
    c.set("bc.left.pressure", 1.2e5);
    c.set("bc.left.temperature", 300.0);
    c.set<std::string>("bc.right.type", "OUTLET");
    c.set("bc.right.pressure", 1e5);
    c.set<std::string>("bc.top.type", "SYMMETRY");
    c.set<std::string>("bc.bottom.type", "SYMMETRY");
    const Result result = runOnThread(request);
    ASSERT_TRUE(result.finished);
    EXPECT_EQ(result.outcome, RunOutcome::CONVERGED);
    ASSERT_FALSE(result.snapshots.empty());
    const FlowSnapshot& last = *result.snapshots.back();
    ASSERT_FALSE(last.mach.empty());
    // Isentropic: M² = 5 ((p0 / p)^(2/7) - 1), T = T0 / (1 + M²/5), rho = p / (R T).
    const double mach = std::sqrt(5.0 * (std::pow(1.2, 2.0 / 7.0) - 1.0));
    const double t = 300.0 / (1.0 + 0.2 * mach * mach), rho = 1e5 / (287.05 * t);
    EXPECT_NEAR(last.mach[last.mach.size() / 2], mach, 1e-3);
    EXPECT_NEAR(last.density[last.density.size() / 2], rho, 1e-3);
    ASSERT_TRUE(last.grid);
    EXPECT_NEAR(last.grid->sample(FieldKind::MACH, 0.2, 0.05), mach, 1e-3);
    EXPECT_TRUE(last.massFlow);
    ASSERT_EQ(last.inflow.size(), 2u);
    EXPECT_NEAR(std::abs(last.inflow[0].second),
                0.1 * rho * mach * std::sqrt(1.4 * 287.05 * t), 0.05);

    // In time it takes the steps asked for, and does not stop when one of them is solved.
    c.set<std::string>("solver.time_scheme", "bdf2");
    c.set("solver.dt", 1e-5);
    request.maxIterations = 5;
    const Result inTime   = runOnThread(request);
    ASSERT_TRUE(inTime.finished);
    EXPECT_EQ(inTime.outcome, RunOutcome::STEP_LIMIT);
    EXPECT_EQ(inTime.snapshots.back()->step, 5);
    ASSERT_TRUE(inTime.snapshots.back()->time);
    EXPECT_NEAR(*inTime.snapshots.back()->time, 5e-5, 1e-12);
    EXPECT_FALSE(last.time);
}

TEST(SolverWorker, Run_MeshThatRefinesItself_SendsTheNewMesh)
{
    RunRequest request;
    request.run = 1;
    request.lx = request.ly = 1.0;
    request.maxIterations   = 400;
    Config& c = request.config;
    c.set("mesh.Lx", 1.0);
    c.set("mesh.Ly", 1.0);
    c.set("mesh.Nx", 10);
    c.set("mesh.Ny", 10);
    c.set("solver.nu", 0.01);
    c.set("solver.tolerance", 1e-4);
    c.set<std::string>("mesh.adapt", "true");
    c.set("mesh.adapt_every", 20);
    for (const char* side : {"left", "right", "bottom", "top"})
        c.set<std::string>(std::string("bc.") + side + ".type", "WALL");
    c.set("bc.top.value_x", 1.0);
    const Result result = runOnThread(request);
    ASSERT_TRUE(result.finished);
    EXPECT_EQ(result.outcome, RunOutcome::CONVERGED);
    ASSERT_FALSE(result.snapshots.empty());
    const FlowSnapshot& last = *result.snapshots.back();
    EXPECT_GT(last.meshCells, 100);
    ASSERT_TRUE(last.meshEdges);
    EXPECT_GT(last.meshEdges->size(), 220u);  // of the first mesh
    ASSERT_TRUE(last.grid);
}
