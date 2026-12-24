#include "core/ConsoleCommand.hpp"
#include "core/EditHistory.hpp"
#include "core/LogTap.hpp"
#include "utils/Logger.hpp"

#include <gtest/gtest.h>

using Kind = ConsoleRequest::Kind;

TEST(Console, ParseConsoleLine_Settings_GiveKeyAndValue)
{
    const ConsoleRequest set = parseConsoleLine("  solver.nu=0.002 ");
    EXPECT_EQ(set.kind, Kind::SET);
    EXPECT_EQ(set.key, "solver.nu");
    EXPECT_EQ(set.value, "0.002");
    EXPECT_EQ(parseConsoleLine("bc.top.value = 2").key, "bc.top.value_x");
    EXPECT_EQ(parseConsoleLine("bc.top.type = parabolic inlet").value, "PARABOLIC_INLET");
    EXPECT_EQ(parseConsoleLine("solver.nu").kind, Kind::SHOW);
    EXPECT_EQ(parseConsoleLine("RUN").kind, Kind::RUN);
    EXPECT_EQ(parseConsoleLine("help").kind, Kind::HELP);
}

TEST(Console, ParseConsoleLine_WrongInput_IsExplained)
{
    for (const auto& [line, message] :
         {std::pair{"solver.nuu = 1", "No setting called solver.nuu."},
          std::pair{"go", "Type a key and a value, or a command. Type help for the list."},
          std::pair{"solver.nu =", "Give a value after the equals sign."},
          std::pair{"=re = 5", "Reynolds number is worked out and cannot be set."}})
    {
        const ConsoleRequest request = parseConsoleLine(line);
        EXPECT_EQ(request.kind, Kind::ERROR) << line;
        EXPECT_EQ(request.message, message) << line;
    }
}

TEST(EditHistory, Record_SameKeyUntilSealed_MergesIntoOneStep)
{
    EditHistory history;
    (void)history.record("a", "1", "12");
    (void)history.record("a", "12", "128");
    const auto sealed = history.seal();
    ASSERT_TRUE(sealed.has_value());
    EXPECT_EQ(sealed->before, "1");
    EXPECT_EQ(sealed->after, "128");
    EXPECT_FALSE(history.seal().has_value());

    (void)history.record("a", "128", "64");  // a new step after the seal
    EXPECT_EQ(history.undo()->before, "128");
    EXPECT_EQ(history.undo()->before, "1");
    EXPECT_FALSE(history.canUndo());
    EXPECT_EQ(history.redo()->after, "128");
    (void)history.record("b", "0", "1");
    EXPECT_FALSE(history.canRedo());
}

TEST(EditHistory, Record_BackToTheStart_LeavesNoStep)
{
    EditHistory history;
    (void)history.record("a", "1", "2");
    (void)history.record("a", "2", "1");
    EXPECT_FALSE(history.canUndo());
}

TEST(LogTap, Take_AfterAWarning_ReturnsItsText)
{
    LogTap tap;
    Logger::get().info("not kept");
    Logger::get().warn("the step was shortened");
    const auto warnings = tap.take();
    ASSERT_EQ(warnings.size(), 1u);
    EXPECT_EQ(warnings[0], "the step was shortened");
    EXPECT_TRUE(tap.take().empty());
}
