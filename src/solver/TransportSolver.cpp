#include "solver/TransportSolver.hpp"

#include "utils/Parallel.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

namespace
{
constexpr double TINY = 1e-300;
/// Eigen keeps nearly every entry of the factors by default. Dropping the small ones cut the
/// time of a turbulent 3D run on 42 050 cells to a third.
constexpr double DROP_BELOW = 1e-3;
constexpr int    FILL       = 3;  ///< Entries kept in the factors, over those of the matrix.

constexpr int BLOCK = 4096;

/// Calls body(first, last) for blocks of rows and adds up what each returns, in order.
template <std::size_t Sums, typename Body>
std::array<double, Sums> sumOver(int size, const Body& body)
{
    const int                             blocks = (size + BLOCK - 1) / BLOCK;
    std::vector<std::array<double, Sums>> part(static_cast<std::size_t>(blocks));
    Parallel::run(blocks, [&](int k) {
        part[static_cast<std::size_t>(k)] = body(k * BLOCK, std::min(size, (k + 1) * BLOCK));
    });
    std::array<double, Sums> total{};
    for (const auto& p : part)
        for (std::size_t s = 0; s < Sums; ++s)
            total[s] += p[s];
    return total;
}
}  // namespace

TransportSolver::TransportSolver(const Matrix& matrix, Preconditioner preconditioner)
    : m_matrix(&matrix)
{
    if (preconditioner == Preconditioner::DIAGONAL)
    {
        m_inverse = matrix.diagonal().cwiseInverse();
        return;
    }
    m_factors.emplace();
    m_factors->setDroptol(DROP_BELOW);
    m_factors->setFillfactor(FILL);
    m_factors->compute(matrix);
}

void TransportSolver::precondition(const Eigen::VectorXd& in, Eigen::VectorXd& out) const
{
    if (m_factors)
    {
        out = m_factors->solve(in);
        return;
    }
    Parallel::forRange(static_cast<int>(in.size()), [&](int first, int last) {
        const int n         = last - first;
        out.segment(first, n) = m_inverse.segment(first, n).cwiseProduct(in.segment(first, n));
    });
}

void TransportSolver::multiply(const Eigen::VectorXd& x, Eigen::VectorXd& out) const
{
    const auto*   start  = m_matrix->outerIndexPtr();
    const auto*   column = m_matrix->innerIndexPtr();
    const double* value  = m_matrix->valuePtr();
    Parallel::forRange(static_cast<int>(x.size()), [&](int first, int last) {
        for (int row = first; row < last; ++row)
        {
            double sum = 0.0;
            for (auto k = start[row]; k < start[row + 1]; ++k)
                sum += value[k] * x[column[k]];
            out[row] = sum;
        }
    });
}

Eigen::VectorXd TransportSolver::solve(const Eigen::VectorXd& rhs, double reduction,
                                       int maxSteps) const
{
    const int       n = static_cast<int>(rhs.size());
    Eigen::VectorXd x = Eigen::VectorXd::Zero(n);
    const auto dot = [n](const Eigen::VectorXd& a, const Eigen::VectorXd& b) {
        return sumOver<1>(n, [&](int first, int last) {
            return std::array{a.segment(first, last - first).dot(b.segment(first, last - first))};
        })[0];
    };
    const double size = std::sqrt(dot(rhs, rhs));
    if (size < TINY)
        return x;
    const double target = reduction * size;

    Eigen::VectorXd r = rhs, start = rhs;
    Eigen::VectorXd p = Eigen::VectorXd::Zero(n), v = p;
    Eigen::VectorXd y(n), z(n), t(n);
    double          startNorm = size, rNorm = size;
    double          rho = 1.0, alpha = 0.0, omega = 1.0;
    const auto restart = [&] {
        multiply(x, r);
        r         = rhs - r;
        start     = r;
        rho       = dot(r, r);
        startNorm = rNorm = std::sqrt(rho);
        alpha     = 0.0;
        omega     = 1.0;
    };
    constexpr double EPSILON = std::numeric_limits<double>::epsilon();
    for (int step = 0; step < maxSteps && rNorm > target; ++step)
    {
        const double before = rho;
        rho                 = dot(start, r);
        if (std::abs(rho) < EPSILON * startNorm * rNorm)  // no longer a useful direction
            restart();
        const double beta = rho / before * (alpha / omega);
        Parallel::forRange(n, [&](int first, int last) {
            for (int i = first; i < last; ++i)
                p[i] = r[i] + beta * (p[i] - omega * v[i]);
        });
        precondition(p, y);
        multiply(y, v);
        const double along = dot(start, v);
        if (along == 0.0)  // breakdown: what there is has to do
            break;
        alpha = rho / along;
        Parallel::forRange(n, [&](int first, int last) {
            for (int i = first; i < last; ++i)
                r[i] -= alpha * v[i];
        });
        precondition(r, z);
        multiply(z, t);
        const auto [tt, tr] = sumOver<2>(n, [&](int first, int last) {
            const auto part = t.segment(first, last - first);
            return std::array{part.squaredNorm(), part.dot(r.segment(first, last - first))};
        });
        omega = tt > 0.0 ? tr / tt : 0.0;
        rNorm = std::sqrt(sumOver<1>(n, [&](int first, int last) {
            double sum = 0.0;
            for (int i = first; i < last; ++i)
            {
                x[i] += alpha * y[i] + omega * z[i];
                r[i] -= omega * t[i];
                sum += r[i] * r[i];
            }
            return std::array{sum};
        })[0]);
        if (omega == 0.0)
            break;
    }
    return x;
}
