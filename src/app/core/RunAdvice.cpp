#include "core/RunAdvice.hpp"

#include <algorithm>
#include <cmath>

namespace
{
constexpr std::size_t LOOKED_AT = 200;  ///< Steps at the end.
constexpr std::size_t FEWEST    = 100;  ///< Shorter runs say nothing yet.
constexpr double      FALL      = 0.1;  ///< Powers of ten in those steps that count as falling.
constexpr double      SWING     = 0.3;  ///< Powers of ten between high and low that count as up and down.
constexpr double      LOST_MASS = 0.01;  ///< Of the mass that flows in.
}  // namespace

QString adviceForUnsettled(const std::vector<std::array<double, 3>>& residuals, const FlowSnapshot& result,
                           bool upwind)
{
    if (result.time || residuals.size() < FEWEST)
        return {};
    std::vector<double> powers;
    for (std::size_t k = residuals.size() - std::min(LOOKED_AT, residuals.size()); k < residuals.size(); ++k)
        powers.push_back(std::log10(std::max(residuals[k][0], 1e-300)));
    const auto half = static_cast<std::ptrdiff_t>(powers.size() / 2);
    const auto mean = [](auto from, auto to) {
        double sum = 0.0;
        for (auto p = from; p != to; ++p)
            sum += *p;
        return sum / static_cast<double>(to - from);
    };
    // The means of the halves lie half the steps apart.
    const double fall      = 2.0 * (mean(powers.begin(), powers.begin() + half) - mean(powers.begin() + half, powers.end()));
    const auto [low, high] = std::minmax_element(powers.begin(), powers.end());

    QString text = "This result has not settled. ";
    if (fall > FALL)
        text += "It still gets better with every step, so press Continue.";
    else
    {
        text += *high - *low > SWING ? "The residual goes up and down, as in a flow that changes in time. Try a "
                                       "Time-accurate run"
                                     : "The residual has stopped falling. Try smaller cells";
        text += !result.mach.empty() || (result.volume && !result.volume->mach.empty())
                    ? (upwind ? ", or a lower Courant number." : ", or the Upwind scheme if there is a shock.")
                    : (upwind ? "." : ", or the Upwind scheme.");
    }

    double in = 0.0, sum = 0.0;
    for (const auto& [side, flow] : result.inflow)
    {
        in += std::max(0.0, flow);
        sum += flow;
    }
    if (result.massFlow && in > 0.0 && std::abs(sum) > LOST_MASS * in)
        text += QString(" %1 % more gas flows %2, so do not trust the numbers yet.")
                    .arg(100.0 * std::abs(sum) / in, 0, 'g', 2)
                    .arg(sum > 0.0 ? "in than out" : "out than in");
    return text;
}
