#include "ui/FlowView.hpp"

#include "ui/Style.hpp"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace
{
constexpr double MARGIN       = 30.0;  ///< Room for boundary labels around the domain.
constexpr double BAR_SPACE    = 84.0;  ///< Colour bar and its tick labels.
constexpr int    IMAGE_LIMIT  = 900;   ///< Longest side of the field image [px].
constexpr double EDGE_GRAB    = 9.0;
constexpr double MAX_ZOOM     = 200.0;
constexpr double ZOOM_STEP    = 1.25;  ///< For one notch of the wheel.

bool isSigned(FieldKind field)
{
    return field == FieldKind::U || field == FieldKind::V || field == FieldKind::VORTICITY;
}

QString unitOf(FieldKind field) { return nameOf(field).unit; }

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
    setAccessibleDescription("Arrow keys move the probe over the flow. With the section selected, "
                             "the arrows across its line move the line. Plus and minus zoom, 0 shows "
                             "everything.");
}

void FlowView::setGeometryPreview(double lx, double ly, int nx, int ny)
{
    if (!m_snapshot)
    {
        if (lx != m_lx || ly != m_ly)
            fit();
        m_lx = lx > 0.0 ? lx : 1.0;
        m_ly = ly > 0.0 ? ly : 1.0;
        m_nx = std::max(nx, 1);
        m_ny = std::max(ny, 1);
        invalidate();
    }
}

void FlowView::setSnapshot(std::shared_ptr<const FlowSnapshot> snapshot,
                           std::shared_ptr<const FlowGrid> grid)
{
    if (snapshot == m_snapshot && (!snapshot || grid == m_grid))
        return;
    m_snapshot = std::move(snapshot);
    m_grid     = m_snapshot ? std::move(grid) : nullptr;
    m_streams.clear();
    if (m_snapshot)
    {
        if (m_snapshot->lx != m_lx || m_snapshot->ly != m_ly)
            fit();
        m_lx = m_snapshot->lx;
        m_ly = m_snapshot->ly;
        m_nx = m_snapshot->nx;
        m_ny = m_snapshot->ny;
        if (m_snapshot->step > 0)
            m_streams = m_snapshot->streamlines.empty()
                            ? streamlines(m_stream, *m_grid, m_snapshot->boundaries)
                            : m_snapshot->streamlines;
    }
    m_image = QImage();
    setProbe(m_probe);
    invalidate();
}

void FlowView::setShape(const QPolygonF& outline)
{
    if (outline == m_shape)
        return;
    m_shape = outline;
    invalidate();
}

void FlowView::setPlaneMesh(std::shared_ptr<const PlaneMesh> mesh)
{
    if (mesh == m_plane)
        return;
    m_plane = std::move(mesh);
    invalidate();
}

void FlowView::invalidate()
{
    m_base = QPixmap();
    update();
}

void FlowView::setField(FieldKind field)
{
    m_field = field;
    m_image = QImage();
    setProbe(m_probe);
    invalidate();
}

void FlowView::setStreamlines(bool on)
{
    m_showStreams = on;
    invalidate();
}

void FlowView::setMesh(bool on)
{
    m_showMesh = on;
    invalidate();
}

void FlowView::setWorstCells(bool on)
{
    m_showWorst = on;
    invalidate();
}

void FlowView::setVectors(bool on)
{
    m_showVectors = on;
    invalidate();
}

void FlowView::setSelection(const QString& side, const QString& label)
{
    m_side  = side;
    m_label = label;
    update();
}

void FlowView::setSection(const SectionSpec& spec, bool selected)
{
    m_section         = spec;
    m_sectionSelected = selected;
    update();
}

void FlowView::hideSection()
{
    m_section.reset();
    update();
}

void FlowView::setHint(const QString& hint)
{
    m_hint = hint;
    update();
}

QPointF FlowView::pixelOf(const QPointF& physical) const { return transform().toPixel(physical); }

void FlowView::refresh()
{
    m_image = QImage();
    invalidate();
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
    case FieldKind::W:
        return "Velocity to the front, m/s";
    case FieldKind::VORTICITY:
        return "Vorticity, 1/s";
    case FieldKind::TEMPERATURE:
        return "Temperature, K";
    case FieldKind::EDDY_VISCOSITY:
        return "Eddy viscosity over viscosity";
    case FieldKind::TURBULENT_ENERGY:
        return "Turbulent energy, m²/s²";
    case FieldKind::MACH:
        return "Mach number";
    case FieldKind::DENSITY:
        return "Density, kg/m³";
    case FieldKind::PRESSURE:
        break;
    }
    return "Pressure, Pa";
}

QSize FlowView::sizeFor(double lx, double ly, int width)
{
    const double height = (width - 2 * MARGIN - BAR_SPACE) * ly / lx + 2 * MARGIN;
    return {width, static_cast<int>(std::clamp(height, 220.0, 1.0 * width))};
}

QRectF FlowView::plotArea() const
{
    return {MARGIN, MARGIN, std::max(1.0, width() - 2 * MARGIN - BAR_SPACE),
            std::max(1.0, height() - 2 * MARGIN)};
}

ViewTransform FlowView::transform() const
{
    const QRectF        area = plotArea();
    const ViewTransform whole(area, m_lx, m_ly);
    if (m_zoom <= 1.0)
        return whole;
    const QSizeF  size  = whole.rect().size() * m_zoom;
    const double  scale = size.width() / m_lx;
    const QPointF corner(area.center().x() - m_centre.x() * scale,
                         area.center().y() - (m_ly - m_centre.y()) * scale);
    return {QRectF(corner, size), m_lx, m_ly};
}

QRectF FlowView::visibleRect() const { return transform().rect().intersected(plotArea()); }

QRectF FlowView::visiblePart() const
{
    const ViewTransform view = transform();
    const QRectF        seen = visibleRect();
    return QRectF(view.toPhysical(seen.bottomLeft()), view.toPhysical(seen.topRight()));
}

double FlowView::zoom() const { return m_zoom; }

void FlowView::zoomAt(const QPointF& pixel, double factor)
{
    const QPointF kept = transform().toPhysical(pixel);
    m_zoom             = std::clamp(m_zoom * factor, 1.0, MAX_ZOOM);
    m_centre           = QPointF(m_lx / 2, m_ly / 2);
    centreOn(m_centre + kept - transform().toPhysical(pixel));
}

void FlowView::centreOn(QPointF physical)
{
    // A direction that fits stays in the middle.
    const QRectF  area  = plotArea();
    const double  scale = transform().rect().width() / m_lx;
    const auto    keep  = [scale](double at, double length, double pixels) {
        const double half = 0.5 * pixels / scale;
        return 2.0 * half >= length ? 0.5 * length : std::clamp(at, half, length - half);
    };
    m_centre = {keep(physical.x(), m_lx, area.width()), keep(physical.y(), m_ly, area.height())};
    invalidate();
}

void FlowView::fit()
{
    m_zoom = 1.0;
    invalidate();
}

void FlowView::setColourRanges(const ColourRanges& ranges)
{
    if (ranges == m_ranges)
        return;
    m_ranges = ranges;
    invalidate();
}

std::pair<double, double> FlowView::colourRange() const
{
    if (const auto fixed = m_ranges.find(m_field); fixed != m_ranges.end())
        return fixed->second;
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
    if (m_field == FieldKind::VORTICITY)
    {
        // Where a moving wall meets one at rest the vorticity has no limit; a scale
        // of the flow itself keeps the rest visible.
        const double typical = 8.0 * m_grid->range(FieldKind::SPEED).second
                               / std::min(m_lx, m_ly);
        if (typical > 0.0 && typical < hi)
        {
            hi = typical;
            lo = -typical;
        }
    }
    if (hi - lo < 1e-12)
        hi = lo + 1.0;
    return {lo, hi};
}

void FlowView::renderImage(const QSize& pixels, const QRectF& part)
{
    m_imagePart             = part;
    m_image = QImage(pixels, QImage::Format_RGB32);
    const auto [lo, hi]     = colourRange();
    const bool diverging    = isSigned(m_field);
    const PaletteId colours = Style::theme().palette;
    const std::vector<double> values = m_grid->raster(m_field, pixels.width(), pixels.height(), part);

    // One table look-up a pixel; finer steps cannot be told apart.
    std::array<QRgb, 1024> table{};
    for (std::size_t k = 0; k < table.size(); ++k)
        table[k] = mapColour(colours, diverging, static_cast<double>(k) / (table.size() - 1));
    const double scale = (table.size() - 1) / (hi - lo);
    std::size_t k = 0;
    for (int row = 0; row < pixels.height(); ++row)
    {
        QRgb* line = reinterpret_cast<QRgb*>(m_image.scanLine(row));
        for (int col = 0; col < pixels.width(); ++col)
        {
            const double at = (values[k++] - lo) * scale;
            line[col] = table[static_cast<std::size_t>(
                std::clamp(std::isnan(at) ? 0.0 : at, 0.0, table.size() - 1.0))];
        }
    }
}

void FlowView::drawBase(QPainter& painter) const
{
    const Theme& theme = Style::theme();
    painter.fillRect(rect(), theme.field);
    const ViewTransform view = transform();
    const QRectF domain      = view.rect();
    const QRectF seen        = visibleRect();
    if (m_zoom > 1.0)
        painter.setClipRect(plotArea().adjusted(-1.0, -1.0, 1.0, 1.0));

    if (m_grid)
    {
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawImage(seen, m_image);
    }

    // Lines over the dark-to-light map are pale; over the pale-middle map they are dark.
    const bool dim = isSigned(m_field);
    painter.setRenderHint(QPainter::Antialiasing);

    if (m_showMesh)
    {
        painter.setPen(QPen(!m_grid ? theme.line
                            : dim   ? QColor(0, 0, 0, 64)
                                    : QColor(255, 255, 255, 72), 0.8));
        const std::vector<QLineF>* edges =
            m_snapshot ? m_snapshot->meshEdges.get() : m_plane ? &m_plane->edges() : nullptr;
        if (edges)
        {
            for (const QLineF& edge : *edges)
                painter.drawLine(view.toPixel(edge.p1()), view.toPixel(edge.p2()));
        }
        else
        {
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
    }

    if (m_showWorst && m_plane)
        for (const QPolygonF& cell : m_plane->worstCells())
        {
            QPolygonF pixels;
            for (const QPointF& p : cell)
                pixels << view.toPixel(p);
            painter.setPen(QPen(theme.bad, 1.2));
            painter.setBrush(theme.bad);
            painter.drawPolygon(pixels);
            // Small cells would be lost without a ring around them.
            const QRectF box    = pixels.boundingRect();
            const double radius = std::max(9.0, 0.5 * std::hypot(box.width(), box.height()) + 4.0);
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(box.center(), radius, radius);
        }

    if (m_showStreams && m_grid)
    {
        painter.setPen(QPen(dim ? QColor(10, 20, 25, 150) : QColor(255, 255, 255, 180), 1.1,
                            Qt::SolidLine, Qt::RoundCap));
        std::vector<QLineF> lines;
        lines.reserve(m_streams.size());
        for (const QLineF& line : m_streams)
            lines.emplace_back(view.toPixel(line.p1()), view.toPixel(line.p2()));
        for (const QLineF& line : lines)
            painter.drawLine(line);
    }

    if (m_showVectors && m_grid)
        drawVectors(painter, view);

    painter.setPen(QPen(theme.ink, 1.5));
    if (!m_shape.isEmpty())
    {
        QPolygonF pixels;
        for (const QPointF& p : m_shape)
            pixels << view.toPixel(p);
        if (m_field == FieldKind::TEMPERATURE && m_snapshot && m_snapshot->solid)
        {
            // The solid has a temperature too; only the streamlines must not show in it.
            QPainterPath inside;
            inside.addPolygon(pixels);
            painter.save();
            painter.setClipPath(inside, Qt::IntersectClip);
            painter.drawImage(seen, m_image);
            painter.restore();
            painter.setBrush(Qt::NoBrush);
        }
        else
            painter.setBrush(theme.field);
        painter.drawPolygon(pixels);
    }
    painter.setBrush(Qt::NoBrush);
    if (!m_plane)
    {
        painter.drawRect(domain);
        return;
    }
    // Cover what lies outside the mesh and in its holes, then draw the outline.
    std::vector<QPolygonF> loops;
    QPainterPath           outside;
    outside.addRect(domain.adjusted(-1.0, -1.0, 1.0, 1.0));
    for (const QPolygonF& loop : m_plane->loops())
    {
        QPolygonF pixels;
        for (const QPointF& p : loop)
            pixels << view.toPixel(p);
        outside.addPolygon(pixels);
        outside.closeSubpath();
        loops.push_back(std::move(pixels));
    }
    painter.fillPath(outside, theme.field);
    for (const QPolygonF& loop : loops)
        painter.drawPolygon(loop);
}

void FlowView::drawVectors(QPainter& painter, const ViewTransform& view) const
{
    const QRectF domain = visibleRect();
    const QRectF part   = visiblePart();
    // Arrows about the same distance apart both ways, seventeen along the longer side.
    const double spacing = std::max({domain.width() / 18.0, domain.height() / 18.0, 12.0});
    const int columns = std::max(2, static_cast<int>(std::lround(domain.width() / spacing)));
    const int rows    = std::max(4, static_cast<int>(std::lround(domain.height() / spacing)));
    const double cell = std::min(domain.width() / columns, domain.height() / rows);
    const double fastest = m_grid->range(FieldKind::SPEED).second;
    if (!(fastest > 0.0))
        return;

    painter.setPen(QPen(isSigned(m_field) ? QColor(16, 24, 28) : QColor(Qt::white), 1.2));
    painter.setBrush(painter.pen().color());
    for (int i = 0; i < columns; ++i)
        for (int j = 0; j < rows; ++j)
        {
            const double x = part.x() + (i + 0.5) * part.width() / columns;
            const double y = part.y() + (j + 0.5) * part.height() / rows;
            const double u = m_grid->sample(FieldKind::U, x, y) / fastest;
            const double v = m_grid->sample(FieldKind::V, x, y) / fastest;
            const double speed = std::hypot(u, v);
            if (speed < 0.01)
                continue;
            // Short arrows still show their direction.
            const double length = cell * std::min(1.0, 0.3 + speed);
            const QPointF d(u / speed * length, -v / speed * length);
            const QPointF centre = view.toPixel({x, y});
            const QPointF tip  = centre + d / 2;
            const QPointF neck = centre + d * 0.2;
            const QPointF side(-d.y() * 0.13, d.x() * 0.13);
            painter.drawLine(centre - d / 2, neck);
            painter.drawPolygon(QPolygonF{tip, neck + side, neck - side});
        }
}

void FlowView::paintEvent(QPaintEvent*)
{
    const Theme& theme = Style::theme();
    const ViewTransform view = transform();
    const QRectF domain      = visibleRect();
    if (domain.width() < 2 || domain.height() < 2)
    {
        QPainter(this).fillRect(rect(), theme.field);
        return;
    }

    if (m_grid)
    {
        QSizeF size = domain.size() * devicePixelRatioF();
        const double longest = std::max(size.width(), size.height());
        if (longest > IMAGE_LIMIT)
            size *= IMAGE_LIMIT / longest;
        const QSize pixels = size.toSize().expandedTo(QSize(1, 1));
        const QRectF part = visiblePart();
        if (m_image.size() != pixels || m_imagePart != part)
        {
            renderImage(pixels, part);
            m_base = QPixmap();
        }
    }

    const qreal ratio   = devicePixelRatioF();
    const QSize backing = (QSizeF(this->size()) * ratio).toSize();
    if (m_base.size() != backing)
    {
        m_base = QPixmap(backing);
        m_base.setDevicePixelRatio(ratio);
        QPainter base(&m_base);
        drawBase(base);
    }

    QPainter painter(this);
    painter.drawPixmap(0, 0, m_base);
    painter.setRenderHint(QPainter::Antialiasing);
    if (m_section)
        drawSection(painter, domain);
    if (!m_grid && !m_hint.isEmpty())
    {
        const QRectF  area = domain.adjusted(8, 8, -8, -8);
        constexpr int FLAGS = Qt::AlignCenter | Qt::TextWordWrap;
        painter.setFont(Style::uiFont());
        // Interrupts the section line, which would cross the text.
        painter.fillRect(painter.boundingRect(area, FLAGS, m_hint).adjusted(-6, -4, 6, 4),
                         theme.field);
        painter.setPen(theme.ink2);
        painter.drawText(area, FLAGS, m_hint);
    }
    painter.save();
    if (m_zoom > 1.0)
        painter.setClipRect(plotArea().adjusted(-MARGIN, -MARGIN, 6.0, MARGIN));
    for (const Guide& guide : m_guides)
    {
        const QRectF box =
            QRectF(view.toPixel(guide.box.topLeft()), view.toPixel(guide.box.bottomRight())).normalized();
        painter.setBrush(Qt::NoBrush);
        for (const QPen& pen : {QPen(theme.field, 4), QPen(theme.dye, 2, Qt::DashLine)})
        {
            painter.setPen(pen);
            guide.round ? painter.drawEllipse(box) : painter.drawRect(box);
        }
    }
    const std::vector<QRectF> boxes = nameBoxes();
    painter.setFont(Style::uiFont(14, true));
    for (std::size_t k = 0; k < boxes.size(); ++k)
    {
        if (boxes[k].isEmpty())
            continue;
        painter.setPen(QPen(theme.line, 1));
        painter.setBrush(theme.panel);
        painter.drawRect(boxes[k]);
        painter.setPen(theme.ink);
        painter.drawText(boxes[k], Qt::AlignCenter, m_names[k].second);
    }
    drawSelection(painter, view.rect());
    painter.restore();
    if (m_grid)
        drawColourBar(painter, domain);

    if (m_probe && m_grid && visibleRect().contains(view.toPixel(*m_probe)))
    {
        const QPointF p = view.toPixel(*m_probe);
        for (const auto& [width, colour] : {std::pair{3.0, theme.field}, std::pair{1.0, theme.ink}})
        {
            painter.setPen(QPen(colour, width));
            painter.setBrush(Qt::NoBrush);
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

void FlowView::drawSection(QPainter& painter, const QRectF& r) const
{
    const Theme& theme  = Style::theme();
    const bool vertical = m_section->axis == SectionAxis::VERTICAL;
    const double at     = std::clamp(m_section->position, 0.0, vertical ? m_lx : m_ly);
    const QPointF p     = pixelOf(vertical ? QPointF(at, 0.0) : QPointF(0.0, at));
    if (m_zoom > 1.0 && !r.adjusted(-1.0, -1.0, 1.0, 1.0).contains(
                            vertical ? QPointF(p.x(), r.center().y())
                                     : QPointF(r.center().x(), p.y())))
        return;  // out of sight
    const QLineF line   = vertical ? QLineF(p.x(), r.top(), p.x(), r.bottom())
                                   : QLineF(r.left(), p.y(), r.right(), p.y());

    if (m_sectionSelected)
    {
        painter.setPen(QPen(theme.field, 7, Qt::SolidLine, Qt::FlatCap));
        painter.drawLine(line);
        painter.setPen(QPen(theme.dye, 3, Qt::SolidLine, Qt::FlatCap));
    }
    else
    {
        const QColor over = !m_grid            ? theme.ink
                            : isSigned(m_field) ? QColor(16, 24, 28)
                                                : QColor(Qt::white);
        QPen pen(over, 1.6, Qt::SolidLine, Qt::FlatCap);
        pen.setDashPattern({4, 2.5});
        painter.setPen(pen);
    }
    painter.drawLine(line);

    // The handle outside the domain, where nothing else is drawn.
    painter.setPen(Qt::NoPen);
    painter.setBrush(m_sectionSelected ? theme.dye : theme.ink);
    const QPointF tip = vertical ? QPointF(p.x(), r.bottom() + 2) : QPointF(r.left() - 2, p.y());
    painter.drawPolygon(vertical
                            ? QPolygonF{tip, tip + QPointF(-7, 9), tip + QPointF(7, 9)}
                            : QPolygonF{tip, tip + QPointF(-9, -7), tip + QPointF(-9, 7)});

    if (m_sectionSelected)
    {
        const QString text = QString("%1 = %2 m").arg(vertical ? "x" : "y").arg(at, 0, 'g', 3);
        painter.setFont(Style::uiFont(14, true));
        const double w = painter.fontMetrics().horizontalAdvance(text) + 14;
        QRectF box(0, 0, w, 22);
        if (vertical)
            box.moveCenter({std::clamp(p.x(), w / 2, width() - w / 2), r.top() - 14});
        else
            box.moveTopLeft({r.left() + 8, std::max(r.top() + 2, p.y() - 26)});
        painter.fillRect(box, theme.dye);
        painter.setPen(theme.onDye);
        painter.drawText(box, Qt::AlignCenter, text);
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
    if (m_plane)
    {
        const ViewTransform view = transform();
        for (const PlaneMesh::Patch& patch : m_plane->patches())
        {
            if (patch.name != m_side)
                continue;
            stroke(11, 6, [&] {
                // Round ends close the gaps between the short edges of a curve.
                QPen pen = painter.pen();
                pen.setCapStyle(Qt::RoundCap);
                painter.setPen(pen);
                for (const QLineF& edge : patch.edges)
                    painter.drawLine(view.toPixel(edge.p1()), view.toPixel(edge.p2()));
            });
        }
    }
    else
    {
        const QLineF edge = m_side == "top"      ? QLineF(r.topLeft(), r.topRight())
                            : m_side == "bottom" ? QLineF(r.bottomLeft(), r.bottomRight())
                            : m_side == "left"   ? QLineF(r.topLeft(), r.bottomLeft())
                                                 : QLineF(r.topRight(), r.bottomRight());
        stroke(11, 6, [&] { painter.drawLine(edge); });
    }
    if (const QRectF box = labelBox(m_side, m_label); !box.isEmpty())
    {
        painter.setFont(Style::uiFont(14, true));
        painter.fillRect(box, theme.dye);
        painter.setPen(theme.onDye);
        painter.drawText(box, Qt::AlignCenter, m_label);
    }
}

QRectF FlowView::domainRect() const { return transform().rect(); }

QRectF FlowView::labelBox(const QString& side, const QString& text) const
{
    const QRectF r = transform().rect();
    const double w = QFontMetricsF(Style::uiFont(14, true)).horizontalAdvance(text) + 14;
    QRectF       box(0, 0, w, 22);
    if (m_plane)
    {
        const auto& patches = m_plane->patches();
        const auto  patch   = std::ranges::find_if(patches, [&](const auto& p) { return p.name == side; });
        if (patch == patches.end() || patch->edges.empty())
            return {};
        // Beside the middle of the patch, on the side where there is more room.
        const QPointF at = transform().toPixel(patch->edges[patch->edges.size() / 2].center());
        box.moveTopLeft({at.x() < r.center().x() ? at.x() + 10 : at.x() - 10 - w,
                         at.y() < r.center().y() ? at.y() + 8 : at.y() - 30});
        return box;
    }
    if (side == "top")
        box.moveCenter({r.center().x(), r.top() - 16});
    else if (side == "bottom")
        box.moveCenter({r.center().x(), r.bottom() + 17});
    else if (side == "left")
        box.moveTopLeft({r.left() + 8, r.center().y() - 11});
    else if (side == "right")
        box.moveTopLeft({r.right() - 8 - w, r.center().y() - 11});
    else
        return {};
    return box;
}

std::vector<QRectF> FlowView::nameBoxes() const
{
    std::vector<QRectF> boxes;
    const QRectF        chosen = m_side.isEmpty() ? QRectF() : labelBox(m_side, m_label);
    for (const auto& [side, text] : m_names)
    {
        const QRectF box  = side == m_side ? QRectF() : labelBox(side, text);
        const bool   room = !box.intersects(chosen)
                          && std::ranges::none_of(boxes, [&](const QRectF& b) { return b.intersects(box); });
        boxes.push_back(room ? box : QRectF());
    }
    return boxes;
}

void FlowView::setSideNames(std::vector<std::pair<QString, QString>> names)
{
    if (m_names == names)
        return;
    m_names = std::move(names);
    update();
}

void FlowView::setGuides(std::vector<Guide> guides)
{
    if (m_guides == guides)
        return;
    m_guides = std::move(guides);
    update();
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
                         Qt::AlignLeft | Qt::AlignVCenter, number(v));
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
    const std::vector<QRectF> boxes = nameBoxes();
    for (std::size_t k = 0; k < boxes.size(); ++k)
        if (boxes[k].contains(p))
            return m_names[k].first;
    if (!plotArea().adjusted(-EDGE_GRAB, -EDGE_GRAB, EDGE_GRAB, EDGE_GRAB).contains(p))
        return {};
    if (m_plane)
    {
        const ViewTransform view = transform();
        QString             nearest;
        double              least = EDGE_GRAB;
        for (const PlaneMesh::Patch& patch : m_plane->patches())
            for (const QLineF& edge : patch.edges)
            {
                const QPointF a = view.toPixel(edge.p1());
                const QPointF d = view.toPixel(edge.p2()) - a;
                const double  length = QPointF::dotProduct(d, d);
                const double  t =
                    length > 0.0 ? std::clamp(QPointF::dotProduct(p - a, d) / length, 0.0, 1.0)
                                 : 0.0;
                const double distance = QLineF(p, a + t * d).length();
                if (distance < least)
                {
                    least   = distance;
                    nearest = patch.name;
                }
            }
        return nearest;
    }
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
    {
        // As many decimals as a pixel is worth, three or more.
        const double pixel    = m_lx / transform().rect().width();
        const int    decimals = std::clamp(static_cast<int>(std::ceil(-std::log10(pixel))), 3, 9);
        emit probeChanged(QString("%1 %2 at x %3 m, y %4 m")
                              .arg(number(m_grid->sample(m_field, m_probe->x(), m_probe->y())),
                                   unitOf(m_field))
                              .arg(m_probe->x(), 0, 'f', decimals)
                              .arg(m_probe->y(), 0, 'f', decimals));
    }
}

bool FlowView::onSectionLine(const QPointF& pixel) const
{
    if (!m_section)
        return false;
    const QRectF r      = visibleRect();
    const bool vertical = m_section->axis == SectionAxis::VERTICAL;
    const QPointF p     = pixelOf(vertical ? QPointF(m_section->position, 0.0)
                                           : QPointF(0.0, m_section->position));
    // The line and its handle beyond the domain.
    if (vertical)
        return std::abs(pixel.x() - p.x()) < EDGE_GRAB && pixel.y() > r.top()
               && pixel.y() < r.bottom() + 14;
    return std::abs(pixel.y() - p.y()) < EDGE_GRAB && pixel.x() > r.left() - 14
           && pixel.x() < r.right();
}

double FlowView::snapped(double position) const
{
    const double length = m_section->axis == SectionAxis::VERTICAL ? m_lx : m_ly;
    const double step   = length / 100.0;
    return std::clamp(std::round(position / step) * step, 0.0, length);
}

void FlowView::mouseMoveEvent(QMouseEvent* event)
{
    if (m_dragging)
    {
        const QPointF p = transform().toPhysical(event->position());
        const double at = snapped(m_section->axis == SectionAxis::VERTICAL ? p.x() : p.y());
        if (std::abs(at - m_section->position) > 0.0)
            emit sectionMoved(at);
        return;
    }
    if (m_grabbed)
    {
        centreOn(m_centre + *m_grabbed - transform().toPhysical(event->position()));
        return;
    }
    if (!sideAt(event->position()).isEmpty())
        setCursor(Qt::PointingHandCursor);
    else if (onSectionLine(event->position()))
        setCursor(m_section->axis == SectionAxis::VERTICAL ? Qt::SizeHorCursor
                                                           : Qt::SizeVerCursor);
    else
        setCursor(Qt::CrossCursor);
    if (visibleRect().contains(event->position()))
        setProbe(transform().toPhysical(event->position()));
    else
        setProbe(std::nullopt);
    update();
}

void FlowView::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton)
        return;
    // The handle below the domain lies within reach of the lower edge.
    const QRectF r = visibleRect();
    const QString side = sideAt(event->position());
    if (onSectionLine(event->position()) && (side.isEmpty() || !r.contains(event->position())))
    {
        m_dragging = true;
        emit sectionPressed();
    }
    else if (!side.isEmpty())
    {
        emit sideClicked(side);
    }
    else if (m_zoom > 1.0)
    {
        m_grabbed = transform().toPhysical(event->position());
        setCursor(Qt::ClosedHandCursor);
    }
}

void FlowView::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && sideAt(event->position()).isEmpty())
        fit();
}

void FlowView::wheelEvent(QWheelEvent* event)
{
    constexpr double NOTCH = 120.0;
    zoomAt(event->position(), std::pow(ZOOM_STEP, event->angleDelta().y() / NOTCH));
    event->accept();
}

void FlowView::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && m_grabbed)
    {
        m_grabbed.reset();
        setCursor(Qt::CrossCursor);
    }
    if (event->button() == Qt::LeftButton && m_dragging)
    {
        m_dragging = false;
        emit sectionReleased();
    }
}

void FlowView::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    if (m_zoom > 1.0)
        centreOn(m_centre);
}

void FlowView::leaveEvent(QEvent*)
{
    setProbe(std::nullopt);
    update();
}

void FlowView::keyPressEvent(QKeyEvent* event)
{
    const int key = event->key();
    if (key == Qt::Key_Plus || key == Qt::Key_Equal || key == Qt::Key_Minus)
    {
        zoomAt(plotArea().center(), key == Qt::Key_Minus ? 1.0 / ZOOM_STEP : ZOOM_STEP);
        return;
    }
    if (key == Qt::Key_0)
    {
        fit();
        return;
    }
    if (key != Qt::Key_Left && key != Qt::Key_Right && key != Qt::Key_Up && key != Qt::Key_Down)
    {
        QWidget::keyPressEvent(event);
        return;
    }
    const int dx = key == Qt::Key_Right ? 1 : key == Qt::Key_Left ? -1 : 0;
    const int dy = key == Qt::Key_Up ? 1 : key == Qt::Key_Down ? -1 : 0;

    // With the section selected, the arrows across its line move the line.
    if (m_section && m_sectionSelected)
    {
        const bool vertical = m_section->axis == SectionAxis::VERTICAL;
        const int  along    = vertical ? dx : dy;
        if (along != 0)
        {
            const double step = (vertical ? m_lx : m_ly) / 100.0
                                * ((event->modifiers() & Qt::ShiftModifier) ? 10.0 : 1.0);
            emit sectionMoved(snapped(m_section->position + along * step));
            return;
        }
    }

    QPointF p = m_probe.value_or(QPointF(m_lx / 2, m_ly / 2));
    if (m_probe)
    {
        p.rx() += dx * m_lx / 50;
        p.ry() += dy * m_ly / 50;
    }
    p = {std::clamp(p.x(), 0.0, m_lx), std::clamp(p.y(), 0.0, m_ly)};
    if (m_zoom > 1.0 && !visiblePart().contains(p))
        centreOn(p);
    setProbe(p);
    update();
}
