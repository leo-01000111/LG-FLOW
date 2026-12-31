#include "sketch/Sketch.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <iostream>
#include <numbers>
#include <source_location>
#include <sstream>
#include <string>
#include <vector>

namespace
{
using Kind = SketchRule::Kind;

SketchChange add(Sketch& s, Kind kind, std::vector<PointId> points, std::vector<CurveId> curves,
                 const std::string& size = "", const std::string& name = "", RuleId* id = nullptr)
{
    return s.add({.kind = kind, .points = std::move(points), .curves = std::move(curves),
                  .name = name, .size = size},
                 id);
}

double length(const Sketch& s, CurveId line)
{
    return (s.point(s.curve(line).end) - s.point(s.curve(line).start)).norm();
}

std::string text(const Sketch& s)
{
    std::ostringstream out;
    s.write(out);
    return out.str();
}

Sketch parse(const std::string& words)
{
    std::istringstream in(words);
    return Sketch::read(in);
}

std::string complaint(const std::function<void()>& action)
{
    try
    {
        action();
    }
    catch (const std::invalid_argument& e)
    {
        return e.what();
    }
    return {};
}

/// A box with its lower left corner on the origin, its width and height given.
struct Box
{
    Sketch               s;
    std::vector<CurveId> side;
    RuleId               width{}, height{};

    Box()
    {
        side = s.addRectangle({0.1, 0.2}, {2.0, 1.0}, "wall");
        EXPECT_EQ(s.join(Sketch::ORIGIN, s.curve(side[0]).start), SketchChange::DONE);
        EXPECT_EQ(add(s, Kind::DISTANCE, {}, {side[0]}, "3", "width", &width), SketchChange::DONE);
        EXPECT_EQ(add(s, Kind::DISTANCE, {}, {side[1]}, "width / 2", "height", &height),
                  SketchChange::DONE);
    }
};

/// The housing of the fan case: three arcs that run into each other and an outlet.
Sketch housing()
{
    Sketch        s;
    const PointId c1 = s.addPoint({0.02, 0.01}), c2 = s.addPoint({-0.06, 0.01}),
                  c3 = s.addPoint({-0.04, -0.03});
    const PointId tongue = s.addPoint({0.22, -0.12}), right = s.addPoint({0.26, 0.02}),
                  top = s.addPoint({-0.07, 0.3}), low = s.addPoint({-0.04, -0.33}),
                  corner = s.addPoint({0.24, -0.3}), lip = s.addPoint({0.26, -0.1});
    const CurveId a1 = s.addArc(c1, tongue, right, "housing");
    const CurveId a2 = s.addArc(c2, right, top, "housing");
    const CurveId a3 = s.addArc(c3, top, low, "housing");
    const CurveId floor = s.addLine(low, corner, "housing");
    const CurveId out = s.addLine(corner, lip, "outlet");
    const CurveId roof = s.addLine(lip, tongue, "housing");
    EXPECT_EQ(add(s, Kind::TANGENT, {}, {a1, a2}), SketchChange::DONE);
    EXPECT_EQ(add(s, Kind::TANGENT, {}, {a2, a3}), SketchChange::DONE);
    EXPECT_EQ(add(s, Kind::TANGENT, {}, {a3, floor}), SketchChange::DONE);
    EXPECT_EQ(add(s, Kind::HORIZONTAL, {}, {floor}), SketchChange::DONE);
    EXPECT_EQ(add(s, Kind::HORIZONTAL, {}, {roof}), SketchChange::DONE);
    EXPECT_EQ(add(s, Kind::VERTICAL, {}, {out}), SketchChange::DONE);
    EXPECT_EQ(add(s, Kind::RADIUS, {}, {a1}, "0.25", "r1"), SketchChange::DONE);
    EXPECT_EQ(add(s, Kind::RADIUS, {}, {a2}, "0.33", "r2"), SketchChange::DONE);
    EXPECT_EQ(add(s, Kind::RADIUS, {}, {a3}, "0.35", "r3"), SketchChange::DONE);
    return s;
}
}  // namespace

TEST(Sketch, Add_SizesOfARectangle_MovesItAndDefinesIt)
{
    Box b;
    EXPECT_NEAR(length(b.s, b.side[0]), 3.0, 1e-9);
    EXPECT_NEAR(length(b.s, b.side[1]), 1.5, 1e-9);
    EXPECT_EQ(b.s.freedom(), 0);
    EXPECT_TRUE(b.s.freePoints().empty());
    EXPECT_TRUE(b.s.freeCurves().empty());

    // The height is half the width, and follows it.
    ASSERT_EQ(b.s.setSize(b.width, "8"), SketchChange::DONE);
    EXPECT_NEAR(length(b.s, b.side[3]), 4.0, 1e-8);
    EXPECT_NEAR(b.s.sizeOf(b.height), 4.0, 1e-12);
}

TEST(Sketch, Freedom_LooseRectangle_CountsWhatCanMove)
{
    Sketch     s;
    const auto side = s.addRectangle({0.0, 0.0}, {2.0, 1.0}, "wall");
    EXPECT_EQ(s.freedom(), 4);  // where it is and its two sizes
    EXPECT_EQ(s.freePoints().size(), 4U);
    ASSERT_EQ(add(s, Kind::FIXED, {s.curve(side[0]).start}, {}), SketchChange::DONE);
    EXPECT_EQ(s.freedom(), 2);
    EXPECT_EQ(s.freePoints().size(), 3U);
}

TEST(Sketch, Add_WhatIsTrueAlready_IsRedundantOrAReference)
{
    Box          b;
    const auto   before = text(b.s);
    EXPECT_EQ(add(b.s, Kind::PARALLEL, {}, {b.side[0], b.side[2]}), SketchChange::REDUNDANT);
    EXPECT_EQ(add(b.s, Kind::EQUAL, {}, {b.side[1], b.side[3]}), SketchChange::REDUNDANT);
    EXPECT_EQ(text(b.s), before);

    RuleId top{};
    EXPECT_EQ(add(b.s, Kind::DISTANCE, {}, {b.side[2]}, "", "top", &top), SketchChange::REFERENCE);
    EXPECT_NEAR(b.s.sizeOf(top), 3.0, 1e-9);
    ASSERT_EQ(b.s.setSize(b.width, "5"), SketchChange::DONE);
    EXPECT_NEAR(b.s.sizeOf(top), 5.0, 1e-8);
    EXPECT_FALSE(complaint([&] { (void)b.s.setSize(top, "2"); }).empty());
}

TEST(Sketch, Add_Contradiction_ChangesNothing)
{
    Box        b;
    const auto before = text(b.s);
    EXPECT_EQ(add(b.s, Kind::DISTANCE, {}, {b.side[2]}, "4"), SketchChange::CONFLICT);
    EXPECT_EQ(add(b.s, Kind::EQUAL, {}, {b.side[0], b.side[1]}), SketchChange::CONFLICT);
    EXPECT_EQ(add(b.s, Kind::VERTICAL, {}, {b.side[0]}), SketchChange::CONFLICT);
    EXPECT_EQ(text(b.s), before);
}

TEST(Sketch, Add_WrongKindOfThing_Throws)
{
    Box           b;
    const CurveId circle = b.s.addCircle(b.s.addPoint({1.0, 0.5}), 0.1, "pipe");
    EXPECT_THROW((void)add(b.s, Kind::PARALLEL, {}, {b.side[0], circle}), std::invalid_argument);
    EXPECT_THROW((void)add(b.s, Kind::RADIUS, {}, {b.side[0]}, "1"), std::invalid_argument);
    EXPECT_THROW((void)add(b.s, Kind::EQUAL, {}, {b.side[0], b.side[0]}), std::invalid_argument);
    EXPECT_THROW((void)add(b.s, Kind::RADIUS, {}, {circle}, "-1"), std::invalid_argument);
    EXPECT_THROW((void)add(b.s, Kind::RADIUS, {}, {circle}, "1", "width"), std::invalid_argument);
    EXPECT_THROW((void)b.s.addCircle(Sketch::ORIGIN, 1.0, "two words"), std::invalid_argument);
}

TEST(Sketch, SetSize_CircularNames_ThrowsAndKeepsTheSketch)
{
    Box        b;
    const auto before = text(b.s);
    EXPECT_NE(complaint([&] { (void)b.s.setSize(b.width, "height * 2"); }).find("circle"),
              std::string::npos);
    EXPECT_NE(complaint([&] { (void)b.s.setSize(b.width, "depth"); }).find("depth"),
              std::string::npos);
    EXPECT_EQ(text(b.s), before);
}

TEST(Sketch, RenameSize_UsedElsewhere_KeepsTheLink)
{
    Box b;
    b.s.renameSize(b.width, "span");
    EXPECT_EQ(b.s.rules().at(b.height).size, "span / 2");
    EXPECT_THROW(b.s.renameSize(b.width, "height"), std::invalid_argument);
    EXPECT_THROW(b.s.renameSize(b.width, "2nd"), std::invalid_argument);
    EXPECT_EQ(b.s.rules().at(b.width).name, "span");

    b.s.remove(b.width);  // the other one keeps its value
    EXPECT_NEAR(b.s.sizeOf(b.height), 1.5, 1e-12);
    EXPECT_EQ(b.s.freedom(), 1);
}

TEST(Sketch, RenameSide_AllItsCurves_TakeTheName)
{
    Box b;
    b.s.setSide(b.side[3], "left");
    b.s.renameSide("left", "inlet");
    b.s.renameSide("wall", "walls");
    EXPECT_EQ(b.s.curve(b.side[3]).side, "inlet");
    EXPECT_EQ(b.s.curve(b.side[0]).side, "walls");
}

TEST(Sketch, Remove_Line_TakesItsRulesAndLoosePoints)
{
    Box b;
    b.s.remove(b.side[1]);
    EXPECT_EQ(b.s.curves().size(), 3U);
    EXPECT_EQ(b.s.points().size(), 4U);  // each corner is still the end of another side
    EXPECT_FALSE(b.s.rules().contains(b.height));
    b.s.remove(b.side[2]);
    EXPECT_EQ(b.s.points().size(), 3U);
}

TEST(Sketch, Remove_CurvesAndUsedSizes_LeavesASoundSketch)
{
    Box b;
    b.s.remove(b.side[0]);  // the width goes with it, and the height used it
    EXPECT_NEAR(b.s.sizeOf(b.height), 1.5, 1e-12);
    const PointId c = b.s.addPoint({1.0, 0.5});
    const CurveId circle = b.s.addCircle(c, 0.1, "pipe");
    ASSERT_EQ(add(b.s, Kind::DISTANCE, {c, Sketch::ORIGIN}, {}, "1", "off"), SketchChange::DONE);
    b.s.remove(circle);
    EXPECT_FALSE(b.s.points().contains(c));
    EXPECT_EQ(text(parse(text(b.s))), text(b.s));
}

TEST(Sketch, Drag_FreeCorner_FollowsAndKeepsTheRules)
{
    Sketch        s;
    const auto    side   = s.addRectangle({0.0, 0.0}, {2.0, 1.0}, "wall");
    const PointId corner = s.curve(side[1]).end;
    s.drag(corner, {2.5, 1.7});
    EXPECT_NEAR((s.point(corner) - Eigen::Vector2d(2.5, 1.7)).norm(), 0.0, 1e-2);
    EXPECT_NEAR(s.point(s.curve(side[0]).end).x(), s.point(corner).x(), 1e-9);

    Box fixed;
    fixed.s.drag(fixed.s.curve(fixed.side[1]).end, {9.0, 9.0});
    EXPECT_NEAR(length(fixed.s, fixed.side[0]), 3.0, 1e-8);
}

TEST(Sketch, Drag_PointOnACircle_StaysOnIt)
{
    Sketch        s;
    const CurveId circle = s.addCircle(Sketch::ORIGIN, 1.0, "pipe");
    const PointId p      = s.addPoint({0.9, 0.3});
    ASSERT_EQ(add(s, Kind::ON_CURVE, {p}, {circle}), SketchChange::DONE);
    ASSERT_EQ(add(s, Kind::DIAMETER, {}, {circle}, "2"), SketchChange::DONE);
    EXPECT_EQ(s.freedom(), 1);
    s.drag(p, {-1.0, 2.0});
    EXPECT_NEAR(s.point(p).norm(), 1.0, 1e-8);
    EXPECT_GT(s.point(p).y(), 0.5);
}

TEST(Sketch, DragRadius_FreeCircle_TakesTheRadius)
{
    Sketch        s;
    const CurveId circle = s.addCircle(Sketch::ORIGIN, 1.0, "pipe");
    s.dragRadius(circle, 2.5);
    EXPECT_NEAR(s.radius(circle), 2.5, 1e-9);
    ASSERT_EQ(add(s, Kind::RADIUS, {}, {circle}, "2"), SketchChange::DONE);
    s.dragRadius(circle, 5.0);
    EXPECT_NEAR(s.radius(circle), 2.0, 1e-8);
}

TEST(Sketch, Add_EveryConstraint_Holds)
{
    Sketch        s;
    const PointId a = s.addPoint({0.0, 0.1}), b = s.addPoint({1.0, 0.0}), c = s.addPoint({1.2, 1.0}),
                  d = s.addPoint({0.1, 1.3}), m = s.addPoint({0.4, 0.2});
    const CurveId ab = s.addLine(a, b, "wall"), cd = s.addLine(c, d, "wall");
    const CurveId big = s.addCircle(s.addPoint({3.0, 0.1}), 0.5, "pipe");
    const CurveId small = s.addCircle(s.addPoint({3.2, 0.0}), 0.2, "pipe");
    ASSERT_EQ(add(s, Kind::MIDPOINT, {m}, {ab}), SketchChange::DONE);
    ASSERT_EQ(add(s, Kind::PARALLEL, {}, {ab, cd}), SketchChange::DONE);
    ASSERT_EQ(add(s, Kind::EQUAL, {}, {ab, cd}), SketchChange::DONE);
    ASSERT_EQ(add(s, Kind::CONCENTRIC, {}, {big, small}), SketchChange::DONE);
    ASSERT_EQ(add(s, Kind::TANGENT, {}, {ab, big}), SketchChange::DONE);
    const Eigen::Vector2d u = s.point(b) - s.point(a), v = s.point(d) - s.point(c);
    EXPECT_NEAR(u.x() * v.y() - u.y() * v.x(), 0.0, 1e-8);
    EXPECT_NEAR(u.norm(), v.norm(), 1e-8);
    EXPECT_NEAR((s.point(m) - 0.5 * (s.point(a) + s.point(b))).norm(), 0.0, 1e-8);
    const Eigen::Vector2d o = s.point(s.curve(big).centre);
    EXPECT_NEAR((o - s.point(s.curve(small).centre)).norm(), 0.0, 1e-8);
    const Eigen::Vector2d w = o - s.point(a);
    EXPECT_NEAR(std::abs(u.x() * w.y() - u.y() * w.x()) / u.norm(), s.radius(big), 1e-8);
}

TEST(Sketch, Add_AngleAndSymmetry_Hold)
{
    Sketch        s;
    const PointId up = s.addPoint({0.1, 2.0}), a = s.addPoint({-1.0, 1.0}), b = s.addPoint({0.8, 1.2});
    const CurveId axis = s.addLine(Sketch::ORIGIN, up, "axis");
    s.setConstruction(axis, true);
    const CurveId leg = s.addLine(Sketch::ORIGIN, b, "wall");
    ASSERT_EQ(add(s, Kind::VERTICAL, {}, {axis}), SketchChange::DONE);
    ASSERT_EQ(add(s, Kind::SYMMETRIC, {a, b}, {axis}), SketchChange::DONE);
    RuleId angle{};
    ASSERT_EQ(add(s, Kind::ANGLE, {}, {axis, leg}, "30", "lean", &angle), SketchChange::DONE);
    EXPECT_NEAR(s.point(b).x() / s.point(b).y(), std::tan(std::numbers::pi / 6.0), 1e-8);
    EXPECT_NEAR(s.point(a).x(), -s.point(b).x(), 1e-8);
    ASSERT_EQ(s.setSize(angle, "120"), SketchChange::DONE);
    EXPECT_GT(s.point(b).x(), 0.0);  // on the same side as before
    EXPECT_LT(s.point(b).y(), 0.0);
}

TEST(Sketch, Fillet_CornerOfABox_RoundsItAndKeepsItsSizes)
{
    Box           b;
    const PointId corner = b.s.curve(b.side[1]).end;
    ASSERT_EQ(b.s.fillet(corner, "0.25"), SketchChange::DONE);
    EXPECT_EQ(b.s.freedom(), 0);
    const Drawing::Loop loop = b.s.drawing().outline();
    EXPECT_EQ(loop.size(), 5U);
    EXPECT_NEAR(std::abs(Drawing::area(loop)),
                4.5 - (1.0 - std::numbers::pi / 4.0) * 0.25 * 0.25, 1e-9);
    // The height was that of the side with the round corner, and still goes to the corner.
    ASSERT_EQ(b.s.setSize(b.width, "4"), SketchChange::DONE);
    EXPECT_NEAR(b.s.point(corner).y(), 2.0, 1e-8);
    EXPECT_EQ(b.s.fillet(b.s.curve(b.side[2]).end, "9"), SketchChange::CONFLICT);
}

TEST(Sketch, Drawing_PatternOfBlades_GivesOneHoleEach)
{
    Sketch s;
    (void)s.addCircle(Sketch::ORIGIN, 0.5, "casing");
    const auto blade = s.addRectangle({-0.005, 0.1}, {0.005, 0.2}, "blades");
    s.setPattern(blade[2], Sketch::ORIGIN, "11");
    const Drawing d = s.drawing();
    ASSERT_EQ(d.holes().size(), 11U);
    EXPECT_EQ(d.outline().front().patch, "casing");
    EXPECT_NEAR(std::abs(Drawing::area(d.holes()[7])), 0.001, 1e-12);
    EXPECT_EQ(d.problem(), "");
    s.setPattern(blade[0], Sketch::ORIGIN, "300");  // the same outline, now too crowded
    EXPECT_EQ(s.patterns().size(), 1U);
    EXPECT_NE(s.drawing().problem().find("cross"), std::string::npos);
    s.setPattern(blade[0], Sketch::ORIGIN, "1");
    EXPECT_TRUE(s.patterns().empty());
    EXPECT_THROW(s.setPattern(blade[0], Sketch::ORIGIN, "2.5"), std::invalid_argument);
}

TEST(Sketch, Drawing_OpenOrSplitOutline_SaysWhere)
{
    Box b;
    b.s.remove(b.side[1]);
    EXPECT_NE(complaint([&] { (void)b.s.drawing(); }).find("open at (3, 0)"), std::string::npos);
    Box c;
    (void)c.s.addLine(Sketch::ORIGIN, c.s.curve(c.side[1]).end, "wall");
    EXPECT_NE(complaint([&] { (void)c.s.drawing(); }).find("more than two"), std::string::npos);
    EXPECT_FALSE(complaint([] { (void)Sketch().drawing(); }).empty());
}

TEST(Sketch, Housing_ArcsAndTangents_SolvesFromARoughDrawing)
{
    Sketch s = housing();
    const Drawing d = s.drawing();
    EXPECT_EQ(d.problem(), "");
    // Three tangent joints: the direction does not jump there.
    int smooth = 0;
    const auto& loop = d.outline();
    const auto  along = [](const DrawnCurve& c, const Eigen::Vector2d& p) -> Eigen::Vector2d {
        if (!(std::abs(c.angle) > 0.0))
            return (c.end - c.start).normalized();
        const Eigen::Vector2d r = (p - c.centre).normalized();
        return (c.angle > 0.0 ? 1.0 : -1.0) * Eigen::Vector2d(-r.y(), r.x());
    };
    for (std::size_t k = 0; k < loop.size(); ++k)
    {
        const DrawnCurve &a = loop[k], &b = loop[(k + 1) % loop.size()];
        if (along(a, a.end).dot(along(b, b.start)) > 1.0 - 1e-9)
            ++smooth;
    }
    EXPECT_EQ(smooth, 3);
    EXPECT_GT(s.freedom(), 0);
}

/// The shape of cases/fan, drawn roughly and then pinned down by its constraints and sizes.
Sketch fan()
{
    Sketch        s      = housing();
    const auto    centre = [&](int curve) { return s.curve(CurveId{curve}).centre; };
    const CurveId floor{4}, out{5};
    const auto    done = [](SketchChange change, std::source_location at = std::source_location::current()) {
        EXPECT_EQ(change, SketchChange::DONE) << "line " << at.line();
    };
    done(add(s, Kind::HORIZONTAL, {centre(1), centre(2)}, {}));
    done(add(s, Kind::VERTICAL, {centre(2), centre(3)}, {}));
    done(add(s, Kind::DISTANCE_X, {centre(2), Sketch::ORIGIN}, {}, "0.05", "offset"));
    done(add(s, Kind::HORIZONTAL, {centre(2), Sketch::ORIGIN}, {}));
    done(add(s, Kind::DISTANCE, {}, {out}, "0.23", "outlet"));
    done(add(s, Kind::DISTANCE_X, {Sketch::ORIGIN, s.curve(floor).end}, {}, "0.25", "reach"));
    EXPECT_EQ(s.freedom(), 0);

    const CurveId inlet = s.addCircle(Sketch::ORIGIN, 0.05, "inlet");
    done(add(s, Kind::DIAMETER, {}, {inlet}, "0.14", "eye"));
    const auto    blade = s.addRectangle({-0.01, 0.09}, {0.02, 0.17}, "blade");
    const CurveId axis  = s.addLine(Sketch::ORIGIN, s.addPoint({0.0, 0.3}), "axis");
    s.setConstruction(axis, true);
    done(add(s, Kind::VERTICAL, {}, {axis}));
    done(add(s, Kind::SYMMETRIC, {s.curve(blade[0]).start, s.curve(blade[0]).end}, {axis}));
    done(add(s, Kind::DISTANCE, {}, {blade[0]}, "0.01", "thickness"));
    done(add(s, Kind::DISTANCE, {Sketch::ORIGIN}, {blade[0]}, "0.1", "blade_in"));
    done(add(s, Kind::DISTANCE, {Sketch::ORIGIN}, {blade[2]}, "2 * blade_in", "blade_out"));
    s.setPattern(blade[0], Sketch::ORIGIN, "11");
    EXPECT_EQ(s.freedom(), 1);  // the length of the axis
    return s;
}

TEST(Sketch, Fan_FromConstraints_GivesTheShapeOfTheCase)
{
    const Drawing made = fan().drawing();
    const Drawing read = Drawing::read(std::filesystem::path(LGFLOW_SOURCE_DIR) / "tests/data/fan.draw");
    EXPECT_EQ(made.problem(), "");
    EXPECT_EQ(read.problem(), "");
    ASSERT_EQ(made.holes().size(), read.holes().size());
    EXPECT_NEAR(std::abs(Drawing::area(made.outline())), std::abs(Drawing::area(read.outline())), 1e-6);
    for (const DrawnCurve& c : read.outline())
        EXPECT_TRUE(std::ranges::any_of(made.outline(), [&](const DrawnCurve& m) {
            return (m.start - c.start).norm() < 1e-6;
        })) << c.start.transpose();
}

TEST(Sketch, Fan_OneSizeChanged_EverythingFollows)
{
    Sketch     s    = fan();
    const auto size = [&](const std::string& name) {
        return std::ranges::find_if(s.rules(), [&](const auto& r) { return r.second.name == name; })->first;
    };
    ASSERT_EQ(s.setSize(size("blade_in"), "0.09"), SketchChange::DONE);
    EXPECT_NEAR(s.sizeOf(size("blade_out")), 0.18, 1e-12);
    ASSERT_EQ(s.setSize(size("r3"), "0.38"), SketchChange::DONE);
    ASSERT_EQ(s.setSize(size("outlet"), "0.3"), SketchChange::DONE);
    EXPECT_EQ(s.drawing().problem(), "");
    EXPECT_EQ(s.freedom(), 1);
    // So large that the outlet would lie below the arc that it has to meet.
    EXPECT_EQ(s.setSize(size("r3"), "0.6"), SketchChange::CONFLICT);
    const Sketch copy = parse(text(s));
    EXPECT_EQ(text(copy), text(s));
}

TEST(Sketch, WriteRead_Everything_ComesBackTheSame)
{
    Sketch s = housing();
    const auto blade = s.addRectangle({-0.005, 0.1}, {0.005, 0.2}, "blades");
    s.setPattern(blade[0], Sketch::ORIGIN, "2 * 5 + 1");
    s.setConstruction(s.addLine(Sketch::ORIGIN, s.addPoint({0.0, 1.0}), "axis"), true);
    ASSERT_EQ(add(s, Kind::FIXED, {s.curve(blade[0]).start}, {}), SketchChange::DONE);
    const Sketch copy = parse(text(s));
    EXPECT_EQ(text(copy), text(s));
    EXPECT_EQ(copy.freedom(), s.freedom());
    EXPECT_EQ(copy.drawing().holes().size(), 11U);
}

TEST(Sketch, Read_Mistakes_NamesTheLine)
{
    const auto says = [](const std::string& words) {
        return complaint([&] { (void)parse(words); });
    };
    EXPECT_NE(says("").find("empty"), std::string::npos);
    EXPECT_NE(says("point p1 0 0\n").find("line 1"), std::string::npos);
    EXPECT_NE(says("sketch 1\npoint p1 0 zero\n").find("line 2"), std::string::npos);
    EXPECT_NE(says("sketch 1\npoint p1 1 0\nline c1 p1 p2 wall\n").find("p2"), std::string::npos);
    EXPECT_NE(says("sketch 1\npoint p1 1 0\nline c1 p0 p1 wall\nrule radius c1\n").find("line 4"),
              std::string::npos);
    EXPECT_NE(says("sketch 1\npoint p1 1 0\nrule on p1 c9\n").find("line 3"), std::string::npos);
    const std::string two = "sketch 1\npoint p1 1 0\nline c1 p0 p1 wall\n"
                            "size a distance c1 = 1\nsize b distance c1 = 2\n";
    EXPECT_NE(says(two).find("contradict"), std::string::npos);
}

TEST(Sketch, Trim_LineAcrossABox_LeavesTheOutside)
{
    Sketch     s;
    const auto box = s.addRectangle({0.0, 0.0}, {2.0, 1.0}, "wall");
    const PointId a = s.addPoint({1.0, -0.5}), b = s.addPoint({1.0, 1.5});
    const CurveId across = s.addLine(a, b, "wall");
    // The middle of a line that crosses two others: it falls into two pieces.
    ASSERT_EQ(s.trim(across, {1.0, 0.5}), SketchChange::DONE);
    EXPECT_EQ(s.curves().size(), 6U);
    EXPECT_NEAR(length(s, across), 0.5, 1e-9);
    // What crosses nothing any more goes as a whole.
    ASSERT_EQ(s.trim(across, {1.0, -0.25}), SketchChange::DONE);
    EXPECT_FALSE(s.curves().contains(across));
    EXPECT_FALSE(s.points().contains(a));
    // The floor is whole again, the lid is still met by the rest.
    ASSERT_EQ(s.trim(box[2], {1.5, 1.0}), SketchChange::DONE);
    EXPECT_NEAR(length(s, box[2]), 1.0, 1e-9);
}

TEST(Sketch, Trim_CirclesThatCross_MakeOneOutline)
{
    Sketch        s;
    const CurveId left  = s.addCircle(s.addPoint({0.0, 0.0}), 1.0, "wall");
    const CurveId right = s.addCircle(s.addPoint({1.0, 0.0}), 1.0, "wall");
    ASSERT_EQ(s.trim(left, {1.0, 0.0}), SketchChange::DONE);
    ASSERT_EQ(s.trim(right, {0.0, 0.0}), SketchChange::DONE);
    const Drawing::Loop outline = s.drawing().outline();
    ASSERT_EQ(outline.size(), 2U);
    // Two circles without the lens that they share.
    const double lens = 2.0 * std::numbers::pi / 3.0 - std::sqrt(3.0) / 2.0;
    EXPECT_NEAR(std::abs(Drawing::area(outline)), 2.0 * std::numbers::pi - lens, 1e-6);
}

TEST(Sketch, Mirror_HalfAnOutline_StaysSymmetric)
{
    Sketch        s;
    const PointId top = s.addPoint({0.0, 1.0}), side = s.addPoint({0.7, 0.5});
    const CurveId axis = s.addLine(Sketch::ORIGIN, top, "axis");
    s.setConstruction(axis, true);
    const CurveId a = s.addLine(Sketch::ORIGIN, side, "wall"), b = s.addLine(side, top, "wall");
    ASSERT_EQ(add(s, Kind::VERTICAL, {}, {axis}), SketchChange::DONE);
    ASSERT_EQ(s.mirror({a, b}, axis), SketchChange::DONE);
    EXPECT_NEAR(std::abs(Drawing::area(s.drawing().outline())), 0.7, 1e-9);
    s.drag(side, {0.9, 0.4});
    EXPECT_NEAR(std::abs(Drawing::area(s.drawing().outline())), 0.9, 1e-3);
    EXPECT_THROW(static_cast<void>(s.mirror({axis}, axis)), std::invalid_argument);
}

TEST(Sketch, Mirror_ArcAndCircle_KeepTheirRadius)
{
    Sketch        s;
    const PointId centre = s.addPoint({2.0, 0.0});
    const CurveId axis = s.addLine(Sketch::ORIGIN, s.addPoint({0.0, 3.0}), "axis");
    const CurveId arc = s.addArc(centre, s.addPoint({3.0, 0.0}), s.addPoint({2.0, 1.0}), "wall");
    const CurveId circle = s.addCircle(centre, 0.3, "wall");
    ASSERT_EQ(s.mirror({arc, circle}, axis), SketchChange::DONE);
    int rounds = 0;
    for (const auto& [id, c] : s.curves())
    {
        if (c.kind == SketchCurve::Kind::LINE)
            continue;
        ++rounds;
        EXPECT_NEAR(std::abs(s.point(c.centre).x()), 2.0, 1e-9);
        EXPECT_NEAR(s.radius(id), c.kind == SketchCurve::Kind::ARC ? 1.0 : 0.3, 1e-9);
    }
    EXPECT_EQ(rounds, 4);
}

TEST(Sketch, From_DrawingOfTheFan_GivesTheSameShape)
{
    const Drawing fan = Drawing::read(std::filesystem::path(LGFLOW_SOURCE_DIR) / "tests/data/fan.draw");
    const Sketch  s   = Sketch::from(fan);
    const Drawing again = s.drawing();
    EXPECT_NEAR(std::abs(Drawing::area(again.outline())), std::abs(Drawing::area(fan.outline())), 1e-6);
    EXPECT_EQ(again.holes().size(), fan.holes().size());
    EXPECT_FALSE(s.rules().empty());
    EXPECT_EQ(parse(text(s)).curves().size(), s.curves().size());
}

TEST(Sketch, Add_AngleAtACorner_IsTheOneInside)
{
    // Whichever way the lines run.
    for (const bool forward : {true, false})
    {
        Sketch        s;
        const PointId a = s.addPoint({1.0, 0.0}), b = s.addPoint({1.0, 1.0});
        const CurveId floor = s.addLine(a, Sketch::ORIGIN, "wall");
        const CurveId slope = forward ? s.addLine(Sketch::ORIGIN, b, "wall")
                                      : s.addLine(b, Sketch::ORIGIN, "wall");
        ASSERT_EQ(add(s, Kind::HORIZONTAL, {}, {floor}), SketchChange::DONE);
        RuleId angle{};
        ASSERT_EQ(add(s, Kind::ANGLE, {}, {floor, slope}, "", "", &angle), SketchChange::DONE);
        EXPECT_NEAR(s.sizeOf(angle), 45.0, 1e-9);
        ASSERT_EQ(s.setSize(angle, "30"), SketchChange::DONE);
        EXPECT_NEAR(s.point(b).y() / s.point(b).x(), std::tan(std::numbers::pi / 6.0), 1e-8);
        EXPECT_NEAR(parse(text(s)).sizeOf(parse(text(s)).rules().rbegin()->first), 30.0, 1e-6);
    }
}

TEST(Sketch, PlaceLabel_WriteRead_StaysWhereItWas)
{
    Sketch     s;
    const auto box = s.addRectangle({0.0, 0.0}, {2.0, 1.0}, "wall");
    RuleId     width{};
    ASSERT_EQ(add(s, Kind::DISTANCE, {}, {box[0]}, "2", "width", &width), SketchChange::DONE);
    s.placeLabel(width, {1.0, -0.25});
    const Sketch again = parse(text(s));
    const auto   rule  = std::ranges::find_if(again.rules(), [](const auto& r) { return r.second.isDimension(); });
    ASSERT_NE(rule, again.rules().end());
    ASSERT_TRUE(rule->second.label.has_value());
    EXPECT_NEAR(rule->second.label->y(), -0.25, 1e-12);
    EXPECT_FALSE(complaint([] { static_cast<void>(parse("sketch 1\npoint p1 0 1 @ 1 2")); }).empty());
}

TEST(Sketch, Drag_DetailedSketch_IsFastEnoughToFollowTheMouse)
{
    // A comb of 20 teeth: 80 corners, all sides horizontal or vertical.
    Sketch               s;
    std::vector<PointId> p;
    for (int k = 0; k < 20; ++k)
        for (const Eigen::Vector2d& q : {Eigen::Vector2d(k, 1.0), Eigen::Vector2d(k, 2.0),
                                         Eigen::Vector2d(k + 0.5, 2.0), Eigen::Vector2d(k + 0.5, 1.0)})
            p.push_back(s.addPoint(q));
    std::ostringstream words;
    s.write(words);
    std::string all = words.str();
    for (std::size_t k = 0; k + 1 < p.size(); ++k)
        all += "line c" + std::to_string(k + 1) + " p" + std::to_string(k + 1) + " p"
               + std::to_string(k + 2) + " wall\nrule "
               + (k % 2 == 0 ? "vertical c" : "horizontal c") + std::to_string(k + 1) + "\n";
    s = parse(all);
    const auto start = std::chrono::steady_clock::now();
    s.drag(p[41], {10.2, 2.4});
    const std::chrono::duration<double> time = std::chrono::steady_clock::now() - start;
    RecordProperty("seconds", std::to_string(time.count()));
    EXPECT_NEAR(s.point(p[41]).y(), 2.4, 0.05);
    EXPECT_LT(time.count(), 2.0);  // generous: other tests and slow machines share the time
    std::cout << "one drag: " << 1e3 * time.count() << " ms\n";
}

namespace
{
/// An ellipse of 120 points, 2 long and 0.5 high, around (1, 0.5).
std::vector<Eigen::Vector2d> ellipse()
{
    std::vector<Eigen::Vector2d> points;
    for (int k = 0; k < 120; ++k)
    {
        const double angle = 2.0 * std::numbers::pi * k / 120;
        points.emplace_back(1.0 + std::cos(angle), 0.5 + 0.25 * std::sin(angle));
    }
    return points;
}
}  // namespace

TEST(Sketch, AddOutline_ManyPoints_MovesTurnsAndScalesAsOne)
{
    Sketch             s;
    const CurveId      shape = s.addOutline(ellipse(), "wing");
    const SketchCurve& c     = s.curve(shape);
    EXPECT_NEAR((s.point(c.start) - Eigen::Vector2d(0.0, 0.5)).norm(), 0.0, 1e-12);
    EXPECT_NEAR((s.point(c.end) - Eigen::Vector2d(2.0, 0.5)).norm(), 0.0, 1e-12);
    EXPECT_EQ(s.freedom(), 4);
    const double before = std::abs(Drawing::area(s.drawing().outline()));

    ASSERT_EQ(add(s, Kind::FIXED, {c.start}, {}), SketchChange::DONE);
    s.drag(c.end, {0.5, 2.0});
    ASSERT_EQ(add(s, Kind::VERTICAL, {}, {shape}), SketchChange::DONE);
    ASSERT_EQ(add(s, Kind::DISTANCE, {}, {shape}, "4", "chord"), SketchChange::DONE);
    EXPECT_EQ(s.freedom(), 0);
    const Drawing::Loop loop = s.drawing().outline();
    ASSERT_EQ(loop.size(), 120u);
    EXPECT_NEAR(std::abs(Drawing::area(loop)), 4.0 * before, 1e-9);
    for (const DrawnCurve& piece : loop)
    {
        // An upright ellipse, 4 high and 1 wide.
        const Eigen::Vector2d p = piece.start - 0.5 * (s.point(c.start) + s.point(c.end));
        EXPECT_NEAR(std::pow(p.x() / 0.5, 2) + std::pow(p.y() / 2.0, 2), 1.0, 1e-9);
        EXPECT_EQ(piece.patch, "wing");
    }
}

TEST(Sketch, AddOutline_WriteRead_IsTheSame)
{
    Sketch        s;
    const CurveId shape = s.addOutline(ellipse(), "wing");
    s.setPattern(shape, Sketch::ORIGIN, "3");
    const Sketch again = parse(text(s));
    EXPECT_EQ(text(again), text(s));
    EXPECT_EQ(again.drawing().holes().size(), 2u);
    for (const char* wrong : {"sketch 1\ncorner 0 0", "sketch 1\npoint p1 1 0\nshape c1 p0 p1 wall\ncorner 0 1",
                              "sketch 1\npoint p1 1 0\nline c1 p0 p1 wall\ncorner 0 1"})
        EXPECT_FALSE(complaint([&] { static_cast<void>(parse(wrong)); }).empty()) << wrong;
}

TEST(Sketch, AddOutline_RulesThatNeedAnEdge_AreRefused)
{
    Sketch        s;
    const CurveId shape = s.addOutline(ellipse(), "wing");
    const PointId p     = s.addPoint({3.0, 3.0});
    const CurveId line  = s.addLine(Sketch::ORIGIN, p, "wall");
    EXPECT_FALSE(s.fits({.kind = Kind::ON_CURVE, .points = {p}, .curves = {shape}}));
    EXPECT_FALSE(s.fits({.kind = Kind::TANGENT, .curves = {line, shape}}));
    EXPECT_FALSE(s.fits({.kind = Kind::RADIUS, .curves = {shape}}));
    EXPECT_TRUE(s.fits({.kind = Kind::ANGLE, .curves = {shape, line}}));
    EXPECT_TRUE(s.fits({.kind = Kind::EQUAL, .curves = {shape, line}}));
    EXPECT_FALSE(complaint([&] { static_cast<void>(s.trim(shape, {1.0, 0.75})); }).empty());
    EXPECT_FALSE(complaint([&] { s.addOutline({{0.0, 0.0}, {0.0, 0.0}, {0.0, 0.0}}, "w"); }).empty());
}

TEST(Sketch, Mirror_Outline_IsTheOtherWayUp)
{
    // A triangle whose mirror image cannot be turned into it.
    Sketch        s;
    const CurveId shape = s.addOutline({{0.0, 1.0}, {4.0, 1.0}, {1.0, 2.0}}, "wall");
    const CurveId axis  = s.addLine(Sketch::ORIGIN, s.addPoint({5.0, 0.0}), "wall");
    s.setConstruction(axis, true);
    ASSERT_EQ(s.mirror({shape}, axis), SketchChange::DONE);
    double low = 0.0;
    for (const DrawnCurve& piece : s.loopOf(s.curves().rbegin()->first))
        if (piece.start.y() < low)
        {
            low = piece.start.y();
            EXPECT_TRUE(piece.start.y() > -1.5 || std::abs(piece.start.x() - 1.0) < 1e-9);
        }
    EXPECT_NEAR(low, -2.0, 1e-9);
}

TEST(Sketch, From_DrawingWithALongLoop_MakesItOnePiece)
{
    Sketch s;
    s.addRectangle({-1.0, -1.0}, {4.0, 3.0}, "box");
    s.addOutline(ellipse(), "wing");
    const Sketch again = Sketch::from(s.drawing());
    EXPECT_EQ(again.curves().size(), 5u);
    EXPECT_NEAR(std::abs(Drawing::area(again.drawing().holes().at(0))),
                std::abs(Drawing::area(s.drawing().holes().at(0))), 1e-9);
}

TEST(Sketch, ThinLines_GoToTheDrawingAndBack)
{
    std::istringstream text("outline\nfrom 0 0\nline 2 0 a\nline 2 1 a\nline 0 1 a\nline 0 0 a\n"
                            "circle 1.5 0.5 0.2 pipe\n"
                            "thin\nfrom 0.5 0\nline 0.5 0.6 plate\narc 0.7 0.6 -90 plate\n"
                            "thin\nfrom 1 0.5\nline 1.3 0.5 fan\n");
    const Sketch s = Sketch::from(Drawing::read(text));
    EXPECT_EQ(std::ranges::count_if(s.curves(), [](const auto& c) { return c.second.thin; }), 3);
    const Drawing d = s.drawing();
    EXPECT_EQ(d.problem(), "");
    EXPECT_EQ(d.holes().size(), 1u);
    EXPECT_EQ(d.thin().size(), 3u);

    std::stringstream file;
    s.write(file);
    EXPECT_NE(file.str().find("plate thin"), std::string::npos);
    Sketch again = Sketch::read(file);
    EXPECT_EQ(again.drawing().thin().size(), 3u);

    // The plate stays on the floor when one drags it.
    const auto foot = std::ranges::find_if(again.points(), [](const auto& p) {
        return (p.second - Eigen::Vector2d(0.5, 0.0)).norm() < 1e-9;
    });
    ASSERT_NE(foot, again.points().end());
    again.drag(foot->first, {0.8, 0.3});
    const Drawing moved = again.drawing();
    double        away  = 1.0;
    for (const DrawnCurve& c : moved.outline())
        away = std::min(away, nearest(c, again.point(foot->first)).second);
    EXPECT_NEAR(away, 0.0, 1e-7);
    EXPECT_GT(again.point(foot->first).x(), 0.6);
    EXPECT_EQ(moved.problem(), "");
}

TEST(Sketch, SetThin_CopiesAround_RepeatTheLinesOnly)
{
    Sketch s;
    (void)s.addCircle(Sketch::ORIGIN, 1.0, "tank");
    const CurveId blade = s.addLine(s.addPoint({0.2, 0.0}), s.addPoint({0.6, 0.0}), "blade");
    s.setThin(blade, true);
    s.setPattern(blade, Sketch::ORIGIN, "4");
    EXPECT_EQ(s.drawing().thin().size(), 4u);
    EXPECT_TRUE(s.drawing().holes().empty());
    EXPECT_EQ(s.drawing().problem(), "");
    s.setConstruction(blade, true);
    EXPECT_FALSE(s.curve(blade).thin);
    const CurveId round = s.addCircle(Sketch::ORIGIN, 0.1, "shaft");
    EXPECT_THROW(s.setThin(round, true), std::invalid_argument);
}

TEST(Sketch, SizeOf_LongChainOfReusedSizes_IsQuick)
{
    // Each size names the one before three times. Without a memory of the values this takes 3^40 steps.
    Sketch  s;
    PointId last = Sketch::ORIGIN;
    RuleId  id{};
    for (int k = 0; k < 40; ++k)
    {
        const PointId next = s.addPoint({k + 1.0, 0.0});
        const std::string before = "s" + std::to_string(k - 1);
        const std::string size   = k == 0 ? "1" : before + " + " + before + " - " + before;
        ASSERT_EQ(add(s, SketchRule::Kind::DISTANCE_X, {last, next}, {}, size, "s" + std::to_string(k), &id),
                  SketchChange::DONE);
        last = next;
    }
    EXPECT_NEAR(s.sizeOf(id), 1.0, 1e-12);
}
