#include "core/RunAdvice.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <functional>

namespace
{
std::vector<std::array<double, 3>> history(int steps, const std::function<double(int)>& power)
{
    std::vector<std::array<double, 3>> residuals;
    for (int k = 0; k < steps; ++k)
        residuals.push_back({std::pow(10.0, power(k)), 1.0, 1.0});
    return residuals;
}
}  // namespace

TEST(RunAdvice, AdviceForUnsettled_ShapesOfTheResidual_AreToldApart)
{
    const FlowSnapshot result;
    const auto         falls = history(500, [](int k) { return -0.005 * k; });
    const auto         swings = history(500, [](int k) { return -2.0 + 0.5 * std::sin(0.3 * k); });
    const auto         flat   = history(500, [](int) { return -3.0; });
    EXPECT_TRUE(adviceForUnsettled(falls, result, false).contains("Continue"));
    EXPECT_TRUE(adviceForUnsettled(swings, result, false).contains("up and down"));
    EXPECT_TRUE(adviceForUnsettled(flat, result, false).contains("stopped falling"));
    EXPECT_TRUE(adviceForUnsettled(flat, result, false).contains("Upwind"));
    EXPECT_FALSE(adviceForUnsettled(flat, result, true).contains("Upwind"));
}

TEST(RunAdvice, AdviceForUnsettled_ShortRunOrRunInTime_SaysNothing)
{
    FlowSnapshot result;
    EXPECT_TRUE(adviceForUnsettled(history(20, [](int) { return 0.0; }), result, false).isEmpty());
    result.time = 1.0;
    EXPECT_TRUE(adviceForUnsettled(history(500, [](int) { return 0.0; }), result, false).isEmpty());
}

TEST(RunAdvice, AdviceForUnsettled_GasThatGetsLost_IsSaid)
{
    FlowSnapshot result;
    result.massFlow  = true;
    result.mach      = {0.5};
    result.inflow    = {{"left", 10.0}, {"right", -9.5}};
    const auto flat  = history(500, [](int) { return -3.0; });
    EXPECT_TRUE(adviceForUnsettled(flat, result, false).contains("5 % more gas flows in than out"));
    result.inflow[1].second = -9.99;
    EXPECT_FALSE(adviceForUnsettled(flat, result, false).contains("more gas"));
}
