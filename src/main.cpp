#include "io/Checkpoint.hpp"
#include "io/RunFiles.hpp"
#include "io/VTKWriter.hpp"
#include "solver/CompressibleSolver.hpp"
#include "solver/NavierStokesSolver.hpp"
#include "solver/UnstructuredNavierStokesSolver.hpp"
#include "utils/Config.hpp"
#include "utils/KnownKeys.hpp"
#include "utils/Interrupt.hpp"
#include "utils/Logger.hpp"
#include "validate/SelfCheck.hpp"

#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
/** @brief Logs the wall forces and writes forces.csv. */
void reportForces(const std::string& outDir, const std::vector<WallForce>& forces,
                  const char* unit = "N/m")
{
    Logger& log = Logger::get();
    for (const WallForce& f : forces)
        log.info(std::format("Force on the {} wall [{}]: x {:.6g}, y {:.6g} "
                             "(friction x {:.6g}, y {:.6g})",
                             f.wall, unit, f.total().x(), f.total().y(), f.viscous.x(), f.viscous.y()));
    writeWallForces(outDir + "/forces.csv", forces);
    log.info("Wall forces written to " + outDir + "/forces.csv");
}

/** @brief The same for forces in 3D. */
void reportForces(const std::string& outDir, const std::vector<WallForceIn<3>>& forces, const char* unit = "N")
{
    for (const WallForceIn<3>& f : forces)
        Logger::get().info(std::format("Force on the {} wall [{}]: x {:.6g}, y {:.6g}, z {:.6g}", f.wall, unit,
                                       f.total().x(), f.total().y(), f.total().z()));
    writeWallForces(outDir + "/forces.csv", forces);
}

/** @brief Logs the largest y+, with a warning if the cells at the walls do not suit the model. */
void reportYPlus(double yPlus, bool wallFunctions)
{
    Logger::get().info(std::format("Largest y+ of the cells at the walls: {:.3g}", yPlus));
    if (wallFunctions)
    {
        if (yPlus < 30.0 || yPlus > 300.0)
            Logger::get().warn("Wall functions need a y+ from 30 to 300");
    }
    else if (yPlus > 2.0)
        Logger::get().warn("y+ should be about 1 or less; the friction is rough");
}

/** @brief Logs what flows through the open sides, which is a result where a pressure is given. */
void reportFlow(const UnstructuredNavierStokesSolver& solver, const Config& config)
{
    for (const std::string& side : solver.pressureSides())
        Logger::get().info(std::format("Flow in through {} [{}]: {:.6g}", side,
                                       solver.isAxisymmetric(config) ? "m³/s" : "m²/s",
                                       -solver.flowOut(side)));
    for (const FanResult& fan : solver.fans())
        Logger::get().info(std::format("Fan {}: {:.5g} {}, rise {:.5g} Pa", fan.name, fan.flow,
                                       solver.isAxisymmetric(config) ? "m³/s" : "m²/s", fan.jump));
    if (const std::optional<double> torque = solver.rotorTorque())
        Logger::get().info(std::format("Torque of the fluid on the rotor [N]: {:.6g}, power it "
                                       "takes [W/m]: {:.6g}", *torque,
                                       -*torque * config.get<double>("rotor.speed")));
}

/** @brief Gets the solver ready, for a new run or from the state of the stopped one in `output.dir`. */
template <typename Solver>
void start(Solver& solver, const Config& config, bool resume)
{
    if (!resume)
        solver.initialize();
    else
        solver.resume(Checkpoint::read(std::filesystem::path(config.get<std::string>("output.dir", "output"))
                                       / RESTART_FILE));
}

/** @brief Runs a case with a mesh file, a shape in the domain or heat. */
void runUnstructured(const Config& config, bool resume)
{
    UnstructuredNavierStokesSolver solver(config);
    start(solver, config, resume);
    solver.run(config.get<int>("solver.max_iter", 1000));

    const std::string   outDir = config.get<std::string>("output.dir", "output");
    const HeatTransfer* heat   = solver.heat();
    VTKWriter().write(outDir + "/result.vtk", solver.mesh(), solver.pressure(), solver.velocity(),
                      heat ? &heat->temperature() : nullptr,
                      solver.turbulence() ? solver.turbulence()->energy() : nullptr);
    Logger::get().info("VTK output written to " + outDir + "/result.vtk");
    reportForces(outDir, solver.wallForces(), solver.isAxisymmetric(config) ? "N" : "N/m");
    reportFlow(solver, config);
    if (solver.turbulence())
        reportYPlus(solver.largestYPlus(), solver.turbulence()->hasWallFunctions());
    if (!heat)
        return;
    if (const UnstructuredMesh* solid = heat->solidMesh())
        VTKWriter().write(outDir + "/result_solid.vtk", *solid,
                          UnstructuredField<double>(*solid, 0.0),
                          UnstructuredField<Eigen::Vector2d>(*solid, Eigen::Vector2d::Zero()),
                          &heat->solidTemperature());
    for (const WallHeat& w : heat->wallHeat())
        Logger::get().info(std::format("Heat from the {} wall [W/m]: {:.6g}", w.wall, w.heat));
    writeWallHeat(outDir + "/heat.csv", heat->wallHeat());
}

/** @brief Writes the flow of a gas. @return Largest Mach number. */
template <int Dim>
double writeGas(const CompressibleSolverIn<Dim>& solver, const std::string& file)
{
    using Vector = typename MeshTraits<Dim>::Vector;
    const auto&                                        mesh = solver.mesh();
    typename MeshTraits<Dim>::template Field<double>   pressure(mesh, 0.0), temperature(mesh, 0.0);
    typename MeshTraits<Dim>::template Field<double>   mach(mesh, 0.0), density(mesh, 0.0);
    typename MeshTraits<Dim>::template Field<Vector>   velocity(mesh, Vector::Zero());
    double                                             fastest = 0.0;
    for (int c = 0; c < mesh.numCells(); ++c)
    {
        const CellId cell{c};
        const auto&  state = solver.state(cell);
        pressure[cell]     = state.pressure;
        temperature[cell]  = state.temperature;
        velocity[cell]     = state.velocity;
        mach[cell]         = solver.gas().mach(state);
        density[cell]      = solver.gas().density(state);
        fastest            = std::max(fastest, mach[cell]);
    }
    VTKWriter().write(file, mesh, pressure, velocity, &temperature,
                      solver.turbulence() ? solver.turbulence()->energy() : nullptr,
                      {{"mach", mach}, {"density", density}});
    return fastest;
}

/** @brief Follows the flow of a gas in time, `solver.max_iter` steps. Writes the forces and the mass
 *         flows of every step, and the fields of every `output.vtk_interval`-th. */
template <int Dim>
void runGasInTime(CompressibleSolverIn<Dim>& solver, const Config& config, const std::string& outDir, bool resume,
                  Autosave& autosave)
{
    constexpr int REPORT = 100;
    const int     done   = solver.steps();
    const auto    open   = [&](const std::string& name, const std::string& header) {
        // Half a step more, as the first number is rounded.
        const double now = name == "history.csv" ? done + 0.5 : solver.time() + 0.5 * config.get<double>("solver.dt", 0.01);
        return openTable(outDir + "/" + name, header, resume ? std::optional(now) : std::nullopt);
    };
    const bool    whole   = Dim == 3 || config.get<std::string>("mesh.axis", "none") != "none";
    std::ofstream history = open("history.csv", "step,time_s,iterations,residual");
    std::ofstream forces  = open("forces_history.csv", Dim == 3 ? "time_s,wall,fx_n,fy_n,fz_n"
                                                 : whole  ? "time_s,wall,fx_n,fy_n"
                                                          : "time_s,wall,fx_n_per_m,fy_n_per_m");
    std::ofstream flows   = open("flow_history.csv", whole ? "time_s,side,out_kg_per_s"
                                                          : "time_s,side,out_kg_per_s_m");
    const int     limit = config.get<int>("solver.max_iter", 1000);
    const int     steps = resume ? lastStep(done, limit) : limit;
    const int     every = config.get<int>("output.vtk_interval", 100);
    if (every <= 0)
        throw std::invalid_argument("output.vtk_interval must be > 0");
    int unfinished = 0;
    int k = done + 1;
    for (; k <= steps && !Interrupt::requested(); ++k)
    {
        const int iterations = solver.advance();
        unfinished += solver.isConverged() ? 0 : 1;
        history << std::format("{},{:.8e},{},{:.3e}\n", k, solver.time(), iterations, solver.residual());
        for (const WallForceIn<Dim>& f : solver.wallForces())
        {
            forces << std::format("{:.8e},{}", solver.time(), f.wall);
            for (const double part : f.total())
                forces << std::format(",{:.8e}", part);
            forces << '\n';
        }
        for (int p = 0; p < solver.mesh().numPatches(); ++p)
            if (const std::string& side = solver.mesh().patchName(p); solver.isOpen(side))
                flows << std::format("{:.8e},{},{:.8e}\n", solver.time(), side, solver.massFlowOut(side));
        if (k % every == 0)
            writeGas(solver, outDir + "/iter_" + std::to_string(k) + ".vtk");
        if (k % REPORT == 0)
            Logger::get().info(std::format("step {}: {:.6g} s, {} iterations", k, solver.time(), iterations));
        autosave.step(solver, history, forces, flows);
    }
    if (Interrupt::requested())
        Logger::get().warn(std::format("Stopped with Ctrl+C after step {}", k - 1));
    if (unfinished > 0)
        Logger::get().warn(std::format("{} of {} time steps stopped at solver.max_inner before converging. Try a "
                                       "smaller solver.dt",
                                       unfinished, k - 1 - done));
}

/** @brief Replaces unfinished.vtk by the flow so far. A kill during the writing leaves the last one. */
template <int Dim>
void writeUnfinished(const CompressibleSolverIn<Dim>& solver, const std::filesystem::path& outDir)
{
    const std::filesystem::path part = outDir / "unfinished.part";
    writeGas(solver, part.string());
    std::filesystem::rename(part, outDir / "unfinished.vtk");
}

/** @brief Runs a case of compressible flow, `solver.compressible` = true. */
template <int Dim>
void runCompressible(const Config& config, bool resume)
{
    constexpr int             REPORT = 100;
    Logger&                   log    = Logger::get();
    CompressibleSolverIn<Dim> solver(config);
    start(solver, config, resume);

    const std::string outDir = config.get<std::string>("output.dir", "output");
    std::filesystem::create_directories(outDir);
    Autosave autosave(config);
    if (!resume)
        autosave.clear();
    // The result of an earlier run must not pass for one of this run if it fails.
    std::filesystem::remove(outDir + "/result.vtk");
    std::filesystem::remove(outDir + "/unfinished.vtk");
    if (solver.isTransient())
        runGasInTime(solver, config, outDir, resume, autosave);
    else
    {
        const int     limit   = config.get<int>("solver.max_iter", 1000);
        const int     maxIter = resume ? lastStep(solver.steps(), limit) : limit;
        std::ofstream history = openTable(outDir + "/history.csv", "iter,mass_residual",
                                          resume ? std::optional(solver.steps() + 0.5) : std::nullopt);
        const int every   = config.get<int>("output.vtk_interval", 100);
        if (every <= 0)
            throw std::invalid_argument("output.vtk_interval must be > 0");
        while (solver.iteration() < maxIter && !solver.isConverged() && !Interrupt::requested())
        {
            solver.iterate();
            history << std::format("{},{:.8e}\n", solver.iteration(), solver.residual());
            if (solver.iteration() % REPORT == 0)
                log.info(std::format("step {}: residual {:.3e}", solver.iteration(), solver.residual()));
            if (solver.iteration() % every == 0)
                writeUnfinished(solver, outDir);
            autosave.step(solver, history);
        }
        if (solver.isConverged())
            log.info(std::format("Converged after {} steps", solver.iteration()));
        else if (Interrupt::requested())
            log.warn(std::format("Stopped with Ctrl+C after step {}", solver.iteration()));
        else
            log.warn(std::format("Stopped after {} steps, solver.max_iter, before converging", maxIter));
    }
    autosave.finish(solver);

    const auto&  mesh    = solver.mesh();
    const double fastest = writeGas(solver, outDir + "/result.vtk");
    std::filesystem::remove(outDir + "/unfinished.vtk");
    log.info("VTK output written to " + outDir + "/result.vtk");
    log.info(std::format("Largest Mach number: {:.4g}", fastest));

    const bool whole = Dim == 3 || config.get<std::string>("mesh.axis", "none") != "none";
    double     sum   = 0.0;
    for (int p = 0; p < mesh.numPatches(); ++p)
        if (const double flow = solver.massFlowOut(mesh.patchName(p)); flow != 0.0)
        {
            log.info(std::format("Mass flow out through {} [{}]: {:.6g}", mesh.patchName(p),
                                 whole ? "kg/s" : "kg/(s m)", flow));
            sum += flow;
        }
    log.info(std::format("Sum of the mass flows: {:.3g}", sum));
    reportForces(outDir, solver.wallForces(), whole ? "N" : "N/m");
    if (const std::vector<WallHeat> heat = solver.wallHeat(); !heat.empty())
    {
        for (const WallHeat& w : heat)
            log.info(std::format("Heat from the {} wall [{}]: {:.6g}", w.wall, whole ? "W" : "W/m", w.heat));
        writeWallHeat(outDir + "/heat.csv", heat, whole ? 3 : 2);
    }
    if (solver.turbulence())
        reportYPlus(solver.largestYPlus(), false);
}

/** @brief Runs a 3D case, `mesh.dimensions` = 3. */
void runVolume(const Config& config, bool resume)
{
    VolumeNavierStokesSolver solver(config);
    start(solver, config, resume);
    solver.run(config.get<int>("solver.max_iter", 1000));

    const std::string outDir = config.get<std::string>("output.dir", "output");
    const HeatTransferIn<3>* heat = solver.heat();
    VTKWriter().write(outDir + "/result.vtk", solver.mesh(), solver.pressure(), solver.velocity(),
                      heat ? &heat->temperature() : nullptr);
    reportForces(outDir, solver.wallForces());
    for (const FanResult& fan : solver.fans())
        Logger::get().info(std::format("Fan {}: {:.5g} m3/s through {:.5g} m2, rise {:.5g} Pa, thrust {:.5g} N, power "
                                       "{:.5g} W",
                                       fan.name, fan.flow, fan.area, fan.jump, fan.thrust(), fan.power()));
    if (solver.turbulence())
        reportYPlus(solver.largestYPlus(), solver.turbulence()->hasWallFunctions());
    if (heat)
    {
        for (const WallHeat& w : heat->wallHeat())
            Logger::get().info(std::format("Heat from the {} wall [W]: {:.6g}", w.wall, w.heat));
        writeWallHeat(outDir + "/heat.csv", heat->wallHeat(), 3);
    }
    Logger::get().info("Results written to " + outDir + "/result.vtk and forces.csv");
}
/** @brief 130 after Ctrl+C, as shells expect, or else 0. */
int exitCode() { return Interrupt::requested() ? 130 : 0; }
}  // namespace

/**
 * @brief Entry point for the LG-Flow solver.
 *
 * Usage: lgflow <config-file>
 *        lgflow --continue <config-file>    go on from restart.lgf in output.dir
 *        lgflow --check    self-test; exit code = number of failed checks
 *        lgflow --help
 *
 * Loads the configuration, constructs the solver, runs the SIMPLE loop,
 * and writes VTK output on completion.
 */
int main(int argc, char* argv[])
{
    Logger& log = Logger::get();
    log.info("LG-Flow");

    const std::string usage = "Usage: lgflow [--continue] <config-file> | --check | --help";
    if (argc < 2)
    {
        log.error(usage);
        return 1;
    }

    const bool resume = std::string(argv[1]) == "--continue";
    if (resume && argc < 3)
    {
        log.error("--continue needs the case file of the stopped run. " + usage);
        return 1;
    }
    const std::string configPath = argv[resume ? 2 : 1];

    if (configPath == "--help")
    {
        log.info(usage);
        return 0;
    }

    try
    {
        if (configPath == "--check")
            return SelfCheck::standard().run(std::cout);

        // Validate that the config file path exists.
        // Use the error_code overload so no exception is thrown by exists() itself.
        std::error_code ecExists;
        if (!std::filesystem::exists(configPath, ecExists))
        {
            log.error("Config file not found: '" + configPath + "'" +
                      (ecExists ? " (" + ecExists.message() + ")" : ""));
            return 1;
        }

        Interrupt::listen();

        // Load configuration
        Config config;
        config.load(configPath);
        log.info("Config loaded from: " + configPath);
        for (const UnknownKey& unknown : unknownKeys(config))
            log.warn(describe(unknown));
        // An outline, a mesh or a profile may lie beside its case file.
        std::vector<std::string> keys{"shape.file", "mesh.file"};
        for (const std::string& key : config.keys())
            if ((key.starts_with("bc.") && (key.ends_with(".profile") || key.ends_with(".curve")))
                || (key.starts_with("sheet.") && key.ends_with(".file")))
                keys.push_back(key);
        for (const std::string& key : keys)
        {
            const std::filesystem::path file = config.get<std::string>(key, std::string());
            if (file.empty() || std::filesystem::exists(file))
                continue;
            // Older cases name the file from the folder of the program, hence the bare name.
            const std::filesystem::path folder = std::filesystem::path(configPath).parent_path();
            for (const std::filesystem::path& beside : {folder / file, folder / file.filename()})
                if (std::filesystem::exists(beside))
                {
                    config.set(key, beside.string());
                    break;
                }
        }

        if (CompressibleSolver::isNeeded(config))
        {
            runCompressible<2>(config, resume);
            return exitCode();
        }
        if (VolumeCompressibleSolver::isNeeded(config))
        {
            runCompressible<3>(config, resume);
            return exitCode();
        }
        if (VolumeNavierStokesSolver::isNeeded(config))
        {
            runVolume(config, resume);
            return exitCode();
        }
        if (UnstructuredNavierStokesSolver::isNeeded(config))
        {
            runUnstructured(config, resume);
            return exitCode();
        }

        // Construct and initialise solver
        NavierStokesSolver solver(config);
        start(solver, config, resume);

        // Run SIMPLE loop
        const int maxIter = config.get<int>("solver.max_iter", 1000);
        solver.run(maxIter);

        log.info("Solver finished. Residual = "
                 + std::to_string(solver.residual()));

        // Prepare output directory: create it if it does not exist.
        const std::string outDir = config.get<std::string>("output.dir", "output");
        std::error_code ec;
        std::filesystem::create_directories(outDir, ec);
        if (ec)
        {
            log.error("Cannot create output directory '" + outDir
                      + "': " + ec.message());
            return 1;
        }

        // Write VTK output
        VTKWriter writer(VTKWriter::parseFormat(
            config.get<std::string>("output.vtk_format", "ascii")));
        writer.write(outDir + "/result.vtu",
                     solver.velocity().mesh(),
                     solver.pressure(),
                     solver.velocity());

        log.info("VTK output written to " + outDir + "/result.vtu");

        reportForces(outDir, solver.wallForces());
    }
    catch (const std::exception& e)
    {
        Logger::get().error(std::string("Fatal error: ") + e.what());
        return 1;
    }

    return exitCode();
}
