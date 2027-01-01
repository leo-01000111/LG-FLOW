#include "solver/BlockSystem.hpp"

#include "solver/BlockAlgebra.hpp"
#include "utils/Parallel.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <stdexcept>

namespace
{
/// Rows that are factorised together: 16 blocks, for the threads to share, unless they get very short or long.
/// Short blocks slow the convergence. Depends on the mesh alone, so that the threads do not change the result.
int rowsPerBlock(std::size_t rows) { return std::clamp(static_cast<int>(rows / 16) + 1, 512, 8192); }

std::size_t at(int i) { return static_cast<std::size_t>(i); }

template <typename Unknown>
double dot(const std::vector<Unknown>& a, const std::vector<Unknown>& b)
{
    return BlockAlgebra::sumOver<1>(static_cast<int>(a.size()), [&](int first, int last) {
        double sum = 0.0;
        for (int i = first; i < last; ++i)
            sum += a[at(i)].dot(b[at(i)]);
        return std::array{sum};
    })[0];
}

/// Numbers the cells from one end to the other, each after the cells it touches (Cuthill-McKee).
std::vector<int> frontToBack(const std::vector<std::vector<int>>& others)
{
    const int        cells = static_cast<int>(others.size());
    std::vector<int> order, row(others.size(), -1);
    order.reserve(others.size());
    const auto visit = [&](int cell) {
        row[at(cell)] = static_cast<int>(order.size());
        order.push_back(cell);
    };
    for (int first = 0; first < cells; ++first)
    {
        if (row[at(first)] >= 0)
            continue;
        std::size_t next = order.size();
        visit(first);
        for (; next < order.size(); ++next)
        {
            std::vector<int> fresh;
            for (int other : others[at(order[next])])
                if (row[at(other)] < 0)
                    fresh.push_back(other);
            std::ranges::sort(fresh, {}, [&](int c) { return others[at(c)].size(); });
            for (int other : fresh)
                visit(other);
        }
    }
    return row;
}
}  // namespace

template <int Size>
BlockSystemIn<Size>::BlockSystemIn(int cells, std::span<const std::array<int, 2>> links)
{
    std::vector<std::vector<int>> others(at(cells));
    for (const auto& [owner, neighbour] : links)
    {
        if (owner < 0 || owner >= cells || neighbour >= cells)
            throw std::invalid_argument("BlockSystem: a face belongs to a cell that does not exist");
        if (neighbour < 0)
            continue;
        others[at(owner)].push_back(neighbour);
        others[at(neighbour)].push_back(owner);
    }
    m_row = frontToBack(others);

    std::vector<std::vector<int>> columns(at(cells));
    for (int c = 0; c < cells; ++c)
    {
        std::vector<int>& row = columns[at(m_row[at(c)])];
        row.push_back(m_row[at(c)]);
        for (int other : others[at(c)])
            row.push_back(m_row[at(other)]);
        std::ranges::sort(row);
        row.erase(std::unique(row.begin(), row.end()), row.end());
    }
    m_start.assign(1, 0);
    for (int r = 0; r < cells; ++r)
    {
        const std::vector<int>& row = columns[at(r)];
        m_diagonal.push_back(m_start.back()
                             + static_cast<int>(std::ranges::lower_bound(row, r) - row.begin()));
        m_column.insert(m_column.end(), row.begin(), row.end());
        m_start.push_back(static_cast<int>(m_column.size()));
    }
    const auto place = [&](int row, int column) {
        const auto first = m_column.begin() + m_start[at(row)];
        const auto last  = m_column.begin() + m_start[at(row) + 1];
        return static_cast<int>(std::lower_bound(first, last, column) - m_column.begin());
    };
    for (const auto& [owner, neighbour] : links)
    {
        const bool inside = neighbour >= 0;
        m_upper.push_back(inside ? place(m_row[at(owner)], m_row[at(neighbour)]) : -1);
        m_lower.push_back(inside ? place(m_row[at(neighbour)], m_row[at(owner)]) : -1);
    }
    m_value.assign(m_column.size(), Block::Zero());
}

template <int Size>
void BlockSystemIn<Size>::clear() { std::ranges::fill(m_value, Block::Zero()); }

template <int Size>
auto BlockSystemIn<Size>::diagonal(int cell) -> Block& { return m_value[at(m_diagonal[at(m_row[at(cell)])])]; }
template <int Size>
auto BlockSystemIn<Size>::ofNeighbour(int face) -> Block& { return m_value[at(m_upper[at(face)])]; }
template <int Size>
auto BlockSystemIn<Size>::ofOwner(int face) -> Block& { return m_value[at(m_lower[at(face)])]; }

template <int Size>
void BlockSystemIn<Size>::factorise()
{
    m_factor.resize(m_value.size());
    const auto factoriseRow = [&](int r, int first) {
        const int end = m_start[at(r) + 1];
        std::copy(m_value.begin() + m_start[at(r)], m_value.begin() + end, m_factor.begin() + m_start[at(r)]);
        for (int k = m_start[at(r)]; k < m_diagonal[at(r)]; ++k)
        {
            const int   pivot = m_column[at(k)];
            if (pivot < first)
                continue;
            const Block share = m_factor[at(k)] * m_factor[at(m_diagonal[at(pivot)])];
            m_factor[at(k)]   = share;
            // Both rows are sorted, so one pass finds the blocks they share.
            int mine = k + 1;
            for (int j = m_diagonal[at(pivot)] + 1; j < m_start[at(pivot) + 1]; ++j)
            {
                while (mine < end && m_column[at(mine)] < m_column[at(j)])
                    ++mine;
                if (mine < end && m_column[at(mine)] == m_column[at(j)])
                    m_factor[at(mine)] -= share * m_factor[at(j)];
            }
        }
        const Block inverse = m_factor[at(m_diagonal[at(r)])].inverse();
        m_factor[at(m_diagonal[at(r)])] = inverse;
    };
    BlockAlgebra::forBlocks(static_cast<int>(m_diagonal.size()), [&](int first, int last) {
        for (int r = first; r < last; ++r)
            factoriseRow(r, first);
    }, rowsPerBlock(m_diagonal.size()));
}

template <int Size>
void BlockSystemIn<Size>::precondition(std::span<const Unknown> in, std::vector<Unknown>& out) const
{
    BlockAlgebra::forBlocks(static_cast<int>(m_diagonal.size()), [&](int from, int to) {
        for (int r = from; r < to; ++r)
        {
            Unknown sum = in[at(r)];
            for (int k = m_start[at(r)]; k < m_diagonal[at(r)]; ++k)
                if (const int column = m_column[at(k)]; column >= from)
                    sum -= m_factor[at(k)] * out[at(column)];
            out[at(r)] = sum;
        }
        for (int r = to - 1; r >= from; --r)
        {
            Unknown sum = out[at(r)];
            for (int k = m_diagonal[at(r)] + 1; k < m_start[at(r) + 1] && m_column[at(k)] < to; ++k)
                sum -= m_factor[at(k)] * out[at(m_column[at(k)])];
            out[at(r)] = m_factor[at(m_diagonal[at(r)])] * sum;
        }
    }, rowsPerBlock(m_diagonal.size()));
}

template <int Size>
void BlockSystemIn<Size>::multiply(std::span<const Unknown> in, std::vector<Unknown>& out) const
{
    Parallel::forRange(static_cast<int>(m_diagonal.size()), [&](int first, int last) {
        for (int r = first; r < last; ++r)
        {
            Unknown sum = Unknown::Zero();
            for (int k = m_start[at(r)]; k < m_start[at(r) + 1]; ++k)
                sum += m_value[at(k)] * in[at(m_column[at(k)])];
            out[at(r)] = sum;
        }
    });
}

template <int Size>
auto BlockSystemIn<Size>::solve(std::span<const Unknown> rhs, double reduction, int maxSteps)
    -> std::vector<Unknown>
{
    factorise();
    const std::size_t    size = rhs.size();
    std::vector<Unknown> x(size, Unknown::Zero()), r(size), p(size, Unknown::Zero()), v = p, s = p,
                         t = p, pHat = p, sHat = p;
    for (std::size_t c = 0; c < size; ++c)
        r[at(m_row[c])] = rhs[c];
    const auto each = [&](const auto& change) {
        Parallel::forRange(static_cast<int>(size), [&](int first, int last) {
            for (int i = first; i < last; ++i)
                change(at(i));
        });
    };
    const std::vector<Unknown> shadow = r;
    const double target = reduction * std::sqrt(dot(r, r));
    double       rho = 1.0, alpha = 1.0, omega = 1.0;
    for (int step = 0; step < maxSteps && std::sqrt(dot(r, r)) > target; ++step)
    {
        const double next = dot(shadow, r);
        const double beta = next / rho * (alpha / omega);
        rho               = next;
        each([&](std::size_t i) { p[i] = r[i] + beta * (p[i] - omega * v[i]); });
        precondition(p, pHat);
        multiply(pHat, v);
        alpha = rho / dot(shadow, v);
        if (!std::isfinite(alpha))
            break;
        each([&](std::size_t i) { s[i] = r[i] - alpha * v[i]; });
        precondition(s, sHat);
        multiply(sHat, t);
        const double length = dot(t, t);
        omega               = length > 0.0 ? dot(t, s) / length : 0.0;
        each([&](std::size_t i) {
            x[i] += alpha * pHat[i] + omega * sHat[i];
            r[i] = s[i] - omega * t[i];
        });
        if (!(std::abs(omega) > 0.0) || !(std::abs(rho) > 0.0))
            break;
    }
    std::vector<Unknown> result(size);
    for (std::size_t c = 0; c < size; ++c)
        result[c] = x[at(m_row[c])];
    return result;
}

template class BlockSystemIn<4>;
template class BlockSystemIn<5>;
