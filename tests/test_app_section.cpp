#include "core/CaseDocument.hpp"
#include "core/Section.hpp"

#include <QFile>
#include <QTemporaryDir>
#include <gtest/gtest.h>

#include <cmath>

namespace
{
/// u = 2y and v = 3x at the cell centres of a 4 x 4 unit square, walls matching at the edges.
FlowSnapshot linearFlow()
{
    FlowSnapshot s;
    s.nx = 4;
    s.ny = 4;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
        {
            s.u.push_back(2.0 * (j + 0.5) / 4.0);
            s.v.push_back(3.0 * (i + 0.5) / 4.0);
            s.p.push_back(1.0);
        }
    return s;
}

ReferenceCase cavityAt(double nu)
{
    ReferenceCase facts;
    for (SideCondition& c : facts.boundaries)
        c.type = BoundaryType::WALL;
    facts.boundaries[static_cast<std::size_t>(Side::TOP)].u = 1.0;
    facts.ny = 8;
    facts.nu = nu;
    return facts;
}

ReferenceCase channel(BoundaryType inlet)
{
    ReferenceCase facts;
    facts.boundaries = {SideCondition{inlet, 2.0, 0.0}, SideCondition{BoundaryType::OUTLET},
                        SideCondition{BoundaryType::WALL}, SideCondition{BoundaryType::WALL}};
    facts.lx = 4.0;
    facts.ny = 2;
    facts.nu = 0.01;
    return facts;
}
}  // namespace

TEST(Section, SampleSection_LinearField_ReturnsTheValuesAlongTheLine)
{
    const FlowGrid grid(linearFlow());
    const auto vertical = sampleSection(grid, SectionSpec{});
    ASSERT_EQ(vertical.size(), 6u);  // two edges and four cells
    EXPECT_NEAR(vertical[2].s, 0.375, 1e-12);
    EXPECT_NEAR(vertical[2].value, 0.75, 1e-12);

    SectionSpec across;
    across.axis     = SectionAxis::HORIZONTAL;
    across.position = 0.5;
    const auto horizontal = sampleSection(grid, across);
    EXPECT_NEAR(horizontal[3].s, 0.625, 1e-12);
    EXPECT_NEAR(horizontal[3].value, 1.875, 1e-12);  // v = 3x
}

TEST(Section, ReferenceFor_Cavity_OnlyWhenItApplies)
{
    const SectionSpec centre;
    const auto re100 = referenceFor(cavityAt(0.01), centre);
    ASSERT_TRUE(re100.has_value());
    EXPECT_EQ(re100->name, "Ghia 1982");
    ASSERT_EQ(re100->points.size(), 17u);
    EXPECT_NEAR(re100->points[8].value, -0.20581, 1e-9);
    ASSERT_TRUE(referenceFor(cavityAt(0.001), centre).has_value());
    EXPECT_NEAR(referenceFor(cavityAt(0.001), centre)->points[8].value, -0.06080, 1e-9);

    EXPECT_FALSE(referenceFor(cavityAt(0.004), centre).has_value());  // Re 250
    SectionSpec off = centre;
    off.position    = 0.4;
    EXPECT_FALSE(referenceFor(cavityAt(0.01), off).has_value());
    SectionSpec speed = centre;
    speed.quantity    = SectionQuantity::SPEED;
    EXPECT_FALSE(referenceFor(cavityAt(0.01), speed).has_value());
    ReferenceCase wide = cavityAt(0.01);
    wide.lx            = 2.0;
    EXPECT_FALSE(referenceFor(wide, centre).has_value());
    ReferenceCase twoLids = cavityAt(0.01);
    twoLids.boundaries[static_cast<std::size_t>(Side::BOTTOM)].u = -1.0;
    EXPECT_FALSE(referenceFor(twoLids, centre).has_value());
}

TEST(Section, ReferenceFor_Cavity_ScalesWithTheLidSpeed)
{
    ReferenceCase facts = cavityAt(0.02);
    facts.boundaries[static_cast<std::size_t>(Side::TOP)].u = 2.0;  // still Re 100
    const auto reference = referenceFor(facts, SectionSpec{});
    ASSERT_TRUE(reference.has_value());
    EXPECT_NEAR(reference->points[8].value, -0.41162, 1e-9);
}

TEST(Section, ReferenceFor_Channel_IsThePoiseuilleProfile)
{
    SectionSpec spec;
    spec.position = 3.0;
    for (const BoundaryType inlet : {BoundaryType::PARABOLIC_INLET, BoundaryType::INLET})
    {
        const auto reference = referenceFor(channel(inlet), spec);
        ASSERT_TRUE(reference.has_value());
        EXPECT_EQ(reference->name, "Poiseuille");
        EXPECT_NEAR(reference->points[0].value, 6.0 * 2.0 * 0.25 * 0.75, 1e-12);
    }
    spec.axis = SectionAxis::HORIZONTAL;
    EXPECT_FALSE(referenceFor(channel(BoundaryType::INLET), spec).has_value());
}

TEST(Section, ReferenceFor_ChannelWithAShape_IsEmpty)
{
    ReferenceCase facts = channel(BoundaryType::PARABOLIC_INLET);
    facts.shape         = true;
    EXPECT_FALSE(referenceFor(facts, SectionSpec{}).has_value());
}

TEST(Section, RmsDifference_KnownPoints_MatchesTheHandValue)
{
    const FlowGrid grid(linearFlow());  // u = 0.75 at y = 0.375 and 1.25 at y = 0.625
    const Reference reference{"hand", true, {{0.375, 0.45}, {0.625, 1.65}}};
    // sqrt((0.3^2 + 0.4^2) / 2)
    EXPECT_NEAR(rmsDifference(grid, SectionSpec{}, reference), std::sqrt(0.125), 1e-12);
}

TEST(Section, CaseDocument_ViewSettings_AreNeverWritten)
{
    CaseDocument document;
    document.load(QString(LGFLOW_SOURCE_DIR) + "/cases/lid_driven_cavity/case.cfg");
    EXPECT_NEAR(document.section().position, 0.5, 1e-12);

    document.setValue("section.axis", "horizontal");
    document.setValue("section.position", "0.25");
    EXPECT_NEAR(document.section().position, 0.25, 1e-12);
    EXPECT_FALSE(document.hasEdits());
    EXPECT_EQ(document.toText().find("section."), std::string::npos);
    EXPECT_FALSE(document.toConfig().has("section.position"));

    document.setValue("section.position", "3");
    EXPECT_EQ(document.problems().size(), 1u);
    EXPECT_TRUE(document.blockingProblems().empty());
}

TEST(Section, ReadReference_FluentFile_FollowsTheAxesOfThePlot)
{
    QTemporaryDir folder;
    const QString file = folder.filePath("measured.xy");
    QFile         out(file);
    ASSERT_TRUE(out.open(QIODevice::WriteOnly));
    out.write("(title \"profile\")\n((xy/key/label \"exp\")\n0.004\t0.010\n-1e-3, 0.02 # comment\n)\n");
    out.close();

    const auto vertical = readReference(file, SectionAxis::VERTICAL);
    ASSERT_TRUE(vertical);
    EXPECT_EQ(vertical->name, "measured");
    EXPECT_TRUE(vertical->markers);
    ASSERT_EQ(vertical->points.size(), 2u);
    EXPECT_NEAR(vertical->points[0].s, 0.010, 1e-15);
    EXPECT_NEAR(vertical->points[0].value, 0.004, 1e-15);
    const auto horizontal = readReference(file, SectionAxis::HORIZONTAL);
    ASSERT_TRUE(horizontal);
    EXPECT_NEAR(horizontal->points[1].s, -1e-3, 1e-15);
    EXPECT_NEAR(horizontal->points[1].value, 0.02, 1e-15);
    EXPECT_FALSE(readReference(folder.filePath("none.xy"), SectionAxis::VERTICAL));
}

TEST(Section, WallPieces_LinearFlow_GiveTheFrictionOfTheSolver)
{
    FlowSnapshot s = linearFlow();  // u = 2y, so du/dy = 2 on the floor
    s.boundaries[static_cast<std::size_t>(Side::BOTTOM)].type = BoundaryType::WALL;
    s.boundaries[static_cast<std::size_t>(Side::TOP)].type    = BoundaryType::WALL;
    s.boundaries[static_cast<std::size_t>(Side::TOP)].u       = 2.0;
    s.walls = wallPieces(s, 0.5);
    ASSERT_EQ(s.walls.size(), 8u);
    const FlowGrid grid(s);
    SectionSpec    spec;
    spec.axis     = SectionAxis::HORIZONTAL;
    spec.quantity = SectionQuantity::FRICTION;
    spec.position = 0.1;
    const auto floor = sampleSection(grid, spec);
    ASSERT_EQ(floor.size(), 4u);
    EXPECT_NEAR(floor[1].s, 0.375, 1e-12);
    EXPECT_NEAR(floor[1].value, 1.0, 1e-12);
    spec.position = 0.9;  // the lid is as fast as the flow above it
    EXPECT_NEAR(sampleSection(grid, spec)[1].value, -1.0, 1e-12);
}

TEST(Section, WallFriction_WallsOverEachOther_TakesTheNearest)
{
    FlowSnapshot s = linearFlow();
    s.walls = {{QLineF(0.0, 0.5, 0.4, 0.5), {3.0, 0.0}},   // the top of a step
               {QLineF(0.4, 0.5, 0.4, 0.0), {0.0, 9.0}},   // its front
               {QLineF(0.4, 0.0, 0.7, 0.0), {-1.0, 0.0}},  // the floor behind it
               {QLineF(0.7, 0.0, 1.0, 0.0), {2.0, 0.0}},
               {QLineF(1.0, 1.0, 0.0, 1.0), {5.0, 0.0}}};
    const FlowGrid grid(s);
    SectionSpec    spec;
    spec.axis     = SectionAxis::HORIZONTAL;
    spec.quantity = SectionQuantity::FRICTION;
    spec.position = 0.0;
    const auto profile = wallFriction(grid, spec);
    ASSERT_EQ(profile.size(), 3u);
    EXPECT_NEAR(profile[0].value, 3.0, 1e-12);
    EXPECT_NEAR(profile[1].value, -1.0, 1e-12);
    const auto places = signChanges(profile);
    ASSERT_EQ(places.size(), 2u);
    EXPECT_NEAR(places[1], 0.55 + 0.3 / 3.0, 1e-12);
    EXPECT_NEAR(sectionValue(grid, spec, 0.7), 0.5, 1e-12);
    spec.position = 0.9;
    EXPECT_EQ(wallFriction(grid, spec).size(), 1u);
}
