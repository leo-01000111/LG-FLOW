#include "sketch/SketchSolver.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace
{
constexpr double RADIANS     = std::numbers::pi / 180.0;
constexpr double TOLERANCE   = 1e-10;  ///< Largest error of an equation, relative to the sketch.
constexpr double HOLDS       = 1e-7;   ///< The same for asking whether a rule is true already.
constexpr double DIFFERENCE  = 1e-6;   ///< Step of the central differences.
constexpr double RANK_LIMIT  = 1e-6;   ///< Smaller pivots count as 0.
constexpr double FIRM        = 1e-3;   ///< The same for what should not be seen to move.
constexpr double HELD        = 0.02;   ///< How easily what is held moves compared with the rest.
constexpr double LARGEST     = 0.1;    ///< Change of a size per stage, relative to the sketch.
constexpr double SHORTEST    = 1e-6;   ///< Curves may not shrink below this.
constexpr int    MAX_STAGES  = 200;
constexpr int    MAX_STEPS   = 60;
constexpr int    MAX_HALVING = 12;
constexpr double LEVEL       = 1e-7;  ///< Below this a size of 0 has no sign; it then grows upwards.

double cross(const Eigen::Vector2d& a, const Eigen::Vector2d& b)
{
    return a.x() * b.y() - a.y() * b.x();
}
Eigen::Vector2d unit(const Eigen::Vector2d& a) { return a / std::max(a.norm(), 1e-300); }
double          signOf(double x) { return x < 0.0 ? -1.0 : 1.0; }

using RuleKind  = SketchRule::Kind;
using CurveKind = SketchCurve::Kind;

/// Point that two curves share at their ends, if they do.
const PointId* shared(const SketchCurve& a, const SketchCurve& b)
{
    if (a.isClosed() || b.isClosed())
        return nullptr;
    for (const PointId* p : {&a.start, &a.end})
        if (*p == b.start || *p == b.end)
            return p;
    return nullptr;
}

/// Positions and radii out of the vector of unknowns.
struct View
{
    const std::map<PointId, int>& points;
    const std::map<CurveId, int>& circles;
    const Sketch&                 sketch;
    const Eigen::VectorXd&        x;

    [[nodiscard]] Eigen::Vector2d at(PointId id) const
    {
        const auto found = points.find(id);
        return found == points.end() ? Eigen::Vector2d(0.0, 0.0)
                                     : Eigen::Vector2d(x.segment<2>(found->second));
    }
    [[nodiscard]] Eigen::Vector2d along(const SketchCurve& line) const
    {
        return at(line.end) - at(line.start);
    }
    [[nodiscard]] double radius(CurveId id) const
    {
        const SketchCurve& c = sketch.curve(id);
        return c.kind == CurveKind::CIRCLE ? x[circles.at(id)]
                                           : (at(c.start) - at(c.centre)).norm();
    }
    /// Distance from a line, positive on its left.
    [[nodiscard]] double left(const SketchCurve& line, const Eigen::Vector2d& p) const
    {
        return cross(unit(along(line)), p - at(line.start));
    }
};

/// The two points a rule about horizontal or vertical distances is about.
std::pair<PointId, PointId> ends(const Sketch& sketch, const SketchRule& rule)
{
    if (rule.points.size() == 2)
        return {rule.points[0], rule.points[1]};
    const SketchCurve& line = sketch.curve(rule.curves.front());
    return {line.start, line.end};
}
}  // namespace

/// Sizes to reach, relative to the sketch, and which of two mirrored solutions is meant.
struct SketchSolver::Equations
{
    struct Goal
    {
        const SketchRule* rule;
        double            size{0.0};
        double            side{1.0};
    };
    std::vector<Goal> goals;
    int               count{0};
};

namespace
{
int equationsOf(RuleKind kind)
{
    return kind == RuleKind::CONCENTRIC || kind == RuleKind::MIDPOINT || kind == RuleKind::SYMMETRIC
                   || kind == RuleKind::FIXED
               ? 2
               : 1;
}

/// What a dimension measures, signed where it can point either way.
double measured(const View& v, const SketchRule& rule)
{
    const Sketch& s = v.sketch;
    switch (rule.kind)
    {
    case RuleKind::DISTANCE_X:
    case RuleKind::DISTANCE_Y:
    {
        const auto [a, b]       = ends(s, rule);
        const Eigen::Vector2d d = v.at(b) - v.at(a);
        return rule.kind == RuleKind::DISTANCE_X ? d.x() : d.y();
    }
    case RuleKind::DISTANCE:
        if (rule.points.size() == 1)
            return v.left(s.curve(rule.curves[0]), v.at(rule.points[0]));
        if (rule.curves.size() == 2)
        {
            const SketchCurve& other = s.curve(rule.curves[1]);
            return v.left(s.curve(rule.curves[0]), 0.5 * (v.at(other.start) + v.at(other.end)));
        }
        {
            const auto [a, b] = ends(s, rule);
            return (v.at(b) - v.at(a)).norm();
        }
    case RuleKind::RADIUS:
        return v.radius(rule.curves[0]);
    case RuleKind::DIAMETER:
        return 2.0 * v.radius(rule.curves[0]);
    case RuleKind::ANGLE:
    {
        const Eigen::Vector2d a = v.along(s.curve(rule.curves[0]));
        const Eigen::Vector2d b = (rule.turned ? -1.0 : 1.0) * v.along(s.curve(rule.curves[1]));
        return std::atan2(cross(a, b), a.dot(b));
    }
    default:
        return 0.0;
    }
}

/// Dimensions whose sign only says on which side something lies.
bool unsignedSize(RuleKind kind) { return kind == RuleKind::DISTANCE || kind == RuleKind::ANGLE; }
}  // namespace

SketchSolver::SketchSolver(Sketch& sketch) : m_sketch(sketch)
{
    Eigen::Vector2d low(0.0, 0.0), high(0.0, 0.0);
    for (const auto& [id, position] : sketch.points())
    {
        low  = low.cwiseMin(position);
        high = high.cwiseMax(position);
        if (id == Sketch::ORIGIN)
            continue;
        m_point[id] = m_size;
        m_size += 2;
    }
    double size = (high - low).maxCoeff();
    for (const auto& [id, c] : sketch.curves())
        if (c.kind == CurveKind::CIRCLE)
        {
            m_circle[id] = m_size++;
            size         = std::max(size, c.radius);
        }
    m_scale = size > 0.0 ? size : 1.0;
}

int SketchSolver::indexOf(PointId point) const
{
    const auto found = m_point.find(point);
    return found == m_point.end() ? -1 : found->second;
}

int SketchSolver::indexOf(CurveId circle) const { return m_circle.at(circle); }

Eigen::VectorXd SketchSolver::unknowns() const
{
    Eigen::VectorXd x(m_size);
    for (const auto& [id, at] : m_point)
        x.segment<2>(at) = m_sketch.point(id) / m_scale;
    for (const auto& [id, at] : m_circle)
        x[at] = m_sketch.curve(id).radius / m_scale;
    return x;
}

void SketchSolver::apply(const Eigen::VectorXd& x)
{
    for (const auto& [id, at] : m_point)
        m_sketch.m_points[id] = m_scale * x.segment<2>(at);
    for (const auto& [id, at] : m_circle)
        m_sketch.m_curves[id].radius = m_scale * x[at];
}

SketchSolver::Equations SketchSolver::equations() const
{
    const Eigen::VectorXd x = unknowns();
    const View            v{m_point, m_circle, m_sketch, x};
    Equations             all;
    for (const auto& [id, c] : m_sketch.curves())
        all.count += c.kind == CurveKind::ARC ? 1 : 0;
    for (const auto& [id, rule] : m_sketch.rules())
    {
        if (rule.reference)
            continue;
        Equations::Goal goal{&rule};
        if (rule.isDimension())
        {
            const double size = m_sketch.sizeOf(id);
            goal.size         = rule.kind == RuleKind::ANGLE ? RADIANS * size : size / m_scale;
            if (unsignedSize(rule.kind))
                goal.side = signOf(measured(v, rule) + LEVEL);
        }
        else if (rule.kind == RuleKind::TANGENT)
        {
            const SketchCurve& a = m_sketch.curve(rule.curves[0]);
            const SketchCurve& b = m_sketch.curve(rule.curves[1]);
            if (a.kind == CurveKind::LINE)
                goal.side = signOf(v.left(a, v.at(b.centre)));
            else if (b.kind == CurveKind::LINE)
                goal.side = signOf(v.left(b, v.at(a.centre)));
            else
            {
                // From outside or from within, whichever is nearer.
                const double apart = (v.at(a.centre) - v.at(b.centre)).norm();
                const double r = v.radius(rule.curves[0]), q = v.radius(rule.curves[1]);
                goal.side = std::abs(apart - r - q) < std::abs(apart - std::abs(r - q)) ? 1.0 : -1.0;
            }
        }
        all.goals.push_back(goal);
        all.count += equationsOf(rule.kind);
    }
    return all;
}

Eigen::VectorXd SketchSolver::residual(const Eigen::VectorXd& x, const Equations& goal) const
{
    const View      v{m_point, m_circle, m_sketch, x};
    Eigen::VectorXd r(goal.count);
    Eigen::Index    n = 0;
    for (const auto& [id, c] : m_sketch.curves())
        if (c.kind == CurveKind::ARC)
            r[n++] = (v.at(c.start) - v.at(c.centre)).norm() - (v.at(c.end) - v.at(c.centre)).norm();
    for (const Equations::Goal& g : goal.goals)
    {
        const SketchRule& rule  = *g.rule;
        const auto        curve = [&](std::size_t k) -> const SketchCurve& {
            return m_sketch.curve(rule.curves[k]);
        };
        switch (rule.kind)
        {
        case RuleKind::HORIZONTAL:
        case RuleKind::VERTICAL:
        {
            const auto [a, b]       = ends(m_sketch, rule);
            const Eigen::Vector2d d = v.at(b) - v.at(a);
            r[n++]                  = rule.kind == RuleKind::HORIZONTAL ? d.y() : d.x();
            break;
        }
        case RuleKind::PARALLEL:
            r[n++] = cross(unit(v.along(curve(0))), unit(v.along(curve(1))));
            break;
        case RuleKind::PERPENDICULAR:
            r[n++] = unit(v.along(curve(0))).dot(unit(v.along(curve(1))));
            break;
        case RuleKind::TANGENT:
        {
            const bool         first = curve(0).kind == CurveKind::LINE;
            const SketchCurve &a = curve(first ? 0 : 1), &b = curve(first ? 1 : 0);
            const CurveId      round = rule.curves[first ? 1 : 0];
            const PointId*     p     = shared(a, b);
            if (a.kind == CurveKind::LINE)
                r[n++] = p ? unit(v.along(a)).dot(unit(v.at(*p) - v.at(b.centre)))
                           : g.side * v.left(a, v.at(b.centre)) - v.radius(round);
            else if (p)
                r[n++] = cross(unit(v.at(*p) - v.at(a.centre)), unit(v.at(*p) - v.at(b.centre)));
            else
            {
                const double q = v.radius(rule.curves[0]), s = v.radius(rule.curves[1]);
                r[n++] = (v.at(a.centre) - v.at(b.centre)).norm()
                         - (g.side > 0.0 ? q + s : std::abs(q - s));
            }
            break;
        }
        case RuleKind::EQUAL:
            r[n++] = curve(0).hasDirection()
                         ? v.along(curve(0)).norm() - v.along(curve(1)).norm()
                         : v.radius(rule.curves[0]) - v.radius(rule.curves[1]);
            break;
        case RuleKind::CONCENTRIC:
            r.segment<2>(n) = v.at(curve(0).centre) - v.at(curve(1).centre);
            n += 2;
            break;
        case RuleKind::ON_CURVE:
            r[n++] = curve(0).kind == CurveKind::LINE
                         ? v.left(curve(0), v.at(rule.points[0]))
                         : (v.at(rule.points[0]) - v.at(curve(0).centre)).norm()
                               - v.radius(rule.curves[0]);
            break;
        case RuleKind::MIDPOINT:
            r.segment<2>(n) = v.at(rule.points[0])
                              - 0.5 * (v.at(curve(0).start) + v.at(curve(0).end));
            n += 2;
            break;
        case RuleKind::SYMMETRIC:
        {
            const Eigen::Vector2d a = v.at(rule.points[0]), b = v.at(rule.points[1]);
            r[n++] = v.left(curve(0), 0.5 * (a + b));
            r[n++] = unit(v.along(curve(0))).dot(b - a);
            break;
        }
        case RuleKind::FIXED:
            r.segment<2>(n) = v.at(rule.points[0]) - rule.place / m_scale;
            n += 2;
            break;
        case RuleKind::ANGLE:
            r[n++] = std::remainder(measured(v, rule) - g.side * g.size, 2.0 * std::numbers::pi);
            break;
        default:
            r[n++] = measured(v, rule) - g.side * g.size;
        }
    }
    return r;
}

Eigen::MatrixXd SketchSolver::slopes(const Eigen::VectorXd& x, const Equations& goal) const
{
    Eigen::MatrixXd j(goal.count, m_size);
    Eigen::VectorXd moved = x;
    for (int k = 0; k < m_size; ++k)
    {
        moved[k]                   = x[k] + DIFFERENCE;
        const Eigen::VectorXd more = residual(moved, goal);
        moved[k]                   = x[k] - DIFFERENCE;
        j.col(k)                   = (more - residual(moved, goal)) / (2.0 * DIFFERENCE);
        moved[k]                   = x[k];
    }
    return j;
}

bool SketchSolver::newton(Eigen::VectorXd& x, const Equations& goal,
                          const Eigen::VectorXd& ease) const
{
    if (goal.count == 0)
        return true;
    Eigen::VectorXd r = residual(x, goal);
    for (int step = 0; step < MAX_STEPS; ++step)
    {
        if (!r.allFinite())
            return false;
        if (r.lpNorm<Eigen::Infinity>() < TOLERANCE)
            return true;
        if (m_size == 0)
            return false;
        const Eigen::MatrixXd j = slopes(x, goal) * ease.asDiagonal();
        Eigen::CompleteOrthogonalDecomposition<Eigen::MatrixXd> parts;
        parts.setThreshold(RANK_LIMIT);
        parts.compute(j);
        const Eigen::VectorXd move = -(ease.asDiagonal() * parts.solve(r));
        double                part = 1.0;
        for (int half = 0;; ++half)
        {
            const Eigen::VectorXd next = x + part * move;
            const Eigen::VectorXd q    = residual(next, goal);
            if (q.allFinite() && q.norm() < r.norm())
            {
                x = next;
                r = q;
                break;
            }
            if (half == MAX_HALVING)
                return false;
            part *= 0.5;
        }
    }
    return false;
}

bool SketchSolver::solve(const Eigen::VectorXd& ease)
{
    Equations       goal = equations();
    Eigen::VectorXd x    = unknowns();
    // Large changes of a size go in stages, so that the shape follows instead of folding over.
    std::vector<double> target, now;
    double              change = 0.0;
    {
        const View v{m_point, m_circle, m_sketch, x};
        for (const Equations::Goal& g : goal.goals)
        {
            target.push_back(g.size);
            now.push_back(g.rule->isDimension() ? g.side * measured(v, *g.rule) : g.size);
            change = std::max(change, std::abs(target.back() - now.back()));
        }
    }
    const int stages = std::clamp(static_cast<int>(std::ceil(change / LARGEST)), 1, MAX_STAGES);
    for (int stage = 1; stage <= stages; ++stage)
    {
        const double t = static_cast<double>(stage) / stages;
        for (std::size_t k = 0; k < target.size(); ++k)
            goal.goals[k].size = stage == stages ? target[k] : now[k] + t * (target[k] - now[k]);
        if (!newton(x, goal, ease))
            return false;
    }
    const View v{m_point, m_circle, m_sketch, x};
    for (const auto& [id, c] : m_sketch.curves())
    {
        const double length = c.hasDirection() ? v.along(c).norm() : v.radius(id);
        if (!(length > SHORTEST)
            || (c.kind == CurveKind::ARC && !((v.at(c.end) - v.at(c.start)).norm() > SHORTEST)))
            return false;
    }
    apply(x);
    return true;
}

bool SketchSolver::solve() { return solve(Eigen::VectorXd::Ones(m_size)); }

bool SketchSolver::solveHolding(PointId point)
{
    Eigen::VectorXd ease = Eigen::VectorXd::Ones(m_size);
    if (const int at = indexOf(point); at >= 0)
        ease.segment<2>(at).setConstant(HELD);
    return solve(ease);
}

bool SketchSolver::solveHolding(CurveId circle)
{
    Eigen::VectorXd ease   = Eigen::VectorXd::Ones(m_size);
    ease[indexOf(circle)] = HELD;
    return solve(ease);
}

bool SketchSolver::solveMoving(CurveId arc)
{
    Eigen::VectorXd    ease = Eigen::VectorXd::Constant(m_size, FIRM);
    const SketchCurve& c    = m_sketch.curve(arc);
    for (const PointId point : {c.centre, c.start, c.end})
        if (const int at = indexOf(point); at >= 0)
            ease.segment<2>(at).setOnes();
    return solve(ease);
}

bool SketchSolver::holds() const
{
    const Eigen::VectorXd r = residual(unknowns(), equations());
    return r.size() == 0 || r.lpNorm<Eigen::Infinity>() < HOLDS;
}

int SketchSolver::rank() const
{
    const Equations goal = equations();
    if (goal.count == 0 || m_size == 0)
        return 0;
    Eigen::FullPivLU<Eigen::MatrixXd> parts;
    parts.setThreshold(RANK_LIMIT);
    parts.compute(slopes(unknowns(), goal));
    return static_cast<int>(parts.rank());
}

int SketchSolver::freedom() const { return m_size - rank(); }

std::vector<bool> SketchSolver::free() const
{
    std::vector<bool> result(static_cast<std::size_t>(m_size), true);
    const Equations   goal = equations();
    if (goal.count == 0 || m_size == 0)
        return result;
    Eigen::FullPivLU<Eigen::MatrixXd> parts;
    parts.setThreshold(RANK_LIMIT);
    parts.compute(slopes(unknowns(), goal));
    const Eigen::MatrixXd ways = parts.kernel();  // a zero column if there are none
    for (int k = 0; k < m_size; ++k)
        result[static_cast<std::size_t>(k)] =
            ways.row(k).cwiseAbs().maxCoeff() > RANK_LIMIT * std::max(1.0, ways.cwiseAbs().maxCoeff());
    return result;
}
