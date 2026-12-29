#include "core/CaseDocument.hpp"
#include "core/CaseSketch.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <map>
#include <set>
#include <string>

namespace
{
/// A channel of 4 m by 1 m with a rectangle in it.
CaseDocument channelWith(double x, double y, double width, double height, double angle = 0.0)
{
    CaseDocument document;
    document.load(QString(LGFLOW_SOURCE_DIR) + "/cases/channel_flow/case.cfg");
    document.setValue("shape.type", "rectangle");
    const auto set = [&](const char* key, double value) {
        document.setValue(key, QString::number(value));
    };
    set("shape.x", x);
    set("shape.y", y);
    set("shape.width", width);
    set("shape.height", height);
    set("shape.angle", angle);
    return document;
}

/// Area of the fluid in a sketch that must be closed and have nothing left to move.
double definedArea(const Sketch& sketch)
{
    EXPECT_EQ(sketch.freedom(), 0);
    const Drawing drawing = sketch.drawing();
    EXPECT_EQ(drawing.problem(), "");
    double area = std::abs(Drawing::area(drawing.outline()));
    for (const Drawing::Loop& hole : drawing.holes())
        area -= std::abs(Drawing::area(hole));
    return area;
}
}  // namespace

TEST(CaseSketch, SketchOf_BlockAtTheSides_IsCutOutAndDefined)
{
    struct Place
    {
        double x, y;
        const char* what;
    };
    for (const Place& p : {Place{0.5, 0.15, "bottom left"}, Place{3.5, 0.15, "bottom right"},
                           Place{3.5, 0.85, "top right"}, Place{0.5, 0.85, "top left"},
                           Place{1.5, 0.15, "bottom"}, Place{1.5, 0.85, "top"},
                           Place{0.5, 0.4, "left"}, Place{3.5, 0.4, "right"}})
    {
        SCOPED_TRACE(p.what);
        const Sketch sketch = sketchOf(channelWith(p.x, p.y, 1.0, 0.3));
        EXPECT_NEAR(definedArea(sketch), 4.0 - 0.3, 1e-9);
        std::set<std::string> sides;
        for (const auto& [id, curve] : sketch.curves())
            sides.insert(curve.side);
        EXPECT_EQ(sides, (std::set<std::string>{"bottom", "right", "top", "left", "shape"}));
    }
}

TEST(CaseSketch, SketchOf_BlockWiderByItsSize_PushesTheRest)
{
    Sketch sketch = sketchOf(channelWith(0.5, 0.15, 1.0, 0.3));
    for (const auto& [id, rule] : sketch.rules())
        if (rule.name == "block_width")
        {
            EXPECT_EQ(sketch.setSize(id, "2"), SketchChange::DONE);
            break;
        }
    EXPECT_NEAR(definedArea(sketch), 4.0 - 0.6, 1e-9);
}

TEST(CaseSketch, SketchOf_BlockAwayFromTheSides_IsAHoleAndDefined)
{
    for (const double angle : {0.0, 20.0, -35.0, 90.0, 130.0})
    {
        SCOPED_TRACE(angle);
        EXPECT_NEAR(definedArea(sketchOf(channelWith(2.0, 0.5, 0.4, 0.2, angle))), 4.0 - 0.08, 1e-9);
    }
}

TEST(CaseSketch, SketchOf_ShippedCases_AreClosedAndDefined)
{
    for (const char* name : {"step/case.cfg", "heated_block/case.cfg", "cylinder/case_re100.cfg",
                             "lid_driven_cavity/case.cfg"})
    {
        SCOPED_TRACE(name);
        CaseDocument document;
        document.load(QString(LGFLOW_SOURCE_DIR) + "/cases/" + name);
        EXPECT_GT(definedArea(sketchOf(document)), 0.0);
    }
}

TEST(CaseSketch, SketchOf_Airfoil_HasAChordAndAnAngle)
{
    CaseDocument document;
    document.load(QString(LGFLOW_SOURCE_DIR) + "/cases/airfoil/case.cfg");
    Sketch       sketch = sketchOf(document);
    const double area   = definedArea(sketch);
    EXPECT_NEAR(area, 18.0 - 0.0817, 1e-3);  // the section of a NACA 0012 is 0.0817 c^2
    for (const auto& [id, rule] : std::map(sketch.rules()))
    {
        if (rule.name == "angle")
        {
            EXPECT_NEAR(sketch.sizeOf(id), 0.0, 1e-9);
            EXPECT_EQ(sketch.setSize(id, "10"), SketchChange::DONE);
        }
        else if (rule.name == "chord")
        {
            EXPECT_EQ(sketch.setSize(id, "2"), SketchChange::DONE);
        }
    }
    EXPECT_NEAR(definedArea(sketch), 18.0 - 4.0 * 0.0817, 4e-3);
    // The nose is higher than the tail, so the lift points up.
    const SketchCurve& wing = sketch.curves().rbegin()->second;
    ASSERT_EQ(wing.kind, SketchCurve::Kind::OUTLINE);
    EXPECT_NEAR(sketch.point(wing.start).y() - sketch.point(wing.end).y(),
                2.0 * std::sin(10.0 * 3.14159265358979 / 180.0), 1e-6);
}
