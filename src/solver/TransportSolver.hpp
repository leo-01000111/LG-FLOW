#pragma once

#include <Eigen/IterativeLinearSolvers>
#include <Eigen/SparseCore>

#include <optional>

/**
 * @brief BiCGSTAB for the matrices of transport equations, which are not symmetric.
 *
 * Shares its work between the threads of Parallel. The result does not depend on how many
 * there are: sums are taken over blocks of a fixed size.
 *
 * Reference: van der Vorst (1992), SIAM J. Sci. Stat. Comput. 13, 631-644.
 */
class TransportSolver
{
public:
    using Matrix = Eigen::SparseMatrix<double, Eigen::RowMajor>;

    enum class Preconditioner
    {
        DIAGONAL,
        INCOMPLETE_LU  ///< For thin cells at walls, which are too much for the diagonal.
    };

    /** @brief Prepares the preconditioner. @param matrix Must outlive this object. */
    TransportSolver(const Matrix& matrix, Preconditioner preconditioner);

    /**
     * @brief Solves A x = b from x = 0. Can be called from several threads at once.
     * @param reduction Stops once |b − A x| is below this times |b|.
     * @param maxSteps  Stops here at the latest; the outer iterations do the rest.
     */
    [[nodiscard]] Eigen::VectorXd solve(const Eigen::VectorXd& rhs, double reduction,
                                        int maxSteps) const;

private:
    void precondition(const Eigen::VectorXd& in, Eigen::VectorXd& out) const;
    void multiply(const Eigen::VectorXd& x, Eigen::VectorXd& out) const;

    const Matrix*                                m_matrix;
    Eigen::VectorXd                              m_inverse;  ///< 1 over the diagonal.
    std::optional<Eigen::IncompleteLUT<double>> m_factors;
};
