#include "utils/Logger.hpp"
#include "validate/SelfCheck.hpp"

#include <gtest/gtest.h>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>

TEST(SelfCheck, Run_ValuesInBand_ReturnsZero)
{
    const SelfCheck check({{"ok", 0.0, 1.0, [] { return 0.5; }}});
    std::ostringstream out;

    EXPECT_EQ(check.run(out), 0);
    EXPECT_NE(out.str().find("PASS"), std::string::npos);
    EXPECT_NE(out.str().find("0 of 1 checks failed"), std::string::npos);
}

TEST(SelfCheck, Run_FailingChecks_AreCounted)
{
    const SelfCheck check({
        {"below", 1.0, 2.0, [] { return 0.5; }},
        {"above", 1.0, 2.0, [] { return 2.5; }},
        {"nan", 0.0, 1.0, [] { return std::numeric_limits<double>::quiet_NaN(); }},
        {"throws", 0.0, 1.0, []() -> double { throw std::runtime_error("boom"); }},
        {"ok", 1.0, 2.0, [] { return 1.5; }},
    });
    std::ostringstream out;

    EXPECT_EQ(check.run(out), 4);
    EXPECT_NE(out.str().find("(boom)"), std::string::npos);
    EXPECT_NE(out.str().find("4 of 5 checks failed"), std::string::npos);
}

TEST(SelfCheck, Run_AnyOutcome_RestoresLogLevel)
{
    Logger::get().setLevel(LogLevel::WARN);
    LogLevel during = LogLevel::DEBUG;
    const SelfCheck check({{"level", 0.0, 1.0, [&during] {
        during = Logger::get().level();
        return 0.0;
    }}});
    std::ostringstream out;

    EXPECT_EQ(check.run(out), 0);
    EXPECT_EQ(during, LogLevel::ERROR);
    EXPECT_EQ(Logger::get().level(), LogLevel::WARN);
    Logger::get().setLevel(LogLevel::INFO);
}

TEST(SelfCheck, Standard_CurrentSolver_PassesEveryCheck)
{
    std::ostringstream out;

    EXPECT_EQ(SelfCheck::standard().run(out), 0) << out.str();
}
