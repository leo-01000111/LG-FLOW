#include "solver/TransportSolver.hpp"

#include "solver/BlockAlgebra.hpp"
#include "utils/Parallel.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

using BlockAlgebra::dot;
using BlockAlgebra::multiply;
using BlockAlgebra::sumOver;

namespace
{
constexpr double TINY = 1e-300;
}

TransportSolver::TransportSolver(const Matrix& matrix, Preconditioner preconditioner)
    : m_matrix(&matrix)
{
    if (preconditioner == Preconditioner::DIAGONAL)
        m_inverse = matrix.diagonal().cwiseInverse();
    else
        factorize();
}

/// Row by row, Saad (2003), Iterative Methods for Sparse Linear Systems, algorithm 10.4.
void TransportSolver::factorize()
{
    const int     n      = static_cast<int>(m_matrix->rows());
    const auto*   start  = m_matrix->outerIndexPtr();
    const auto*   column = m_matrix->innerIndexPtr();
    const double* value  = m_matrix->valuePtr();
    m_factors.resize(static_cast<std::size_t>(m_matrix->nonZeros()));
    m_diagonal.resize(static_cast<std::size_t>(n));
    m_inverse.resize(n);
    BlockAlgebra::forBlocks(n, [&](int first, int last) {
        std::vector<int> place(static_cast<std::size_t>(last - first), -1);  // in the present row
        const auto       placeOf = [&](int c) -> int& {
            return place[static_cast<std::size_t>(c - first)];
        };
        const auto factor = [&](int k) -> double& {
            return m_factors[static_cast<std::size_t>(k)];
        };
        const auto inBlock = [&](int c) { return c >= first && c < last; };
        for (int i = first; i < last; ++i)
        {
            for (int k = start[i]; k < start[i + 1]; ++k)
            {
                factor(k) = value[k];
                if (inBlock(column[k]))
                    placeOf(column[k]) = k;
            }
            int k = start[i];
            for (; column[k] < i; ++k)
            {
                const int above = column[k];
                if (above < first)
                    continue;
                factor(k) *= m_inverse[above];
                for (int m = m_diagonal[static_cast<std::size_t>(above)] + 1;
                     m < start[above + 1] && column[m] < last; ++m)
                    if (const int here = placeOf(column[m]); here >= 0)
                        factor(here) -= factor(k) * factor(m);
            }
            m_diagonal[static_cast<std::size_t>(i)] = k;
            m_inverse[i]                            = 1.0 / factor(k);
            for (int m = start[i]; m < start[i + 1]; ++m)
                if (inBlock(column[m]))
                    placeOf(column[m]) = -1;
        }
    });
}

void TransportSolver::precondition(const Eigen::VectorXd& in, Eigen::VectorXd& out) const
{
    if (m_factors.empty())
    {
        Parallel::forRange(static_cast<int>(in.size()), [&](int first, int last) {
            const int n = last - first;
            out.segment(first, n) =
                m_inverse.segment(first, n).cwiseProduct(in.segment(first, n));
        });
        return;
    }
    const auto*   start  = m_matrix->outerIndexPtr();
    const auto*   column = m_matrix->innerIndexPtr();
    const double* factor = m_factors.data();
    const int*    middle = m_diagonal.data();
    BlockAlgebra::forBlocks(static_cast<int>(in.size()), [&](int first, int last) {
        for (int i = first; i < last; ++i)
        {
            double sum = in[i];
            for (int k = middle[i] - 1; k >= start[i] && column[k] >= first; --k)
                sum -= factor[k] * out[column[k]];
            out[i] = sum;
        }
        for (int i = last; i-- > first;)
        {
            double sum = out[i];
            for (int k = middle[i] + 1; k < start[i + 1] && column[k] < last; ++k)
                sum -= factor[k] * out[column[k]];
            out[i] = sum * m_inverse[i];
        }
    });
}

Eigen::VectorXd TransportSolver::solve(const Eigen::VectorXd& rhs, double reduction,
                                       int maxSteps) const
{
    const int       n = static_cast<int>(rhs.size());
    Eigen::VectorXd x = Eigen::VectorXd::Zero(n);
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
        multiply(*m_matrix, x, r);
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
        multiply(*m_matrix, y, v);
        const double along = dot(start, v);
        if (along == 0.0)  // breakdown: what there is has to do
            break;
        alpha = rho / along;
        Parallel::forRange(n, [&](int first, int last) {
            for (int i = first; i < last; ++i)
                r[i] -= alpha * v[i];
        });
        precondition(r, z);
        multiply(*m_matrix, z, t);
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
