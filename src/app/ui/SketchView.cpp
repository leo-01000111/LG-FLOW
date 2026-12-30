#include "ui/SketchView.hpp"

#include "ui/Style.hpp"

#include <QGuiApplication>
#include <QKeyEvent>
#include <QLineEdit>
#include <QLineF>
#include <QMouseEvent>
#include <QPainter>
#include <QRegularExpression>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>

namespace
{
using Eigen::Vector2d;
using Curve = SketchCurve::Kind;
using Kind  = SketchRule::Kind;

constexpr double POINT_REACH = 9.0;   ///< From the cursor to a point that catches it [px].
constexpr double CURVE_REACH = 6.0;
constexpr double LEVEL_REACH = 6.0;   ///< For horizontal, vertical and aligned.
constexpr double DRAG_START  = 4.0;
constexpr double SIZE_GAP    = 30.0;  ///< From a curve to its size [px].
constexpr double MARK        = 16.0;  ///< Side of the mark of a constraint [px].
constexpr double MIN_GRID    = 14.0;  ///< Between grid lines [px].
constexpr double MARGIN      = 90.0;  ///< Around the sketch when all of it is shown [px].
constexpr double DEGREES     = 180.0 / std::numbers::pi;
constexpr double WHOLE       = 1e-12;
constexpr const char* NEW_SIDE = "wall";  ///< Of everything drawn, until it gets a name.

double cross(const Vector2d& a, const Vector2d& b) { return a.x() * b.y() - a.y() * b.x(); }

double length(const QPointF& p) { return std::hypot(p.x(), p.y()); }

/// The size in the fewest digits that say it to a hundred-thousandth.
QString shortNumber(double value)
{
    return QString::number(std::abs(value) < WHOLE ? 0.0 : value, 'g', 5);
}

/// Names that the program gives: d1, d2 and so on.
bool isPlainName(const std::string& name)
{
    return name.size() > 1 && name[0] == 'd'
           && std::ranges::all_of(name.substr(1), [](char c) { return c >= '0' && c <= '9'; });
}

/// Whether a curve ends or has its centre in a point.
bool uses(const SketchCurve& c, PointId id)
{
    return (c.kind != Curve::CIRCLE && (c.start == id || c.end == id))
           || (c.isRound() && c.centre == id);
}
}  // namespace

SketchView::SketchView(SketchEditor& editor, QWidget* parent) : QWidget(parent), m_editor(editor)
{
    setObjectName("sketchView");
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setAccessibleName("Sketch");
    setMinimumSize(300, 220);
    m_box = makeOwned<QLineEdit>(this);
    m_box->setObjectName("sketchSize");
    m_box->setAccessibleName("Size");
    m_box->setToolTip("A number, a formula with other sizes, or name = size. Enter to take it.");
    m_box->setFont(Style::monoFont());
    m_box->installEventFilter(this);
    m_box->hide();
    connect(&m_editor, &SketchEditor::changed, this, [this] {
        const Sketch& s = m_editor.sketch();
        if (m_chain && !s.points().contains(*m_chain))
            forget();
        std::erase_if(m_measured.points, [&](PointId id) { return !s.points().contains(id); });
        std::erase_if(m_measured.curves, [&](CurveId id) { return !s.curves().contains(id); });
        if (m_boxRule && !s.rules().contains(*m_boxRule))
            closeBox(false);
        if (m_fitted && !m_dragging && m_places.empty() && !m_chain && s.curves().size() < 2)
            fit();
        layOutRules();
        update();
    });
    connect(&m_editor, &SketchEditor::selectionChanged, this, [this] {
        layOutRules();
        update();
    });
}

void SketchView::setTool(SketchTool tool)
{
    closeBox(true);
    forget();
    if (tool != m_tool)
    {
        m_tool = tool;
        emit toolChanged(tool);
    }
    setCursor(tool == SketchTool::SELECT ? Qt::ArrowCursor : Qt::CrossCursor);
    say();
    update();
}

void SketchView::setRulesShown(bool on)
{
    m_rulesShown = on;
    layOutRules();
    update();
}

void SketchView::forget()
{
    m_places.clear();
    m_chain.reset();
    m_typed.clear();
    m_measured = {};
    m_band.reset();
}

void SketchView::cancel()
{
    if (m_box->isVisible())
        closeBox(false);
    else if (!m_places.empty() || m_chain || !m_measured.isEmpty() || !m_typed.isEmpty())
        forget();
    else if (m_tool != SketchTool::SELECT)
        setTool(SketchTool::SELECT);
    else
        m_editor.select({});
    say();
    update();
}

// --- The view ---------------------------------------------------------------------------------

QPointF SketchView::pixelOf(const Vector2d& place) const
{
    return {0.5 * width() + m_scale * (place.x() - m_centre.x()),
            0.5 * height() - m_scale * (place.y() - m_centre.y())};
}

Vector2d SketchView::placeOf(const QPointF& pixel) const
{
    return {m_centre.x() + (pixel.x() - 0.5 * width()) / m_scale,
            m_centre.y() - (pixel.y() - 0.5 * height()) / m_scale};
}

QRectF SketchView::extent() const
{
    const Sketch& s = m_editor.sketch();
    QRectF        all;
    const auto    take = [&all](const Vector2d& low, const Vector2d& high) {
        // QRectF ignores those without an area.
        const double tiny = 1e-9;
        all |= QRectF(low.x(), low.y(), std::max(high.x() - low.x(), tiny),
                      std::max(high.y() - low.y(), tiny));
    };
    for (const auto& [id, c] : s.curves())
    {
        if (c.kind != Curve::CIRCLE)
            take(s.point(c.start).cwiseMin(s.point(c.end)), s.point(c.start).cwiseMax(s.point(c.end)));
        if (c.kind == Curve::OUTLINE)
            for (const DrawnCurve& piece : s.loopOf(id))
                take(piece.start, piece.start);
        if (c.isRound())
        {
            const Vector2d r = Vector2d::Constant(s.radius(id));
            const Vector2d m = s.point(c.centre);
            // Only the quarters that an arc passes through.
            for (const Vector2d& d : {Vector2d(1, 0), Vector2d(0, 1), Vector2d(-1, 0), Vector2d(0, -1)})
            {
                const Vector2d p = m + r.x() * d;
                if ((nearestOn(id, p) - p).norm() < 1e-6 * r.x())
                    take(p, p);
            }
        }
    }
    return all;
}

void SketchView::fit()
{
    const QRectF all = extent();
    m_fitted         = true;
    if (all.isNull() || !(std::max(all.width(), all.height()) > 1e-8))
    {
        m_centre = {0.5 * m_sheet.width(), 0.5 * m_sheet.height()};
        m_scale  = 0.75 * std::min(width() / m_sheet.width(), height() / m_sheet.height());
    }
    else
    {
        const double margin = std::min(MARGIN, 0.2 * std::min(width(), height()));
        const double beside = std::min(1.5 * MARGIN, 0.2 * width());  // texts are wider than high
        m_centre = {all.center().x(), all.center().y()};
        m_scale  = std::min((width() - 2.0 * beside) / all.width(),
                            (height() - 2.0 * margin) / all.height());
    }
    m_scale = std::clamp(m_scale, 1e-3, 1e9);
    layOutRules();
    update();
}

void SketchView::setSheet(double width, double height)
{
    if (width > 0.0 && height > 0.0)
        m_sheet = {width, height};
}

void SketchView::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    if (m_fitted)
        fit();
    layOutRules();
}

void SketchView::wheelEvent(QWheelEvent* event)
{
    const Vector2d under  = placeOf(event->position());
    const double   factor = std::pow(1.0015, event->angleDelta().y());
    m_scale  = std::clamp(m_scale * factor, 1e-3, 1e9);
    m_fitted = false;
    m_centre += under - placeOf(event->position());
    closeBox(true);
    layOutRules();
    update();
    event->accept();
}

double SketchView::gridStep() const
{
    const double least = MIN_GRID / m_scale;
    const double power = std::pow(10.0, std::floor(std::log10(least)));
    for (const double part : {1.0, 2.0, 5.0})
        if (part * power >= least)
            return part * power;
    return 10.0 * power;
}

void SketchView::insertOutline(std::vector<Vector2d> corners)
{
    if (corners.empty())
        return;
    setTool(SketchTool::SELECT);
    Vector2d low = corners.front(), high = low;
    for (const Vector2d& p : corners)
    {
        low  = low.cwiseMin(p);
        high = high.cwiseMax(p);
    }
    const double   step = gridStep();
    const Vector2d to(step * std::round(m_centre.x() / step), step * std::round(m_centre.y() / step));
    for (Vector2d& p : corners)
        p += to - 0.5 * (low + high);
    CurveId    id{};
    const bool seen = pixels(high.x() - low.x()) < width() && pixels(high.y() - low.y()) < height()
                      && pixels((high - low).maxCoeff()) > 4.0 * POINT_REACH;
    if (!m_editor.change([&](Sketch& s) {
            id = s.addOutline(corners, NEW_SIDE);
            return SketchChange::DONE;
        }))
        return;
    m_editor.select({.curves = {id}});
    if (!seen)
        fit();
    emit hintChanged("Drag it to move it, or one of its ends to turn and scale it. D gives it a size");
}

Vector2d SketchView::middle() const
{
    const QRectF all = extent();
    return {all.center().x(), all.center().y()};
}

// --- What is where ----------------------------------------------------------------------------

QPainterPath SketchView::pathOf(const DrawnCurve& c) const
{
    QPainterPath path(pixelOf(c.start));
    if (std::abs(c.angle) > 0.0)
    {
        const double   r = pixels((c.start - c.centre).norm());
        const QPointF  m = pixelOf(c.centre);
        const Vector2d out = c.start - c.centre;
        path.arcTo(QRectF(m.x() - r, m.y() - r, 2 * r, 2 * r),
                   DEGREES * std::atan2(out.y(), out.x()), DEGREES * c.angle);
    }
    else
        path.lineTo(pixelOf(c.end));
    return path;
}

QPainterPath SketchView::pathOf(CurveId id) const
{
    const Sketch&      s = m_editor.sketch();
    const SketchCurve& c = s.curve(id);
    if (c.kind == Curve::CIRCLE)
    {
        QPainterPath path;
        path.addEllipse(pixelOf(s.point(c.centre)), pixels(c.radius), pixels(c.radius));
        return path;
    }
    if (c.kind == Curve::OUTLINE)
    {
        QPolygonF corners;
        for (const DrawnCurve& piece : s.loopOf(id))
            corners << pixelOf(piece.start);
        QPainterPath path;
        path.addPolygon(corners);
        path.closeSubpath();
        return path;
    }
    return pathOf(s.drawn(id, true));
}

Vector2d SketchView::nearestOn(CurveId id, const Vector2d& place) const
{
    const Sketch&      s = m_editor.sketch();
    const SketchCurve& c = s.curve(id);
    const auto onLine = [&place](const Vector2d& a, const Vector2d& b) -> Vector2d {
        const Vector2d d = b - a;
        const double   t = d.squaredNorm() > 0.0 ? (place - a).dot(d) / d.squaredNorm() : 0.0;
        return a + std::clamp(t, 0.0, 1.0) * d;
    };
    if (c.kind == Curve::LINE)
        return onLine(s.point(c.start), s.point(c.end));
    if (c.kind == Curve::OUTLINE)
    {
        Vector2d best  = s.point(c.start);
        double   least = std::numeric_limits<double>::max();
        for (const DrawnCurve& piece : s.loopOf(id))
            if (const Vector2d p = onLine(piece.start, piece.end); (p - place).squaredNorm() < least)
            {
                least = (p - place).squaredNorm();
                best  = p;
            }
        return best;
    }
    const Vector2d m   = s.point(c.centre);
    const Vector2d out = place - m;
    const double   r   = s.radius(id);
    if (!(out.norm() > 0.0))
        return m + Vector2d(r, 0.0);
    const Vector2d on = m + r * out.normalized();
    if (c.kind == Curve::CIRCLE)
        return on;
    const DrawnCurve arc = s.drawn(id, true);
    const Vector2d   u   = arc.start - m;
    double           at  = std::atan2(cross(u, out), u.dot(out));
    at += at < 0.0 ? 2.0 * std::numbers::pi : 0.0;
    if (at <= arc.angle)
        return on;
    return (place - arc.start).norm() < (place - arc.end).norm() ? arc.start : arc.end;
}

std::optional<PointId> SketchView::pointAt(const QPointF& pixel) const
{
    std::optional<PointId> best;
    double                 least = POINT_REACH;
    for (const auto& [id, place] : m_editor.sketch().points())
        if (const double d = length(pixelOf(place) - pixel); d < least)
        {
            least = d;
            best  = id;
        }
    return best;
}

std::optional<CurveId> SketchView::curveAt(const QPointF& pixel) const
{
    std::optional<CurveId> best;
    double                 least = CURVE_REACH;
    const Vector2d         place = placeOf(pixel);
    for (const auto& [id, c] : m_editor.sketch().curves())
        if (const double d = pixels((nearestOn(id, place) - place).norm()); d < least)
        {
            least = d;
            best  = id;
        }
    return best;
}

std::optional<RuleId> SketchView::ruleAt(const QPointF& pixel) const
{
    for (const auto& [id, shape] : m_sizes)
        if (shape.box.contains(pixel))
            return id;
    for (const Mark& mark : m_marks)
        if (mark.box.contains(pixel))
            return mark.rule;
    return std::nullopt;
}

SketchView::Snap SketchView::snapAt(const QPointF& pixel, const Snap* from) const
{
    const Sketch& s = m_editor.sketch();
    Snap          snap{.place = placeOf(pixel), .cursor = placeOf(pixel)};
    if (QGuiApplication::keyboardModifiers() & Qt::ControlModifier)
        return snap;
    if (const auto point = pointAt(pixel))
    {
        snap.point = point;
        snap.place = s.point(*point);
        return snap;
    }
    for (const auto& [id, c] : s.curves())
        if (c.kind == Curve::LINE)
        {
            const Vector2d half = 0.5 * (s.point(c.start) + s.point(c.end));
            if (length(pixelOf(half) - pixel) < POINT_REACH
                && pixels((s.point(c.end) - s.point(c.start)).norm()) > 4.0 * POINT_REACH)
                return {.place = half, .cursor = snap.cursor, .curve = id, .middle = true};
        }
    // Nothing can be tied to the edge of an outline, only to its ends.
    if (const auto curve = curveAt(pixel); curve && s.curve(*curve).kind != Curve::OUTLINE)
    {
        snap.curve = curve;
        snap.place = nearestOn(*curve, snap.place);
        return snap;
    }
    const double   step = gridStep();
    const Vector2d free = snap.place;
    snap.place          = {step * std::round(free.x() / step), step * std::round(free.y() / step)};
    // Level with a point somewhere else, which only guides the eye.
    double leastX = LEVEL_REACH, leastY = LEVEL_REACH;
    std::optional<Vector2d> above, beside;
    for (const auto& [id, p] : s.points())
    {
        if (const double d = pixels(std::abs(p.x() - free.x())); d < leastX)
        {
            leastX = d;
            above  = p;
        }
        if (const double d = pixels(std::abs(p.y() - free.y())); d < leastY)
        {
            leastY = d;
            beside = p;
        }
    }
    if (above)
    {
        snap.place.x() = above->x();
        snap.aligned.push_back(*above);
    }
    if (beside)
    {
        snap.place.y() = beside->y();
        snap.aligned.push_back(*beside);
    }
    if (from && (m_tool == SketchTool::LINE))
    {
        const Vector2d d = free - from->place;
        if (pixels(std::abs(d.y())) < LEVEL_REACH && pixels(std::abs(d.x())) > 2 * LEVEL_REACH)
        {
            snap.place.y()  = from->place.y();
            snap.horizontal = true;
        }
        else if (pixels(std::abs(d.x())) < LEVEL_REACH && pixels(std::abs(d.y())) > 2 * LEVEL_REACH)
        {
            snap.place.x() = from->place.x();
            snap.vertical  = true;
        }
    }
    return snap;
}

// --- Drawing ----------------------------------------------------------------------------------

PointId SketchView::pointFor(Sketch& sketch, const Snap& snap)
{
    if (snap.point && sketch.points().contains(*snap.point))
        return *snap.point;
    const PointId id = sketch.addPoint(snap.place);
    if (snap.curve && sketch.curves().contains(*snap.curve))
        // A catch that cannot hold is no reason to refuse the point.
        static_cast<void>(sketch.add({.kind   = snap.middle ? Kind::MIDPOINT : Kind::ON_CURVE,
                                      .points = {id},
                                      .curves = {*snap.curve}}));
    return id;
}

void SketchView::click(const QPointF& pixel, bool more)
{
    switch (m_tool)
    {
    case SketchTool::SELECT:
        if (const auto rule = ruleAt(pixel))
            m_editor.pick(*rule, more);
        else if (const auto point = pointAt(pixel))
            m_editor.pick(*point, more);
        else if (const auto curve = curveAt(pixel))
            m_editor.pick(*curve, more);
        else if (!more)
            m_editor.select({});
        break;
    case SketchTool::LINE:
        clickLine(snapAt(pixel, m_places.empty() ? nullptr : &m_places.back()));
        break;
    case SketchTool::ARC:
        clickArc(snapAt(pixel, nullptr));
        break;
    case SketchTool::CIRCLE:
        clickCircle(snapAt(pixel, nullptr), {});
        break;
    case SketchTool::RECTANGLE:
        clickRectangle(snapAt(pixel, nullptr), {}, {});
        break;
    case SketchTool::SIZE:
        clickSize(pixel);
        break;
    case SketchTool::FILLET:
        clickFillet(pixel);
        break;
    case SketchTool::TRIM:
        if (const auto curve = curveAt(pixel))
            m_editor.change([&](Sketch& s) { return s.trim(*curve, placeOf(pixel)); });
        break;
    }
    say();
    update();
}

void SketchView::clickLine(const Snap& snap)
{
    if (m_places.empty())
    {
        m_places = {snap};
        return;
    }
    const Snap from = m_places.back();
    if (pixels((snap.place - from.place).norm()) < DRAG_START || (snap.point && snap.point == from.point))
        return;
    const bool closes = snap.point.has_value() || (snap.curve && !snap.middle);
    PointId    end{};
    const bool drawn = m_editor.change([&](Sketch& s) {
        const PointId start = pointFor(s, from);
        end                 = pointFor(s, snap);
        const CurveId line  = s.addLine(start, end, NEW_SIDE);
        if (snap.horizontal || snap.vertical)
            static_cast<void>(s.add({.kind   = snap.horizontal ? Kind::HORIZONTAL : Kind::VERTICAL,
                                     .curves = {line}}));
        if (!m_typed.isEmpty() && s.add({.kind = Kind::DISTANCE, .curves = {line},
                                         .size = m_typed.toStdString()}) == SketchChange::CONFLICT)
            return SketchChange::CONFLICT;
        return SketchChange::DONE;
    });
    m_typed.clear();
    if (!drawn)
        return;
    if (closes)
    {
        forget();
        return;
    }
    m_chain  = end;
    m_places = {Snap{.place = m_editor.sketch().point(end), .point = end}};
}

std::optional<DrawnCurve> SketchView::pendingArc(const Snap& through, CurveId* tangent) const
{
    if (m_places.size() != 2)
        return std::nullopt;
    const Sketch&  s = m_editor.sketch();
    const Vector2d a = m_places[0].place, b = m_places[1].place, p = through.place;
    const Vector2d chord = b - a;
    const auto     arc   = [&](const Vector2d& centre, bool left) {
        const Vector2d u = a - centre, v = b - centre;
        double         angle = std::atan2(cross(u, v), u.dot(v));
        // Counter-clockwise if the arc lies on the right of the way from a to b.
        if (!left && angle < 0.0)
            angle += 2.0 * std::numbers::pi;
        if (left && angle > 0.0)
            angle -= 2.0 * std::numbers::pi;
        return DrawnCurve{a, b, centre, angle, NEW_SIDE};
    };
    const bool left = cross(chord, p - a) > 0.0;
    // An arc that goes on smoothly from a line or an arc, if the cursor is near it. The grid must not
    // pull the cursor away from there.
    const Vector2d            near  = through.point || through.curve ? p : through.cursor;
    double                    least = POINT_REACH;
    std::optional<DrawnCurve> smooth;
    for (const std::size_t k : {std::size_t{0}, std::size_t{1}})
    {
        const std::optional<PointId> joint = m_places[k].point;
        if (!joint)
            continue;
        for (const auto& [id, c] : s.curves())
        {
            if (c.construction || c.isClosed() || (c.start != *joint && c.end != *joint))
                continue;
            const Vector2d at = s.point(*joint), other = k == 0 ? b : a;
            const Vector2d d  = c.kind == Curve::LINE ? Vector2d(s.point(c.end) - s.point(c.start))
                                                      : Vector2d(at - s.point(c.centre));
            // Towards the centre: across a line, along the radius of an arc.
            const Vector2d n  = (c.kind == Curve::LINE ? Vector2d(-d.y(), d.x()) : d).normalized();
            const double   up = 2.0 * n.dot(other - at);
            if (std::abs(up) < 1e-9 * chord.norm())
                continue;
            const Vector2d centre = at + (other - at).squaredNorm() / up * n;
            const double   away   = pixels(std::abs((near - centre).norm() - (at - centre).norm()));
            if (away < least)
            {
                least  = away;
                smooth = arc(centre, cross(chord, near - a) > 0.0);
                if (tangent)
                    *tangent = id;
            }
        }
    }
    if (smooth)
        return smooth;
    const double twice = 2.0 * cross(chord, p - a);
    if (std::abs(twice) < 1e-4 * chord.squaredNorm())
        return std::nullopt;
    const Vector2d q = p - a;
    const Vector2d centre =
        a + Vector2d(q.y() * chord.squaredNorm() - chord.y() * q.squaredNorm(),
                     chord.x() * q.squaredNorm() - q.x() * chord.squaredNorm()) / twice;
    return arc(centre, left);
}

void SketchView::clickArc(const Snap& snap)
{
    if (m_places.size() < 2)
    {
        if (m_places.empty() || pixels((snap.place - m_places[0].place).norm()) > DRAG_START)
            m_places.push_back(snap);
        return;
    }
    CurveId    tangent{};
    const auto arc = pendingArc(snap, &tangent);
    if (!arc)
        return;
    const std::vector<Snap> places = m_places;
    m_editor.change([&](Sketch& s) {
        PointId start = pointFor(s, places[0]), end = pointFor(s, places[1]);
        if (arc->angle < 0.0)
            std::swap(start, end);
        const CurveId id = s.addArc(s.addPoint(arc->centre), start, end, NEW_SIDE);
        if (tangent != CurveId{})
            static_cast<void>(s.add({.kind = Kind::TANGENT, .curves = {tangent, id}}));
        return SketchChange::DONE;
    });
    forget();
}

void SketchView::clickCircle(const Snap& snap, const QString& size)
{
    if (m_places.empty())
    {
        m_places = {snap};
        return;
    }
    const Snap   centre = m_places[0];
    const double r      = (snap.place - centre.place).norm();
    if (size.isEmpty() && pixels(r) < DRAG_START)
        return;
    m_editor.change([&](Sketch& s) {
        const CurveId id = s.addCircle(pointFor(s, centre), std::max(r, 1.0 / m_scale),
                                       NEW_SIDE);
        if (!size.isEmpty())
            return s.add({.kind = Kind::DIAMETER, .curves = {id}, .size = size.toStdString()});
        if (snap.point || snap.curve)
            static_cast<void>(s.add({.kind = Kind::ON_CURVE, .points = {pointFor(s, snap)}, .curves = {id}}));
        return SketchChange::DONE;
    });
    forget();
}

void SketchView::clickRectangle(const Snap& snap, const QString& width, const QString& height)
{
    if (m_places.empty())
    {
        m_places = {snap};
        return;
    }
    const Snap from = m_places[0];
    Snap       to   = snap;
    if (width.isEmpty() && (pixels(std::abs(to.place.x() - from.place.x())) < DRAG_START
                            || pixels(std::abs(to.place.y() - from.place.y())) < DRAG_START))
        return;
    if (!width.isEmpty())
    {
        // The typed sizes say how large; the cursor only says on which side.
        const double tiny = 10.0 / m_scale;
        to       = {.place = snap.place};
        for (int k = 0; k < 2; ++k)
            if (std::abs(to.place[k] - from.place[k]) < tiny)
                to.place[k] = from.place[k] + tiny;
    }
    m_editor.change([&](Sketch& s) {
        const std::vector<CurveId> lines = s.addRectangle(from.place, to.place, NEW_SIDE);
        for (const Snap& corner : {from, to})
        {
            if (!corner.point && !corner.curve)
                continue;
            for (const CurveId line : lines)
                if (const PointId p = s.curve(line).start;
                    (s.point(p) - corner.place).norm() < 1e-9 * (to.place - from.place).norm())
                {
                    if (corner.point)
                        static_cast<void>(s.join(*corner.point, p));
                    else
                        static_cast<void>(s.add({.kind = corner.middle ? Kind::MIDPOINT : Kind::ON_CURVE,
                                                 .points = {p}, .curves = {*corner.curve}}));
                    break;
                }
        }
        if (!width.isEmpty())
            for (const auto& [line, size] : {std::pair{lines[0], width}, std::pair{lines[1], height}})
                if (!size.isEmpty()
                    && s.add({.kind = Kind::DISTANCE, .curves = {line}, .size = size.toStdString()})
                           == SketchChange::CONFLICT)
                    return SketchChange::CONFLICT;
        return SketchChange::DONE;
    });
    forget();
}

void SketchView::finishTyped()
{
    const QStringList sizes = m_typed.split(QRegularExpression("[,;x]"), Qt::SkipEmptyParts);
    if (m_places.empty() || sizes.isEmpty())
        return;
    const Snap from = m_places.back();
    Snap       to   = snapAt(m_cursor, &from);
    switch (m_tool)
    {
    case SketchTool::LINE:
    {
        // In the direction of the cursor, as long as was typed.
        bool           ok   = false;
        const double   size = m_typed.toDouble(&ok);
        const Vector2d d    = to.place - from.place;
        if (d.norm() > 0.0 && ok && size > 0.0 && !to.point && !to.curve)
            to.place = from.place + size * d.normalized();
        clickLine(to);
        break;
    }
    case SketchTool::CIRCLE:
        clickCircle(to, m_typed);
        break;
    case SketchTool::RECTANGLE:
        clickRectangle(to, sizes[0].trimmed(), sizes.value(1).trimmed());
        break;
    default:
        break;
    }
    m_typed.clear();
    say();
    update();
}

void SketchView::clickFillet(const QPointF& pixel)
{
    const auto corner = pointAt(pixel);
    if (!corner)
        return;
    const Sketch& s = m_editor.sketch();
    QString       size = m_filletSize;
    if (size.isEmpty())
    {
        double least = 1e300;
        for (const auto& [id, c] : s.curves())
            if (c.kind == Curve::LINE && !c.construction && uses(c, *corner))
                least = std::min(least, (s.point(c.end) - s.point(c.start)).norm());
        if (least > 1e299)
            return;
        // A fifth of the shorter side, in round numbers.
        const double wanted = 0.2 * least, power = std::pow(10.0, std::floor(std::log10(wanted)));
        size = QString::number(std::max(1.0, std::floor(wanted / power)) * power, 'g', 3);
    }
    if (m_editor.change([&](Sketch& sketch) { return sketch.fillet(*corner, size.toStdString()); }))
        editSize(m_editor.sketch().rules().rbegin()->first);
}

std::optional<SketchRule> SketchView::pendingSize(const QPointF& pixel) const
{
    const Sketch&  s     = m_editor.sketch();
    const Vector2d label = placeOf(pixel);
    SketchRule     rule{.points = m_measured.points, .curves = m_measured.curves};
    rule.label = label;
    const auto fits = [&](Kind kind) {
        rule.kind = kind;
        return s.fits(rule);
    };
    if (m_measured.isEmpty())
        return std::nullopt;
    if (rule.points.empty() && rule.curves.size() == 1 && s.curve(rule.curves[0]).isRound())
        return fits(s.curve(rule.curves[0]).kind == Curve::CIRCLE ? Kind::DIAMETER : Kind::RADIUS)
                   ? std::optional(rule)
                   : std::nullopt;
    if (rule.curves.size() == 2 && rule.points.empty())
    {
        if (!fits(Kind::ANGLE))
            return std::nullopt;
        const auto along = [&](CurveId id) -> Vector2d {
            return (s.point(s.curve(id).end) - s.point(s.curve(id).start)).normalized();
        };
        if (std::abs(cross(along(rule.curves[0]), along(rule.curves[1]))) < 1e-6
            && fits(Kind::DISTANCE))
            return rule;
        rule.kind = Kind::ANGLE;
        return rule;
    }
    if (!fits(Kind::DISTANCE))
        return std::nullopt;
    if (!fits(Kind::DISTANCE_X))
    {
        rule.kind = Kind::DISTANCE;
        return rule;
    }
    // Along the slope, across or up: whichever way the text is pulled.
    const auto [a, b] = rule.points.size() == 2
                            ? std::pair{s.point(rule.points[0]), s.point(rule.points[1])}
                            : std::pair{s.point(s.curve(rule.curves[0]).start),
                                        s.point(s.curve(rule.curves[0]).end)};
    const Vector2d low = a.cwiseMin(b), high = a.cwiseMax(b), d = b - a;
    const double   flat = 1e-6 * d.norm();
    rule.kind           = Kind::DISTANCE;
    if (std::abs(d.x()) > flat && std::abs(d.y()) > flat)
    {
        const bool beyondX = label.x() < low.x() || label.x() > high.x();
        const bool beyondY = label.y() < low.y() || label.y() > high.y();
        if (beyondY && !beyondX)
            rule.kind = Kind::DISTANCE_X;
        else if (beyondX && !beyondY)
            rule.kind = Kind::DISTANCE_Y;
    }
    return rule;
}

void SketchView::clickSize(const QPointF& pixel)
{
    if (const auto rule = ruleAt(pixel); rule && m_editor.sketch().rules().at(*rule).isDimension())
    {
        m_measured = {};
        editSize(*rule);
        return;
    }
    // Points and curves are picked as long as there is a size for them together.
    SketchEditor::Selection next = m_measured;
    if (const auto point = pointAt(pixel))
        next.points.push_back(*point);
    else if (const auto curve = curveAt(pixel))
        next.curves.push_back(*curve);
    else
    {
        const auto rule = pendingSize(pixel);
        m_measured      = {};
        RuleId id{};
        if (!rule)
            return;
        if (m_editor.change([&](Sketch& s) {
                const SketchChange result = s.add(*rule, &id);
                return result;
            }))
        {
            m_editor.select({.rules = {id}});
            if (!m_editor.sketch().rules().at(id).reference)
                editSize(id);
            else
                emit m_editor.failed("This size follows from the others, so it is only shown.");
        }
        return;
    }
    const SketchEditor::Selection before = std::exchange(m_measured, next);
    const bool onePoint = m_measured.points.size() == 1 && m_measured.curves.empty();
    if (!onePoint && !pendingSize(pixel))
    {
        m_measured = before;
        emit m_editor.failed("There is no size between those.");
    }
}

// --- Mouse and keys ---------------------------------------------------------------------------

void SketchView::mousePressEvent(QMouseEvent* event)
{
    setFocus(Qt::MouseFocusReason);
    closeBox(true);
    m_pressed  = event->position();
    m_cursor   = event->position();
    m_button   = event->button();
    m_dragging = false;
    m_grabbed  = placeOf(m_pressed);
    m_dragPoint.reset();
    m_dragCurve.reset();
    m_dragSize.reset();
    if (m_button != Qt::LeftButton || m_tool != SketchTool::SELECT)
        return;
    if (const auto rule = ruleAt(m_pressed))
    {
        if (m_editor.sketch().rules().at(*rule).isDimension())
            m_dragSize = rule;
    }
    else if (const auto point = pointAt(m_pressed))
        m_dragPoint = point;
    else
        m_dragCurve = curveAt(m_pressed);
}

void SketchView::drag(const QPointF& pixel)
{
    const Sketch&  s     = m_editor.sketch();
    const Vector2d place = placeOf(pixel);
    if (m_dragSize)
        m_editor.dragTo([&](Sketch& sketch) { sketch.placeLabel(*m_dragSize, place); });
    else if (m_dragPoint)
    {
        const double   step = gridStep();
        const bool     exact = QGuiApplication::keyboardModifiers() & Qt::ControlModifier;
        const Vector2d to =
            exact ? place
                  : Vector2d(step * std::round(place.x() / step), step * std::round(place.y() / step));
        m_editor.dragTo([&](Sketch& sketch) { sketch.drag(*m_dragPoint, to); });
    }
    else if (m_dragCurve)
    {
        const SketchCurve c = s.curve(*m_dragCurve);
        if (c.kind == Curve::CIRCLE)
            m_editor.dragTo([&](Sketch& sketch) {
                sketch.dragRadius(*m_dragCurve, (place - sketch.point(c.centre)).norm());
            });
        else if (c.kind == Curve::ARC)
            m_editor.dragTo([&](Sketch& sketch) {
                const Vector2d m = sketch.point(c.centre), out = sketch.point(c.start) - m;
                sketch.drag(c.start, m + (place - m).norm() * out.normalized());
            });
        else
            m_editor.dragTo([&](Sketch& sketch) {
                for (const auto& [id, from] : m_dragFrom)
                    sketch.drag(id, from + place - m_grabbed);
            });
    }
}

void SketchView::mouseMoveEvent(QMouseEvent* event)
{
    m_cursor = event->position();
    m_inside = true;
    if (m_button == Qt::MiddleButton || m_button == Qt::RightButton)
    {
        if (length(m_cursor - m_pressed) > DRAG_START)
            m_dragging = true;
        if (m_dragging)
        {
            m_fitted = false;
            m_centre += m_grabbed - placeOf(m_cursor);
            layOutRules();
        }
    }
    else if (m_button == Qt::LeftButton && m_tool == SketchTool::SELECT)
    {
        if (!m_dragging && length(m_cursor - m_pressed) > DRAG_START)
        {
            m_dragging = true;
            m_dragFrom.clear();
            const Sketch& s = m_editor.sketch();
            if (m_dragCurve && s.curve(*m_dragCurve).hasDirection())
                for (const PointId id : {s.curve(*m_dragCurve).start, s.curve(*m_dragCurve).end})
                    m_dragFrom.emplace_back(id, s.point(id));
            if (m_dragPoint || m_dragCurve || m_dragSize)
                m_editor.beginDrag();
        }
        if (m_dragging && (m_dragPoint || m_dragCurve || m_dragSize))
            drag(m_cursor);
        else if (m_dragging)
            m_band = QRectF(m_pressed, m_cursor).normalized();
    }
    if (m_tool == SketchTool::SELECT && m_button == Qt::NoButton)
        setCursor(ruleAt(m_cursor) || pointAt(m_cursor) || curveAt(m_cursor) ? Qt::PointingHandCursor
                                                                             : Qt::ArrowCursor);
    say();
    update();
}

void SketchView::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() != m_button)
        return;
    const bool more = event->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier);
    const bool dragged = m_dragging;
    const Qt::MouseButton button = m_button;
    m_button   = Qt::NoButton;
    m_dragging = false;
    if (button == Qt::RightButton && !dragged)
        cancel();
    if (button != Qt::LeftButton)
        return;
    if (!dragged || m_tool != SketchTool::SELECT)
        // A press, a drag and a release draw a line or a rectangle just as two clicks do.
        click(m_places.empty() && dragged ? m_pressed : event->position(), more);
    else if (m_band)
    {
        const Sketch& s = m_editor.sketch();
        SketchEditor::Selection chosen = more ? m_editor.selection() : SketchEditor::Selection{};
        for (const auto& [id, c] : s.curves())
            if (m_band->contains(pathOf(id).boundingRect()) && std::ranges::find(chosen.curves, id) == chosen.curves.end())
                chosen.curves.push_back(id);
        m_band.reset();
        m_editor.select(chosen);
    }
    else
        m_editor.endDrag();
    update();
}

void SketchView::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && m_tool == SketchTool::SELECT)
    {
        if (const auto rule = ruleAt(event->position());
            rule && m_editor.sketch().rules().at(*rule).isDimension())
            editSize(*rule);
        return;
    }
    // The second click of a pair that ends a row of lines.
    if (m_tool == SketchTool::LINE)
        forget();
    update();
}

void SketchView::leaveEvent(QEvent*)
{
    m_inside = false;
    update();
}

bool SketchView::focusNextPrevChild(bool next)
{
    // Tab goes from the width to the height of a rectangle that is being typed.
    return !(m_tool == SketchTool::RECTANGLE && !m_typed.isEmpty()) && QWidget::focusNextPrevChild(next);
}

void SketchView::keyPressEvent(QKeyEvent* event)
{
    const QString text = event->text();
    const bool    begun = !m_places.empty()
                       && (m_tool == SketchTool::LINE || m_tool == SketchTool::CIRCLE
                           || m_tool == SketchTool::RECTANGLE);
    const bool plain = !(event->modifiers() & (Qt::ControlModifier | Qt::AltModifier));
    if (event->key() == Qt::Key_Escape)
        cancel();
    else if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)
    {
        if (!m_typed.isEmpty())
            finishTyped();
        else
            forget();
    }
    else if (event->key() == Qt::Key_Backspace && !m_typed.isEmpty())
        m_typed.chop(1);
    else if (event->key() == Qt::Key_Tab && begun && !m_typed.isEmpty())
        m_typed += m_typed.contains(',') ? "" : ",";
    else if (event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace)
        m_editor.removeSelected();
    else if (event->key() == Qt::Key_Home)
        fit();
    else if (begun && plain && !text.isEmpty() && text[0].isPrint()
             && (!m_typed.isEmpty() || text[0].isDigit() || text[0] == '.'))
        m_typed += text;
    else
    {
        constexpr std::array<std::pair<int, SketchTool>, 8> KEYS{{{Qt::Key_S, SketchTool::SELECT},
                                                                  {Qt::Key_L, SketchTool::LINE},
                                                                  {Qt::Key_A, SketchTool::ARC},
                                                                  {Qt::Key_C, SketchTool::CIRCLE},
                                                                  {Qt::Key_R, SketchTool::RECTANGLE},
                                                                  {Qt::Key_D, SketchTool::SIZE},
                                                                  {Qt::Key_F, SketchTool::FILLET},
                                                                  {Qt::Key_T, SketchTool::TRIM}}};
        const auto key = std::ranges::find(KEYS, event->key(), &std::pair<int, SketchTool>::first);
        if (!plain || key == KEYS.end())
        {
            QWidget::keyPressEvent(event);
            return;
        }
        setTool(key->second);
    }
    say();
    update();
}

void SketchView::say()
{
    const bool begun = !m_places.empty();
    QString    text;
    switch (m_tool)
    {
    case SketchTool::SELECT:
        text = "Click to select, drag to move, double-click a size to change it";
        break;
    case SketchTool::LINE:
        text = begun ? "Click the next point, or type a length. Esc ends the row" : "Click where the line begins";
        break;
    case SketchTool::ARC:
        text = !begun                 ? "Click where the arc begins"
               : m_places.size() == 1 ? "Click where the arc ends"
                                      : "Click a place on the arc";
        break;
    case SketchTool::CIRCLE:
        text = begun ? "Click a place on the circle, or type its diameter" : "Click the centre";
        break;
    case SketchTool::RECTANGLE:
        text = begun ? "Click the opposite corner, or type width, height" : "Click a corner";
        break;
    case SketchTool::SIZE:
        text = m_measured.isEmpty() ? "Click a line, a circle or two things to measure"
                                    : "Click where the size should stand, or a second thing";
        break;
    case SketchTool::FILLET:
        text = "Click a corner between two lines";
        break;
    case SketchTool::TRIM:
        text = "Click the piece to cut away";
        break;
    }
    emit hintChanged(text);
}

// --- The box for sizes ------------------------------------------------------------------------

void SketchView::editSize(RuleId id)
{
    const auto found = m_editor.sketch().rules().find(id);
    if (found == m_editor.sketch().rules().end() || !found->second.isDimension())
        return;
    if (found->second.reference)
    {
        emit m_editor.failed("This size follows from the others, so it is only shown.");
        return;
    }
    layOutRules();
    m_boxRule = id;
    const SketchRule& rule = found->second;
    m_box->setText(QString::fromStdString(isPlainName(rule.name) ? rule.size
                                                                 : rule.name + " = " + rule.size));
    const int wide = std::clamp(m_box->fontMetrics().horizontalAdvance(m_box->text()) + 30, 110, 260);
    m_box->resize(wide, 28);
    const QPointF at = sizeText(id);
    m_box->move(std::clamp(static_cast<int>(at.x()) - wide / 2, 4, std::max(4, width() - wide - 4)),
                std::clamp(static_cast<int>(at.y()) - 14, 4, std::max(4, height() - 32)));
    m_box->show();
    m_box->raise();
    m_box->setFocus();
    const auto equals = m_box->text().indexOf('=');
    m_box->setSelection(equals < 0 ? 0 : static_cast<int>(equals) + 2,
                        static_cast<int>(m_box->text().size()));
}

void SketchView::closeBox(bool take)
{
    if (!m_boxRule)
        return;
    const RuleId id = *m_boxRule;
    if (take && m_editor.sketch().rules().contains(id) && !m_editor.setSize(id, m_box->text()))
        return;  // the mistake stays in the box, to be put right
    if (take && m_tool == SketchTool::FILLET && m_editor.sketch().rules().contains(id))
        m_filletSize = QString::fromStdString(m_editor.sketch().rules().at(id).size);
    m_boxRule.reset();
    m_box->hide();
    setFocus();
}

bool SketchView::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_box && event->type() == QEvent::KeyPress)
    {
        const int key = static_cast<QKeyEvent*>(event)->key();
        if (key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Escape)
        {
            closeBox(key != Qt::Key_Escape);
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

// --- Painting ---------------------------------------------------------------------------------

QString SketchView::wordsOf(RuleId id) const
{
    const Sketch&     s    = m_editor.sketch();
    const SketchRule& rule = s.rules().at(id);
    QString text = shortNumber(s.measure(rule));
    if (rule.kind == Kind::ANGLE)
        text += "°";
    if (rule.kind == Kind::RADIUS)
        text.prepend("R ");
    if (rule.kind == Kind::DIAMETER)
        text.prepend("⌀ ");
    if (rule.reference)
        text = "(" + text + ")";
    return isPlainName(rule.name) ? text : QString::fromStdString(rule.name) + " " + text;
}

SketchView::SizeShape SketchView::shapeOf(const SketchRule& rule, const QString& words, int order) const
{
    const Sketch& s = m_editor.sketch();
    SizeShape     shape;
    shape.words = words;
    const auto finish = [&](const QPointF& text) {
        const QFontMetricsF metrics(Style::monoFont(12));
        const double        wide = metrics.horizontalAdvance(words) + 10.0;
        shape.text = text;
        shape.box  = QRectF(text.x() - 0.5 * wide, text.y() - 9.0, wide, 18.0);
        return shape;
    };
    const auto arrow = [&](const QPointF& tip, const QPointF& along) {
        shape.arrows << tip << along;
    };

    if (rule.kind == Kind::RADIUS || rule.kind == Kind::DIAMETER)
    {
        const CurveId id     = rule.curves[0];
        const QPointF centre = pixelOf(s.point(s.curve(id).centre));
        const double  r      = pixels(s.radius(id));
        Vector2d      out(std::cos(0.7 + 0.9 * order), std::sin(0.7 + 0.9 * order));
        if (s.curve(id).kind == Curve::ARC)
        {
            const DrawnCurve arc = s.drawn(id, true);
            const Vector2d   u   = (arc.start - arc.centre).normalized();
            const double     h   = 0.5 * arc.angle;
            out = {u.x() * std::cos(h) - u.y() * std::sin(h), u.x() * std::sin(h) + u.y() * std::cos(h)};
        }
        QPointF text = centre + QPointF(out.x(), -out.y()) * (r + SIZE_GAP);
        if (rule.label)
            text = pixelOf(*rule.label);
        const QPointF d    = text - centre;
        const QPointF unit = length(d) > 0.0 ? d / length(d) : QPointF(1, 0);
        shape.lines.moveTo(rule.kind == Kind::RADIUS ? centre : centre - r * unit);
        shape.lines.lineTo(centre + std::max(r, length(d)) * unit);
        arrow(centre + r * unit, unit);
        if (rule.kind == Kind::DIAMETER)
            arrow(centre - r * unit, -unit);
        return finish(text);
    }
    if (rule.kind == Kind::ANGLE)
    {
        const SketchCurve &a = s.curve(rule.curves[0]), &b = s.curve(rule.curves[1]);
        Vector2d u = s.point(a.end) - s.point(a.start), v = s.point(b.end) - s.point(b.start);
        const double   turn = cross(u, v);
        const Vector2d gap  = s.point(b.start) - s.point(a.start);
        // The angle of an outline stands behind it, as its lines may meet far away.
        const bool   behind = a.kind == Curve::OUTLINE;
        const double beyond = behind ? pixels(u.norm()) + 54.0 : 58.0;
        if (!behind && std::abs(turn) < 1e-9 * u.norm() * v.norm())
            return finish(pixelOf(s.point(a.start)));
        const Vector2d tip = behind ? s.point(a.start)
                                    : Vector2d(s.point(a.start) + cross(gap, v) / turn * u);
        if (rule.turned)
            v = -v;
        // Both are counted from the corner outwards.
        if ((0.5 * (s.point(a.start) + s.point(a.end)) - tip).dot(u) < 0.0)
        {
            u = -u;
            v = -v;
        }
        const double from  = std::atan2(u.y(), u.x());
        const double sweep = std::atan2(cross(u, v), u.dot(v));
        const double half  = from + 0.5 * sweep;
        const QPointF corner = pixelOf(tip);
        QPointF       text   = corner + beyond * QPointF(std::cos(half), -std::sin(half));
        if (rule.label)
            text = pixelOf(*rule.label);
        const double r = std::max(length(text - corner) - (rule.label ? 0.0 : 18.0), 12.0);
        const QRectF circle(corner.x() - r, corner.y() - r, 2 * r, 2 * r);
        shape.lines.arcMoveTo(circle, DEGREES * from);
        shape.lines.arcTo(circle, DEGREES * from, DEGREES * sweep);
        if (behind)
        {
            // Where the other line would run from here.
            const QPointF along(std::cos(from + sweep), -std::sin(from + sweep));
            shape.lines.moveTo(corner);
            shape.lines.lineTo(corner + (r + 6.0) * along);
        }
        const double sign = sweep > 0.0 ? 1.0 : -1.0;
        for (const auto& [angle, way] : {std::pair{from, -sign}, std::pair{from + sweep, sign}})
            arrow(corner + r * QPointF(std::cos(angle), -std::sin(angle)),
                  way * QPointF(-std::sin(angle), -std::cos(angle)));
        return finish(text);
    }

    // Between two places, along their line or along an axis.
    Vector2d   a, b;
    const auto foot = [&](CurveId id, const Vector2d& p) -> Vector2d {
        const Vector2d from = s.point(s.curve(id).start);
        const Vector2d d    = (s.point(s.curve(id).end) - from).normalized();
        return from + (p - from).dot(d) * d;
    };
    if (rule.points.size() == 2)
    {
        a = s.point(rule.points[0]);
        b = s.point(rule.points[1]);
    }
    else if (rule.points.size() == 1)
    {
        a = s.point(rule.points[0]);
        b = foot(rule.curves[0], a);
    }
    else if (rule.curves.size() == 2)
    {
        a = 0.5 * (s.point(s.curve(rule.curves[1]).start) + s.point(s.curve(rule.curves[1]).end));
        b = foot(rule.curves[0], a);
    }
    else
    {
        a = s.point(s.curve(rule.curves[0]).start);
        b = s.point(s.curve(rule.curves[0]).end);
    }
    const QPointF p = pixelOf(a), q = pixelOf(b);
    QPointF       d = q - p;
    if (rule.kind == Kind::DISTANCE_X)
        d = {q.x() >= p.x() ? 1.0 : -1.0, 0.0};
    else if (rule.kind == Kind::DISTANCE_Y)
        d = {0.0, q.y() >= p.y() ? 1.0 : -1.0};
    else
        d = length(d) > 0.0 ? d / length(d) : QPointF(1, 0);
    const QPointF n(-d.y(), d.x());
    const QPointF half = 0.5 * (p + q);
    const auto    dot  = [](const QPointF& u, const QPointF& v) { return u.x() * v.x() + u.y() * v.y(); };
    double        away = 0.0, along = 0.0;
    if (rule.label)
    {
        const QPointF text = pixelOf(*rule.label) - half;
        away  = dot(text, n);
        along = dot(text, d);
    }
    else
    {
        // On the side that looks away from the middle, beyond both ends.
        const double sign = dot(half - pixelOf(middle()), n) >= 0.0 ? 1.0 : -1.0;
        // Far enough for the text to clear the curve.
        const double wide = QFontMetricsF(Style::monoFont(12)).horizontalAdvance(words) + 10.0;
        const double room = std::max(SIZE_GAP, 0.5 * wide * std::abs(n.x()) + 9.0 * std::abs(n.y()) + 8.0);
        away = sign * (room + 0.5 * std::abs(dot(q - p, n)));
    }
    const QPointF first  = p + (dot(half - p, n) + away) * n;
    const QPointF second = q + (dot(half - q, n) + away) * n;
    const auto    helper = [&](const QPointF& from, const QPointF& to) {
        if (const double l = length(to - from); l > 6.0)
        {
            const QPointF unit = (to - from) / l;
            shape.lines.moveTo(from + 4.0 * unit);
            shape.lines.lineTo(to + 5.0 * unit);
        }
    };
    helper(p, first);
    helper(q, second);
    const QPointF text = half + away * n + along * d;
    const double  span = length(second - first);
    // The line reaches the text also where that stands outside.
    const double low = std::min(0.0, dot(text - first, d)), high = std::max(span, dot(text - first, d));
    shape.lines.moveTo(first + low * d);
    shape.lines.lineTo(first + high * d);
    // Arrows from outside where there is no room between.
    const double way = span < 34.0 ? -1.0 : 1.0;
    arrow(first, -way * d);
    arrow(second, way * d);
    return finish(text);
}

QPointF SketchView::sizeText(RuleId id) const
{
    for (const auto& [rule, shape] : m_sizes)
        if (rule == id)
            return shape.text;
    return {};
}

void SketchView::layOutRules()
{
    const Sketch& s = m_editor.sketch();
    m_sizes.clear();
    m_marks.clear();
    int order = 0;
    for (const auto& [id, rule] : s.rules())
        if (rule.isDimension())
            m_sizes.emplace_back(id, shapeOf(rule, wordsOf(id), order++));
    if (!m_rulesShown)
        return;
    std::map<CurveId, int> onCurve;
    std::map<PointId, int> onPoint;
    const Vector2d         centre = middle();
    for (const auto& [id, rule] : s.rules())
    {
        if (rule.isDimension())
            continue;
        // A rule about points stands at the first one; the others at each of their curves.
        const bool atPoint = !rule.points.empty();
        if (atPoint)
        {
            const PointId p = rule.points[0];
            const int     k = onPoint[p]++;
            m_marks.push_back({id, QRectF(pixelOf(s.point(p)) + QPointF(9.0 + k * (MARK + 2.0), 7.0),
                                          QSizeF(MARK, MARK))});
            continue;
        }
        for (const CurveId curve : rule.curves)
        {
            const SketchCurve& c    = s.curve(curve);
            const QPainterPath path = pathOf(curve);
            const double       size = path.length();
            const int          k    = onCurve[curve]++;
            if (size < 3.0 * MARK && !m_editor.isSelected(curve) && !m_editor.isSelected(id))
                continue;
            // A little before the middle, where the text of a size may stand; on the inside.
            const double  part = std::clamp(0.36 + (k * (MARK + 2.0)) / std::max(size, 1.0), 0.05, 0.95);
            const QPointF at   = path.pointAtPercent(part);
            const double  turn = path.angleAtPercent(part) / DEGREES;
            QPointF       n(std::sin(turn), std::cos(turn));
            const QPointF in = (c.isRound() ? pixelOf(s.point(c.centre)) : pixelOf(centre)) - at;
            if (n.x() * in.x() + n.y() * in.y() < 0.0)
                n = -n;
            m_marks.push_back({id, QRectF(at + 15.0 * n - QPointF(0.5 * MARK, 0.5 * MARK),
                                          QSizeF(MARK, MARK))});
        }
    }
}

void SketchView::paintGrid(QPainter& painter) const
{
    const Theme&   theme = Style::theme();
    const double   step  = 5.0 * gridStep();
    const Vector2d low = placeOf({0.0, static_cast<double>(height())});
    const Vector2d high = placeOf({static_cast<double>(width()), 0.0});
    painter.setRenderHint(QPainter::Antialiasing, false);
    QColor faint = theme.soft;
    painter.setPen(QPen(faint, 1));
    for (double x = step * std::ceil(low.x() / step); x < high.x(); x += step)
        painter.drawLine(QLineF(pixelOf({x, low.y()}), pixelOf({x, high.y()})));
    for (double y = step * std::ceil(low.y() / step); y < high.y(); y += step)
        painter.drawLine(QLineF(pixelOf({low.x(), y}), pixelOf({high.x(), y})));
    painter.setPen(QPen(theme.line, 1));
    painter.drawLine(QLineF(pixelOf({0.0, low.y()}), pixelOf({0.0, high.y()})));
    painter.drawLine(QLineF(pixelOf({low.x(), 0.0}), pixelOf({high.x(), 0.0})));
    painter.setRenderHint(QPainter::Antialiasing, true);
}

void SketchView::paintCurves(QPainter& painter) const
{
    const Theme&  theme = Style::theme();
    const Sketch& s     = m_editor.sketch();
    const QColor  loose = mapColour(theme.palette, false, theme.dark ? 0.62 : 0.42);
    const auto    hovered =
        m_inside && m_button == Qt::NoButton
                && (m_tool == SketchTool::SELECT || m_tool == SketchTool::SIZE || m_tool == SketchTool::TRIM)
                && !pointAt(m_cursor) && !ruleAt(m_cursor)
               ? curveAt(m_cursor)
               : std::nullopt;

    try
    {
        QColor faint = theme.ink2;
        faint.setAlphaF(0.55F);
        painter.setPen(QPen(faint, 1.3));
        for (const DrawnCurve& c : s.copies())
            painter.drawPath(pathOf(c));
    }
    catch (const std::invalid_argument&)  // a count that is being changed
    {
    }
    // Curves that a selected rule is about are shown with it.
    std::vector<CurveId> meant;
    std::vector<PointId> meantPoints;
    for (const RuleId id : m_editor.selection().rules)
    {
        const SketchRule& rule = s.rules().at(id);
        meant.insert(meant.end(), rule.curves.begin(), rule.curves.end());
        meantPoints.insert(meantPoints.end(), rule.points.begin(), rule.points.end());
    }
    const auto picked = [&](CurveId id) {
        return m_editor.isSelected(id) || std::ranges::find(meant, id) != meant.end()
               || std::ranges::find(m_measured.curves, id) != m_measured.curves.end();
    };
    for (const auto& [id, c] : s.curves())
    {
        const QPainterPath path = pathOf(id);
        if (hovered == id)
        {
            QColor halo = m_tool == SketchTool::TRIM ? theme.bad : theme.dye;
            halo.setAlphaF(0.25F);
            painter.setPen(QPen(halo, 8, Qt::SolidLine, Qt::RoundCap));
            painter.drawPath(path);
        }
        QPen pen(picked(id) ? theme.dye : m_editor.isFree(id) ? loose : theme.ink,
                 picked(id) ? 3.0 : c.construction ? 1.2 : 2.0);
        if (c.construction)
            pen.setDashPattern({8, 3, 2, 3});
        pen.setCapStyle(Qt::RoundCap);
        if (c.thin)  // two lines, as it has two sides
            pen.setWidthF(6.0);
        painter.setPen(pen);
        painter.drawPath(path);
        if (c.thin)
        {
            painter.setPen(QPen(theme.field, 2.5, Qt::SolidLine, Qt::FlatCap));
            painter.drawPath(path);
        }
        if (c.kind == Curve::OUTLINE)
        {
            // The line that carries it, which sizes and constraints are about.
            pen.setWidthF(1.0);
            pen.setDashPattern({6, 5});
            painter.setPen(pen);
            painter.drawLine(pixelOf(s.point(c.start)), pixelOf(s.point(c.end)));
        }
    }
    const auto& open = m_editor.openEnds();
    for (const auto& [id, place] : s.points())
    {
        const QPointF p = pixelOf(place);
        const bool    chosen = m_editor.isSelected(id)
                            || std::ranges::find(meantPoints, id) != meantPoints.end()
                            || std::ranges::find(m_measured.points, id) != m_measured.points.end();
        const bool isOpen = std::ranges::find(open, id) != open.end() && id != m_chain;
        if (isOpen)
        {
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(theme.bad, 2));
            painter.drawEllipse(p, 8, 8);
        }
        painter.setPen(QPen(chosen ? theme.dye : m_editor.isFree(id) ? loose : theme.ink, 1.5));
        painter.setBrush(chosen ? theme.dye : theme.field);
        if (id == Sketch::ORIGIN)
        {
            painter.drawLine(p - QPointF(7, 0), p + QPointF(7, 0));
            painter.drawLine(p - QPointF(0, 7), p + QPointF(0, 7));
        }
        painter.drawEllipse(p, chosen ? 4.5 : 3.2, chosen ? 4.5 : 3.2);
        painter.setBrush(Qt::NoBrush);
    }
}

void SketchView::paintSize(QPainter& painter, const SizeShape& shape, const QColor& colour, bool filled) const
{
    const Theme& theme = Style::theme();
    painter.setPen(QPen(colour, 1));
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(shape.lines);
    painter.setBrush(colour);
    for (int k = 0; k + 1 < shape.arrows.size(); k += 2)
    {
        const QPointF tip = shape.arrows[k], d = shape.arrows[k + 1], n(-d.y(), d.x());
        painter.drawPolygon(QPolygonF{tip, tip - 8.0 * d + 2.6 * n, tip - 8.0 * d - 2.6 * n});
    }
    painter.setPen(Qt::NoPen);
    painter.setBrush(filled ? theme.dye : theme.field);
    painter.drawRect(shape.box);
    painter.setPen(filled ? theme.onDye : theme.ink);
    painter.setFont(Style::monoFont(12));
    painter.drawText(shape.box, Qt::AlignCenter, shape.words);
    painter.setBrush(Qt::NoBrush);
}

void SketchView::paintSizes(QPainter& painter) const
{
    const Theme& theme = Style::theme();
    const auto   under = m_inside && m_button == Qt::NoButton ? ruleAt(m_cursor) : std::nullopt;
    for (const auto& [id, shape] : m_sizes)
        if (id != m_boxRule)
            paintSize(painter, shape, m_editor.isSelected(id) || under == id ? theme.dye : theme.ink2,
                      m_editor.isSelected(id));
    for (const Mark& mark : m_marks)
    {
        const bool chosen = m_editor.isSelected(mark.rule);
        painter.setPen(Qt::NoPen);
        painter.setBrush(chosen ? theme.dye : under == mark.rule ? theme.dyeWash : theme.panel);
        painter.drawRoundedRect(mark.box, 3, 3);
        painter.setBrush(Qt::NoBrush);
        Style::paintIcon(painter,
                         SketchEditor::ruleIcon(m_editor.sketch().rules().at(mark.rule).kind)
                             + (chosen ? ":chosen" : ""),
                         mark.box.adjusted(2, 2, -2, -2));
    }
}

void SketchView::paintPending(QPainter& painter) const
{
    const Theme& theme = Style::theme();
    if (m_band)
    {
        QColor wash = theme.dye;
        wash.setAlphaF(0.12F);
        painter.fillRect(*m_band, wash);
        painter.setPen(QPen(theme.dye, 1));
        painter.drawRect(*m_band);
    }
    if (!m_inside && m_places.empty())
        return;
    if (m_tool == SketchTool::SIZE)
    {
        if (const auto rule = pendingSize(m_cursor); rule && !pointAt(m_cursor) && !curveAt(m_cursor))
        {
            SketchRule shown = *rule;
            try
            {
                // As add() would turn it.
                Sketch copy = m_editor.sketch();
                RuleId id{};
                static_cast<void>(copy.add(shown, &id));
                if (copy.rules().contains(id))
                    shown = copy.rules().at(id);
            }
            catch (const std::invalid_argument&)
            {
                return;
            }
            const double size = std::abs(m_editor.sketch().measure(shown));
            paintSize(painter, shapeOf(shown, shortNumber(size) + (shown.kind == Kind::ANGLE ? "°" : ""), 0),
                      theme.dye, false);
        }
        return;
    }
    if (m_tool == SketchTool::SELECT || m_tool == SketchTool::FILLET || m_tool == SketchTool::TRIM)
        return;

    const Snap snap = snapAt(m_cursor, m_places.empty() ? nullptr : &m_places.back());
    const QPointF at = pixelOf(snap.place);
    painter.setPen(QPen(theme.ink2, 1, Qt::DotLine));
    for (const Vector2d& p : snap.aligned)
        painter.drawLine(QLineF(pixelOf(p), at));
    painter.setPen(QPen(theme.dye, 2));
    QString size;
    if (!m_places.empty())
    {
        const QPointF from = pixelOf(m_places[0].place);
        const Vector2d d   = snap.place - m_places[0].place;
        if (m_tool == SketchTool::LINE)
        {
            painter.drawLine(QLineF(from, at));
            size = shortNumber(d.norm());
        }
        else if (m_tool == SketchTool::CIRCLE)
        {
            painter.drawEllipse(from, pixels(d.norm()), pixels(d.norm()));
            size = "⌀ " + shortNumber(2.0 * d.norm());
        }
        else if (m_tool == SketchTool::RECTANGLE)
        {
            painter.drawRect(QRectF(from, at).normalized());
            size = shortNumber(std::abs(d.x())) + " × " + shortNumber(std::abs(d.y()));
        }
        else if (m_places.size() == 1)
            painter.drawLine(QLineF(from, at));
        else if (CurveId tangent{}; const auto arc = pendingArc(snap, &tangent))
        {
            painter.drawPath(pathOf(*arc));
            size = "R " + shortNumber((arc->start - arc->centre).norm())
                   + (tangent != CurveId{} ? "  tangent" : "");
        }
    }
    painter.setBrush(snap.point || snap.curve ? theme.dye : theme.field);
    painter.drawEllipse(at, 4, 4);
    painter.setBrush(Qt::NoBrush);

    QString catches = snap.middle       ? "middle"
                      : snap.point      ? ""
                      : snap.curve      ? "on the curve"
                      : snap.horizontal ? "horizontal"
                      : snap.vertical   ? "vertical"
                                        : "";
    QString words = !m_typed.isEmpty() ? m_typed + "▏"
                    : size.isEmpty() ? QString("%1, %2").arg(shortNumber(snap.place.x()), shortNumber(snap.place.y()))
                                       : size;
    if (!catches.isEmpty() && m_typed.isEmpty())
        words += "  " + catches;
    painter.setFont(Style::monoFont(12));
    const QRectF box = QRectF(painter.fontMetrics().boundingRect(words)).adjusted(-6, -3, 6, 3)
                           .translated(at + QPointF(16, 26));
    painter.setPen(Qt::NoPen);
    painter.setBrush(m_typed.isEmpty() ? theme.panel : theme.dyeWash);
    painter.drawRect(box);
    painter.setPen(theme.ink);
    painter.drawText(box, Qt::AlignCenter, words);
    painter.setBrush(Qt::NoBrush);
}

void SketchView::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(rect(), Style::theme().field);
    painter.setRenderHint(QPainter::Antialiasing);
    paintGrid(painter);
    paintSizes(painter);
    paintCurves(painter);
    paintPending(painter);
}
