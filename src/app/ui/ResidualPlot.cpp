#include "ui/ResidualPlot.hpp"

#include "ui/Style.hpp"

#include <QPainter>
#include <QPolygonF>

#include <algorithm>
#include <cmath>

ResidualPlot::ResidualPlot(QWidget* parent) : QWidget(parent)
{
    setMinimumHeight(90);
    setAccessibleName("Residual plot");
}

void ResidualPlot::clear()
{
    m_history.clear();
    update();
}

void ResidualPlot::append(const std::vector<std::array<double, 3>>& residuals)
{
    m_history.insert(m_history.end(), residuals.begin(), residuals.end());
    if (!m_history.empty())
        setAccessibleDescription(QString("%1 steps, velocity residual %2")
                                     .arg(m_history.size())
                                     .arg(m_history.back()[0], 0, 'e', 1));
    update();
}

void ResidualPlot::setTolerances(double velocity, double continuity)
{
    m_tolerance = {velocity, continuity};
    update();
}

void ResidualPlot::paintEvent(QPaintEvent*)
{
    const Theme& theme = Style::theme();
    QPainter painter(this);
    painter.fillRect(rect(), theme.field);

    const QRectF area(54, 22, std::max(1, width() - 70), std::max(1, height() - 50));

    // Decades that hold the data and the targets.
    double lo = 1e-6;
    double hi = 1.0;
    for (const double t : m_tolerance)
        if (t > 0.0)
            lo = std::min(lo, t);
    // The velocity residual of the first step is relative to a fluid at rest and
    // means nothing, so it is neither scaled to nor drawn.
    for (std::size_t i = 1; i < m_history.size(); ++i)
        for (const double v : {m_history[i][0], m_history[i][1]})
            if (v > 0.0 && std::isfinite(v))
            {
                lo = std::min(lo, v);
                hi = std::max(hi, v);
            }
    const int bottom = std::max(-16, static_cast<int>(std::floor(std::log10(lo))));
    const int top    = std::min(16, static_cast<int>(std::ceil(std::log10(hi))));
    const auto yOf = [&](double v) {
        const double e = v > 0.0 ? std::clamp(std::log10(v), double(bottom), double(top)) : bottom;
        return area.top() + area.height() * (top - e) / std::max(1, top - bottom);
    };

    painter.setFont(Style::monoFont(12));
    const int labelStep = std::max(1, static_cast<int>(std::ceil((top - bottom) * 18.0
                                                                 / area.height())));
    for (int e = bottom; e <= top; e += labelStep)
    {
        const double y = yOf(std::pow(10.0, e));
        painter.setPen(theme.soft);
        painter.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
        painter.setPen(theme.ink2);
        painter.drawText(QRectF(0, y - 9, area.left() - 8, 18), Qt::AlignRight | Qt::AlignVCenter,
                         QString("1e%1").arg(e));
    }

    const std::size_t steps = m_history.size();
    const double span = static_cast<double>(std::max<std::size_t>(steps, 50));
    painter.drawText(QRectF(area.left(), area.bottom() + 4, 60, 18), Qt::AlignLeft, "0");
    painter.drawText(QRectF(area.right() - 160, area.bottom() + 4, 160, 18), Qt::AlignRight,
                     QString("%1 steps").arg(static_cast<int>(span)));

    const QVector<qreal> dashes{5, 4};
    painter.setRenderHint(QPainter::Antialiasing);
    for (std::size_t k = 0; k < 2; ++k)
    {
        const QColor colour = k == 0 ? theme.ink : theme.ink2;
        if (m_tolerance[k] > 0.0)
        {
            QPen pen(colour, 1);
            pen.setDashPattern({2, 4});
            painter.setPen(pen);
            const double y = yOf(m_tolerance[k]);
            painter.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
        }
        if (steps == 0)
            continue;

        // At most about two points a pixel, keeping the peak of every group.
        const std::size_t stride = std::max<std::size_t>(
            1, steps / static_cast<std::size_t>(2 * area.width() + 1));
        QPolygonF line;
        for (std::size_t i = k == 0 ? 1 : 0; i < steps; i += stride)
        {
            double peak = 0.0;
            for (std::size_t j = i; j < std::min(i + stride, steps); ++j)
                peak = std::max(peak, m_history[j][k]);
            line << QPointF(area.left() + area.width() * (i + 1) / span, yOf(peak));
        }
        QPen pen(colour, k == 0 ? 1.8 : 1.4);
        if (k == 1)
            pen.setDashPattern(dashes);
        painter.setPen(pen);
        painter.drawPolyline(line);
    }

    // Legend.
    painter.setFont(Style::uiFont(12));
    double x = area.left();
    constexpr double FULL_LEGEND = 400.0;  ///< Width from which both limits fit [px].
    const QString limit = width() < FULL_LEGEND ? " to %1" : ", stop below %1";
    for (std::size_t k = 0; k < 2; ++k)
    {
        QPen pen(k == 0 ? theme.ink : theme.ink2, k == 0 ? 1.8 : 1.4);
        if (k == 1)
            pen.setDashPattern(dashes);
        painter.setPen(pen);
        painter.drawLine(QPointF(x, 11), QPointF(x + 22, 11));
        QString name = k == 0 ? "Velocity" : "Continuity";
        if (m_tolerance[k] > 0.0)
            name += limit.arg(m_tolerance[k], 0, 'g', 2);
        painter.setPen(theme.ink2);
        painter.drawText(QRectF(x + 28, 2, 260, 18), Qt::AlignLeft | Qt::AlignVCenter, name);
        x += 40 + painter.fontMetrics().horizontalAdvance(name) + 6;
    }
}
