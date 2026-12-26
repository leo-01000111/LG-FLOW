#include "core/RunReport.hpp"

#include <gtest/gtest.h>

#include <algorithm>

namespace
{
QString factNamed(const RunRecord& run, const QString& name)
{
    for (const auto& [key, value] : reportFacts(run))
        if (key == name)
            return value;
    return {};
}
}  // namespace

TEST(RunReport, ReportPage_TextsWithMarkup_AreEscaped)
{
    RunReport report;
    report.caseName = "<b>Box</b> & lid";
    report.version  = "1.2.3";
    report.when     = QDateTime(QDate(2026, 12, 26), QTime(9, 5));
    report.state    = "Converged";
    report.settings = "case.title = <script>alert(1)</script>";
    report.forces   = {{"Wall", "Force x"}, {"a<b", "1"}};
    const QString page = reportPage(report);
    EXPECT_TRUE(page.contains("&lt;b&gt;Box&lt;/b&gt; &amp; lid"));
    EXPECT_FALSE(page.contains("<script"));
    EXPECT_TRUE(page.contains("a&lt;b"));
    EXPECT_TRUE(page.contains("LG-Flow 1.2.3, 26 December 2026, 09:05"));
    EXPECT_FALSE(page.contains("did not converge"));
}

TEST(RunReport, ReportPage_Stopped_Warns)
{
    RunReport report;
    report.state = "Stopped";
    EXPECT_TRUE(reportPage(report).contains("did not converge"));
    EXPECT_FALSE(reportPage(report).contains("Forces on the walls"));  // there are none
}

TEST(RunReport, ReportPage_Picture_IsInsideThePage)
{
    QImage image(40, 20, QImage::Format_RGB32);
    image.fill(Qt::red);
    image.setDevicePixelRatio(2.0);
    RunReport report;
    report.pictures = {{"Speed", image}, {"Empty", QImage()}};
    const QString page = reportPage(report);
    EXPECT_EQ(page.count("<img"), 1);
    EXPECT_TRUE(page.contains("width=\"20\" height=\"10\""));
    EXPECT_TRUE(page.contains("data:image/png;base64,iVBOR"));
    EXPECT_FALSE(page.contains("Empty"));
}

TEST(RunReport, ReportFacts_TurbulentRun_HasWhatApplies)
{
    auto snapshot   = std::make_shared<FlowSnapshot>();
    snapshot->speed = 2.0;
    snapshot->size  = 0.5;
    snapshot->nu    = 1e-3;
    snapshot->yPlus = 0.8;
    RunRecord run;
    run.mesh         = "8 × 8";
    run.steps        = 12;
    run.milliseconds = 125000;
    run.snapshot     = snapshot;
    EXPECT_EQ(factNamed(run, "Mesh"), "8 × 8 cells");
    EXPECT_EQ(factNamed(run, "Reynolds number"), "1,000, with 2 m/s and 0.5 m");
    EXPECT_EQ(factNamed(run, "Largest y+ at the walls"), "0.8");
    EXPECT_EQ(factNamed(run, "Computing time"), "2 min 5 s");
    EXPECT_TRUE(factNamed(run, "Rayleigh number").isEmpty());
    run.mesh = "500 cells";
    EXPECT_EQ(factNamed(run, "Mesh"), "500 cells");
}
