#include "ui/SectionPlot.hpp"

#include "ui/Style.hpp"

#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace
{
QString number(double v, int digits = 3)
{
    return std::abs(v) < 1e-12 ? QString("0") : QString::number(v, 'g', digits);
}

/// A round step that gives three to six ticks over the range.
double tickStep(double span)
{
    const double rough = span / 4.0;
    const double power = std::pow(10.0, std::floor(std::log10(rough)));
    const double unit  = rough / power;
    return power * (unit < 1.5 ? 1.0 : unit < 3.5 ? 2.0 : unit < 7.5 ? 5.0 : 10.0);
}

QString quantityName(const SectionSpec& spec)
{
    if (spec.quantity == SectionQuantity::FRICTION)
        return spec.divisor > 0.0 ? "Wall friction over ½ρU²" : "Wall friction, Pa";
    if (spec.divisor > 0.0)
        switch (sectionField(spec))
        {
        case FieldKind::U:
            return "Horizontal velocity over U";
        case FieldKind::V:
            return "Vertical velocity over U";
        case FieldKind::SPEED:
            return "Speed over U";
        case FieldKind::TURBULENT_ENERGY:
            return "Turbulent energy over U²";
        default:
            return "Pressure over ½ρU²";
        }
    switch (sectionField(spec))
    {
    case FieldKind::TURBULENT_ENERGY:
        return "Turbulent energy, m²/s²";
    case FieldKind::U:
        return "Horizontal velocity, m/s";
    case FieldKind::V:
        return "Vertical velocity, m/s";
    case FieldKind::SPEED:
        return "Speed, m/s";
    case FieldKind::TEMPERATURE:
        return "Temperature, K";
    case FieldKind::MACH:
        return "Mach number";
    default:
        break;
    }
    return "Pressure, Pa";
}
}  // namespace

SectionPlot::SectionPlot(QWidget* parent) : QWidget(parent)
{
    setMinimumSize(180, 120);
    setAccessibleName("Section plot");
}

void SectionPlot::setData(std::shared_ptr<const FlowGrid> grid, const ReferenceCase& facts)
{
    m_grid  = std::move(grid);
    m_facts = facts;
    refresh();
}

void SectionPlot::setCompare(std::shared_ptr<const FlowGrid> grid, const QString& name)
{
    m_compare     = std::move(grid);
    m_compareName = name;
    refresh();
}

void SectionPlot::setSection(const SectionSpec& spec, bool selected)
{
    m_spec     = spec;
    m_selected = selected;
    refresh();
}

void SectionPlot::refresh()
{
    // Read once, not at every step of a dragged line.
    if (m_measuredFile != m_spec.file || m_measuredAxis != m_spec.axis)
    {
        m_measuredFile = m_spec.file;
        m_measuredAxis = m_spec.axis;
        m_measured = m_measuredFile.isEmpty() ? std::nullopt
                                              : readReference(m_measuredFile, m_measuredAxis);
    }
    if (!m_grid)
        m_reference.reset();
    else
        m_reference = m_measuredFile.isEmpty() ? referenceFor(m_facts, m_spec) : m_measured;
    if (m_reference && !m_measuredFile.isEmpty())
        for (ProfilePoint& p : m_reference->points)
            p = {p.s - m_spec.fileStart, p.value * unit()};
    setAccessibleDescription(title() + ". " + note());
    update();
    emit textChanged();
}

QString SectionPlot::title() const
{
    return QString(m_spec.quantity == SectionQuantity::FRICTION ? "Wall nearest %1 = %2 m"
                                                                : "Section at %1 = %2 m")
        .arg(m_spec.axis == SectionAxis::VERTICAL ? "x" : "y", number(m_spec.position));
}

double SectionPlot::unit() const { return m_spec.divisor > 0.0 ? m_spec.divisor : 1.0; }

std::optional<double> SectionPlot::rms() const
{
    if (!m_grid || !m_reference)
        return std::nullopt;
    return rmsDifference(*m_grid, m_spec, *m_reference) / unit();
}

QString SectionPlot::note() const
{
    const bool fromFile = !m_spec.file.isEmpty();
    if (m_grid && m_spec.quantity == SectionQuantity::FRICTION && !fromFile)
    {
        // What a plot of friction is mostly for: where the flow leaves the wall and comes back.
        constexpr std::size_t     MOST   = 4;
        const std::vector<double> places = signChanges(wallFriction(*m_grid, m_spec));
        QStringList               at;
        for (const double place : places)
            at << number(place);
        const QString axis = m_spec.axis == SectionAxis::VERTICAL ? "y" : "x";
        return places.empty() || places.size() > MOST
                   ? QString()
                   : QString("0 at %1 = %2 m").arg(axis, at.join(", "));
    }
    if (!m_grid || !(m_spec.reference || fromFile))
        return {};
    if (!m_reference)
        return fromFile ? "No points in the file" : "No reference data here";
    if (fromFile)
        return QString("%1, RMS %2").arg(m_reference->name, number(*rms()));
    return QString("%1, RMS %2")
        .arg(m_reference->name)
        .arg(*rms(), 0, 'f', 4);
}

void SectionPlot::paintEvent(QPaintEvent*)
{
    const Theme& theme = Style::theme();
    QPainter painter(this);
    painter.fillRect(rect(), theme.field);
    painter.setFont(Style::uiFont(13));

    if (!m_grid)
    {
        painter.setPen(theme.ink2);
        painter.drawText(rect().adjusted(12, 12, -12, -12), Qt::AlignCenter | Qt::TextWordWrap,
                         "The profile along the line appears here");
        return;
    }

    const bool vertical = m_spec.axis == SectionAxis::VERTICAL;
    const FieldKind field = sectionField(m_spec);
    const double length = sectionLength(m_spec, m_grid->lx(), m_grid->ly());

    // The range of the whole field keeps the axis still while the line is dragged.
    const bool friction   = m_spec.quantity == SectionQuantity::FRICTION;
    const auto profile    = sampleSection(*m_grid, m_spec);
    const auto rangeAlong = [](const std::vector<ProfilePoint>& points) {
        std::pair<double, double> range{0.0, 0.0};
        for (const ProfilePoint& p : points)
            range = {std::min(range.first, p.value), std::max(range.second, p.value)};
        return range;
    };
    // k is far larger in some places than along most lines.
    const bool ownRange = friction || m_spec.quantity == SectionQuantity::ENERGY
                          || m_spec.quantity == SectionQuantity::MACH;
    auto [lo, hi] = ownRange ? rangeAlong(profile) : m_grid->range(field);
    lo = std::min(lo, 0.0);
    hi = std::max(hi, 0.0);
    if (m_compare)
    {
        const auto [a, b] = ownRange ? rangeAlong(sampleSection(*m_compare, m_spec))
                                     : m_compare->range(field);
        lo = std::min(lo, a);
        hi = std::max(hi, b);
    }
    if (m_reference)
        for (const ProfilePoint& p : m_reference->points)
        {
            lo = std::min(lo, p.value);
            hi = std::max(hi, p.value);
        }
    if (hi - lo < 1e-9 * unit())
        hi = lo + unit();
    const double pad = 0.04 * (hi - lo);
    lo -= pad;
    hi += pad;

    const double left = vertical ? 52.0 : 68.0;  // the name of the values stands beside them
    const QRectF area(left, 12, std::max(1.0, width() - left - 18.0),
                      std::max(1, height() - 54));
    // Fraction along the value axis and along the line, to a pixel.
    const auto point = [&](double s, double value) {
        const double v = (value - lo) / (hi - lo);
        const double t = s / length;
        return vertical ? QPointF(area.left() + area.width() * v, area.bottom() - area.height() * t)
                        : QPointF(area.left() + area.width() * t,
                                  area.bottom() - area.height() * v);
    };

    const double step = tickStep((hi - lo) / unit()) * unit();
    for (double v = std::ceil(lo / step) * step; v <= hi; v += step)
    {
        const bool zero = std::abs(v) < step / 2;
        painter.setPen(zero ? theme.line : theme.soft);
        painter.drawLine(point(0.0, v), point(length, v));
        painter.setPen(theme.ink2);
        const QPointF at = point(0.0, v);
        if (vertical)
            painter.drawText(QRectF(at.x() - 30, area.bottom() + 4, 60, 16), Qt::AlignCenter,
                             number(zero ? 0.0 : v / unit()));
        else
            painter.drawText(QRectF(0, at.y() - 8, area.left() - 7, 16),
                             Qt::AlignRight | Qt::AlignVCenter, number(zero ? 0.0 : v / unit()));
    }
    painter.setPen(theme.ink2);
    for (const double t : {0.0, 0.5, 1.0})
    {
        const QPointF at = point(t * length, lo);
        if (vertical)
            painter.drawText(QRectF(0, at.y() - 8, area.left() - 7, 16),
                             Qt::AlignRight | Qt::AlignVCenter, number(t * length));
        else
            painter.drawText(QRectF(at.x() - 30, area.bottom() + 4, 60, 16), Qt::AlignCenter,
                             number(t * length));
    }
    painter.drawText(QRectF(0, height() - 22, width(), 18), Qt::AlignCenter,
                     vertical ? quantityName(m_spec) : QString("x, m"));
    if (!vertical)
    {
        painter.save();
        painter.translate(12, area.center().y());
        painter.rotate(-90);
        painter.drawText(QRectF(-area.height() / 2, -9, area.height(), 18), Qt::AlignCenter,
                         quantityName(m_spec));
        painter.restore();
    }

    painter.setRenderHint(QPainter::Antialiasing);
    const auto draw = [&](const std::vector<ProfilePoint>& profile, const QPen& pen) {
        QPolygonF line;
        for (const ProfilePoint& p : profile)
            line << point(p.s, p.value);
        painter.setPen(pen);
        painter.setBrush(Qt::NoBrush);
        painter.drawPolyline(line);
    };

    const bool sameDomain = m_compare
                            && m_spec.position
                                   <= (vertical ? m_compare->lx() : m_compare->ly());
    if (sameDomain)
    {
        QPen pen(theme.ink2, 1.8);
        pen.setDashPattern({5, 3});
        draw(sampleSection(*m_compare, m_spec), pen);
    }
    draw(profile,
         QPen(m_selected ? theme.dye : theme.ink, 2.2, Qt::SolidLine, Qt::RoundCap));

    if (m_reference && m_reference->markers)
    {
        painter.setPen(QPen(theme.ink, 1.6));
        painter.setBrush(theme.field);
        for (const ProfilePoint& p : m_reference->points)
            painter.drawEllipse(point(p.s, p.value), 4, 4);
    }
    else if (m_reference)
    {
        QPen pen(theme.ink, 1.4);
        pen.setDashPattern({2, 4});
        std::vector<ProfilePoint> curve{{0.0, 0.0}};
        curve.insert(curve.end(), m_reference->points.begin(), m_reference->points.end());
        curve.push_back({length, 0.0});
        draw(curve, pen);
    }

    if (sameDomain)
    {
        const double w = painter.fontMetrics().horizontalAdvance(m_compareName);
        const QPointF at(area.right() - w - 30, area.bottom() - 12);
        QPen pen(theme.ink2, 1.8);
        pen.setDashPattern({5, 3});
        painter.setPen(pen);
        painter.drawLine(at, at + QPointF(22, 0));
        painter.setPen(theme.ink2);
        painter.drawText(QRectF(at.x() + 28, at.y() - 9, w + 4, 18), Qt::AlignVCenter,
                         m_compareName);
    }
}
