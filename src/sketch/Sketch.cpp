#include "sketch/Sketch.hpp"

#include "sketch/Expression.hpp"
#include "sketch/SketchSolver.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <format>
#include <fstream>
#include <iterator>
#include <numbers>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace
{
using RuleKind  = SketchRule::Kind;
using CurveKind = SketchCurve::Kind;

constexpr double DEGREES    = 180.0 / std::numbers::pi;
constexpr int    MAX_DEPTH  = 50;     ///< Of sizes that use other sizes.
constexpr int    MAX_COPIES = 10000;
constexpr double WHOLE      = 1e-9;   ///< How far a number of copies may be from a whole one.
constexpr std::array<double, 5> DRAG_PARTS{1.0, 0.5, 0.25, 0.1, 0.02};

constexpr std::array<std::pair<RuleKind, std::string_view>, 17> RULE_NAMES{{
    {RuleKind::HORIZONTAL, "horizontal"},
    {RuleKind::VERTICAL, "vertical"},
    {RuleKind::PARALLEL, "parallel"},
    {RuleKind::PERPENDICULAR, "perpendicular"},
    {RuleKind::TANGENT, "tangent"},
    {RuleKind::EQUAL, "equal"},
    {RuleKind::CONCENTRIC, "concentric"},
    {RuleKind::ON_CURVE, "on"},
    {RuleKind::MIDPOINT, "middle"},
    {RuleKind::SYMMETRIC, "symmetric"},
    {RuleKind::FIXED, "fixed"},
    {RuleKind::DISTANCE, "distance"},
    {RuleKind::DISTANCE_X, "across"},
    {RuleKind::DISTANCE_Y, "up"},
    {RuleKind::RADIUS, "radius"},
    {RuleKind::DIAMETER, "diameter"},
    {RuleKind::ANGLE, "angle"},
}};

[[noreturn]] void refuse(const std::string& why) { throw std::invalid_argument("Sketch: " + why); }

/// Names of sides become part of the keys of a case.
void checkSide(const std::string& side)
{
    const auto fits = [](char c) {
        return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '-';
    };
    if (side.empty() || !std::ranges::all_of(side, fits))
        refuse("the name of a side has letters, digits, _ and - only, not '" + side + "'");
}

std::string text(double value) { return std::format("{}", value); }

/// A value that can stand in for a name within an expression.
std::string inBrackets(double value) { return value < 0.0 ? "(" + text(value) + ")" : text(value); }

/// Angle of an arc, counter-clockwise from start to end, up to a full turn.
double arcAngle(const Eigen::Vector2d& centre, const Eigen::Vector2d& start,
                const Eigen::Vector2d& end)
{
    const Eigen::Vector2d a = start - centre, b = end - centre;
    const double          angle = std::atan2(a.x() * b.y() - a.y() * b.x(), a.dot(b));
    return angle > 0.0 ? angle : angle + 2.0 * std::numbers::pi;
}

/// A place for a message, without the last digits that the solver leaves behind.
std::string where(const Eigen::Vector2d& p)
{
    constexpr double STEP  = 1e-9;
    const auto       clean = [](double x) { return std::round(x / STEP) * STEP + 0.0; };
    return std::format("({:.4g}, {:.4g})", clean(p.x()), clean(p.y()));
}
}  // namespace

Sketch::Sketch() { m_points[ORIGIN] = Eigen::Vector2d(0.0, 0.0); }

double Sketch::radius(CurveId id) const
{
    const SketchCurve& c = curve(id);
    if (c.kind == CurveKind::LINE)
        refuse("a line has no radius");
    return c.kind == CurveKind::CIRCLE ? c.radius : (point(c.start) - point(c.centre)).norm();
}

double Sketch::measure(const SketchRule& rule) const
{
    const auto direction = [&](CurveId id) -> Eigen::Vector2d {
        return point(curve(id).end) - point(curve(id).start);
    };
    const auto gap = [&](CurveId line, const Eigen::Vector2d& p) {
        const Eigen::Vector2d d = direction(line), q = p - point(curve(line).start);
        return std::abs(d.x() * q.y() - d.y() * q.x()) / d.norm();
    };
    const auto across = [&]() -> Eigen::Vector2d {
        return rule.points.size() == 2 ? Eigen::Vector2d(point(rule.points[1]) - point(rule.points[0]))
                                       : direction(rule.curves[0]);
    };
    switch (rule.kind)
    {
    case RuleKind::DISTANCE:
        if (rule.points.size() == 1)
            return gap(rule.curves[0], point(rule.points[0]));
        if (rule.curves.size() == 2)
            return gap(rule.curves[0], 0.5 * (point(curve(rule.curves[1]).start)
                                              + point(curve(rule.curves[1]).end)));
        return across().norm();
    case RuleKind::DISTANCE_X:
        return across().x();
    case RuleKind::DISTANCE_Y:
        return across().y();
    case RuleKind::RADIUS:
        return radius(rule.curves[0]);
    case RuleKind::DIAMETER:
        return 2.0 * radius(rule.curves[0]);
    case RuleKind::ANGLE:
    {
        const Eigen::Vector2d a = direction(rule.curves[0]), b = direction(rule.curves[1]);
        return DEGREES * std::abs(std::atan2(a.x() * b.y() - a.y() * b.x(), a.dot(b)));
    }
    default:
        refuse("this rule has no size");
    }
}

double Sketch::sizeOf(const std::string& expression, int depth) const
{
    if (depth > MAX_DEPTH)
        refuse("sizes that depend on each other go round in a circle");
    return evaluate(expression, [&](const std::string& name) {
        for (const auto& [id, rule] : m_rules)
            if (rule.isDimension() && rule.name == name)
            {
                if (rule.reference)
                    refuse("'" + name + "' follows from other sizes, so none can use it");
                return sizeOf(rule.size, depth + 1);
            }
        refuse("there is no size called '" + name + "'");
    });
}

double Sketch::sizeOf(RuleId id) const
{
    const SketchRule& rule = m_rules.at(id);
    if (!rule.isDimension())
        refuse("this rule has no size");
    return rule.reference ? measure(rule) : sizeOf(rule.size, 0);
}

PointId Sketch::addPoint(const Eigen::Vector2d& position)
{
    if (!position.allFinite())
        refuse("a point needs two numbers");
    const PointId id{m_nextPoint++};
    m_points[id] = position;
    return id;
}

CurveId Sketch::addLine(PointId start, PointId end, const std::string& side)
{
    checkSide(side);
    if (!m_points.contains(start) || !m_points.contains(end) || start == end)
        refuse("a line needs two different points");
    const CurveId id{m_nextCurve++};
    m_curves[id] = {.kind = CurveKind::LINE, .start = start, .end = end, .side = side};
    return id;
}

CurveId Sketch::addArc(PointId centre, PointId start, PointId end, const std::string& side)
{
    checkSide(side);
    if (!m_points.contains(centre) || !m_points.contains(start) || !m_points.contains(end)
        || start == end || centre == start || centre == end)
        refuse("an arc needs three different points");
    const Eigen::Vector2d middle = point(centre);
    const double          r      = (point(start) - middle).norm();
    const Eigen::Vector2d out    = point(end) - middle;
    if (!(r > 0.0) || !(out.norm() > 0.0))
        refuse("an arc needs a radius");
    const CurveId id{m_nextCurve++};
    m_curves[id] = {.kind = CurveKind::ARC, .start = start, .end = end, .centre = centre,
                    .side = side};
    // Without rules in the way the end goes onto the circle; the solver settles the rest.
    const Eigen::Vector2d was = point(end);
    if (end != ORIGIN)
        m_points[end] = middle + r * out.normalized();
    if (!SketchSolver(*this).solve())
    {
        m_points[end] = was;
        m_curves.erase(id);
        refuse("the rules leave no room for this arc");
    }
    return id;
}

CurveId Sketch::addCircle(PointId centre, double radius, const std::string& side)
{
    checkSide(side);
    if (!m_points.contains(centre) || !(radius > 0.0) || !std::isfinite(radius))
        refuse("a circle needs a centre and a radius above 0");
    const CurveId id{m_nextCurve++};
    m_curves[id] = {.kind = CurveKind::CIRCLE, .centre = centre, .radius = radius, .side = side};
    return id;
}

std::vector<CurveId> Sketch::addRectangle(const Eigen::Vector2d& corner,
                                          const Eigen::Vector2d& opposite, const std::string& side)
{
    checkSide(side);
    const Eigen::Vector2d low = corner.cwiseMin(opposite), high = corner.cwiseMax(opposite);
    if (!((high - low).minCoeff() > 0.0))
        refuse("a rectangle needs a width and a height");
    const std::array<PointId, 4> p{addPoint(low), addPoint({high.x(), low.y()}), addPoint(high),
                                   addPoint({low.x(), high.y()})};
    std::vector<CurveId>         lines;
    for (std::size_t k = 0; k < p.size(); ++k)
    {
        lines.push_back(addLine(p[k], p[(k + 1) % p.size()], side));
        m_rules[RuleId{m_nextRule++}] = {
            .kind = k % 2 == 0 ? RuleKind::HORIZONTAL : RuleKind::VERTICAL, .curves = {lines.back()}};
    }
    return lines;
}

void Sketch::setConstruction(CurveId id, bool construction)
{
    m_curves.at(id).construction = construction;
}

void Sketch::remove(RuleId id)
{
    const SketchRule rule = m_rules.at(id);
    if (rule.isDimension() && !rule.reference)
    {
        // Sizes that used this one keep the number.
        const std::string value = inBrackets(sizeOf(id));
        for (auto& [other, r] : m_rules)
            r.size = renamed(r.size, rule.name, value);
        for (SketchPattern& pattern : m_patterns)
            pattern.count = renamed(pattern.count, rule.name, value);
    }
    m_rules.erase(id);
}

void Sketch::remove(CurveId id)
{
    const SketchCurve gone = m_curves.at(id);
    m_curves.erase(id);
    std::erase_if(m_patterns, [&](const SketchPattern& p) { return p.curve == id; });
    std::set<PointId> loose;
    if (gone.kind != CurveKind::LINE)
        loose.insert(gone.centre);
    if (gone.kind != CurveKind::CIRCLE)
        loose.insert({gone.start, gone.end});
    loose.erase(ORIGIN);
    for (const auto& [other, c] : m_curves)
    {
        if (c.kind != CurveKind::LINE)
            loose.erase(c.centre);
        if (c.kind != CurveKind::CIRCLE)
        {
            loose.erase(c.start);
            loose.erase(c.end);
        }
    }
    for (const SketchPattern& p : m_patterns)
        loose.erase(p.centre);
    std::vector<RuleId> rules;
    for (const auto& [rule, r] : m_rules)
        if (std::ranges::find(r.curves, id) != r.curves.end()
            || std::ranges::any_of(r.points, [&](PointId p) { return loose.contains(p); }))
            rules.push_back(rule);
    for (const RuleId rule : rules)
        remove(rule);
    for (const PointId p : loose)
        m_points.erase(p);
}

void Sketch::check(const SketchRule& rule) const
{
    for (const PointId p : rule.points)
        if (!m_points.contains(p))
            refuse("a rule points at a point that is not there");
    for (const CurveId c : rule.curves)
        if (!m_curves.contains(c))
            refuse("a rule points at a curve that is not there");
    const std::size_t points = rule.points.size(), curves = rule.curves.size();
    const auto        isLine = [&](std::size_t k) { return curve(rule.curves[k]).kind == CurveKind::LINE; };
    if ((points == 2 && rule.points[0] == rule.points[1])
        || (curves == 2 && rule.curves[0] == rule.curves[1]))
        refuse("a rule needs two different things");
    const bool pair    = points == 2 && curves == 0;
    const bool oneLine = points == 0 && curves == 1 && isLine(0);
    const bool lines   = points == 0 && curves == 2 && isLine(0) && isLine(1);
    const bool rounds  = points == 0 && curves == 2 && !isLine(0) && !isLine(1);
    bool       fits    = false;
    switch (rule.kind)
    {
    case RuleKind::HORIZONTAL:
    case RuleKind::VERTICAL:
    case RuleKind::DISTANCE_X:
    case RuleKind::DISTANCE_Y:
        fits = pair || oneLine;
        break;
    case RuleKind::PARALLEL:
    case RuleKind::PERPENDICULAR:
    case RuleKind::ANGLE:
        fits = lines;
        break;
    case RuleKind::TANGENT:
        fits = points == 0 && curves == 2 && !lines;
        break;
    case RuleKind::EQUAL:
        fits = lines || rounds;
        break;
    case RuleKind::CONCENTRIC:
        fits = rounds;
        break;
    case RuleKind::ON_CURVE:
        fits = points == 1 && curves == 1;
        break;
    case RuleKind::MIDPOINT:
        fits = points == 1 && curves == 1 && isLine(0);
        break;
    case RuleKind::SYMMETRIC:
        fits = points == 2 && curves == 1 && isLine(0);
        break;
    case RuleKind::FIXED:
        fits = points == 1 && curves == 0;
        break;
    case RuleKind::DISTANCE:
        fits = pair || oneLine || lines || (points == 1 && curves == 1 && isLine(0));
        break;
    case RuleKind::RADIUS:
    case RuleKind::DIAMETER:
        fits = points == 0 && curves == 1 && !isLine(0);
        break;
    }
    if (!fits)
        refuse("this rule does not fit what it points at");
}

void Sketch::checkSizes() const
{
    std::set<std::string> names;
    for (const auto& [id, rule] : m_rules)
    {
        if (!rule.isDimension())
            continue;
        if (!isName(rule.name) || rule.name == "pi")
            refuse("'" + rule.name + "' cannot be the name of a size");
        if (!names.insert(rule.name).second)
            refuse("there are two sizes called '" + rule.name + "'");
        if (rule.reference)
            continue;
        const double size = sizeOf(id);
        if (rule.kind == RuleKind::ANGLE)
        {
            if (size < 0.0 || size > 180.0)
                refuse("the angle '" + rule.name + "' must lie between 0 and 180 degrees");
        }
        else if (rule.kind != RuleKind::DISTANCE_X && rule.kind != RuleKind::DISTANCE_Y
                 && !(size > 0.0))
            refuse("the size '" + rule.name + "' must be above 0");
    }
    for (const SketchPattern& pattern : m_patterns)
    {
        const double count = sizeOf(pattern.count, 0);
        if (count < 1.0 || count > MAX_COPIES || std::abs(count - std::round(count)) > WHOLE)
            refuse("the number of copies must be a whole number of 1 or more");
    }
}

SketchChange Sketch::add(SketchRule rule, RuleId* added)
{
    check(rule);
    rule.reference    = false;
    const Sketch before = *this;
    if (rule.kind == RuleKind::FIXED)
        rule.place = point(rule.points[0]);
    if (rule.isDimension())
    {
        if (rule.kind == RuleKind::DISTANCE_X || rule.kind == RuleKind::DISTANCE_Y)
        {
            // Points in the order that makes the size positive.
            if (rule.curves.size() == 1)
                rule.points = {curve(rule.curves[0]).start, curve(rule.curves[0]).end};
            rule.curves.clear();
            if (measure(rule) < 0.0)
                std::swap(rule.points[0], rule.points[1]);
        }
        if (rule.size.empty())
            rule.size = text(measure(rule));
        for (int k = 1; rule.name.empty(); ++k)
        {
            const std::string name = "d" + std::to_string(k);
            if (std::ranges::none_of(m_rules, [&](const auto& r) { return r.second.name == name; }))
                rule.name = name;
        }
    }
    const RuleId id{m_nextRule++};
    m_rules[id] = rule;
    try
    {
        checkSizes();
    }
    catch (...)
    {
        *this = before;
        throw;
    }
    if (!SketchSolver(*this).solve())
    {
        *this = before;
        return SketchChange::CONFLICT;
    }
    // Does it say anything that the others do not?
    const int with = SketchSolver(*this).rank();
    Sketch    without = *this;
    without.m_rules.erase(id);
    if (with == SketchSolver(without).rank() && SketchSolver(without).holds())
    {
        Sketch asBefore = before;
        asBefore.m_rules[id] = rule;
        if (SketchSolver(asBefore).holds())
        {
            if (!rule.isDimension())
            {
                *this = before;
                return SketchChange::REDUNDANT;
            }
            *this                 = before;
            m_nextRule            = static_cast<int>(id) + 1;
            m_rules[id]           = rule;
            m_rules[id].reference = true;
            if (added)
                *added = id;
            return SketchChange::REFERENCE;
        }
    }
    if (added)
        *added = id;
    return SketchChange::DONE;
}

SketchChange Sketch::setSize(RuleId id, const std::string& size)
{
    const Sketch before = *this;
    SketchRule&  rule   = m_rules.at(id);
    if (!rule.isDimension())
        refuse("this rule has no size");
    if (rule.reference)
        refuse("'" + rule.name + "' follows from the other sizes");
    rule.size = size;
    try
    {
        checkSizes();
    }
    catch (...)
    {
        *this = before;
        throw;
    }
    if (SketchSolver(*this).solve())
        return SketchChange::DONE;
    *this = before;
    return SketchChange::CONFLICT;
}

SketchChange Sketch::join(PointId kept, PointId gone)
{
    if (!m_points.contains(kept) || !m_points.contains(gone))
        refuse("there is no such point");
    if (kept == gone)
        return SketchChange::REDUNDANT;
    if (gone == ORIGIN)
        std::swap(kept, gone);
    const Sketch before = *this;
    const auto   swap   = [&](PointId& p) { p = p == gone ? kept : p; };
    for (auto& [id, c] : m_curves)
    {
        if (c.kind != CurveKind::CIRCLE)
        {
            swap(c.start);
            swap(c.end);
        }
        if (c.kind != CurveKind::LINE)
            swap(c.centre);
        if ((c.kind != CurveKind::CIRCLE && c.start == c.end)
            || (c.kind == CurveKind::ARC && (c.centre == c.start || c.centre == c.end)))
        {
            *this = before;
            return SketchChange::CONFLICT;
        }
    }
    for (SketchPattern& p : m_patterns)
        swap(p.centre);
    std::vector<RuleId> pointless;
    for (auto& [id, r] : m_rules)
    {
        for (PointId& p : r.points)
            swap(p);
        if (r.points.size() == 2 && r.points[0] == r.points[1])
            pointless.push_back(id);
    }
    for (const RuleId id : pointless)
        remove(id);
    m_points.erase(gone);
    if (SketchSolver(*this).solve())
        return SketchChange::DONE;
    *this = before;
    return SketchChange::CONFLICT;
}

SketchChange Sketch::fillet(PointId corner, const std::string& size)
{
    const double         r = sizeOf(size, 0);
    std::vector<CurveId> lines;
    for (const auto& [id, c] : m_curves)
        if (!c.construction && c.kind != CurveKind::CIRCLE && (c.start == corner || c.end == corner))
            lines.push_back(id);
    if (lines.size() != 2 || curve(lines[0]).kind != CurveKind::LINE
        || curve(lines[1]).kind != CurveKind::LINE)
        refuse("only a corner between two lines can be rounded");
    if (!(r > 0.0))
        refuse("the radius must be above 0");
    const auto away = [&](CurveId id) -> Eigen::Vector2d {
        const SketchCurve& c = curve(id);
        return point(c.start == corner ? c.end : c.start) - point(corner);
    };
    const Eigen::Vector2d a = away(lines[0]), b = away(lines[1]);
    const double half = 0.5 * std::acos(std::clamp(a.normalized().dot(b.normalized()), -1.0, 1.0));
    const double back = r / std::tan(half);  // from the corner to where the arc begins
    if (!(back < a.norm()) || !(back < b.norm()) || !(std::cos(half) > WHOLE))
        return SketchChange::CONFLICT;

    const Sketch          before = *this;
    const Eigen::Vector2d tip    = point(corner);
    const PointId         p      = addPoint(tip + back * a.normalized());
    const PointId         q      = addPoint(tip + back * b.normalized());
    const PointId         centre =
        addPoint(tip + r / std::sin(half) * (a.normalized() + b.normalized()).normalized());
    for (const auto& [line, end] : {std::pair{lines[0], p}, std::pair{lines[1], q}})
    {
        SketchCurve&  c     = m_curves[line];
        const PointId other = c.start == corner ? c.end : c.start;
        // The length of the line still goes to the corner.
        for (auto& [id, rule] : m_rules)
            if (rule.kind == RuleKind::DISTANCE && rule.points.empty() && rule.curves.size() == 1
                && rule.curves[0] == line)
            {
                rule.points = {corner, other};
                rule.curves.clear();
            }
        (c.start == corner ? c.start : c.end) = end;
    }
    const Eigen::Vector2d u = point(p) - point(centre), v = point(q) - point(centre);
    const bool            turnsLeft = u.x() * v.y() - u.y() * v.x() > 0.0;
    const CurveId arc = addArc(centre, turnsLeft ? p : q, turnsLeft ? q : p, curve(lines[0]).side);
    for (SketchRule rule : {SketchRule{.kind = RuleKind::ON_CURVE, .points = {corner}, .curves = {lines[0]}},
                            SketchRule{.kind = RuleKind::ON_CURVE, .points = {corner}, .curves = {lines[1]}},
                            SketchRule{.kind = RuleKind::TANGENT, .curves = {lines[0], arc}},
                            SketchRule{.kind = RuleKind::TANGENT, .curves = {lines[1], arc}},
                            SketchRule{.kind = RuleKind::RADIUS, .curves = {arc}, .size = size}})
        if (add(rule) == SketchChange::CONFLICT)
        {
            *this = before;
            return SketchChange::CONFLICT;
        }
    return SketchChange::DONE;
}

void Sketch::setPattern(CurveId id, PointId centre, const std::string& count)
{
    if (!m_curves.contains(id) || !m_points.contains(centre))
        refuse("copies need an outline and a point to go around");
    const Sketch before = *this;
    // One pattern per outline: find everything that hangs together with this curve.
    std::set<CurveId> outline{id};
    for (std::size_t size = 0; size != outline.size();)
    {
        size = outline.size();
        std::set<PointId> touched;
        for (const CurveId c : outline)
            if (curve(c).kind != CurveKind::CIRCLE)
                touched.insert({curve(c).start, curve(c).end});
        for (const auto& [other, c] : m_curves)
            if (!c.construction && c.kind != CurveKind::CIRCLE
                && (touched.contains(c.start) || touched.contains(c.end)))
                outline.insert(other);
    }
    std::erase_if(m_patterns, [&](const SketchPattern& p) { return outline.contains(p.curve); });
    m_patterns.push_back({id, centre, count});
    try
    {
        checkSizes();
    }
    catch (...)
    {
        *this = before;
        throw;
    }
    if (std::lround(sizeOf(count, 0)) == 1)
        m_patterns.pop_back();
}

void Sketch::renameSide(const std::string& from, const std::string& to)
{
    checkSide(to);
    for (auto& [id, c] : m_curves)
        if (c.side == from)
            c.side = to;
}

void Sketch::setSide(CurveId id, const std::string& side)
{
    checkSide(side);
    m_curves.at(id).side = side;
}

void Sketch::renameSize(RuleId id, const std::string& name)
{
    const Sketch      before = *this;
    const std::string old    = m_rules.at(id).name;
    if (!m_rules.at(id).isDimension())
        refuse("this rule has no size");
    if (name == old)
        return;
    if (std::ranges::any_of(m_rules, [&](const auto& r) { return r.second.name == name; }))
        refuse("there is a size called '" + name + "' already");
    m_rules[id].name = name;
    for (auto& [other, r] : m_rules)
        r.size = renamed(r.size, old, name);
    for (SketchPattern& pattern : m_patterns)
        pattern.count = renamed(pattern.count, old, name);
    try
    {
        checkSizes();
    }
    catch (...)
    {
        *this = before;
        throw;
    }
}

void Sketch::drag(PointId id, const Eigen::Vector2d& to)
{
    if (id == ORIGIN || !to.allFinite())
        return;
    const Eigen::Vector2d from = m_points.at(id);
    for (const double part : DRAG_PARTS)
    {
        m_points[id] = from + part * (to - from);
        if (SketchSolver(*this).solveHolding(id))
            return;
    }
    m_points[id] = from;
}

void Sketch::dragRadius(CurveId id, double radius)
{
    SketchCurve& c = m_curves.at(id);
    if (c.kind != CurveKind::CIRCLE || !std::isfinite(radius))
        return;
    const double from = c.radius;
    for (const double part : DRAG_PARTS)
    {
        c.radius = from + part * (radius - from);
        if (c.radius > 0.0 && SketchSolver(*this).solveHolding(id))
            return;
    }
    c.radius = from;
}

int Sketch::freedom() const
{
    Sketch copy = *this;
    return SketchSolver(copy).freedom();
}

std::vector<PointId> Sketch::freePoints() const
{
    Sketch                  copy = *this;
    const SketchSolver      solver(copy);
    const std::vector<bool> free = solver.free();
    std::vector<PointId>    result;
    for (const auto& [id, position] : m_points)
        if (const int at = solver.indexOf(id);
            at >= 0 && (free[static_cast<std::size_t>(at)] || free[static_cast<std::size_t>(at) + 1]))
            result.push_back(id);
    return result;
}

std::vector<CurveId> Sketch::freeCurves() const
{
    Sketch                     copy = *this;
    const SketchSolver         solver(copy);
    const std::vector<bool>    free   = solver.free();
    const std::vector<PointId> points = freePoints();
    const auto isFree = [&](PointId p) { return std::ranges::find(points, p) != points.end(); };
    std::vector<CurveId> result;
    for (const auto& [id, c] : m_curves)
        if (c.kind == CurveKind::CIRCLE
                ? isFree(c.centre) || free[static_cast<std::size_t>(solver.indexOf(id))]
                : isFree(c.start) || isFree(c.end) || (c.kind == CurveKind::ARC && isFree(c.centre)))
            result.push_back(id);
    return result;
}

std::vector<std::vector<CurveId>> Sketch::outlines() const
{
    std::map<PointId, std::vector<CurveId>> at;
    std::vector<std::vector<CurveId>>       result;
    std::set<CurveId>                       left;
    for (const auto& [id, c] : m_curves)
    {
        if (c.construction)
            continue;
        if (c.kind == CurveKind::CIRCLE)
        {
            result.push_back({id});
            continue;
        }
        at[c.start].push_back(id);
        at[c.end].push_back(id);
        left.insert(id);
    }
    for (const auto& [p, curves] : at)
        if (curves.size() == 1)
            refuse("the outline is open at " + where(point(p)));
        else if (curves.size() > 2)
            refuse("more than two sides meet at " + where(point(p)));
    while (!left.empty())
    {
        std::vector<CurveId> loop{*left.begin()};
        left.erase(left.begin());
        PointId tip = curve(loop.front()).end;
        while (tip != curve(loop.front()).start)
        {
            const std::vector<CurveId>& two  = at.at(tip);
            const CurveId               next = two[0] == loop.back() ? two[1] : two[0];
            loop.push_back(next);
            left.erase(next);
            tip = curve(next).start == tip ? curve(next).end : curve(next).start;
        }
        result.push_back(std::move(loop));
    }
    return result;
}

Drawing Sketch::drawing() const
{
    std::vector<Drawing::Loop> loops;
    for (const std::vector<CurveId>& outline : outlines())
    {
        Drawing::Loop loop;
        if (curve(outline.front()).kind == CurveKind::CIRCLE)
        {
            const SketchCurve& c = curve(outline.front());
            loop                 = Drawing::circle(point(c.centre), c.radius, c.side);
        }
        else
        {
            PointId tip = curve(outline.front()).start;
            for (const CurveId id : outline)
            {
                const SketchCurve& c       = curve(id);
                const bool         forward = c.start == tip;
                DrawnCurve         drawn{point(tip), point(forward ? c.end : c.start),
                                 Eigen::Vector2d(0.0, 0.0), 0.0, c.side};
                if (c.kind == CurveKind::ARC)
                {
                    drawn.centre = point(c.centre);
                    drawn.angle  = (forward ? 1.0 : -1.0)
                                  * arcAngle(drawn.centre, point(c.start), point(c.end));
                }
                loop.push_back(drawn);
                tip = forward ? c.end : c.start;
            }
        }
        const auto pattern = std::ranges::find_if(m_patterns, [&](const SketchPattern& p) {
            return std::ranges::find(outline, p.curve) != outline.end();
        });
        loops.push_back(loop);
        if (pattern == m_patterns.end())
            continue;
        const auto count = std::lround(sizeOf(pattern->count, 0));
        for (long k = 1; k < count; ++k)
            loops.push_back(Drawing::turned(loop, point(pattern->centre),
                                            2.0 * std::numbers::pi * static_cast<double>(k)
                                                / static_cast<double>(count)));
    }
    if (loops.empty())
        refuse("there is no closed outline yet");
    std::ranges::stable_sort(loops, std::ranges::greater{}, [](const Drawing::Loop& loop) {
        return std::abs(Drawing::area(loop));
    });
    return Drawing(loops.front(), {std::next(loops.begin()), loops.end()});
}

bool Sketch::isSketch(const std::filesystem::path& file) { return file.extension() == ".sketch"; }

void Sketch::write(std::ostream& out) const
{
    const auto p = [](PointId id) { return "p" + std::to_string(static_cast<int>(id)); };
    const auto c = [](CurveId id) { return "c" + std::to_string(static_cast<int>(id)); };
    out << "# A sketch of LG-Flow, in metres and degrees. p0 is the origin.\nsketch 1\n\n";
    for (const auto& [id, at] : m_points)
        if (id != ORIGIN)
            out << std::format("point {} {} {}\n", p(id), at.x(), at.y());
    out << '\n';
    for (const auto& [id, curve] : m_curves)
    {
        if (curve.kind == CurveKind::LINE)
            out << std::format("line {} {} {} {}", c(id), p(curve.start), p(curve.end), curve.side);
        else if (curve.kind == CurveKind::ARC)
            out << std::format("arc {} {} {} {} {}", c(id), p(curve.centre), p(curve.start),
                               p(curve.end), curve.side);
        else
            out << std::format("circle {} {} {} {}", c(id), p(curve.centre), curve.radius, curve.side);
        out << (curve.construction ? " construction\n" : "\n");
    }
    out << '\n';
    for (const auto& [id, rule] : m_rules)
    {
        const auto name = std::ranges::find(RULE_NAMES, rule.kind, &decltype(RULE_NAMES)::value_type::first);
        out << (rule.isDimension() ? "size " + rule.name + " " : std::string("rule "))
            << name->second;
        for (const PointId point : rule.points)
            out << ' ' << p(point);
        for (const CurveId curve : rule.curves)
            out << ' ' << c(curve);
        if (rule.reference)
            out << " reference";
        else if (rule.isDimension())
            out << " = " << rule.size;
        out << '\n';
    }
    for (const SketchPattern& pattern : m_patterns)
        out << std::format("copies {} {} = {}\n", c(pattern.curve), p(pattern.centre), pattern.count);
}

Sketch Sketch::read(const std::filesystem::path& file)
{
    std::ifstream in(file);
    if (!in)
        refuse("cannot open '" + file.string() + "'");
    return read(in);
}

Sketch Sketch::read(std::istream& in)
{
    Sketch      sketch;
    std::string line;
    int         number = 0;
    bool        begun  = false;
    const auto  id     = [](const std::string& word, char kind) {
        int value = 0;
        const char* end = word.data() + word.size();
        if (word.size() < 2 || word[0] != kind
            || std::from_chars(word.data() + 1, end, value).ptr != end || value < 0
            || value >= 1'000'000)
            refuse(std::string("needs a number like ") + kind + "1 instead of '" + word + "'");
        return value;
    };
    const auto coordinate = [](const std::string& word) {
        const std::size_t sign   = word.starts_with('-') ? 1 : 0;
        std::size_t       length = 0;
        const double      value  = leadingNumber(std::string_view(word).substr(sign), length);
        if (length == 0 || sign + length != word.size() || !std::isfinite(value))
            refuse("'" + word + "' is not a number");
        return sign == 1 ? -value : value;
    };
    const auto statement = [&](const std::string& words) {
        const std::size_t  equals = words.find('=');
        std::istringstream fields(words.substr(0, equals));
        const std::vector<std::string> w{std::istream_iterator<std::string>(fields), {}};
        if (w.empty())
            return;
        std::string size = equals == std::string::npos ? "" : words.substr(equals + 1);
        size.erase(0, size.find_first_not_of(" \t"));
        size.erase(size.find_last_not_of(" \t\r") + 1);
        const auto count = [&](std::size_t least, std::size_t most) {
            if (w.size() < least || w.size() > most)
                refuse("'" + w[0] + "' has the wrong number of words");
        };
        const auto place = [&](std::size_t k) {
            const PointId p{id(w[k], 'p')};
            if (!sketch.m_points.contains(p))
                refuse("there is no point " + w[k]);
            return p;
        };
        if (!begun)
        {
            if (w != std::vector<std::string>{"sketch", "1"})
                refuse("the file must begin with 'sketch 1'");
            begun = true;
            return;
        }
        if (w[0] == "point")
        {
            count(4, 4);
            const PointId p{id(w[1], 'p')};
            if (sketch.m_points.contains(p))
                refuse(w[1] + " is there twice");
            sketch.m_points[p] = {coordinate(w[2]), coordinate(w[3])};
            sketch.m_nextPoint = std::max(sketch.m_nextPoint, static_cast<int>(p) + 1);
        }
        else if (w[0] == "line" || w[0] == "arc" || w[0] == "circle")
        {
            const std::size_t length = w[0] == "arc" ? 6 : 5;
            count(length, length + 1);
            const CurveId c{id(w[1], 'c')};
            if (sketch.m_curves.contains(c))
                refuse(w[1] + " is there twice");
            SketchCurve curve;
            if (w[0] == "line")
                curve = {.kind = CurveKind::LINE, .start = place(2), .end = place(3)};
            else if (w[0] == "arc")
                curve = {.kind = CurveKind::ARC, .start = place(3), .end = place(4), .centre = place(2)};
            else
                curve = {.kind = CurveKind::CIRCLE, .centre = place(2), .radius = coordinate(w[3])};
            if ((curve.kind != CurveKind::CIRCLE && curve.start == curve.end)
                || (curve.kind == CurveKind::ARC
                    && (curve.centre == curve.start || curve.centre == curve.end))
                || (curve.kind == CurveKind::CIRCLE && !(curve.radius > 0.0)))
                refuse(w[1] + " has no length");
            curve.side = w[length - 1];
            checkSide(curve.side);
            if (w.size() > length && w[length] != "construction")
                refuse("'" + w[length] + "' does not belong here");
            curve.construction = w.size() > length;
            sketch.m_curves[c] = curve;
            sketch.m_nextCurve = std::max(sketch.m_nextCurve, static_cast<int>(c) + 1);
        }
        else if (w[0] == "rule" || w[0] == "size")
        {
            std::size_t k = w[0] == "size" ? 2 : 1;
            count(k + 2, k + 5);
            const auto name = std::ranges::find(RULE_NAMES, w[k], &decltype(RULE_NAMES)::value_type::second);
            SketchRule rule;
            if (name == RULE_NAMES.end())
                refuse("there is no rule '" + w[k] + "'");
            rule.kind = name->first;
            if (rule.isDimension() != (w[0] == "size"))
                refuse("'" + w[k] + "' does not go with '" + w[0] + "'");
            if (rule.isDimension())
                rule.name = w[1];
            while (++k < w.size())
            {
                if (w[k] == "reference")
                    rule.reference = rule.isDimension();
                else if (w[k][0] == 'p')
                    rule.points.push_back(place(k));
                else
                    rule.curves.push_back(CurveId{id(w[k], 'c')});
            }
            rule.size = size;
            sketch.check(rule);
            if (rule.kind == RuleKind::FIXED)
                rule.place = sketch.point(rule.points[0]);
            sketch.m_rules[RuleId{sketch.m_nextRule++}] = rule;
        }
        else if (w[0] == "copies")
        {
            count(3, 3);
            const CurveId c{id(w[1], 'c')};
            if (!sketch.m_curves.contains(c))
                refuse("there is no curve " + w[1]);
            sketch.m_patterns.push_back({c, place(2), size});
        }
        else
            refuse("unknown word '" + w[0] + "'");
    };
    try
    {
        while (std::getline(in, line))
        {
            ++number;
            statement(line.substr(0, line.find('#')));
        }
        if (!begun)
            refuse("the file is empty");
        number = 0;
        sketch.checkSizes();
        if (!SketchSolver(sketch).holds() && !SketchSolver(sketch).solve())
            refuse("its rules contradict each other");
    }
    catch (const std::invalid_argument& e)
    {
        if (number == 0)
            throw;
        throw std::invalid_argument("line " + std::to_string(number) + ": " + e.what());
    }
    return sketch;
}

bool isShape(const std::filesystem::path& file)
{
    return Drawing::isDrawing(file) || Sketch::isSketch(file);
}

Drawing readShape(const std::filesystem::path& file)
{
    return Sketch::isSketch(file) ? Sketch::read(file).drawing() : Drawing::read(file);
}
