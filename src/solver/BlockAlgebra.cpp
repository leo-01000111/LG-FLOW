#include "solver/BlockAlgebra.hpp"

double BlockAlgebra::dot(const Eigen::VectorXd& a, const Eigen::VectorXd& b)
{
    return sumOver<1>(static_cast<int>(a.size()), [&](int first, int last) {
        return std::array{a.segment(first, last - first).dot(b.segment(first, last - first))};
    })[0];
}

void BlockAlgebra::multiply(const Matrix& a, const Eigen::VectorXd& x, Eigen::VectorXd& out)
{
    out.resize(a.rows());
    const auto*   start  = a.outerIndexPtr();
    const auto*   column = a.innerIndexPtr();
    const double* value  = a.valuePtr();
    Parallel::forRange(static_cast<int>(a.rows()), [&](int first, int last) {
        for (int row = first; row < last; ++row)
        {
            double sum = 0.0;
            for (auto k = start[row]; k < start[row + 1]; ++k)
                sum += value[k] * x[column[k]];
            out[row] = sum;
        }
    });
}
