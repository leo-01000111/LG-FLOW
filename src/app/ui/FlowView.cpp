#include "ui/FlowView.hpp"

#include "ui/Style.hpp"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace
{
constexpr double MARGIN       = 30.0;  ///< Room for boundary labels around the domain.
constexpr double BAR_SPACE    = 84.0;  ///< Colour bar and its tick labels.
constexpr int    IMAGE_LIMIT  = 900;   ///< Longest side of the field image [px].
constexpr double EDGE_GRAB    = 9.0;

bool isSigned(FieldKind field) { return field == FieldKind::U || field == FieldKind::V; }

QString unitOf(FieldKind field) { return field == FieldKind::PRESSURE ? "Pa" : "m/s"; }

QString number(double v, int digits = 3)
{
    if (std::abs(v) < 1e-12)
        return "0";
    return QString::number(v, 'g', digits);
}
}  // namespace

FlowView::FlowView(QWidget* parent) : QWidget(parent)
{
    setMouseTracking(true);
    setFocusPolicy(Qt::TabFocus);
    setMinimumSize(240, 160);
    setCursor(Qt::CrossCursor);
    setAccessibleName("Flow field");
    setAccessibleDescription("Arrow keys move the probe over the flow.");
}

void FlowView::setGeometryPreview(double lx, double ly, int nx, int ny)
{
    if (!m_snapshot)
    {
        m_lx = lx > 0.0 ? lx : 1.0;
        m_ly = ly > 0.0 ? ly : 1.0;
        m_nx = std::max(nx, 1);
        m_ny = std::max(ny, 1);
        update();
    }
}

void FlowView::setSnapshot(std::shared_ptr<const FlowSnapshot> snapshot)
{
    m_snapshot = std::move(snapshot);
    if (m_snapshot)
    {
        m_lx = m_snapshot->lx;
        m_ly = m_snapshot->ly;
        m_nx = m_snapshot->nx;
        m_ny = m_snapshot->ny;
    }
    rebuild();
}

void FlowView::rebuild()
{
    m_grid.reset();
    m_streams.clear();
    m_image = QImage();
    if (m_snapshot)
    {
        m_grid.emplace(*m_snapshot);
        bool throughFlow = false;
        for (const SideCondition& c : m_snapshot->boundaries)
            throughFlow = throughFlow || c.type == BoundaryType::INLET
                          || c.type == BoundaryType::PARABOLIC_INLET
                          || c.type == BoundaryType::OUTLET;
        const std::vector<double> psi = m_stream.solve(*m_grid);
        if (m_snapshot->step > 0)
            for (const double level : streamLevels(psi, throughFlow))
            {
                const auto lines = contourLines(psi, m_nx, m_ny, m_lx, m_ly, level);
                m_streams.insert(m_streams.end(), lines.begin(), lines.end());
            }
    }
    setProbe(m_probe);
    update();
}

void FlowView::setField(FieldKind field)
{
    m_field = field;
    m_image = QImage();
    setProbe(m_probe);
    update();
}

void FlowView::setStreamlines(bool on)
{
    m_showStreams = on;
    update();
}

void FlowView::setMesh(bool on)
{
    m_showMesh = on;
    update();
}

void FlowView::setSelection(const QString& side, const QString& label)
{
    m_side  = side;
    m_label = label;
    update();
}

void FlowView::refresh()
{
    m_image = QImage();
    update();
}

QString FlowView::fieldTitle() const
{
    switch (m_field)
    {
    case FieldKind::SPEED:
        return "Speed, m/s";
    case FieldKind::U:
        return "Horizontal velocity, m/s";
    case FieldKind::V:
        return "Vertical velocity, m/s";
    case FieldKind::PRESSURE:
        break;
    }
    return "Pressure, Pa";
}

ViewTransform FlowView::transform() const
{
    const QRectF area(MARGIN, MARGIN, std::max(1.0, width() - 2 * MARGIN - BAR_SPACE),
                      std::max(1.0, height() - 2 * MARGIN));
    return {area, m_lx, m_ly};
}

std::pair<double, double> FlowView::colourRange() const
{
    if (!m_grid)
        return {0.0, 1.0};
    auto [lo, hi] = m_grid->range(m_field);
    if (m_field == FieldKind::SPEED)
        lo = 0.0;
    if (isSigned(m_field))
    {
        hi = std::max(std::abs(lo), std::abs(hi));
        lo = -hi;
    }
    if (hi - lo < 1e-12)
        hi = lo + 1.0;
    return {lo, hi};
}

void FlowView::renderImage(const QSize& pixels)
{
    m_image = QImage(pixels, QImage::Format_RGB32);
    const auto [lo, hi]   = colourRange();
    const bool diverging  = isSigned(m_field);
    const PaletteId colours = Style::theme().palette;
    for (int row = 0; row < pixels.height(); ++row)
    {
        QRgb* line     = reinterpret_cast<QRgb*>(m_image.scanLine(row));
        const double y = (1.0 - (row + 0.5) / pixels.height()) * m_ly;
        for (int col = 0; col < pixels.width(); ++col)
        {
            const double x = (col + 0.5) / pixels.width() * m_lx;
            const double v = m_grid->sample(m_field, x, y);
            line[col] = mapColour(colours, diverging, (v - lo) / (hi - lo));
        }
    }
}

void FlowView::paintEvent(QPaintEvent*)
{
    const Theme& theme = Style::theme();
    QPainter painter(this);
    painter.fillRect(rect(), theme.field);

    const ViewTransform view = transform();
    const QRectF domain      = view.rect();
    if (domain.width() < 2 || domain.height() < 2)
        return;

    if (m_grid)
    {
        QSizeF size = domain.size() * devicePixelRatioF();
        const double longest = std::max(size.width(), size.height());
        if (longest > IMAGE_LIMIT)
            size *= IMAGE_LIMIT / longest;
        const QSize pixels = size.toSize().expandedTo(QSize(1, 1));
        if (m_image.size() != pixels)
            renderImage(pixels);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawImage(domain, m_image);
    }

    // Lines over the dark-to-light map are pale; over the pale-middle map they are dark.
    const bool dim = isSigned(m_field);
    painter.setRenderHint(QPainter::Antialiasing);

    if (m_showMesh)
    {
        painter.setPen(QPen(!m_grid ? theme.soft
                            : dim   ? QColor(0, 0, 0, 64)
                                    : QColor(255, 255, 255, 72), 0.8));
        const int stepX = std::max(1, static_cast<int>(std::ceil(4.0 * m_nx / domain.width())));
        const int stepY = std::max(1, static_cast<int>(std::ceil(4.0 * m_ny / domain.height())));
        for (int i = 0; i <= m_nx; i += stepX)
        {
            const double x = domain.left() + domain.width() * i / m_nx;
            painter.drawLine(QPointF(x, domain.top()), QPointF(x, domain.bottom()));
        }
        for (int j = 0; j <= m_ny; j += stepY)
        {
            const double y = domain.bottom() - domain.height() * j / m_ny;
            painter.drawLine(QPointF(domain.left(), y), QPointF(domain.right(), y));
        }
    }

    if (m_showStreams && m_grid)
    {
        painter.setPen(QPen(dim ? QColor(10, 20, 25, 150) : QColor(255, 255, 255, 180), 1.1,
                            Qt::SolidLine, Qt::RoundCap));
        for (const QLineF& line : m_streams)
            painter.drawLine(view.toPixel(line.p1()), view.toPixel(line.p2()));
    }

    painter.setPen(QPen(theme.ink, 1.5));
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(domain);

    if (!m_grid)
    {
        painter.setFont(Style::uiFont());
        painter.setPen(theme.ink2);
        painter.drawText(domain.adjusted(8, 8, -8, -8), Qt::AlignCenter | Qt::TextWordWrap,
                         "Press Run to compute the flow");
    }

    drawSelection(painter, domain);
    if (m_grid)
        drawColourBar(painter, domain);

    if (m_probe && m_grid)
    {
        const QPointF p = view.toPixel(*m_probe);
        for (const auto& [width, colour] : {std::pair{3.0, theme.field}, std::pair{1.0, theme.ink}})
        {
            painter.setPen(QPen(colour, width));
            painter.drawEllipse(p, 4, 4);
        }
    }

    if (hasFocus())
    {
        painter.setPen(QPen(theme.dye, 2));
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(rect().adjusted(1, 1, -1, -1));
    }
}

void FlowView::drawSelection(QPainter& painter, const QRectF& r) const
{
    if (m_side.isEmpty())
        return;
    const Theme& theme = Style::theme();
    const auto stroke = [&](double outline, double inner, const auto& shape) {
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(theme.field, outline, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
        shape();
        painter.setPen(QPen(theme.dye, inner, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
        shape();
    };
    if (m_side == "all")
    {
        stroke(9, 4, [&] { painter.drawRect(r); });
        return;
    }

    const QLineF edge = m_side == "top"      ? QLineF(r.topLeft(), r.topRight())
                        : m_side == "bottom" ? QLineF(r.bottomLeft(), r.bottomRight())
                        : m_side == "left"   ? QLineF(r.topLeft(), r.bottomLeft())
                                             : QLineF(r.topRight(), r.bottomRight());
    stroke(11, 6, [&] { painter.drawLine(edge); });

    painter.setFont(Style::uiFont(14, true));
    const double w = painter.fontMetrics().horizontalAdvance(m_label) + 14;
    QRectF box(0, 0, w, 22);
    if (m_side == "top")
        box.moveCenter({r.center().x(), r.top() - 16});
    else if (m_side == "bottom")
        box.moveCenter({r.center().x(), r.bottom() + 17});
    else if (m_side == "left")
        box.moveTopLeft({r.left() + 8, r.center().y() - 11});
    else
        box.moveTopLeft({r.right() - 8 - w, r.center().y() - 11});
    painter.fillRect(box, theme.dye);
    painter.setPen(theme.onDye);
    painter.drawText(box, Qt::AlignCenter, m_label);
}

void FlowView::drawColourBar(QPainter& painter, const QRectF& r) const
{
    const Theme& theme  = Style::theme();
    const auto [lo, hi] = colourRange();
    const double x      = r.right() + 18;
    // Keep the ticks apart for a short (wide-channel) domain.
    const double h   = std::max(r.height(), std::min(150.0, height() - 2 * MARGIN));
    const double top = r.center().y() - h / 2.0;

    painter.setRenderHint(QPainter::Antialiasing, false);
    const int rows = static_cast<int>(h);
    for (int k = 0; k < rows; ++k)
        painter.fillRect(QRectF(x, top + k, 14, 1.5),
                         QColor::fromRgb(mapColour(theme.palette, isSigned(m_field),
                                                   1.0 - (k + 0.5) / rows)));
    painter.setRenderHint(QPainter::Antialiasing);

    painter.setFont(Style::monoFont(12));
    painter.setPen(theme.ink2);
    for (int k = 0; k <= 4; ++k)
    {
        const double v = lo + (hi - lo) * k / 4.0;
        painter.drawText(QRectF(x + 19, top + h - h * k / 4.0 - 10, 60, 20),
                         Qt::AlignLeft | Qt::AlignVCenter, number(v, 2));
    }
    painter.drawText(QRectF(x - 10, top - 24, 60, 18), Qt::AlignLeft | Qt::AlignVCenter,
                     unitOf(m_field));
    if (m_probe)
    {
        const double v = m_grid->sample(m_field, m_probe->x(), m_probe->y());
        const double y = top + h * (1.0 - std::clamp((v - lo) / (hi - lo), 0.0, 1.0));
        painter.setPen(QPen(theme.ink, 2));
        painter.drawLine(QPointF(x - 4, y), QPointF(x + 18, y));
    }
}

QString FlowView::sideAt(const QPointF& p) const
{
    const QRectF r    = transform().rect();
    const bool inX    = p.x() > r.left() - EDGE_GRAB && p.x() < r.right() + EDGE_GRAB;
    const bool inY    = p.y() > r.top() - EDGE_GRAB && p.y() < r.bottom() + EDGE_GRAB;
    if (inX && std::abs(p.y() - r.top()) < EDGE_GRAB)
        return "top";
    if (inX && std::abs(p.y() - r.bottom()) < EDGE_GRAB)
        return "bottom";
    if (inY && std::abs(p.x() - r.left()) < EDGE_GRAB)
        return "left";
    if (inY && std::abs(p.x() - r.right()) < EDGE_GRAB)
        return "right";
    return {};
}

void FlowView::setProbe(const std::optional<QPointF>& physical)
{
    m_probe = physical;
    if (m_probe && (m_probe->x() < 0 || m_probe->x() > m_lx || m_probe->y() < 0
                    || m_probe->y() > m_ly))
        m_probe.reset();

    if (!m_grid)
        emit probeChanged({});
    else if (!m_probe)
        emit probeChanged("Point at the flow to read values");
    else
        emit probeChanged(QString("%1 %2 at x %3 m, y %4 m")
                              .arg(number(m_grid->sample(m_field, m_probe->x(), m_probe->y())),
                                   unitOf(m_field))
                              .arg(m_probe->x(), 0, 'f', 3)
                              .arg(m_probe->y(), 0, 'f', 3));
}

void FlowView::mouseMoveEvent(QMouseEvent* event)
{
    setCursor(sideAt(event->position()).isEmpty() ? Qt::CrossCursor : Qt::PointingHandCursor);
    setProbe(transform().toPhysical(event->position()));
    update();
}

void FlowView::mousePressEvent(QMouseEvent* event)
{
    const QString side = sideAt(event->position());
    if (!side.isEmpty())
        emit sideClicked(side);
}

void FlowView::leaveEvent(QEvent*)
{
    setProbe(std::nullopt);
    update();
}

void FlowView::keyPressEvent(QKeyEvent* event)
{
    const int key = event->key();
    if (key != Qt::Key_Left && key != Qt::Key_Right && key != Qt::Key_Up && key != Qt::Key_Down)
    {
        QWidget::keyPressEvent(event);
        return;
    }
    QPointF p = m_probe.value_or(QPointF(m_lx / 2, m_ly / 2));
    if (m_probe)
    {
        p.rx() += (key == Qt::Key_Right ? 1 : key == Qt::Key_Left ? -1 : 0) * m_lx / 50;
        p.ry() += (key == Qt::Key_Up ? 1 : key == Qt::Key_Down ? -1 : 0) * m_ly / 50;
    }
    setProbe(QPointF(std::clamp(p.x(), 0.0, m_lx), std::clamp(p.y(), 0.0, m_ly)));
    update();
}
