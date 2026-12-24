/**
 * @brief Lid-Driven Cavity Validation Executable (Phase 7).
 *
 * Runs the lid-driven cavity case, samples centerline velocities, writes a
 * CSV of sampled data, and compares against Ghia et al. (1982) reference if
 * the reference file is present.
 *
 * Usage (run from FlowCore/ directory):
 *   lgflow_validate_lid [config] [max_iter]
 *
 * Defaults:
 *   config   = cases/lid_driven_cavity/case_validate.cfg  (32x32, dt=0.001)
 *   max_iter = min(solver.max_iter from config, 500)
 *
 * Outputs:
 *   output/lid_driven_cavity/centerline.csv
 *   output/lid_driven_cavity/history.csv
 *   output/lid_driven_cavity/iter_*.vtu  (VTK snapshots)
 *
 * Sampling policy:
 *   u along x = Lx/2 and v along y = Ly/2, interpolated between the two nearest
 *   columns or rows, with the wall values as first and last points.
 *
 * Benchmark comparison:
 *   Reference file: config key validation.reference
 *                   (default cases/lid_driven_cavity/ghia1982_re100.csv)
 *   Matching: the profile is interpolated linearly to each reference point.
 *   Metrics: L2 (sqrt(mean squared error)) and Linf (max absolute error).
 *   No hard threshold is enforced — metrics are reported informally.
 */

#include "solver/NavierStokesSolver.hpp"
#include "utils/Config.hpp"
#include "utils/Logger.hpp"
#include "validate/CavityCentrelines.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

// ── CSV I/O ───────────────────────────────────────────────────────────────────

/// Writes both centrelines to a CSV file.
/// Format: axis,coord,value  (u rows before v rows).
void writeCenterlineCSV(const std::string& path, const CavityCentrelines& lines)
{
    std::ofstream out(path);
    if (!out.is_open())
        throw std::runtime_error("Cannot write centerline CSV: " + path);

    out << std::scientific << std::setprecision(8);
    out << "axis,coord,value\n";
    for (const auto& p : lines.u)
        out << "u," << p.coord << "," << p.value << "\n";
    for (const auto& p : lines.v)
        out << "v," << p.coord << "," << p.value << "\n";
}

// ── Entry point ───────────────────────────────────────────────────────────────

int main(int argc, char* argv[])
{
    // Suppress INFO-level Logger output so only our structured stdout is visible.
    Logger::get().setLevel(LogLevel::WARN);

    const std::string cfgPath =
        (argc >= 2) ? argv[1] : "cases/lid_driven_cavity/case_validate.cfg";

    // Verify config file exists.
    std::error_code ecExists;
    if (!std::filesystem::exists(cfgPath, ecExists))
    {
        std::cerr << "Error: config not found: " << cfgPath << "\n";
        std::cerr << "Run from the FlowCore/ directory.\n";
        return 1;
    }

    try
    {
        Config cfg;
        cfg.load(cfgPath);

        // Determine iteration count: CLI arg overrides config; default cap is
        // 500 iterations. Pass a larger CLI arg for extended runs.
        const int cfgMaxIter = cfg.get<int>("solver.max_iter", 500);
        const int maxIter    = (argc >= 3)
                                ? std::stoi(argv[2])
                                : std::min(cfgMaxIter, 500);

        // Print header
        std::cout << "LG-Flow Validation: Lid-Driven Cavity\n";
        std::cout << "Config  : " << cfgPath << "\n";
        std::cout << "maxIter : " << maxIter << "\n";

        // Build and run solver
        NavierStokesSolver solver(cfg);
        solver.initialize();

        const int    Nx = cfg.get<int>   ("mesh.Nx", 16);
        const int    Ny = cfg.get<int>   ("mesh.Ny", 16);
        std::cout << "Mesh    : " << Nx << "x" << Ny << "\n";

        const std::string outDir =
            cfg.get<std::string>("output.dir", "output/lid_driven_cavity");
        std::filesystem::create_directories(outDir);

        solver.run(maxIter);

        // Count actual iterations from history.csv (written by run()).
        int actualIter = 0;
        {
            std::ifstream hist(outDir + "/history.csv");
            std::string   line;
            while (std::getline(hist, line))
                ++actualIter;
            if (actualIter > 0)
                --actualIter;  // subtract header row
        }

        std::cout << std::scientific << std::setprecision(3);
        std::cout << "Results : vel_residual=" << solver.velocityResidual()
                  << "  cont_residual=" << solver.continuityResidual()
                  << "  iterations=" << actualIter << "\n";

        // Sample centerlines from final velocity field.
        const CavityCentrelines lines =
            sampleCavityCentrelines(solver.velocity(), cfg.get<double>("bc.top.value"));

        // Write centerline CSV
        const std::string csvPath = outDir + "/centerline.csv";
        writeCenterlineCSV(csvPath, lines);
        std::cout << "CSV     : " << csvPath
                  << "  (" << lines.u.size() << " u-points, "
                  << lines.v.size() << " v-points)\n";

        // Load reference data and compute error metrics
        const std::string refPath = cfg.get<std::string>(
            "validation.reference", "cases/lid_driven_cavity/ghia1982_re100.csv");
        std::ifstream refFile(refPath);
        const auto refs      = readCavityReference(refFile);
        const bool refAvail  = !refs.empty();

        // NaN sentinel: written to metrics CSV when reference is not available.
        const double kNaN = std::numeric_limits<double>::quiet_NaN();

        CentrelineError uErr, vErr;

        if (!refAvail)
        {
            std::cout << "Ref     : not found (" << refPath << ")\n";
            std::cout << "[INFO] Reference absent — error metrics written as nan.\n";
            // Leave uErr/vErr at default (will be overridden by kNaN below).
        }
        else
        {
            uErr = centrelineError(lines.u, refs, "u");
            vErr = centrelineError(lines.v, refs, "v");

            std::cout << "Ref     : " << refPath << "\n";
            std::cout << "u-line  : L2=" << uErr.l2
                      << "  Linf=" << uErr.linf
                      << "  (n=" << uErr.n << ")\n";
            std::cout << "v-line  : L2=" << vErr.l2
                      << "  Linf=" << vErr.linf
                      << "  (n=" << vErr.n << ")\n";
        }

        // Write validation_metrics.csv — machine-readable summary.
        // Error columns are 'nan' when reference data is absent so consumers
        // can distinguish "zero error" from "no comparison performed".
        {
            const std::string metricsPath = outDir + "/validation_metrics.csv";
            std::ofstream     mout(metricsPath);
            if (!mout.is_open())
                throw std::runtime_error(
                    "Cannot write validation_metrics.csv: " + metricsPath);

            mout << std::scientific << std::setprecision(8);
            mout << "metric,value\n";
            mout << "ref_available,"       << (refAvail ? 1 : 0)           << "\n";
            mout << "final_vel_residual,"  << solver.velocityResidual()    << "\n";
            mout << "final_cont_residual," << solver.continuityResidual()  << "\n";
            mout << "u_l2,"               << (refAvail ? uErr.l2   : kNaN) << "\n";
            mout << "u_linf,"             << (refAvail ? uErr.linf : kNaN) << "\n";
            mout << "v_l2,"               << (refAvail ? vErr.l2   : kNaN) << "\n";
            mout << "v_linf,"             << (refAvail ? vErr.linf : kNaN) << "\n";
            mout << "iterations,"         << actualIter                    << "\n";
            std::cout << "Metrics : " << metricsPath << "\n";
        }

        // ── Optional pass/fail thresholds ──────────────────────────────────
        // If validation.max_u_l2 / max_v_l2 / max_cont_residual are present
        // in the config and any threshold is exceeded, print a FAIL summary
        // and return exit code 2.  Keys absent → informational mode only.
        {
            bool failMode = cfg.has("validation.max_u_l2")
                         || cfg.has("validation.max_v_l2")
                         || cfg.has("validation.max_cont_residual");

            if (failMode)
            {
                std::vector<std::string> failures;

                if (cfg.has("validation.max_u_l2") && refAvail)
                {
                    const double limit = cfg.get<double>("validation.max_u_l2");
                    if (uErr.l2 > limit)
                        failures.push_back(
                            "u_l2=" + std::to_string(uErr.l2)
                            + " > max_u_l2=" + std::to_string(limit));
                }
                if (cfg.has("validation.max_v_l2") && refAvail)
                {
                    const double limit = cfg.get<double>("validation.max_v_l2");
                    if (vErr.l2 > limit)
                        failures.push_back(
                            "v_l2=" + std::to_string(vErr.l2)
                            + " > max_v_l2=" + std::to_string(limit));
                }
                if (cfg.has("validation.max_cont_residual"))
                {
                    const double limit = cfg.get<double>("validation.max_cont_residual");
                    if (solver.continuityResidual() > limit)
                        failures.push_back(
                            "cont_residual=" + std::to_string(solver.continuityResidual())
                            + " > max_cont_residual=" + std::to_string(limit));
                }

                if (!failures.empty())
                {
                    std::cout << "FAIL\n";
                    for (const auto& f : failures)
                        std::cout << "  " << f << "\n";
                    return 2;
                }

                std::cout << "[INFO] Metrics are informational — no pass/fail"
                             " threshold enforced.\n";
            }
            else
            {
                std::cout << "[INFO] Metrics are informational — no pass/fail"
                             " threshold enforced.\n";
            }
        }
    }
    catch (const std::exception& e)
    {
        std::cerr << "Fatal: " << e.what() << "\n";
        return 1;
    }

    return 0;
}
