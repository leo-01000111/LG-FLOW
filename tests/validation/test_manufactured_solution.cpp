/**
 * @brief [SLOW] Order-of-accuracy verification by manufactured solutions.
 *
 * Reference: Roache, P.J. (2002), "Code Verification by the Method of
 * Manufactured Solutions", J. Fluids Eng. 124(1):4-10.
 *
 * Unit square, four stationary walls. Manufactured steady solution
 *
 *   u =  sin^2(pi x) sin(2 pi y)
 *   v = -sin(2 pi x) sin^2(pi y)
 *   p =  cos(pi x) cos(pi y)
 *
 * It is divergence-free, u = v = 0 on all walls and dp/dn = 0 on all walls, so
 * it satisfies the solver's boundary closures exactly. The momentum source
 *
 *   S = (u.grad)u + (1/rho) grad p - nu lap(u)
 *
 * makes it an exact steady solution of the forced Navier-Stokes equations. The
 * solver is run on successively doubled meshes and the observed order
 * p = log2(E_coarse / E_fine) of the volume-weighted L2 error is measured.
 * Pressure is defined up to a constant, so the mean of p_h - p_exact is
 * removed before the norm.
 *
 * Expected velocity order: 2 for CENTRAL (central convection and diffusion),
 * 1 for UPWIND (first-order donor-cell convection, Ferziger & Peric eq. 4.24),
 * slightly below 2 for VAN_LEER (TVD limiters drop to first order at smooth
 * extrema; Sweby 1984, SIAM J. Numer. Anal. 21).
 * Pressure is expected to follow the velocity order. For CENTRAL that relies on
 * dp/dn = 0 at the walls (true for this solution): the solver's zero-gradient
 * pressure closure is then consistent, which it would not be for a general p.
 */

#include "core/Field.hpp"
#include "core/Mesh.hpp"
#include "solver/NavierStokesSolver.hpp"
#include "utils/Config.hpp"

#include <Eigen/Dense>
#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <format>
#include <iostream>
#include <numbers>
#include <string>
#include <vector>

namespace
{

constexpr double PI  = std::numbers::pi;
constexpr double RHO = 1.0;
/// Cell Peclet number |u|max·h/nu = 0.625 on the coarsest mesh (central is stable).
constexpr double NU = 0.1;

/// Velocity-residual and relative continuity tolerances: tight enough that the
/// iteration error does not show in the discretisation error.
constexpr double TOLERANCE            = 1e-9;
constexpr double TOLERANCE_CONTINUITY = 1e-7;
constexpr int    MAX_ITER             = 200000;

constexpr std::array<int, 3> LEVELS{16, 32, 64};

Eigen::Vector2d exactVelocity(double x, double y)
{
    const double sx = std::sin(PI * x);
    const double sy = std::sin(PI * y);
    return {sx * sx * std::sin(2.0 * PI * y), -std::sin(2.0 * PI * x) * sy * sy};
}

double exactPressure(double x, double y)
{
    return std::cos(PI * x) * std::cos(PI * y);
}

/// S = (u.grad)u + (1/rho) grad p - nu lap(u), differentiated by hand.
Eigen::Vector2d momentumSource(double x, double y)
{
    const double s2x = std::sin(2.0 * PI * x);
    const double s2y = std::sin(2.0 * PI * y);
    const double c2x = std::cos(2.0 * PI * x);
    const double c2y = std::cos(2.0 * PI * y);
    // a = sin^2(pi x): a' = pi sin(2 pi x), a'' = 2 pi^2 cos(2 pi x); same for b(y).
    const double a = std::sin(PI * x) * std::sin(PI * x);
    const double b = std::sin(PI * y) * std::sin(PI * y);

    // u = a(x) sin(2 pi y)
    const double u     = a * s2y;
    const double ux    = PI * s2x * s2y;
    const double uy    = 2.0 * PI * a * c2y;
    const double lapU  = 2.0 * PI * PI * c2x * s2y - 4.0 * PI * PI * a * s2y;

    // v = -sin(2 pi x) b(y)
    const double v     = -s2x * b;
    const double vx    = -2.0 * PI * c2x * b;
    const double vy    = -PI * s2x * s2y;
    const double lapV  = 4.0 * PI * PI * s2x * b - 2.0 * PI * PI * s2x * c2y;

    // p = cos(pi x) cos(pi y)
    const double px = -PI * std::sin(PI * x) * std::cos(PI * y);
    const double py = -PI * std::cos(PI * x) * std::sin(PI * y);

    return {u * ux + v * uy + px / RHO - NU * lapU,
            u * vx + v * vy + py / RHO - NU * lapV};
}

/// Results of one refinement level.
struct LevelResult
{
    int    n{0};
    int    iterations{0};
    bool   converged{false};
    double seconds{0.0};
    double errU{0.0};
    double errV{0.0};
    double errP{0.0};
};

/// Volume-weighted L2 errors of the converged solution.
void computeErrors(const NavierStokesSolver& solver, LevelResult& r)
{
    const Field<Eigen::Vector2d>& vel  = solver.velocity();
    const Field<double>&          pres = solver.pressure();
    const Mesh&                   mesh = vel.mesh();

    double volume = 0.0;
    double meanDp = 0.0;
    for (int i = 0; i < mesh.Nx(); ++i)
        for (int j = 0; j < mesh.Ny(); ++j)
        {
            const Eigen::Vector2d x = mesh.getCellCenter(i, j);
            const double          V = mesh.getCellVolume(mesh.cellIndex(i, j));
            volume += V;
            meanDp += V * (pres(i, j) - exactPressure(x.x(), x.y()));
        }
    meanDp /= volume;

    double sumU = 0.0, sumV = 0.0, sumP = 0.0;
    for (int i = 0; i < mesh.Nx(); ++i)
        for (int j = 0; j < mesh.Ny(); ++j)
        {
            const Eigen::Vector2d x  = mesh.getCellCenter(i, j);
            const double          V  = mesh.getCellVolume(mesh.cellIndex(i, j));
            const Eigen::Vector2d du = vel(i, j) - exactVelocity(x.x(), x.y());
            const double          dp = pres(i, j) - exactPressure(x.x(), x.y()) - meanDp;
            sumU += V * du.x() * du.x();
            sumV += V * du.y() * du.y();
            sumP += V * dp * dp;
        }
    r.errU = std::sqrt(sumU / volume);
    r.errV = std::sqrt(sumV / volume);
    r.errP = std::sqrt(sumP / volume);
}

/// Solves the forced problem on an n x n mesh.
LevelResult solveLevel(int n, const std::string& scheme)
{
    Config cfg;
    cfg.set<int>("mesh.Nx", n);
    cfg.set<int>("mesh.Ny", n);
    cfg.set<double>("solver.rho", RHO);
    cfg.set<double>("solver.nu", NU);
    cfg.set<std::string>("solver.convection_scheme", scheme);
    cfg.set<double>("solver.tolerance", TOLERANCE);
    cfg.set<double>("solver.tolerance_continuity", TOLERANCE_CONTINUITY);
    // The diffusive clamp dt = max_cfl_diff·h²/nu always binds, so dt ~ h² and
    // the dt-proportional Rhie-Chow dissipation vanishes faster than the
    // second-order terms being measured.
    cfg.set<double>("solver.dt", 1.0);
    cfg.set<double>("solver.max_cfl_diff", 0.5);
    for (const char* side : {"left", "right", "bottom", "top"})
        cfg.set<std::string>(std::string("bc.") + side + ".type", "WALL");

    NavierStokesSolver solver(cfg);
    solver.initialize();

    const Mesh& mesh = solver.velocity().mesh();
    Field<Eigen::Vector2d> source(mesh, Eigen::Vector2d::Zero());
    for (int i = 0; i < mesh.Nx(); ++i)
        for (int j = 0; j < mesh.Ny(); ++j)
        {
            const Eigen::Vector2d x = mesh.getCellCenter(i, j);
            source(i, j) = momentumSource(x.x(), x.y());
        }
    solver.setMomentumSource(source);

    LevelResult r;
    r.n = n;
    const auto t0 = std::chrono::steady_clock::now();
    while (r.iterations < MAX_ITER && !r.converged)
    {
        solver.step(1.0);
        ++r.iterations;
        r.converged = solver.isConverged();
    }
    r.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    computeErrors(solver, r);
    return r;
}

double observedOrder(double coarse, double fine)
{
    return std::log(coarse / fine) / std::log(2.0);
}

/// Runs all levels for one scheme and prints the order table.
std::vector<LevelResult> refinementStudy(const std::string& scheme)
{
    std::cout << std::format("MMS, {} convection, nu = {}\n", scheme, NU);
    std::cout << "    N     iter  time[s]      L2(u)  order      L2(v)  order      L2(p)  order\n";

    std::vector<LevelResult> results;
    for (const int n : LEVELS)
    {
        const LevelResult r = solveLevel(n, scheme);
        std::string ou = "-", ov = "-", op = "-";
        if (!results.empty())
        {
            const LevelResult& c = results.back();
            ou = std::format("{:.3f}", observedOrder(c.errU, r.errU));
            ov = std::format("{:.3f}", observedOrder(c.errV, r.errV));
            op = std::format("{:.3f}", observedOrder(c.errP, r.errP));
        }
        std::cout << std::format("{:5d} {:8d} {:8.1f}  {:.4e}  {:>5}  {:.4e}  {:>5}  {:.4e}  {:>5}\n",
                                 r.n, r.iterations, r.seconds,
                                 r.errU, ou, r.errV, ov, r.errP, op)
                  << std::flush;
        results.push_back(r);
    }
    return results;
}

}  // namespace

// Guards the hand differentiation: an algebra slip in momentumSource() would
// otherwise look like a solver that does not converge.
TEST(ManufacturedSolution, MomentumSource_AnalyticForm_MatchesFiniteDifferences)
{
    constexpr double H = 1e-4;  // truncation O(H^2), round-off O(1e-16/H^2)
    const std::array<Eigen::Vector2d, 5> points{Eigen::Vector2d(0.13, 0.27),
                                                Eigen::Vector2d(0.41, 0.83),
                                                Eigen::Vector2d(0.66, 0.09),
                                                Eigen::Vector2d(0.92, 0.55),
                                                Eigen::Vector2d(0.05, 0.96)};
    for (const Eigen::Vector2d& pt : points)
    {
        const double x = pt.x();
        const double y = pt.y();

        const Eigen::Vector2d u  = exactVelocity(x, y);
        const Eigen::Vector2d e  = exactVelocity(x + H, y);
        const Eigen::Vector2d w  = exactVelocity(x - H, y);
        const Eigen::Vector2d n  = exactVelocity(x, y + H);
        const Eigen::Vector2d s  = exactVelocity(x, y - H);
        const Eigen::Vector2d dx = (e - w) / (2.0 * H);
        const Eigen::Vector2d dy = (n - s) / (2.0 * H);
        const Eigen::Vector2d lap = (e + w + n + s - 4.0 * u) / (H * H);
        const Eigen::Vector2d gradP(
            (exactPressure(x + H, y) - exactPressure(x - H, y)) / (2.0 * H),
            (exactPressure(x, y + H) - exactPressure(x, y - H)) / (2.0 * H));

        const Eigen::Vector2d fd = u.x() * dx + u.y() * dy + gradP / RHO - NU * lap;
        const Eigen::Vector2d S  = momentumSource(x, y);
        EXPECT_NEAR(S.x(), fd.x(), 1e-5) << "at (" << x << ", " << y << ")";
        EXPECT_NEAR(S.y(), fd.y(), 1e-5) << "at (" << x << ", " << y << ")";

        // The manufactured velocity is divergence-free.
        EXPECT_NEAR(dx.x() + dy.y(), 0.0, 1e-6) << "at (" << x << ", " << y << ")";
    }
}

TEST(ManufacturedSolution, Central_RefinementStudy_SecondOrderVelocity)
{
    const std::vector<LevelResult> results = refinementStudy("central");
    for (const LevelResult& r : results)
        ASSERT_TRUE(r.converged) << "N = " << r.n << " did not converge";

    const LevelResult& c = results[results.size() - 2];
    const LevelResult& f = results.back();
    EXPECT_GE(observedOrder(c.errU, f.errU), 1.8);
    EXPECT_LE(observedOrder(c.errU, f.errU), 2.3);
    EXPECT_GE(observedOrder(c.errV, f.errV), 1.8);
    EXPECT_LE(observedOrder(c.errV, f.errV), 2.3);
    EXPECT_GE(observedOrder(c.errP, f.errP), 1.8);
    EXPECT_LE(observedOrder(c.errP, f.errP), 2.3);
}

TEST(ManufacturedSolution, VanLeer_RefinementStudy_NearSecondOrderBelowUpwindError)
{
    const std::vector<LevelResult> results = refinementStudy("van_leer");
    for (const LevelResult& r : results)
        ASSERT_TRUE(r.converged) << "N = " << r.n << " did not converge";

    // Measured 32 -> 64: u 1.85, v 1.87, p 1.87, rising with refinement. The
    // limiter clips to upwind at the extrema of the sine profiles, which keeps
    // the L2 order a little below 2 (Sweby 1984). The lower bound is well above
    // anything a first-order scheme can reach.
    const LevelResult& c = results[results.size() - 2];
    const LevelResult& f = results.back();
    EXPECT_GE(observedOrder(c.errU, f.errU), 1.7);
    EXPECT_LE(observedOrder(c.errU, f.errU), 2.1);
    EXPECT_GE(observedOrder(c.errV, f.errV), 1.7);
    EXPECT_LE(observedOrder(c.errV, f.errV), 2.1);
    EXPECT_GE(observedOrder(c.errP, f.errP), 1.7);
    EXPECT_LE(observedOrder(c.errP, f.errP), 2.1);

    // Same mesh, upwind: about 20 times larger velocity error at N = 32.
    const LevelResult upwind = solveLevel(c.n, "upwind");
    ASSERT_TRUE(upwind.converged);
    EXPECT_LT(c.errU, 0.1 * upwind.errU);
    EXPECT_LT(c.errV, 0.1 * upwind.errV);
    EXPECT_LT(c.errP, 0.1 * upwind.errP);
}

TEST(ManufacturedSolution, Upwind_RefinementStudy_FirstOrderVelocity)
{
    const std::vector<LevelResult> results = refinementStudy("upwind");
    for (const LevelResult& r : results)
        ASSERT_TRUE(r.converged) << "N = " << r.n << " did not converge";

    const LevelResult& c = results[results.size() - 2];
    const LevelResult& f = results.back();
    EXPECT_GE(observedOrder(c.errU, f.errU), 0.8);
    EXPECT_LE(observedOrder(c.errU, f.errU), 1.3);
    EXPECT_GE(observedOrder(c.errV, f.errV), 0.8);
    EXPECT_LE(observedOrder(c.errV, f.errV), 1.3);
    EXPECT_GE(observedOrder(c.errP, f.errP), 0.8);
    EXPECT_LE(observedOrder(c.errP, f.errP), 1.3);
}
