#pragma once

#include <functional>
#include <iosfwd>
#include <string>
#include <vector>

/**
 * @brief Short self-test of the numerics, run by `lgflow --check`.
 *
 * Each check measures one number and passes if it lies in an accepted band.
 * Nothing is read from or written to disk.
 */
class SelfCheck
{
public:
    /** @brief One named measurement and the band it must fall in. */
    struct Check
    {
        std::string             name;        ///< Printed label
        double                  lower{0.0};  ///< Smallest accepted value
        double                  upper{0.0};  ///< Largest accepted value
        std::function<double()> measure;     ///< Computes the value; may throw
    };

    /**
     * @brief Creates a self-test from a list of checks.
     * @param checks Checks, run in the order given.
     */
    explicit SelfCheck(std::vector<Check> checks);

    /**
     * @brief The checks shipped with the solver.
     *
     * Exact operator checks on the interior cells of a small mesh (gradient,
     * divergence with Rhie-Chow interpolation, Laplacian) and a 32x32
     * lid-driven cavity at Re=100 compared with Ghia et al. (1982).
     *
     * @return The standard self-test.
     */
    [[nodiscard]] static SelfCheck standard();

    /**
     * @brief Runs every check and prints one line each, then a summary.
     *
     * A value outside its band, a NaN or a thrown exception counts as a
     * failure. Solver logging below ERROR is silenced while running.
     *
     * @param out Stream receiving the report.
     * @return Number of failed checks (0 = all passed).
     */
    [[nodiscard]] int run(std::ostream& out) const;

private:
    std::vector<Check> m_checks;
};
