#include "validate/SelfCheck.hpp"

#include "GhiaRe100Data.hpp"
#include "core/BoundaryCondition.hpp"
#include "core/Field.hpp"
#include "core/Mesh.hpp"
#include "solver/Discretization.hpp"
#include "solver/NavierStokesSolver.hpp"
#include "utils/Config.hpp"
#include "utils/Logger.hpp"

#include <Eigen/Dense>
#include <algorithm>
#include <cmath>
#include <exception>
#include <format>
#include <limits>
#include <memory>
#include <optional>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>

namespace
{

// ── Operator checks ──────────────────────────────────────────────────────────
// Each operator below is exact on a uniform mesh for the polynomial used, so
// the error on interior cells is round-off only.

/// Accepted round-off error of the exact operator checks.
constexpr double OPERATOR_TOLERANCE = 1e-10;

/// Non-square mesh with dx != dy, so that swapped spacings are noticed.
Mesh operatorMesh()
{
    Mesh mesh;
    mesh.load(8, 6, 2.0, 0.9);
    return mesh;
}

/// Samples f(x, y) at the cell centres.
template <typename T, typename F>
Field<T> sample(const Mesh& mesh, const F& f)
{
    Field<T> field(mesh);
    for (int i = 0; i < mesh.Nx(); ++i)
        for (int j = 0; j < mesh.Ny(); ++j)
        {
            const Eigen::Vector2d c = mesh.getCellCenter(i, j);
            field(i, j) = f(c.x(), c.y());
        }
    return field;
}

/// Largest error(i, j) over the cells at least `margin` cells from a boundary.
/// A NaN is returned as it is, so that it fails the check.
template <typename F>
double maxInteriorError(const Mesh& mesh, int margin, const F& error)
{
    double worst = 0.0;
    for (int i = margin; i < mesh.Nx() - margin; ++i)
        for (int j = margin; j < mesh.Ny() - margin; ++j)
        {
            const double e = error(i, j);
            if (std::isnan(e))
                return e;
            worst = std::max(worst, e);
        }
    return worst;
}

// The fields are quadratic, not linear: for a linear field the contributions of
// a wrong face weighting cancel between opposite faces and go unnoticed, while
// central differencing on a uniform mesh is still exact for a quadratic.

/// Gauss gradient (Ferziger, Peric & Street 2020, eq. 5.4) of
/// x^2 + 2y^2 + 3x - 2y, which is (2x + 3, 4y - 2).
double gradientError()
{
    const Mesh mesh  = operatorMesh();
    const auto phi   = sample<double>(mesh, [](double x, double y) {
        return x * x + 2.0 * y * y + 3.0 * x - 2.0 * y;
    });
    const auto faces = BoundaryCondition{}.buildPressureFaces(mesh);
    const auto grad  = Discretization::gradient(phi, mesh, faces);

    return maxInteriorError(mesh, 1, [&](int i, int j) {
        const Eigen::Vector2d c = mesh.getCellCenter(i, j);
        return (grad(i, j) - Eigen::Vector2d(2.0 * c.x() + 3.0, 4.0 * c.y() - 2.0)).norm();
    });
}

/// Rhie-Chow divergence (Rhie & Chow 1983) of u = (x^2 + 3y, 4x + y^2), whose
/// divergence is 2x + 2y, with a quadratic pressure that the face correction
/// must ignore. Two cells are skipped at each side: the pressure gradient of
/// the outermost cells uses the zero-gradient closure and is not exact.
double divergenceError()
{
    const Mesh mesh = operatorMesh();
    const auto u    = sample<Eigen::Vector2d>(mesh, [](double x, double y) {
        return Eigen::Vector2d(x * x + 3.0 * y, 4.0 * x + y * y);
    });
    const auto p    = sample<double>(mesh, [](double x, double y) { return 5.0 * x * x + 7.0 * y * y; });

    const BoundaryCondition bc;
    const auto velocityFaces = bc.buildVelocityFaces(mesh);
    const auto pressureFaces = bc.buildPressureFaces(mesh);
    const auto div = Discretization::divergenceRhieChow(
        u, p, mesh, 0.1, 1.0, velocityFaces, pressureFaces);

    return maxInteriorError(mesh, 2, [&](int i, int j) {
        const Eigen::Vector2d c = mesh.getCellCenter(i, j);
        return std::abs(div(i, j) - 2.0 * (c.x() + c.y()));
    });
}

/// Compact Laplacian (Ferziger, Peric & Street 2020, eq. 4.22) of x^2 + 2y^2,
/// which is 6.
double laplacianError()
{
    const Mesh mesh = operatorMesh();
    const auto phi  = sample<double>(mesh, [](double x, double y) { return x * x + 2.0 * y * y; });
    const auto lap  = Discretization::laplacian(phi, mesh);

    return maxInteriorError(mesh, 1, [&](int i, int j) { return std::abs(lap(i, j) - 6.0); });
}

// ── Lid-driven cavity, Re = 100 ──────────────────────────────────────────────

/// Settings of cases/lid_driven_cavity/case_validate.cfg, default convection
/// scheme (upwind).
Config cavityConfig()
{
    Config cfg;
    cfg.set("mesh.Nx", 32);
    cfg.set("mesh.Ny", 32);
    cfg.set("mesh.Lx", 1.0);
    cfg.set("mesh.Ly", 1.0);
    cfg.set("solver.dt", 0.01);
    cfg.set("solver.tolerance", 1e-5);
    cfg.set("solver.tolerance_continuity", 1e-4);
    cfg.set("solver.max_cfl_conv", 0.5);
    cfg.set("solver.max_cfl_diff", 10.0);
    cfg.set("solver.rho", 1.0);
    cfg.set("solver.nu", 0.01);
    cfg.set("solver.alpha_u", 0.7);
    cfg.set("solver.alpha_p", 0.3);
    cfg.set("bc.top.type", "WALL");
    cfg.set("bc.top.value", 1.0);
    cfg.set("bc.bottom.type", "WALL");
    cfg.set("bc.left.type", "WALL");
    cfg.set("bc.right.type", "WALL");
    return cfg;
}

/// Root-mean-square differences from Ghia et al. (1982) on the two centrelines.
struct CavityError
{
    double u{0.0};
    double v{0.0};
};

/// Runs the cavity to convergence and compares it with the reference table,
/// taking for each reference point the nearest cell on the centreline, as
/// lgflow_validate_lid does. step() is used because run() writes files.
CavityError runCavity()
{
    constexpr int MAX_STEPS = 2000;
    const Config  cfg       = cavityConfig();

    NavierStokesSolver solver(cfg);
    solver.initialize();
    const double dt = cfg.get<double>("solver.dt");
    for (int k = 0; k < MAX_STEPS && !solver.isConverged(); ++k)
        solver.step(dt);
    if (!solver.isConverged())
        throw std::runtime_error("cavity did not converge");

    const auto& vel  = solver.velocity();
    const Mesh& mesh = vel.mesh();

    // Index of the cell, among n, whose centre coordinate is closest to target.
    const auto nearest = [](int n, double target, const auto& centre) {
        int best = 0;
        for (int k = 1; k < n; ++k)
            if (std::abs(centre(k) - target) < std::abs(centre(best) - target))
                best = k;
        return best;
    };
    const auto x    = [&](int i) { return mesh.getCellCenter(i, 0).x(); };
    const auto y    = [&](int j) { return mesh.getCellCenter(0, j).y(); };
    const int  iMid = nearest(mesh.Nx(), 0.5, x);
    const int  jMid = nearest(mesh.Ny(), 0.5, y);

    CavityError sum;
    int         nU = 0;
    int         nV = 0;

    std::istringstream table{std::string(GHIA_RE100_CSV)};
    std::string        line;
    while (std::getline(table, line))
    {
        std::istringstream row(line);
        std::string        axis;
        double             coord = 0.0;
        double             ref   = 0.0;
        char               comma{};
        // Comment and header lines do not parse as a data row.
        if (!std::getline(row, axis, ',') || !(row >> coord >> comma >> ref))
            continue;

        if (axis == "u")
        {
            const double e = vel(iMid, nearest(mesh.Ny(), coord, y)).x() - ref;
            sum.u += e * e;
            ++nU;
        }
        else if (axis == "v")
        {
            const double e = vel(nearest(mesh.Nx(), coord, x), jMid).y() - ref;
            sum.v += e * e;
            ++nV;
        }
    }
    if (nU == 0 || nV == 0)
        throw std::runtime_error("Ghia reference table is empty");

    return {std::sqrt(sum.u / nU), std::sqrt(sum.v / nV)};
}

/// Restores the previous log level on destruction.
class QuietLogger
{
public:
    QuietLogger() : m_previous(Logger::get().level()) { Logger::get().setLevel(LogLevel::ERROR); }
    ~QuietLogger() { Logger::get().setLevel(m_previous); }
    QuietLogger(const QuietLogger&)            = delete;
    QuietLogger& operator=(const QuietLogger&) = delete;

private:
    LogLevel m_previous;
};

}  // namespace

SelfCheck::SelfCheck(std::vector<Check> checks)
    : m_checks(std::move(checks))
{
}

SelfCheck SelfCheck::standard()
{
    // One cavity run serves both velocity checks.
    const auto cache  = std::make_shared<std::optional<CavityError>>();
    const auto cavity = [cache]() -> const CavityError& {
        if (!cache->has_value())
            *cache = runCavity();
        return cache->value();
    };

    // The cavity bands are about +-10 % around the values measured when they
    // were set (u 0.0432, v 0.0221). The lower limit is deliberate: an error
    // that drops without an intended change of scheme is also a changed solver.
    return SelfCheck({
        {"gradient of quadratic field, max error", 0.0, OPERATOR_TOLERANCE, gradientError},
        {"divergence of quadratic field, max error", 0.0, OPERATOR_TOLERANCE, divergenceError},
        {"laplacian of quadratic field, max error", 0.0, OPERATOR_TOLERANCE, laplacianError},
        {"cavity Re=100 32x32, u L2 vs Ghia", 0.039, 0.048, [cavity] { return cavity().u; }},
        {"cavity Re=100 32x32, v L2 vs Ghia", 0.020, 0.0245, [cavity] { return cavity().v; }},
    });
}

int SelfCheck::run(std::ostream& out) const
{
    const QuietLogger quiet;
    int               failed = 0;

    for (const Check& check : m_checks)
    {
        double      value = std::numeric_limits<double>::quiet_NaN();
        std::string error;
        try
        {
            value = check.measure();
        }
        catch (const std::exception& e)
        {
            error = e.what();
        }

        // A NaN compares false and therefore fails.
        const bool passed = error.empty() && value >= check.lower && value <= check.upper;
        if (!passed)
            ++failed;

        out << std::format("{:<42} {:>10.4g}  [{:g}, {:g}]  {}",
                           check.name, value, check.lower, check.upper,
                           passed ? "PASS" : "FAIL");
        if (!error.empty())
            out << "  (" << error << ")";
        out << '\n';
    }

    out << std::format("self-check: {} of {} checks failed\n", failed, m_checks.size());
    return failed;
}
