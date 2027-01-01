#include "solver/NavierStokesSolver.hpp"

#include "io/RunFiles.hpp"
#include "solver/Discretization.hpp"
#include "solver/Turbulence.hpp"
#include "utils/Interrupt.hpp"
#include "utils/Logger.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <optional>
#include <stdexcept>
#include <string>

// ── Internal helpers ──────────────────────────────────────────────────────────

namespace
{

/// Converts a string to upper case in place.
void toUpper(std::string& s)
{
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
}

/// Parses a BC type string (case-insensitive) into a BoundaryType enum.
/// @throws std::invalid_argument on unknown type string.
BoundaryType parseBCType(const std::string& s)
{
    std::string upper = s;
    toUpper(upper);

    if (upper == "INLET")           return BoundaryType::INLET;
    if (upper == "PARABOLIC_INLET") return BoundaryType::PARABOLIC_INLET;
    if (upper == "OUTLET")          return BoundaryType::OUTLET;
    if (upper == "WALL")            return BoundaryType::WALL;
    if (upper == "SYMMETRY")        return BoundaryType::SYMMETRY;

    throw std::invalid_argument(
        "NavierStokesSolver: unknown BC type '" + s + "'"
        " (expected INLET, PARABOLIC_INLET, OUTLET, WALL, or SYMMETRY)");
}

/// Builds and returns a BoundaryCondition populated from config bc.* keys.
/// Sides without a bc.<side>.type key are silently skipped.
/// Value parsing: x = bc.<side>.value_x > bc.<side>.value > 0.0
///                y = bc.<side>.value_y > 0.0
BoundaryCondition buildBoundaryConditions(const Config& config)
{
    BoundaryCondition bc;

    for (const std::string& side : std::initializer_list<std::string>{"left", "right", "bottom", "top"})
    {
        const std::string typeKey = "bc." + side + ".type";
        if (!config.has(typeKey))
            continue;

        const BoundaryType bt = parseBCType(config.get<std::string>(typeKey));

        const std::string vxKey = "bc." + side + ".value_x";
        const std::string vKey  = "bc." + side + ".value";
        const std::string vyKey = "bc." + side + ".value_y";

        double vx = 0.0;
        if (config.has(vxKey))
            vx = config.get<double>(vxKey);
        else if (config.has(vKey))
            vx = config.get<double>(vKey);

        double vy = 0.0;
        if (config.has(vyKey))
            vy = config.get<double>(vyKey);

        bc.addPatch(side, {bt, Eigen::Vector2d(vx, vy)});
    }

    return bc;
}

}  // namespace

// ── NavierStokesSolver ────────────────────────────────────────────────────────

NavierStokesSolver::NavierStokesSolver(const Config& config) : m_config(config)
{
    // Read mesh and solver parameters from config with safe defaults,
    // so that a default-constructed (empty) Config is still valid for testing.
    m_cfgNx     = config.get<int>   ("mesh.Nx",          16);
    m_cfgNy     = config.get<int>   ("mesh.Ny",          16);
    m_cfgLx     = config.get<double>("mesh.Lx",          1.0);
    m_cfgLy     = config.get<double>("mesh.Ly",          1.0);
    m_dt          = config.get<double>("solver.dt",            0.01);
    m_rho         = config.get<double>("solver.rho",           1.0);
    m_nu          = config.get<double>("solver.nu",            0.01);
    m_tolerance   = config.get<double>("solver.tolerance",     1e-6);
    m_toleranceContinuity = config.get<double>("solver.tolerance_continuity", 1e-4);
    m_alphaU      = config.get<double>("solver.alpha_u",       0.7);
    m_alphaP      = config.get<double>("solver.alpha_p",       0.3);
    m_vtkInterval = config.get<int>   ("output.vtk_interval",  100);
    m_outputDir   = config.get<std::string>("output.dir",      std::string("output"));

    // Convection scheme (default: upwind for robustness with explicit Euler).
    {
        std::string scheme = config.get<std::string>("solver.convection_scheme",
                                                     std::string("upwind"));
        toUpper(scheme);
        if (scheme == "UPWIND")
            m_convScheme = ConvectionScheme::UPWIND;
        else if (scheme == "CENTRAL")
            m_convScheme = ConvectionScheme::CENTRAL;
        else if (scheme == "VAN_LEER")
            m_convScheme = ConvectionScheme::VAN_LEER;
        else
            throw std::invalid_argument(
                "NavierStokesSolver: solver.convection_scheme must be 'upwind', 'central'"
                " or 'van_leer'"
                " (got '" + config.get<std::string>("solver.convection_scheme", "") + "')");
    }

    m_vtkWriter = VTKWriter(VTKWriter::parseFormat(
        config.get<std::string>("output.vtk_format", std::string("ascii"))));

    // CFL safety parameters.
    m_maxCflConv = config.get<double>("solver.max_cfl_conv", 0.5);
    m_maxCflDiff = config.get<double>("solver.max_cfl_diff", 0.5);

    // Validate solver parameters — fail fast at construction rather than
    // partway through a long run.
    if (m_dt <= 0.0)
        throw std::invalid_argument(
            "NavierStokesSolver: solver.dt must be > 0 (got "
            + std::to_string(m_dt) + ")");
    if (m_rho <= 0.0)
        throw std::invalid_argument(
            "NavierStokesSolver: solver.rho must be > 0 (got "
            + std::to_string(m_rho) + ")");
    if (m_nu < 0.0)
        throw std::invalid_argument(
            "NavierStokesSolver: solver.nu must be >= 0 (got "
            + std::to_string(m_nu) + ")");
    if (m_tolerance <= 0.0)
        throw std::invalid_argument(
            "NavierStokesSolver: solver.tolerance must be > 0 (got "
            + std::to_string(m_tolerance) + ")");
    if (m_toleranceContinuity <= 0.0)
        throw std::invalid_argument(
            "NavierStokesSolver: solver.tolerance_continuity must be > 0 (got "
            + std::to_string(m_toleranceContinuity) + ")");
    if (m_alphaU <= 0.0 || m_alphaU > 1.0)
        throw std::invalid_argument(
            "NavierStokesSolver: solver.alpha_u must be in (0, 1] (got "
            + std::to_string(m_alphaU) + ")");
    if (m_alphaP <= 0.0 || m_alphaP > 1.0)
        throw std::invalid_argument(
            "NavierStokesSolver: solver.alpha_p must be in (0, 1] (got "
            + std::to_string(m_alphaP) + ")");
    if (m_vtkInterval <= 0)
        throw std::invalid_argument(
            "NavierStokesSolver: output.vtk_interval must be > 0 (got "
            + std::to_string(m_vtkInterval) + ")");
    if (m_maxCflConv <= 0.0)
        throw std::invalid_argument(
            "NavierStokesSolver: solver.max_cfl_conv must be > 0 (got "
            + std::to_string(m_maxCflConv) + ")");
    if (m_maxCflDiff <= 0.0)
        throw std::invalid_argument(
            "NavierStokesSolver: solver.max_cfl_diff must be > 0 (got "
            + std::to_string(m_maxCflDiff) + ")");

    m_pressureCorrectionsPerStep =
        config.get<int>("solver.pressure_corrections_per_step", 1);
    if (m_pressureCorrectionsPerStep < 1)
        throw std::invalid_argument(
            "NavierStokesSolver: solver.pressure_corrections_per_step must be >= 1 (got "
            + std::to_string(m_pressureCorrectionsPerStep) + ")");

    // Initialise m_dtEff to the configured dt; updated by each step() call.
    m_dtEff = m_dt;

    // Parse boundary condition config; throws std::invalid_argument on unknown type.
    m_bc = buildBoundaryConditions(config);

    if (turbulenceKind(config) != TurbulenceKind::LAMINAR)
        throw std::invalid_argument(
            "NavierStokesSolver: solver.turbulence needs UnstructuredNavierStokesSolver");
}

void NavierStokesSolver::initialize()
{
    // Build the mesh from config dimensions. Throws std::invalid_argument on
    // bad dimensions (zero, negative) propagated from Mesh::load().
    m_mesh.load(m_cfgNx, m_cfgNy, m_cfgLx, m_cfgLy);

    // Allocate fields bound to the now-loaded mesh, zero-initialised.
    m_pressure.emplace(m_mesh, 0.0);
    m_velocity.emplace(m_mesh, Eigen::Vector2d::Zero());

    // Construct pressure and momentum solvers bound to the loaded mesh.
    m_pressureSolver.emplace(m_mesh);
    m_momentumSolver.emplace(m_mesh);

    // Build the boundary-face closures once and give each solver its copy.
    // Walls and inlets are Dirichlet on the boundary faces (y = 0, y = Ly, ...),
    // outlets fix p = 0 on the outlet face; all cells remain unknowns.
    // Reference: Ferziger, Perić & Street (2020) Ch. 8 (boundary conditions).
    m_velocityFaces = m_bc.buildVelocityFaces(m_mesh);
    m_pressureFaces = m_bc.buildPressureFaces(m_mesh);
    m_momentumSolver->setBoundaryFaces(m_velocityFaces, m_pressureFaces);
    m_pressureSolver->setBoundaryFaces(m_pressureFaces, m_velocityFaces);

    m_initialized     = true;
    m_velResidual     = 1.0;
    m_contResidual    = 1.0;
    m_contReference   = 0.0;
    m_stepCount       = 0;
    m_resumed         = false;
    m_pressureResidual = 0.0;


    Logger::get().info(
        "NavierStokesSolver::initialize() - mesh "
        + std::to_string(m_cfgNx) + "x" + std::to_string(m_cfgNy));
}

void NavierStokesSolver::checkInitialized(const char* callerName) const
{
    if (!m_initialized)
        throw std::logic_error(
            std::string("NavierStokesSolver::") + callerName +
            "() called before initialize() -- call initialize() first");
}

void NavierStokesSolver::setMomentumSource(const Field<Eigen::Vector2d>& source)
{
    checkInitialized("setMomentumSource");
    m_momentumSolver->setMomentumSource(source);
}

Checkpoint NavierStokesSolver::save() const
{
    checkInitialized("save");
    Checkpoint c("box");
    const int  cells = m_mesh.numCells();
    c.set("mesh", {static_cast<double>(m_cfgNx), static_cast<double>(m_cfgNy), m_cfgLx, m_cfgLy});
    std::vector<double> pressure(static_cast<std::size_t>(cells));
    for (int k = 0; k < cells; ++k)
        pressure[static_cast<std::size_t>(k)] = (*m_pressure)[k];
    c.set("pressure", std::move(pressure));
    c.set("velocity", flattened<2>(cells, [&](int k) { return (*m_velocity)[k]; }));
    c.set("step", m_stepCount);
    c.set("residual.velocity", m_velResidual);
    c.set("residual.mass", m_contResidual);
    c.set("residual.mass.reference", m_contReference);
    c.set("residual.pressure", m_pressureResidual);
    return c;
}

void NavierStokesSolver::resume(const Checkpoint& c)
{
    if (!m_initialized)
        initialize();
    if (c.kind() != "box")
        throw std::runtime_error("the stopped run was of another kind, so it cannot go on. Start it again");
    const std::vector<double>& mesh = c.list("mesh", 4);
    const std::array<double, 4> mine{static_cast<double>(m_cfgNx), static_cast<double>(m_cfgNy), m_cfgLx, m_cfgLy};
    for (std::size_t k = 0; k < mine.size(); ++k)
        if (std::abs(mesh[k] - mine[k]) > 1e-9 * mine[k])
            throw std::runtime_error("the mesh of the case is not the one of the stopped run, so it cannot go on. "
                                     "Start it again");
    const int                  cells    = m_mesh.numCells();
    const std::vector<double>& pressure = c.list("pressure", static_cast<std::size_t>(cells));
    const std::vector<double>& velocity = c.list("velocity", 2 * static_cast<std::size_t>(cells));
    for (int k = 0; k < cells; ++k)
    {
        (*m_pressure)[k] = pressure[static_cast<std::size_t>(k)];
        (*m_velocity)[k] = unflattened<Eigen::Vector2d>(velocity, k);
    }
    m_stepCount        = c.count("step");
    m_velResidual      = c.number("residual.velocity");
    m_contResidual     = c.number("residual.mass");
    m_contReference    = c.number("residual.mass.reference");
    m_pressureResidual = c.number("residual.pressure");
    m_resumed          = true;
    Logger::get().info("The run goes on from iteration " + std::to_string(m_stepCount));
}

void NavierStokesSolver::step(double dt)
{
    checkInitialized("step");

    if (dt <= 0.0)
        throw std::invalid_argument(
            "NavierStokesSolver::step: dt must be > 0 (got "
            + std::to_string(dt) + ")");

    // Save u^k before any modification — needed for residual and under-relaxation.
    const Field<Eigen::Vector2d> uOld = m_velocity.value();
    const int Nc  = m_mesh.numCells();
    const int Nx  = m_cfgNx;
    const int Ny  = m_cfgNy;

    // ── CFL safety clamp ──────────────────────────────────────────────────────
    // Limit effective dt to satisfy convective and diffusive stability criteria.
    // Convective:  dt_conv = max_cfl_conv * h / ||u||_max
    // Diffusive:   dt_diff = max_cfl_diff * h² / ν
    // dt_eff = min(dt, dt_conv, dt_diff)
    // Reference: Courant-Friedrichs-Lewy (CFL) condition; von Neumann criterion.
    {
        const double dx = m_cfgLx / static_cast<double>(Nx);
        const double dy = m_cfgLy / static_cast<double>(Ny);
        const double h  = std::min(dx, dy);

        double maxVelNorm = 0.0;
        for (int c = 0; c < Nc; ++c)
            maxVelNorm = std::max(maxVelNorm, uOld[c].norm());

        const double dtConv = (maxVelNorm > 1e-10)
                                  ? m_maxCflConv * h / maxVelNorm
                                  : dt;
        const double dtDiff = (m_nu > 1e-15)
                                  ? m_maxCflDiff * h * h / m_nu
                                  : dt;
        m_dtEff = std::min({dt, dtConv, dtDiff});
    }

    // ── 1. Momentum predictor (semi-implicit) ─────────────────────────────────
    // Solves the under-relaxed implicit viscous system for u*:
    //   (a_P/α_u) u*_P − ν_eff a_f u*_nb = b_P + (1−α_u)/α_u · a_P · u^k_P
    //
    // Under-relaxation is embedded in the matrix (Patankar 1980, eq. 6.36) so
    // the pressure-corrected u* remains mass-conserving and can be committed
    // directly without a post-solve mixing step (see step 3 below).
    // Reference: Ferziger & Perić (2020) eq. 7.17 (semi-implicit SIMPLE predictor).
    Field<Eigen::Vector2d> uStar(m_mesh, Eigen::Vector2d::Zero());
    m_momentumSolver->solve(
        uStar, uOld, m_pressure.value(), m_dtEff, m_rho, m_nu, m_convScheme, m_alphaU);

    // ── Continuity residual (div_RC of u*, before pressure correction) ───────
    // Measures the mass imbalance in the momentum-predicted velocity — the
    // same quantity the pressure correction step will drive toward zero.
    // Boundary fluxes come from the face closures (exact at walls and inlets,
    // Rhie-Chow at outlets), so at convergence u* ≈ u^{k-1} and this residual
    // → 0 for both cavity and channel flows.
    // Reference: Rhie & Chow (1983); Ferziger & Perić (2020) §7.4.
    //
    // Normalised by R_0 = max raw residual over the first
    // CONTINUITY_REFERENCE_STEPS steps (CLAUDE.md: residuals relative to the
    // initial residual), which also removes the √N growth of the L2 norm.
    const double contRaw = Discretization::divergenceRhieChow(
        uStar, m_pressure.value(), m_mesh, m_dtEff, m_rho,
        m_velocityFaces, m_pressureFaces).norm();
    if (std::isnan(contRaw) || std::isinf(contRaw))
        throw std::runtime_error(
            "NavierStokesSolver::step: continuity residual is non-finite (NaN or Inf)");

    ++m_stepCount;
    if (m_stepCount <= CONTINUITY_REFERENCE_STEPS)
        m_contReference = std::max(m_contReference, contRaw);

    // Smallest R_0 treated as non-zero; below it the predicted field was
    // already divergence-free during the reference steps.
    constexpr double CONT_REFERENCE_FLOOR = 1e-300;
    if (m_stepCount < CONTINUITY_REFERENCE_STEPS)
        m_contResidual = 1.0;
    else if (m_contReference < CONT_REFERENCE_FLOOR)
        m_contResidual = 0.0;
    else
        m_contResidual = contRaw / m_contReference;

    // ── 2. Pressure correction ────────────────────────────────────────────────
    // PressureSolver::solve updates uStar and m_pressure in place.
    // Additional passes (solver.pressure_corrections_per_step > 1) drive the
    // continuity residual lower within a single SIMPLE step at the cost of
    // extra Poisson solves. The final pass residual is stored.
    // Reference: Patankar (1980) eqs. 6.28–6.31.
    for (int pc = 0; pc < m_pressureCorrectionsPerStep; ++pc)
    {
        m_pressureResidual = m_pressureSolver->solve(
            uStar, m_pressure.value(), m_dtEff, m_rho, m_alphaP);
    }

    // ── 3. Commit corrected velocity ──────────────────────────────────────────
    // u^{k+1} = u*  (pressure-corrected; under-relaxation was embedded in step 1)
    // No post-solve mixing with u^k: that would destroy the mass conservation
    // that the pressure correction just achieved.
    Field<Eigen::Vector2d> uNew = uStar;

    // Boundary conditions were applied through the boundary-face fluxes in
    // steps 1–2; no cell values are overwritten here.

    // ── Velocity residual ─────────────────────────────────────────────────────
    const Field<Eigen::Vector2d> diff = uNew + uOld * (-1.0);
    m_velResidual = diff.norm() / std::max(uOld.norm(), 1e-12);

    // Detect non-finite residuals immediately; never let them propagate silently.
    if (std::isnan(m_velResidual) || std::isinf(m_velResidual))
        throw std::runtime_error(
            "NavierStokesSolver::step: velocity residual is non-finite (NaN or Inf)");
    if (std::isnan(m_contResidual) || std::isinf(m_contResidual))
        throw std::runtime_error(
            "NavierStokesSolver::step: continuity residual is non-finite (NaN or Inf)");
    if (std::isnan(m_pressureResidual) || std::isinf(m_pressureResidual))
        throw std::runtime_error(
            "NavierStokesSolver::step: pressure residual is non-finite (NaN or Inf)");

    // Commit the updated velocity field.
    m_velocity.value() = uNew;
}

void NavierStokesSolver::run(int maxIter)
{
    checkInitialized("run");

    if (maxIter < 0)
        throw std::invalid_argument(
            "NavierStokesSolver::run: maxIter must be >= 0 (got "
            + std::to_string(maxIter) + ")");

    // Ensure output directory exists before opening files.
    namespace fs = std::filesystem;
    fs::create_directories(m_outputDir);

    const std::string histPath = m_outputDir + "/history.csv";
    Autosave autosave(m_config);
    if (!m_resumed)
        autosave.clear();
    const int     done     = m_resumed ? m_stepCount : 0;
    const int     last     = m_resumed ? lastStep(done, maxIter) : maxIter;
    std::ofstream histFile = openTable(histPath, "iter,vel_residual,cont_residual,pressure_residual",
                                       m_resumed ? std::optional(done + 0.5) : std::nullopt);
    histFile << std::scientific << std::setprecision(8);

    Logger::get().info(
        "NavierStokesSolver::run() - maxIter=" + std::to_string(maxIter)
        + " outputDir=" + m_outputDir);

    for (int iter = done; iter < last; ++iter)
    {
        step(m_dt);

        // Append one row to history CSV.
        histFile << (iter + 1) << ","
                 << m_velResidual  << ","
                 << m_contResidual << ","
                 << m_pressureResidual << "\n";

        // Periodic progress logging every 50 iterations.
        // Always includes dt_eff so CFL clamping is visible in the log.
        if ((iter + 1) % 50 == 0)
        {
            std::string msg =
                "iter=" + std::to_string(iter + 1)
                + " vel="  + std::to_string(m_velResidual)
                + " cont=" + std::to_string(m_contResidual)
                + " p="    + std::to_string(m_pressureResidual)
                + " dt_eff=" + std::to_string(m_dtEff);
            if (m_dtEff < m_dt * (1.0 - 1e-6))
                msg += " [CFL-clamped]";
            Logger::get().info(msg);
        }

        // VTK snapshot every vtk_interval iterations.
        if ((iter + 1) % m_vtkInterval == 0)
        {
            const std::string vtkFile =
                m_outputDir + "/iter_" + std::to_string(iter + 1) + ".vtu";
            m_vtkWriter.write(vtkFile, m_mesh,
                              m_pressure.value(), m_velocity.value());
        }

        autosave.step(*this, histFile);

        // Convergence: velocity residual drives the check; the continuity
        // residual (div_RC of u*) is logged for diagnostics. With boundary-face
        // fluxes it converges for open-boundary flows too (the former ~0.15
        // structural offset came from overwriting boundary cells).
        if (isConverged())
        {
            Logger::get().info(
                "Converged at iteration " + std::to_string(iter + 1)
                + " (vel=" + std::to_string(m_velResidual)
                + " cont=" + std::to_string(m_contResidual) + ")");
            autosave.finish(*this);
            return;
        }
        if (Interrupt::requested())
        {
            Logger::get().warn("Stopped with Ctrl+C after iteration " + std::to_string(iter + 1));
            autosave.finish(*this);
            return;
        }
    }
    autosave.finish(*this);

    if (maxIter > 0)
        Logger::get().warn(
            "run() reached maxIter=" + std::to_string(last)
            + " without convergence");
}

double NavierStokesSolver::residual() const
{
    return m_velResidual;
}

double NavierStokesSolver::velocityResidual() const
{
    return m_velResidual;
}

double NavierStokesSolver::continuityResidual() const
{
    return m_contResidual;
}

bool NavierStokesSolver::isConverged() const
{
    return m_velResidual < m_tolerance && m_contResidual < m_toleranceContinuity;
}

double NavierStokesSolver::pressureResidual() const
{
    return m_pressureResidual;
}

double NavierStokesSolver::dtEffective() const
{
    return m_dtEff;
}

const Field<double>& NavierStokesSolver::pressure() const
{
    checkInitialized("pressure");
    return m_pressure.value();
}

const Field<Eigen::Vector2d>& NavierStokesSolver::velocity() const
{
    checkInitialized("velocity");
    return m_velocity.value();
}

std::vector<WallForce> NavierStokesSolver::wallForces() const
{
    checkInitialized("wallForces");
    return computeWallForces(m_velocityFaces, m_pressureFaces, m_velocity.value(),
                             m_pressure.value(), m_rho, m_nu);
}
