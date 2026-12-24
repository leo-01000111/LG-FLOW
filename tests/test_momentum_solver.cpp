#include "solver/MomentumSolver.hpp"
#include "solver/Discretization.hpp"
#include "core/BoundaryCondition.hpp"
#include "core/Mesh.hpp"
#include "core/Field.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <gtest/gtest.h>
#include <stdexcept>
#include <utility>
#include <vector>

// ── Helpers ───────────────────────────────────────────────────────────────────

namespace
{

/// Builds a loaded 4×4 unit-square mesh.
Mesh make4x4Mesh()
{
    Mesh m;
    m.load(4, 4, 1.0, 1.0);
    return m;
}

/// Builds a zero velocity field on the given mesh.
Field<Eigen::Vector2d> zeroVelocity(const Mesh& mesh)
{
    return Field<Eigen::Vector2d>(mesh, Eigen::Vector2d::Zero());
}

/// Builds a zero pressure field on the given mesh.
Field<double> zeroPressure(const Mesh& mesh)
{
    return Field<double>(mesh, 0.0);
}

}  // namespace

// ── MomentumSolver: basic sanity ─────────────────────────────────────────────

TEST(MomentumSolver, Solve_ZeroInitial_NoThrow)
{
    // solve() on an all-zero state must not throw and must return a finite uStar.
    Mesh mesh = make4x4Mesh();
    MomentumSolver ms(mesh);

    Field<Eigen::Vector2d> uStar   = zeroVelocity(mesh);
    const auto             uOld    = zeroVelocity(mesh);
    const auto             pressure = zeroPressure(mesh);

    ASSERT_NO_THROW(ms.solve(uStar, uOld, pressure,
                             /*dt=*/0.01, /*rho=*/1.0, /*nu=*/0.01,
                             ConvectionScheme::UPWIND));

    const int N = mesh.numCells();
    for (int c = 0; c < N; ++c)
    {
        EXPECT_TRUE(std::isfinite(uStar[c].x()))
            << "uStar.x is not finite at cell " << c;
        EXPECT_TRUE(std::isfinite(uStar[c].y()))
            << "uStar.y is not finite at cell " << c;
    }
}

TEST(MomentumSolver, Solve_ZeroInitialCentral_NoThrow)
{
    // Same as above but with CENTRAL convection scheme.
    Mesh mesh = make4x4Mesh();
    MomentumSolver ms(mesh);

    Field<Eigen::Vector2d> uStar    = zeroVelocity(mesh);
    const auto             uOld     = zeroVelocity(mesh);
    const auto             pressure = zeroPressure(mesh);

    ASSERT_NO_THROW(ms.solve(uStar, uOld, pressure,
                             0.01, 1.0, 0.01, ConvectionScheme::CENTRAL));

    const int N = mesh.numCells();
    for (int c = 0; c < N; ++c)
    {
        EXPECT_TRUE(std::isfinite(uStar[c].x()));
        EXPECT_TRUE(std::isfinite(uStar[c].y()));
    }
}

// ── MomentumSolver: nu = 0, no pressure → u* = u^k ──────────────────────────

TEST(MomentumSolver, Solve_NuZeroZeroPressure_UStarEqualsUOld)
{
    // When nu = 0 and p = 0, the implicit system reduces to:
    //   (V/dt) u*_P = (V/dt) u^k_P  (diagonal, no off-diagonals)
    // → u* = u^k exactly.
    // Also requires zero convection: use uniform velocity so (u·∇)u = 0.
    Mesh mesh = make4x4Mesh();
    MomentumSolver ms(mesh);

    // Uniform velocity (1, 0) — has zero (u·∇)u.
    Field<Eigen::Vector2d> uOld(mesh, Eigen::Vector2d(1.0, 0.0));
    Field<Eigen::Vector2d> uStar   = zeroVelocity(mesh);
    const auto             pressure = zeroPressure(mesh);

    ms.solve(uStar, uOld, pressure, 0.01, 1.0, /*nu=*/0.0, ConvectionScheme::UPWIND);

    const int N = mesh.numCells();
    for (int c = 0; c < N; ++c)
    {
        EXPECT_NEAR(uStar[c].x(), 1.0, 1e-12)
            << "u* != u^k at cell " << c << " (nu=0, zero pressure)";
        EXPECT_NEAR(uStar[c].y(), 0.0, 1e-12)
            << "v* != 0 at cell " << c << " (nu=0, zero pressure)";
    }
}

// ── MomentumSolver: pressure gradient drives momentum ───────────────────────

TEST(MomentumSolver, Solve_PressureGradient_ModifiesVelocity)
{
    // A non-uniform pressure field produces a non-zero gradient → u* ≠ u^k.
    // Just checks that the solve returns a modified field; not checking exact values.
    Mesh mesh = make4x4Mesh();
    MomentumSolver ms(mesh);

    const auto             uOld = zeroVelocity(mesh);
    Field<Eigen::Vector2d> uStar = zeroVelocity(mesh);

    // Linear pressure increasing in x: p(i,j) = x_cell_centre
    Field<double> pressure(mesh, 0.0);
    const int Nx = mesh.Nx();
    const int Ny = mesh.Ny();
    for (int i = 0; i < Nx; ++i)
        for (int j = 0; j < Ny; ++j)
            pressure(i, j) = mesh.getCellCenter(i, j).x();

    ms.solve(uStar, uOld, pressure, 0.01, 1.0, 0.01, ConvectionScheme::UPWIND);

    // With dp/dx > 0 and (1/ρ)∇p in the source, interior cells should get
    // a negative ux perturbation (pressure pushes fluid in -x direction).
    bool anyChanged = false;
    const int N = mesh.numCells();
    for (int c = 0; c < N; ++c)
        if (std::abs(uStar[c].x()) > 1e-14) { anyChanged = true; break; }

    EXPECT_TRUE(anyChanged)
        << "u* unchanged despite non-zero pressure gradient";
}

// ── MomentumSolver: invalid parameter rejection ───────────────────────────────

TEST(MomentumSolver, Solve_DtZero_Throws)
{
    Mesh mesh = make4x4Mesh();
    MomentumSolver ms(mesh);
    Field<Eigen::Vector2d> uStar = zeroVelocity(mesh);
    const auto uOld              = zeroVelocity(mesh);
    const auto pressure          = zeroPressure(mesh);

    EXPECT_THROW(ms.solve(uStar, uOld, pressure, 0.0, 1.0, 0.01, ConvectionScheme::UPWIND),
                 std::invalid_argument);
}

TEST(MomentumSolver, Solve_AlphaUZero_Throws)
{
    Mesh mesh = make4x4Mesh();
    MomentumSolver ms(mesh);
    Field<Eigen::Vector2d> uStar = zeroVelocity(mesh);
    const auto uOld              = zeroVelocity(mesh);
    const auto pressure          = zeroPressure(mesh);

    EXPECT_THROW(ms.solve(uStar, uOld, pressure, 0.01, 1.0, 0.01,
                          ConvectionScheme::UPWIND, /*alphaU=*/0.0),
                 std::invalid_argument);
}

TEST(MomentumSolver, Solve_AlphaURelaxed_ProducesFiniteResult)
{
    // With alphaU < 1 the under-relaxation modifies the diagonal (a_P → a_P/αu).
    // The two solves must give finite but different results.
    //
    // Degenerate case to avoid: uniform u^k with zero pressure gives u*=u^k
    // regardless of αu, because the under-relaxation adds zero (u^k terms cancel).
    // Instead: zero u^k with a non-zero pressure gradient forces a non-trivial
    // momentum source, so the relaxation factor changes the magnitude of u*.
    Mesh mesh = make4x4Mesh();
    MomentumSolver ms(mesh);

    const auto uOld = zeroVelocity(mesh);  // u^k = 0 → relaxation adds zero to RHS

    // Linear pressure increasing in x: produces a non-zero ∇p source.
    Field<double> pressure(mesh, 0.0);
    const int Nx = mesh.Nx();
    const int Ny = mesh.Ny();
    for (int i = 0; i < Nx; ++i)
        for (int j = 0; j < Ny; ++j)
            pressure(i, j) = mesh.getCellCenter(i, j).x();

    Field<Eigen::Vector2d> uStarFull(mesh, Eigen::Vector2d::Zero());
    Field<Eigen::Vector2d> uStarRelaxed(mesh, Eigen::Vector2d::Zero());

    ms.solve(uStarFull,    uOld, pressure, 0.01, 1.0, 0.01, ConvectionScheme::UPWIND, 1.0);
    ms.solve(uStarRelaxed, uOld, pressure, 0.01, 1.0, 0.01, ConvectionScheme::UPWIND, 0.5);

    // With αu=0.5 the diagonal doubles; u* is damped relative to αu=1 when the
    // RHS (pressure source) is unchanged (u^k=0 so no extra relaxation term).
    const int N = mesh.numCells();
    bool anyDiff = false;
    for (int c = 0; c < N; ++c)
    {
        EXPECT_TRUE(std::isfinite(uStarRelaxed[c].x()));
        EXPECT_TRUE(std::isfinite(uStarRelaxed[c].y()));
        if (std::abs(uStarRelaxed[c].x() - uStarFull[c].x()) > 1e-12)
            anyDiff = true;
    }
    EXPECT_TRUE(anyDiff) << "Relaxed and unrelaxed solves are identical — relaxation has no effect";
}

TEST(MomentumSolver, Solve_RhoZero_Throws)
{
    Mesh mesh = make4x4Mesh();
    MomentumSolver ms(mesh);
    Field<Eigen::Vector2d> uStar = zeroVelocity(mesh);
    const auto uOld              = zeroVelocity(mesh);
    const auto pressure          = zeroPressure(mesh);

    EXPECT_THROW(ms.solve(uStar, uOld, pressure, 0.01, 0.0, 0.01, ConvectionScheme::UPWIND),
                 std::invalid_argument);
}

// ── Discretization::divergenceRhieChow: sanity tests ─────────────────────────

TEST(DivergenceRhieChow, ZeroVelocityZeroPressure_ReturnsZero)
{
    // With u=0 and p=0: ū_f = 0, compact grad = 0, RC correction = 0.
    // Result must be identically zero.
    Mesh mesh = make4x4Mesh();
    const auto vel      = zeroVelocity(mesh);
    const auto pressure = zeroPressure(mesh);

    const Field<double> div =
        Discretization::divergenceRhieChow(vel, pressure, mesh, 0.01, 1.0);

    const int N = mesh.numCells();
    for (int c = 0; c < N; ++c)
        EXPECT_NEAR(div[c], 0.0, 1e-14) << "Non-zero RC divergence at cell " << c;
}

TEST(DivergenceRhieChow, UniformPressure_RCCorrectionIsZero_MatchesStandardDivergence)
{
    // For uniform pressure (p = constant), the compact face gradient and the
    // face-averaged cell-centre gradient are both zero, so the RC correction is
    // identically zero for every interior face.  divergenceRhieChow must equal
    // plain divergence regardless of the velocity field.
    //
    // Note: a *linear* pressure field does NOT give zero RC correction when the
    // gradient is computed with zero-gradient closure at boundary cells (the
    // cell-centre gradient at boundary-adjacent cells is O(h) different from the
    // exact value), which is expected and correct behaviour of the RC scheme.
    Mesh mesh = make4x4Mesh();

    // Non-zero, divergence-free velocity: u = (1, 0) everywhere.
    Field<Eigen::Vector2d> vel(mesh, Eigen::Vector2d(1.0, 0.0));

    // Uniform pressure (non-zero constant to exercise the formula non-trivially).
    const Field<double> pressure(mesh, 5.0);

    const Field<double> divRC  = Discretization::divergenceRhieChow(vel, pressure, mesh, 0.01, 1.0);
    const Field<double> divStd = Discretization::divergence(vel, mesh);

    const int N = mesh.numCells();
    for (int c = 0; c < N; ++c)
        EXPECT_NEAR(divRC[c], divStd[c], 1e-12)
            << "RC and standard divergence differ for uniform pressure at cell " << c;
}

TEST(DivergenceRhieChow, CheckerboardPressure_DiffersFromStandardDivergence)
{
    // For a checkerboard pressure field, the compact face gradient sees the
    // oscillation but the interpolated cell-centre gradient does not.
    // The RC correction is therefore non-zero, and the two divergences differ.
    Mesh mesh = make4x4Mesh();
    const auto vel = zeroVelocity(mesh);

    // Checkerboard: p(i,j) = (-1)^(i+j)
    Field<double> pressure(mesh, 0.0);
    const int Nx = mesh.Nx();
    const int Ny = mesh.Ny();
    for (int i = 0; i < Nx; ++i)
        for (int j = 0; j < Ny; ++j)
            pressure(i, j) = ((i + j) % 2 == 0) ? 1.0 : -1.0;

    const Field<double> divRC  = Discretization::divergenceRhieChow(vel, pressure, mesh, 0.01, 1.0);
    const Field<double> divStd = Discretization::divergence(vel, mesh);  // all zero (u=0)

    // Standard divergence is zero everywhere (velocity is zero).
    // RC divergence is non-zero because the checkerboard pressure has a non-zero
    // compact-minus-interpolated correction.
    bool rcNonZero = false;
    const int N = mesh.numCells();
    for (int c = 0; c < N; ++c)
    {
        EXPECT_NEAR(divStd[c], 0.0, 1e-14);
        if (std::abs(divRC[c]) > 1e-10) rcNonZero = true;
    }

    EXPECT_TRUE(rcNonZero)
        << "RC divergence is zero for checkerboard pressure — correction is missing";
}

TEST(DivergenceRhieChow, FiniteResult_NoNaN)
{
    // Arbitrary non-trivial velocity and pressure: result must be finite.
    Mesh mesh = make4x4Mesh();
    const int Nx = mesh.Nx();
    const int Ny = mesh.Ny();

    Field<Eigen::Vector2d> vel(mesh, Eigen::Vector2d::Zero());
    Field<double>          pressure(mesh, 0.0);

    // Non-uniform velocity and pressure
    for (int i = 0; i < Nx; ++i)
        for (int j = 0; j < Ny; ++j)
        {
            const double x = mesh.getCellCenter(i, j).x();
            const double y = mesh.getCellCenter(i, j).y();
            vel(i, j)      = Eigen::Vector2d(std::sin(x), std::cos(y));
            pressure(i, j) = x * x - y * y;
        }

    // Capture result via lambda to use ASSERT_NO_THROW without a default-constructed Field.
    Field<double> div(mesh, 0.0);
    ASSERT_NO_THROW(
        div = Discretization::divergenceRhieChow(vel, pressure, mesh, 0.001, 1.0));

    const int N = mesh.numCells();
    for (int c = 0; c < N; ++c)
        EXPECT_TRUE(std::isfinite(div[c])) << "Non-finite RC divergence at cell " << c;
}

// ── Boundary faces (setBoundaryFaces) ─────────────────────────────────────────

namespace
{
/// 4×8 mesh on [0, 1] × [0, 1] with a stationary bottom wall and a top wall
/// moving at U = 1; left/right unpatched (zero-gradient).
struct CouetteSetup
{
    Mesh              mesh;
    BoundaryCondition bc;

    CouetteSetup()
    {
        mesh.load(4, 8, 1.0, 1.0);
        bc.addPatch("bottom", {BoundaryType::WALL, Eigen::Vector2d(0.0, 0.0)});
        bc.addPatch("top",    {BoundaryType::WALL, Eigen::Vector2d(1.0, 0.0)});
    }

    /// Exact Couette profile u_x = y at the cell centres.
    [[nodiscard]] Field<Eigen::Vector2d> exactProfile() const
    {
        Field<Eigen::Vector2d> u(mesh, Eigen::Vector2d::Zero());
        for (int i = 0; i < mesh.Nx(); ++i)
            for (int j = 0; j < mesh.Ny(); ++j)
                u(i, j) = Eigen::Vector2d(mesh.getCellCenter(i, j).y(), 0.0);
        return u;
    }
};
}  // namespace

TEST(MomentumSolver, SetBoundaryFaces_Couette_ExactProfileIsSteady)
{
    // u_x = y satisfies the discrete viscous operator exactly when the walls
    // sit on the boundary faces (half-cell distance), so the predictor must
    // return it unchanged. The legacy zero-gradient closure would not.
    CouetteSetup s;
    MomentumSolver solver(s.mesh);
    solver.setBoundaryFaces(s.bc.buildVelocityFaces(s.mesh), s.bc.buildPressureFaces(s.mesh));

    const Field<Eigen::Vector2d> uOld = s.exactProfile();
    Field<Eigen::Vector2d>       uStar(s.mesh, Eigen::Vector2d::Zero());
    const Field<double>          p(s.mesh, 0.0);

    solver.solve(uStar, uOld, p, 1.0, 1.0, 0.1, ConvectionScheme::UPWIND, 1.0);

    for (int c = 0; c < s.mesh.numCells(); ++c)
    {
        EXPECT_NEAR(uStar[c].x(), uOld[c].x(), 1e-12) << "cell " << c;
        EXPECT_NEAR(uStar[c].y(), 0.0,         1e-12) << "cell " << c;
    }
}

TEST(MomentumSolver, SetBoundaryFaces_CouetteVariableNu_ExactProfileIsSteady)
{
    CouetteSetup s;
    MomentumSolver solver(s.mesh);
    solver.setBoundaryFaces(s.bc.buildVelocityFaces(s.mesh), s.bc.buildPressureFaces(s.mesh));

    const Field<Eigen::Vector2d> uOld = s.exactProfile();
    Field<Eigen::Vector2d>       uStar(s.mesh, Eigen::Vector2d::Zero());
    const Field<double>          p(s.mesh, 0.0);
    const Field<double>          nuEff(s.mesh, 0.1);

    solver.solve(uStar, uOld, p, nuEff, 1.0, 1.0, ConvectionScheme::CENTRAL, 1.0);

    for (int c = 0; c < s.mesh.numCells(); ++c)
        EXPECT_NEAR(uStar[c].x(), uOld[c].x(), 1e-12) << "cell " << c;
}

TEST(MomentumSolver, SetBoundaryFaces_StillFluidMovingLid_DragsTopRow)
{
    // Fluid at rest under a moving lid: only the top row feels the wall shear
    // in one implicit step's source, and it must move in +x.
    CouetteSetup s;
    MomentumSolver solver(s.mesh);
    solver.setBoundaryFaces(s.bc.buildVelocityFaces(s.mesh), s.bc.buildPressureFaces(s.mesh));

    const Field<Eigen::Vector2d> uOld(s.mesh, Eigen::Vector2d::Zero());
    Field<Eigen::Vector2d>       uStar(s.mesh, Eigen::Vector2d::Zero());
    const Field<double>          p(s.mesh, 0.0);

    solver.solve(uStar, uOld, p, 0.01, 1.0, 0.1, ConvectionScheme::UPWIND, 1.0);

    const int top = s.mesh.Ny() - 1;
    for (int i = 0; i < s.mesh.Nx(); ++i)
    {
        EXPECT_GT(uStar(i, top).x(), 0.0)              << "top row i=" << i;
        EXPECT_GT(uStar(i, top).x(), uStar(i, 0).x())  << "column i=" << i;
    }
}

TEST(MomentumSolver, SetBoundaryFaces_MismatchedLists_Throws)
{
    CouetteSetup s;
    MomentumSolver solver(s.mesh);
    std::vector<PressureBoundaryFace> pf = s.bc.buildPressureFaces(s.mesh);
    pf.pop_back();

    EXPECT_THROW(solver.setBoundaryFaces(s.bc.buildVelocityFaces(s.mesh), std::move(pf)),
                 std::invalid_argument);
}

// ── MomentumSolver: momentum source ──────────────────────────────────────────

TEST(MomentumSolver, SetMomentumSource_MeshMismatch_Throws)
{
    Mesh mesh  = make4x4Mesh();
    Mesh other = make4x4Mesh();
    MomentumSolver ms(mesh);

    EXPECT_THROW(ms.setMomentumSource(zeroVelocity(other)), std::invalid_argument);
}

TEST(MomentumSolver, SetMomentumSource_UniformFromRest_PredictorIsDtTimesSource)
{
    // With u^k = 0, p = 0, zero-gradient boundaries and alphaU = 1, a uniform
    // u* has no viscous flux, so (V/dt) u* = V*S  ->  u* = dt*S.
    Mesh mesh = make4x4Mesh();
    const auto uOld     = zeroVelocity(mesh);
    const auto pressure = zeroPressure(mesh);
    const Field<double> nuEff(mesh, 0.01);
    const Eigen::Vector2d S(2.0, -3.0);
    const double dt = 0.05;

    for (const ConvectionScheme scheme :
         {ConvectionScheme::UPWIND, ConvectionScheme::CENTRAL, ConvectionScheme::VAN_LEER})
    {
        MomentumSolver ms(mesh);
        Field<Eigen::Vector2d> uStar = zeroVelocity(mesh);

        // Solve once without a source so the matrix is already cached.
        ms.solve(uStar, uOld, pressure, dt, 1.0, 0.01, scheme);
        ms.setMomentumSource(Field<Eigen::Vector2d>(mesh, S));

        ms.solve(uStar, uOld, pressure, dt, 1.0, 0.01, scheme);
        for (int c = 0; c < mesh.numCells(); ++c)
        {
            EXPECT_NEAR(uStar[c].x(), dt * S.x(), 1e-10);
            EXPECT_NEAR(uStar[c].y(), dt * S.y(), 1e-10);
        }

        // Variable-viscosity overload.
        uStar.setAll(Eigen::Vector2d::Zero());
        ms.solve(uStar, uOld, pressure, nuEff, dt, 1.0, scheme);
        for (int c = 0; c < mesh.numCells(); ++c)
        {
            EXPECT_NEAR(uStar[c].x(), dt * S.x(), 1e-10);
            EXPECT_NEAR(uStar[c].y(), dt * S.y(), 1e-10);
        }

        // Clearing the source restores the unforced predictor.
        ms.setMomentumSource(std::nullopt);
        ms.solve(uStar, uOld, pressure, dt, 1.0, 0.01, scheme);
        for (int c = 0; c < mesh.numCells(); ++c)
            EXPECT_NEAR(uStar[c].norm(), 0.0, 1e-12);
    }
}

// ── MomentumSolver: van Leer TVD convection ──────────────────────────────────

namespace
{
/// Flow at constant speed along one axis, carrying a scalar profile in the
/// other velocity component. The profile varies only along the flow, so the
/// exact convection term is speed · dφ/ds and the cross-flow faces cancel.
struct AdvectionLine
{
    static constexpr int N = 12;

    int    axis;   ///< Flow axis (0 = x, 1 = y)
    double speed;  ///< Signed flow speed [m/s]
    Mesh   mesh;

    AdvectionLine(int flowAxis, double flowSpeed) : axis(flowAxis), speed(flowSpeed)
    {
        // Lx != Ly so that mixing up dx and dy would show.
        if (axis == 0)
            mesh.load(N, 4, 1.0, 2.0);
        else
            mesh.load(4, N, 2.0, 1.0);
    }

    [[nodiscard]] static double spacing() { return 1.0 / N; }
    [[nodiscard]] static double centre(int k) { return (k + 0.5) * spacing(); }

    [[nodiscard]] Eigen::Vector2d velocity(double phi) const
    {
        return axis == 0 ? Eigen::Vector2d(speed, phi) : Eigen::Vector2d(phi, speed);
    }

    [[nodiscard]] Field<Eigen::Vector2d> field(const std::vector<double>& profile) const
    {
        Field<Eigen::Vector2d> u(mesh, Eigen::Vector2d::Zero());
        for (int i = 0; i < mesh.Nx(); ++i)
            for (int j = 0; j < mesh.Ny(); ++j)
                u(i, j) = velocity(profile[static_cast<std::size_t>(axis == 0 ? i : j)]);
        return u;
    }

    /// Carried component in cell k along the flow, on cross-flow line m.
    [[nodiscard]] double carried(const Field<Eigen::Vector2d>& u, int k, int m) const
    {
        return axis == 0 ? u(k, m).y() : u(m, k).x();
    }

    /// One explicit convection step: nu = 0, p = 0, alphaU = 1, so
    /// u* = u - dt (u.grad)u.
    [[nodiscard]] Field<Eigen::Vector2d> advance(MomentumSolver&               solver,
                                                 const Field<Eigen::Vector2d>& u,
                                                 double                        dt,
                                                 ConvectionScheme              scheme) const
    {
        Field<Eigen::Vector2d> uStar(mesh, Eigen::Vector2d::Zero());
        solver.solve(uStar, u, Field<double>(mesh, 0.0), dt, 1.0, 0.0, scheme);
        return uStar;
    }
};

/// Linear profile phi = 3 s at the cell centres.
std::vector<double> linearProfile()
{
    std::vector<double> p;
    for (int k = 0; k < AdvectionLine::N; ++k)
        p.push_back(3.0 * AdvectionLine::centre(k));
    return p;
}
}  // namespace

TEST(MomentumSolver, VanLeer_LinearField_ExactDerivativeInInterior)
{
    const double dt = 0.01;
    for (const int axis : {0, 1})
        for (const double speed : {2.0, -2.0})
        {
            const AdvectionLine line(axis, speed);
            MomentumSolver      solver(line.mesh);
            const auto          u     = line.field(linearProfile());
            const auto          uStar = line.advance(solver, u, dt, ConvectionScheme::VAN_LEER);

            // Without boundary faces the far-upwind cell is missing for the
            // face next to each end, so two cells per end are not exact.
            for (int k = 2; k < AdvectionLine::N - 2; ++k)
                for (int m = 0; m < 4; ++m)
                {
                    const double conv =
                        (line.carried(u, k, m) - line.carried(uStar, k, m)) / dt;
                    EXPECT_NEAR(conv, speed * 3.0, 1e-9)
                        << "axis " << axis << " speed " << speed << " cell " << k;
                }
        }
}

TEST(MomentumSolver, VanLeer_LinearFieldDirichletEnds_ExactDerivativeInAllCells)
{
    // Dirichlet faces carrying the exact end values: the half-cell ghost
    // construction reproduces the linear field, so no cell loses accuracy.
    const double dt = 0.01;
    for (const int axis : {0, 1})
        for (const double speed : {2.0, -2.0})
        {
            const AdvectionLine line(axis, speed);
            BoundaryCondition   bc;
            bc.addPatch(axis == 0 ? "left" : "bottom",
                        {BoundaryType::INLET, line.velocity(0.0)});
            bc.addPatch(axis == 0 ? "right" : "top",
                        {BoundaryType::INLET, line.velocity(3.0)});
            MomentumSolver solver(line.mesh);
            solver.setBoundaryFaces(bc.buildVelocityFaces(line.mesh),
                                    bc.buildPressureFaces(line.mesh));

            const auto u     = line.field(linearProfile());
            const auto uStar = line.advance(solver, u, dt, ConvectionScheme::VAN_LEER);
            for (int k = 0; k < AdvectionLine::N; ++k)
                for (int m = 0; m < 4; ++m)
                {
                    const double conv =
                        (line.carried(u, k, m) - line.carried(uStar, k, m)) / dt;
                    EXPECT_NEAR(conv, speed * 3.0, 1e-9)
                        << "axis " << axis << " speed " << speed << " cell " << k;
                }
        }
}

TEST(MomentumSolver, VanLeer_StepProfile_NoNewExtremaAndSharperThanUpwind)
{
    // Explicit Euler with this limiter is TVD for CFL <= 1/2 (Sweby 1984).
    // Several steps are taken: on the initial jump the limiter is zero, so the
    // limited correction only acts once the front has spread over a few cells.
    constexpr int    STEPS = 6;
    constexpr double TOL   = 1e-10;
    const double     dt    = 0.5 * AdvectionLine::spacing();
    for (const int axis : {0, 1})
        for (const double speed : {1.0, -1.0})
        {
            const AdvectionLine line(axis, speed);
            std::vector<double> step(static_cast<std::size_t>(AdvectionLine::N), 0.0);
            // Three cells of upstream state, far enough from the outflow end.
            for (int k = 0; k < 3; ++k)
                step[static_cast<std::size_t>(speed > 0.0 ? k : AdvectionLine::N - 1 - k)] = 1.0;

            MomentumSolver solver(line.mesh);
            auto tvd    = line.field(step);
            auto upwind = tvd;
            for (int s = 0; s < STEPS; ++s)
            {
                tvd    = line.advance(solver, tvd, dt, ConvectionScheme::VAN_LEER);
                upwind = line.advance(solver, upwind, dt, ConvectionScheme::UPWIND);

                double variation = 0.0;
                for (int k = 0; k < AdvectionLine::N; ++k)
                {
                    EXPECT_GE(line.carried(tvd, k, 0), -TOL)      << "step " << s << " cell " << k;
                    EXPECT_LE(line.carried(tvd, k, 0), 1.0 + TOL) << "step " << s << " cell " << k;
                    if (k > 0)
                        variation += std::abs(line.carried(tvd, k, 0) - line.carried(tvd, k - 1, 0));
                }
                EXPECT_LE(variation, 1.0 + TOL) << "step " << s;
            }

            double maxJumpTvd = 0.0, maxJumpUpwind = 0.0;
            for (int k = 1; k < AdvectionLine::N; ++k)
            {
                maxJumpTvd = std::max(
                    maxJumpTvd, std::abs(line.carried(tvd, k, 0) - line.carried(tvd, k - 1, 0)));
                maxJumpUpwind = std::max(
                    maxJumpUpwind,
                    std::abs(line.carried(upwind, k, 0) - line.carried(upwind, k - 1, 0)));
            }
            EXPECT_GT(maxJumpTvd, 1.2 * maxJumpUpwind) << "axis " << axis << " speed " << speed;
        }
}

TEST(MomentumSolver, VanLeer_DivergentFlux_UniformComponentUnchanged)
{
    // u = (1 + x, 5): div(u) = 1, but a uniform component has no gradient. The
    // -phi_P sum(F_f) part of the scheme must cancel the flux imbalance.
    Mesh mesh = make4x4Mesh();
    MomentumSolver solver(mesh);
    Field<Eigen::Vector2d> u = zeroVelocity(mesh);
    for (int i = 0; i < mesh.Nx(); ++i)
        for (int j = 0; j < mesh.Ny(); ++j)
            u(i, j) = Eigen::Vector2d(1.0 + mesh.getCellCenter(i, j).x(), 5.0);

    Field<Eigen::Vector2d> uStar = zeroVelocity(mesh);
    solver.solve(uStar, u, zeroPressure(mesh), 0.1, 1.0, 0.0, ConvectionScheme::VAN_LEER);
    for (int c = 0; c < mesh.numCells(); ++c)
        EXPECT_NEAR(uStar[c].y(), 5.0, 1e-10) << "cell " << c;
}

// The fluxes of one cell sum to its Rhie-Chow divergence times its volume.
TEST(RhieChowFaceFluxes, AnyField_SumToTheDivergence)
{
    Mesh mesh;
    mesh.load(5, 4, 2.0, 1.0);
    BoundaryCondition bc;
    bc.addPatch("left", {BoundaryType::INLET, Eigen::Vector2d(1.0, 0.0)});
    bc.addPatch("right", {BoundaryType::OUTLET, Eigen::Vector2d::Zero()});
    bc.addPatch("bottom", {BoundaryType::WALL, Eigen::Vector2d::Zero()});
    bc.addPatch("top", {BoundaryType::SYMMETRY, Eigen::Vector2d::Zero()});
    const auto velocityFaces = bc.buildVelocityFaces(mesh);
    const auto pressureFaces = bc.buildPressureFaces(mesh);

    Field<Eigen::Vector2d> velocity(mesh, Eigen::Vector2d::Zero());
    Field<double>          pressure(mesh, 0.0);
    for (int c = 0; c < mesh.numCells(); ++c)
    {
        velocity[c] = Eigen::Vector2d(std::sin(1.3 * c), std::cos(0.7 * c));
        pressure[c] = std::sin(2.1 * c);
    }
    const std::vector<double> fluxes = Discretization::rhieChowFaceFluxes(
        velocity, pressure, Discretization::gradient(pressure, mesh, pressureFaces), mesh, 0.02,
        1.3, velocityFaces, pressureFaces);
    const Field<double> divergence = Discretization::divergenceRhieChow(
        velocity, pressure, mesh, 0.02, 1.3, velocityFaces, pressureFaces);

    std::vector<double> sums(static_cast<std::size_t>(mesh.numCells()), 0.0);
    for (int f = 0; f < mesh.numFaces(); ++f)
    {
        const auto [owner, neighbour] = mesh.getNeighbors(f);
        const double flux = fluxes[static_cast<std::size_t>(f)];
        sums[static_cast<std::size_t>(owner)] += flux;
        if (neighbour != -1)
            sums[static_cast<std::size_t>(neighbour)] -= flux;
    }
    for (int c = 0; c < mesh.numCells(); ++c)
        EXPECT_NEAR(sums[static_cast<std::size_t>(c)], divergence[c] * mesh.getCellVolume(c), 1e-12);
}
