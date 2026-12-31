#include "solver/AlgebraicMultigrid.hpp"

#include "solver/BlockAlgebra.hpp"
#include "utils/Parallel.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace
{
using Matrix = AlgebraicMultigrid::Matrix;
using Single = Eigen::SparseMatrix<float, Eigen::RowMajor>;

/// A matrix this small is solved directly.
constexpr int COARSEST_SIZE = 200;

/// Levels stop when a new one has more than this share of the unknowns.
constexpr double SLOWEST_COARSENING = 0.8;

/// |a_ij| > STRONG 2^-level sqrt(a_ii a_jj) is a strong coupling, Vanek et al. (1996) sec. 5.1.
constexpr double STRONG = 0.08;

Eigen::VectorXd positiveDiagonal(const Matrix& a)
{
    Eigen::VectorXd d = a.diagonal();
    for (const double value : d)
        if (!(value > 0.0) || !std::isfinite(value))
            throw std::invalid_argument(
                "AlgebraicMultigrid: the diagonal must be positive and finite");
    return d;
}

/// The matrix without weak couplings, which are added to the diagonal to keep the row sums.
Matrix strongPart(const Matrix& a, const Eigen::VectorXd& d, std::size_t level)
{
    const double                        limit = STRONG * std::pow(0.5, level);
    std::vector<Eigen::Triplet<double>> kept;
    kept.reserve(static_cast<std::size_t>(a.nonZeros()));
    for (int i = 0; i < a.rows(); ++i)
    {
        double diagonal = d[i];
        for (Matrix::InnerIterator it(a, i); it; ++it)
        {
            const int j = static_cast<int>(it.col());
            if (j == i)
                continue;
            if (std::abs(it.value()) > limit * std::sqrt(d[i] * d[j]))
                kept.emplace_back(i, j, it.value());
            else
                diagonal += it.value();
        }
        // A row whose couplings are all weak would end up with nothing.
        kept.emplace_back(i, i, diagonal > 0.0 ? diagonal : d[i]);
    }
    Matrix strong(a.rows(), a.cols());
    strong.setFromTriplets(kept.begin(), kept.end());
    return strong;
}

/// Groups each unknown with its strong neighbours, Vanek et al. (1996) algorithm 5.1.
std::pair<std::vector<int>, int> makeGroups(const Matrix& strong)
{
    const int        n = static_cast<int>(strong.rows());
    std::vector<int> group(static_cast<std::size_t>(n), -1);
    const auto       of     = [&](Eigen::Index i) -> int& { return group[static_cast<std::size_t>(i)]; };
    int              groups = 0;

    // Whole neighbourhoods that are still free.
    for (int i = 0; i < n; ++i)
    {
        bool free = true;
        for (Matrix::InnerIterator it(strong, i); it && free; ++it)
            free = of(it.col()) < 0;
        if (!free)
            continue;
        for (Matrix::InnerIterator it(strong, i); it; ++it)
            of(it.col()) = groups;
        ++groups;
    }
    // Others join the group they are coupled to most, among those of the first pass.
    const std::vector<int> first = group;
    for (int i = 0; i < n; ++i)
    {
        if (of(i) >= 0)
            continue;
        double most = 0.0;
        for (Matrix::InnerIterator it(strong, i); it; ++it)
        {
            const int candidate = first[static_cast<std::size_t>(it.col())];
            if (candidate >= 0 && std::abs(it.value()) > most)
            {
                most  = std::abs(it.value());
                of(i) = candidate;
            }
        }
    }
    // What is left forms groups of its own.
    for (int i = 0; i < n; ++i)
    {
        if (of(i) >= 0)
            continue;
        for (Matrix::InnerIterator it(strong, i); it; ++it)
            if (of(it.col()) < 0)
                of(it.col()) = groups;
        ++groups;
    }
    return {std::move(group), groups};
}

/// Interpolation (I − ω D⁻¹ A) T, with T constant on each group and ω = 4/(3 ρ(D⁻¹ A)).
Matrix smoothedInterpolation(const Matrix& strong, const std::vector<int>& group, int numGroups)
{
    double radius = 0.0;  // Gershgorin's bound
    for (int i = 0; i < strong.rows(); ++i)
    {
        double sum = 0.0, diagonal = 1.0;
        for (Matrix::InnerIterator it(strong, i); it; ++it)
        {
            sum += std::abs(it.value());
            if (it.col() == i)
                diagonal = it.value();
        }
        radius = std::max(radius, sum / diagonal);
    }
    const double omega = 4.0 / (3.0 * radius);

    std::vector<Eigen::Triplet<double>> entries;
    entries.reserve(static_cast<std::size_t>(strong.nonZeros() + strong.rows()));
    for (int i = 0; i < strong.rows(); ++i)
    {
        const double diagonal = strong.coeff(i, i);
        entries.emplace_back(i, group[static_cast<std::size_t>(i)], 1.0);
        for (Matrix::InnerIterator it(strong, i); it; ++it)
            entries.emplace_back(i, group[static_cast<std::size_t>(it.col())],
                                 -omega * it.value() / diagonal);
    }
    Matrix p(strong.rows(), numGroups);
    p.setFromTriplets(entries.begin(), entries.end());
    return p;
}

/// A Gauss-Seidel sweep from x = 0, within each block of rows.
void sweepForward(const Single& a, const Eigen::VectorXf& d, const Eigen::VectorXf& rhs,
                  Eigen::VectorXf& x)
{
    x.resize(rhs.size());
    BlockAlgebra::forBlocks(static_cast<int>(rhs.size()), [&](int first, int last) {
        for (int i = first; i < last; ++i)
        {
            float r = rhs[i];
            for (Single::InnerIterator it(a, i); it && it.col() < i; ++it)
                if (it.col() >= first)
                    r -= it.value() * x[it.col()];
            x[i] = r / d[i];
        }
    });
}

/// The same in the opposite order, which keeps the preconditioner symmetric. Other blocks
/// count with the values from before the sweep.
void sweepBackward(const Single& a, const Eigen::VectorXf& d, const Eigen::VectorXf& rhs,
                   Eigen::VectorXf& x)
{
    const Eigen::VectorXf before = x;
    BlockAlgebra::forBlocks(static_cast<int>(rhs.size()), [&](int first, int last) {
        for (int i = last; i-- > first;)
        {
            float r = rhs[i];
            for (Single::InnerIterator it(a, i); it; ++it)
                r -= it.value()
                     * (it.col() >= first && it.col() < last ? x[it.col()] : before[it.col()]);
            x[i] += r / d[i];
        }
    });
}
}  // namespace

void AlgebraicMultigrid::regroup() { m_levels.clear(); }

int AlgebraicMultigrid::numLevels() const { return static_cast<int>(m_levels.size()); }

void AlgebraicMultigrid::compute(const Matrix& matrix)
{
    if (matrix.rows() != matrix.cols() || matrix.rows() == 0)
        throw std::invalid_argument("AlgebraicMultigrid: the matrix must be square");

    const bool keep = !m_levels.empty() && m_matrix.rows() == matrix.rows();
    if (!keep)
        m_levels.assign(1, Level{});
    m_matrix = matrix;
    m_matrix.makeCompressed();
    Matrix here = m_matrix;  // of the level at hand
    for (std::size_t l = 0;; ++l)
    {
        const Eigen::VectorXd diagonal = positiveDiagonal(here);
        m_levels[l].matrix             = here.cast<float>();
        m_levels[l].diagonal           = diagonal.cast<float>();
        if (keep ? l + 1 == m_levels.size() : here.rows() <= COARSEST_SIZE)
            break;
        const Matrix strong = strongPart(here, diagonal, l);
        if (!keep)
        {
            auto [group, count] = makeGroups(strong);
            if (count > SLOWEST_COARSENING * static_cast<double>(strong.rows()))
                break;
            m_levels[l].group     = std::move(group);
            m_levels[l].numGroups = count;
            m_levels.emplace_back();
        }
        Level&       fine         = m_levels[l];
        const Matrix prolongation = smoothedInterpolation(strong, fine.group, fine.numGroups);
        const Matrix restriction  = prolongation.transpose();
        const Matrix product      = here * prolongation;
        here                      = restriction * product;
        fine.prolongation         = prolongation.cast<float>();
        fine.restriction          = restriction.cast<float>();
    }
    m_coarsest = std::make_unique<Direct>(Eigen::SparseMatrix<double>(here));
    if (m_coarsest->info() != Eigen::Success)
        throw std::invalid_argument("AlgebraicMultigrid: the matrix is singular");
}

void AlgebraicMultigrid::update(const Matrix& matrix)
{
    // With a single level that level is factorised, so there is nothing to keep.
    if (m_levels.size() < 2 || matrix.rows() != matrix.cols() || m_matrix.rows() != matrix.rows())
    {
        compute(matrix);
        return;
    }
    m_matrix = matrix;
    m_matrix.makeCompressed();
    m_levels.front().matrix   = m_matrix.cast<float>();
    m_levels.front().diagonal = positiveDiagonal(m_matrix).cast<float>();
}

void AlgebraicMultigrid::cycle(std::size_t level, const Eigen::VectorXf& rhs,
                               Eigen::VectorXf& x) const
{
    const Level& here = m_levels[level];
    if (level + 1 == m_levels.size())
    {
        x = m_coarsest->solve(rhs.cast<double>()).cast<float>();
        return;
    }
    sweepForward(here.matrix, here.diagonal, rhs, x);
    Eigen::VectorXf fine, coarse, step;
    BlockAlgebra::multiply(here.matrix, x, fine);
    fine = rhs - fine;
    BlockAlgebra::multiply(here.restriction, fine, coarse);
    cycle(level + 1, coarse, step);
    BlockAlgebra::multiply(here.prolongation, step, fine);
    x += fine;
    sweepBackward(here.matrix, here.diagonal, rhs, x);
}

void AlgebraicMultigrid::precondition(const Eigen::VectorXd& r, double size, Eigen::VectorXd& z) const
{
    const int       n = static_cast<int>(r.size());
    Eigen::VectorXf rhs(n), x;
    z.resize(n);
    Parallel::forRange(n, [&](int first, int last) {
        for (int i = first; i < last; ++i)
            rhs[i] = static_cast<float>(r[i] / size);
    });
    cycle(0, rhs, x);
    Parallel::forRange(n, [&](int first, int last) {
        for (int i = first; i < last; ++i)
            z[i] = size * static_cast<double>(x[i]);
    });
}

std::optional<AlgebraicMultigrid::Result>
AlgebraicMultigrid::solve(const Eigen::VectorXd& rhs, double reduction, int maxIterations) const
{
    if (!m_coarsest)
        throw std::logic_error("AlgebraicMultigrid: compute() must come before solve()");
    const Matrix& a = m_matrix;
    if (rhs.size() != a.rows())
        throw std::invalid_argument("AlgebraicMultigrid: the right-hand side has a wrong size");

    Result          result{Eigen::VectorXd::Zero(rhs.size()), 0};
    Eigen::VectorXd r      = rhs;
    const double    start  = rhs.norm();
    const double    target = reduction * start;
    if (start <= target)
        return result;
    const int       n = static_cast<int>(rhs.size());
    Eigen::VectorXd z, ap;
    precondition(r, start, z);
    Eigen::VectorXd p  = z;
    double          rz = BlockAlgebra::dot(r, z);
    for (int k = 1; k <= maxIterations; ++k)
    {
        BlockAlgebra::multiply(a, p, ap);
        const double alpha = rz / BlockAlgebra::dot(p, ap);
        const double size  = std::sqrt(BlockAlgebra::sumOver<1>(n, [&](int first, int last) {
            double sum = 0.0;
            for (int i = first; i < last; ++i)
            {
                result.x[i] += alpha * p[i];
                r[i] -= alpha * ap[i];
                sum += r[i] * r[i];
            }
            return std::array{sum};
        })[0]);
        if (!std::isfinite(size))
            return std::nullopt;
        if (size <= target)
        {
            result.iterations = k;
            return result;
        }
        precondition(r, size, z);
        const double next = BlockAlgebra::dot(r, z);
        const double beta = next / rz;
        Parallel::forRange(n, [&](int first, int last) {
            for (int i = first; i < last; ++i)
                p[i] = z[i] + beta * p[i];
        });
        rz = next;
    }
    return std::nullopt;
}
