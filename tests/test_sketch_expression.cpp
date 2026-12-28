#include "sketch/Expression.hpp"

#include <gtest/gtest.h>

#include <stdexcept>
#include <string>

namespace
{
double value(const std::string& text)
{
    return evaluate(text, [](const std::string& name) {
        if (name == "width")
            return 4.0;
        throw std::invalid_argument("no name " + name);
    });
}
}  // namespace

TEST(Expression, Evaluate_Arithmetic_FollowsTheUsualOrder)
{
    EXPECT_NEAR(value("1 + 2 * 3"), 7.0, 1e-12);
    EXPECT_NEAR(value("(1 + 2) * 3 - 4 / 8"), 8.5, 1e-12);
    EXPECT_NEAR(value("-2^2"), -4.0, 1e-12);
    EXPECT_NEAR(value("2^3^2"), 512.0, 1e-9);
    EXPECT_NEAR(value("10 - 4 - 3"), 3.0, 1e-12);
    EXPECT_NEAR(value("1.5e-3"), 1.5e-3, 1e-15);
}

TEST(Expression, Evaluate_NamesAndFunctions_UsesDegrees)
{
    EXPECT_NEAR(value("width / 2 + sqrt(width)"), 4.0, 1e-12);
    EXPECT_NEAR(value("sin(30) + cos(60) + tan(45)"), 2.0, 1e-12);
    EXPECT_NEAR(value("abs(-pi)"), 3.14159265358979, 1e-12);
}

TEST(Expression, Evaluate_Mistakes_Throws)
{
    for (const char* text : {"", "1 +", "(1", "1 2", "height", "log(2)", "1 / 0", "sqrt(-1)", "*2"})
        EXPECT_THROW((void)value(text), std::invalid_argument) << text;
    EXPECT_THROW((void)value(std::string(100000, '(')), std::invalid_argument);
    EXPECT_THROW((void)value(std::string(100000, '-') + "1"), std::invalid_argument);
}

TEST(Expression, LeadingNumber_AllForms_TakesTheWholeNumber)
{
    std::size_t length = 0;
    EXPECT_NEAR(leadingNumber("12.5e-1x", length), 1.25, 1e-15);
    EXPECT_EQ(length, 7U);
    EXPECT_NEAR(leadingNumber(".5", length), 0.5, 1e-15);
    EXPECT_EQ(length, 2U);
    EXPECT_NEAR(leadingNumber("3.", length), 3.0, 1e-15);
    EXPECT_EQ(length, 2U);
    EXPECT_NEAR(leadingNumber("2em", length), 2.0, 1e-15);
    EXPECT_EQ(length, 1U);
    for (const char* text : {"", ".", "e5", "-1"})
    {
        EXPECT_NEAR(leadingNumber(text, length), 0.0, 1e-15);
        EXPECT_EQ(length, 0U) << text;
    }
}

TEST(Expression, Renamed_WholeNamesOnly_LeavesTheRest)
{
    EXPECT_EQ(renamed("2*d1 + d10 - 1e5 + d1", "d1", "inlet"), "2*inlet + d10 - 1e5 + inlet");
    EXPECT_EQ(renamed("1e5", "e5", "x"), "1e5");
    EXPECT_TRUE(isName("blade_in"));
    EXPECT_FALSE(isName("2d"));
    EXPECT_FALSE(isName("a b"));
}
