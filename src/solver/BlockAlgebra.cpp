#include "solver/BlockAlgebra.hpp"

double BlockAlgebra::dot(const Eigen::VectorXd& a, const Eigen::VectorXd& b)
{
    return sumOver<1>(static_cast<int>(a.size()), [&](int first, int last) {
        return std::array{a.segment(first, last - first).dot(b.segment(first, last - first))};
    })[0];
}
