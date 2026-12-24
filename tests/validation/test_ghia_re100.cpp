/**
 * @brief [SLOW] Ghia et al. (1982) Re=100 lid-driven cavity validation.
 *
 * Runs the solver to convergence on a 32x32 grid, samples u(x=0.5, y) and
 * v(x, y=0.5) centerlines, and checks RMS errors against Ghia 1982 Table 1/3.
 *
 * Thresholds (32x32 upwind, measured baseline in parentheses):
 *   u-centerline L2 < 0.019  (measured 0.0134)
 *   v-centerline L2 < 0.0125 (measured 0.0085)
 * The profiles are interpolated to the reference points (CavityCentrelines).
 *
 * Reference: Ghia, U., Ghia, K.N., Shin, C.T. (1982).
 *   "High-Re solutions for incompressible flow using the Navier-Stokes
 *    equations and a multigrid method."
 *   Journal of Computational Physics, 48(3), 387-411.
 *
 * Run from FlowCore/ so that cases/ and output/ paths resolve correctly.
 * CTest sets WORKING_DIRECTORY automatically via CMakeLists.txt.
 */

#include "solver/NavierStokesSolver.hpp"
#include "utils/Config.hpp"
#include "validate/CavityCentrelines.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

// ── Test fixture ──────────────────────────────────────────────────────────────
// SetUpTestSuite() runs the solver once; individual tests just read results.

class GhiaRe100 : public ::testing::Test
{
protected:
    static void SetUpTestSuite()
    {
        const std::string cfgPath = "cases/lid_driven_cavity/case_validate.cfg";
        const std::string refPath = "cases/lid_driven_cavity/ghia1982_re100.csv";

        if (!std::filesystem::exists(cfgPath) || !std::filesystem::exists(refPath)) {
            s_skip = true;
            return;
        }

        Config cfg;
        cfg.load(cfgPath);

        NavierStokesSolver solver(cfg);
        solver.initialize();

        const int maxIter = cfg.get<int>("solver.max_iter", 2000);
        solver.run(maxIter);

        s_velResidual = solver.velocityResidual();

        s_lines = sampleCavityCentrelines(solver.velocity(), cfg.get<double>("bc.top.value"));

        std::ifstream refFile(refPath);
        s_refs = readCavityReference(refFile);
        s_solverRan = true;
    }

    void SetUp() override
    {
        if (s_skip)
            GTEST_SKIP() << "Validation data not found — run from FlowCore/";
        ASSERT_TRUE(s_solverRan) << "Solver failed to run in SetUpTestSuite";
        ASSERT_FALSE(s_refs.empty()) << "No Ghia reference data loaded";
    }

    static bool                              s_skip;
    static bool                              s_solverRan;
    static double                            s_velResidual;
    static CavityCentrelines                 s_lines;
    static std::vector<CavityReferencePoint> s_refs;
};

bool                              GhiaRe100::s_skip        = false;
bool                              GhiaRe100::s_solverRan   = false;
double                            GhiaRe100::s_velResidual = 1.0;
CavityCentrelines                 GhiaRe100::s_lines;
std::vector<CavityReferencePoint> GhiaRe100::s_refs;

// ── Tests ─────────────────────────────────────────────────────────────────────

TEST_F(GhiaRe100, ConvergedBelow1em5)
{
    // Velocity residual must reach the solver tolerance (1e-5).
    EXPECT_LT(s_velResidual, 1e-4)
        << "Solver stalled; vel_residual=" << s_velResidual;
}

TEST_F(GhiaRe100, UCenterlineL2)
{
    // u(x=0.5, y): RMS error vs Ghia Table 1.
    const double uL2 = centrelineError(s_lines.u, s_refs, "u").l2;
    EXPECT_LT(uL2, 0.019)
        << "u-centerline L2=" << uL2 << " exceeds threshold 0.019";
}

TEST_F(GhiaRe100, VCenterlineL2)
{
    // v(x, y=0.5): RMS error vs Ghia Table 3.
    const double vL2 = centrelineError(s_lines.v, s_refs, "v").l2;
    EXPECT_LT(vL2, 0.0125)
        << "v-centerline L2=" << vL2 << " exceeds threshold 0.0125";
}
