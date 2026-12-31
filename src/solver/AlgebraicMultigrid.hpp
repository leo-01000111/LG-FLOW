#pragma once

#include <Eigen/Dense>
#include <Eigen/Sparse>
#include <memory>
#include <optional>
#include <vector>

/**
 * @brief Conjugate gradients with an algebraic multigrid preconditioner.
 *
 * For the symmetric positive definite matrices of a pressure correction, on any mesh and in
 * any number of dimensions: only the matrix is used. Smoothed aggregation, Vanek, Mandel and
 * Brezina (1996), Computing 56, 179-196: cells that are strongly coupled are grouped, each
 * group becomes one unknown of the next level, and the interpolation back is smoothed once.
 * One V-cycle with a Gauss-Seidel sweep before and after is the preconditioner. The sweeps
 * treat blocks of rows of a fixed size on their own, to share them between threads.
 *
 * The levels are in single precision, which halves what has to come from memory. The conjugate gradients
 * around them are in double precision, so the solution is as accurate as asked for.
 */
class AlgebraicMultigrid
{
public:
    using Matrix = Eigen::SparseMatrix<double, Eigen::RowMajor>;

    /** @brief Solution and the number of iterations it took. */
    struct Result
    {
        Eigen::VectorXd x;
        int             iterations{0};
    };

    /**
     * @brief Prepares the levels for a matrix.
     *
     * The groups are kept from the call before while the size is the same, so a matrix whose
     * coefficients changed is prepared faster; regroup() drops them.
     * @param matrix Symmetric positive definite, both triangles stored.
     * @throws std::invalid_argument if it is not square, or has a diagonal entry that is not
     *         positive and finite.
     */
    void compute(const Matrix& matrix);

    /**
     * @brief Takes new coefficients but keeps the coarse levels, which is far cheaper.
     *
     * The solution is as accurate as after compute(). It takes more iterations the further the
     * coefficients have moved. Does the same as compute() if the size changed.
     * @throws std::invalid_argument as compute().
     */
    void update(const Matrix& matrix);

    /** @brief Makes the next compute() choose its groups again. */
    void regroup();

    /**
     * @brief Solves A x = b from x = 0.
     * @param rhs           Right-hand side.
     * @param reduction     Stops once |b − A x| is below this times |b|.
     * @param maxIterations Largest number of iterations.
     * @return Nothing if the reduction was not reached.
     * @throws std::logic_error before compute(), std::invalid_argument for a wrong size.
     */
    [[nodiscard]] std::optional<Result> solve(const Eigen::VectorXd& rhs, double reduction,
                                              int maxIterations) const;

    /** @brief Number of levels, the given matrix included. */
    [[nodiscard]] int numLevels() const;

private:
    using Single = Eigen::SparseMatrix<float, Eigen::RowMajor>;
    using Direct = Eigen::SimplicialLDLT<Eigen::SparseMatrix<double>>;

    struct Level
    {
        Single           matrix;
        Eigen::VectorXf  diagonal;
        Single           prolongation;  ///< From the next level; empty on the last.
        Single           restriction;   ///< Its transpose.
        std::vector<int> group;         ///< Unknown of the next level for each row.
        int              numGroups{0};
    };

    /// One V-cycle for A x = b, from x = 0.
    void cycle(std::size_t level, const Eigen::VectorXf& rhs, Eigen::VectorXf& x) const;
    /// The same on the first level for r in double precision, scaled by its norm `size`.
    void precondition(const Eigen::VectorXd& r, double size, Eigen::VectorXd& z) const;

    Matrix                  m_matrix;
    std::vector<Level>      m_levels;
    std::unique_ptr<Direct> m_coarsest;
};
