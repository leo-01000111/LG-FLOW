#include "core/CaseDocument.hpp"
#include "core/Section.hpp"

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
