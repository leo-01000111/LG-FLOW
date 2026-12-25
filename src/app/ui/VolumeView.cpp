#include "ui/VolumeView.hpp"

#include "ui/Style.hpp"
#include "ui/Widgets.hpp"

#include <QButtonGroup>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSlider>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace
{
constexpr int    SLIDER_STEPS = 200;
constexpr double TURN         = 0.4;   ///< [degrees] per pixel.
constexpr double KEY_TURN     = 5.0;   ///< [degrees]
constexpr double KEY_ZOOM     = 1.15;
constexpr int    BAR_HEIGHT   = 150;

bool isSigned(FieldKind field)
{
    return field == FieldKind::U || field == FieldKind::V || field == FieldKind::W;
}
}  // namespace

VolumeView::VolumeView(QWidget* parent) : QWidget(parent)
{
    auto* layout = makeOwned<QVBoxLayout>(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    m_canvas = makeOwned<QWidget>();
    m_canvas->setObjectName("volumeCanvas");
    m_canvas->setMinimumSize(240, 160);
    m_canvas->setFocusPolicy(Qt::StrongFocus);
    m_canvas->setCursor(Qt::OpenHandCursor);
    m_canvas->setAccessibleName("Flow in 3D");
    m_canvas->setAccessibleDescription("Arrow keys turn the view, plus and minus zoom, "
                                       "and 0 goes back to the start.");
    m_canvas->installEventFilter(this);
    layout->addWidget(m_canvas, 1);

    QHBoxLayout* row = nullptr;
    QWidget* bar = Widgets::strip("bar", 34, &row);
    row->setContentsMargins(10, 0, 10, 0);
    row->setSpacing(0);
    row->addWidget(Widgets::label("Slice across", "secondary"));
    row->addSpacing(8);
    auto* axes = makeOwned<QButtonGroup>(this);
    for (const auto& [axis, name] : {std::pair{0, "x"}, std::pair{1, "y"}, std::pair{2, "z"}})
    {
        auto* b = Widgets::button(name, QString());
        b->setObjectName(QString("slice:") + name);
        b->setProperty("kind", "seg");
        b->setCheckable(true);
        b->setChecked(axis == m_axis);
        b->setAccessibleName(QString("Slice across ") + name);
        axes->addButton(b);
        row->addWidget(b);
        connect(b, &QPushButton::clicked, this, [this, axis] {
            m_axis = axis;
            placeSlice();
        });
    }
    row->addSpacing(12);
    m_slider = makeOwned<QSlider>(Qt::Horizontal);
    m_slider->setObjectName("slicePosition");
    m_slider->setAccessibleName("Position of the slice");
    m_slider->setRange(0, SLIDER_STEPS);
    m_slider->setValue(SLIDER_STEPS / 2);
    connect(m_slider, &QSlider::valueChanged, this, &VolumeView::placeSlice);
    row->addWidget(m_slider, 1);
    row->addSpacing(10);
    m_position = Widgets::label(QString(), "secondary");
    m_position->setMinimumWidth(80);
    row->addWidget(m_position);
    layout->addWidget(bar);
    bar->setVisible(VolumeScene::isAvailable());
    placeSlice();
}

double VolumeView::slicePosition() const
{
    return m_size[static_cast<std::size_t>(m_axis)] * m_slider->value() / SLIDER_STEPS;
}

void VolumeView::placeSlice()
{
    m_scene.setSlice(m_axis, slicePosition());
    m_position->setText(QString("%1 = %2 m").arg("xyz"[m_axis]).arg(slicePosition(), 0, 'g', 4));
    redraw();
}

void VolumeView::redraw()
{
    m_stale = true;
    m_canvas->update();
}

void VolumeView::setBox(const std::array<double, 3>& size)
{
    std::transform(size.begin(), size.end(), m_size.begin(),
                   [](double length) { return length > 0.0 ? length : 1.0; });
    m_scene.setBox(m_size);
    placeSlice();
}

void VolumeView::setResult(std::shared_ptr<const VolumeResult> result)
{
    m_hasResult = result != nullptr;
    m_scene.setResult(std::move(result));
    redraw();
}

void VolumeView::setField(FieldKind field)
{
    m_field = field;
    m_scene.setField(field);
    redraw();
}

void VolumeView::setStreamlines(bool on)
{
    m_scene.setStreamlines(on);
    redraw();
}

void VolumeView::setMesh(bool on)
{
    m_scene.setMesh(on);
    redraw();
}

void VolumeView::setSide(const QString& side)
{
    m_scene.setSide(side);
    redraw();
}

void VolumeView::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange)
        redraw();
}

bool VolumeView::eventFilter(QObject* watched, QEvent* event)
{
    if (watched != m_canvas)
        return QWidget::eventFilter(watched, event);
    switch (event->type())
    {
    case QEvent::Paint:
        paintCanvas();
        return true;
    case QEvent::Resize:
        redraw();
        break;
    case QEvent::MouseButtonPress:
        m_pressed = static_cast<QMouseEvent*>(event)->position();
        m_canvas->setCursor(Qt::ClosedHandCursor);
        return false;  // the click still gives the focus
    case QEvent::MouseButtonRelease:
        m_canvas->setCursor(Qt::OpenHandCursor);
        return true;
    case QEvent::MouseButtonDblClick:
        m_scene.resetView();
        redraw();
        return true;
    case QEvent::MouseMove:
    {
        const auto*   mouse = static_cast<QMouseEvent*>(event);
        const QPointF by    = mouse->position() - m_pressed;
        m_pressed           = mouse->position();
        const bool shift    = mouse->modifiers().testFlag(Qt::ShiftModifier);
        if (mouse->buttons() & (Qt::RightButton | Qt::MiddleButton)
            || (shift && mouse->buttons() & Qt::LeftButton))
            m_scene.move(QPointF(by.x(), -by.y()) / std::max(m_canvas->height(), 1));
        else if (mouse->buttons() & Qt::LeftButton)
            m_scene.turn(-TURN * by.x(), TURN * by.y());
        else
            return true;
        redraw();
        return true;
    }
    case QEvent::Wheel:
        m_scene.zoom(std::pow(1.0015, static_cast<QWheelEvent*>(event)->angleDelta().y()));
        redraw();
        return true;
    case QEvent::KeyPress:
    {
        const int key = static_cast<QKeyEvent*>(event)->key();
        if (key == Qt::Key_Left || key == Qt::Key_Right)
            m_scene.turn(key == Qt::Key_Left ? KEY_TURN : -KEY_TURN, 0.0);
        else if (key == Qt::Key_Up || key == Qt::Key_Down)
            m_scene.turn(0.0, key == Qt::Key_Up ? -KEY_TURN : KEY_TURN);
        else if (key == Qt::Key_Plus || key == Qt::Key_Equal)
            m_scene.zoom(KEY_ZOOM);
        else if (key == Qt::Key_Minus)
            m_scene.zoom(1.0 / KEY_ZOOM);
        else if (key == Qt::Key_0)
            m_scene.resetView();
        else
            return false;
        redraw();
        return true;
    }
    default:
        break;
    }
    return QWidget::eventFilter(watched, event);
}

void VolumeView::paintCanvas()
{
    const Theme& theme = Style::theme();
    QPainter painter(m_canvas);
    painter.fillRect(m_canvas->rect(), theme.field);
    const auto say = [&](const QString& text) {
        painter.setFont(Style::uiFont());
        painter.setPen(theme.ink2);
        painter.drawText(m_canvas->rect().adjusted(20, 20, -20, -20),
                         Qt::AlignCenter | Qt::TextWordWrap,
                         text + " The case still runs, and Export results writes a file "
                                "for ParaView.");
    };
    if (!VolumeScene::isAvailable())
    {
        say("This build has no 3D view.");
        return;
    }
    if (m_stale)
    {
        const double ratio = m_canvas->devicePixelRatioF();
        m_image = m_scene.render((QSizeF(m_canvas->size()) * ratio).toSize(), theme);
        m_image.setDevicePixelRatio(ratio);
        m_stale = false;
    }
    if (m_image.isNull())
    {
        say("The 3D view needs a graphics driver with OpenGL 3.2.");
        return;
    }
    painter.drawImage(QPoint(0, 0), m_image);
    paintAxes(painter);
    if (m_hasResult)
        paintColourBar(painter);
    if (m_canvas->hasFocus())
    {
        painter.setPen(QPen(theme.dye, 2));
        painter.drawRect(m_canvas->rect().adjusted(1, 1, -1, -1));
    }
}

void VolumeView::paintColourBar(QPainter& painter) const
{
    const Theme& theme  = Style::theme();
    const auto [lo, hi] = m_scene.range();
    const int  height   = std::min(BAR_HEIGHT, m_canvas->height() - 70);
    const QRect bar(m_canvas->width() - 84, 40, 14, height);
    for (int k = 0; k < height; ++k)
        painter.fillRect(bar.x(), bar.y() + k, bar.width(), 1,
                         QColor::fromRgb(mapColour(theme.palette, isSigned(m_field),
                                                   1.0 - (k + 0.5) / height)));
    painter.setFont(Style::monoFont(12));
    painter.setPen(theme.ink2);
    for (int k = 0; k <= 4; ++k)
    {
        const double value = lo + (hi - lo) * k / 4.0;
        painter.drawText(QRectF(bar.right() + 6, bar.bottom() - height * k / 4.0 - 10, 60, 20),
                         Qt::AlignLeft | Qt::AlignVCenter,
                         std::abs(value) < 1e-12 ? QString("0") : QString::number(value, 'g', 3));
    }
    painter.drawText(QRect(bar.x() - 8, bar.y() - 26, 60, 18), Qt::AlignLeft | Qt::AlignVCenter,
                     m_field == FieldKind::PRESSURE         ? "Pa"
                     : m_field == FieldKind::TEMPERATURE    ? "K"
                     : m_field == FieldKind::EDDY_VISCOSITY ? ""
                                                            : "m/s");
}

void VolumeView::paintAxes(QPainter& painter) const
{
    constexpr double LENGTH = 26.0;
    const Theme&  theme = Style::theme();
    const QPointF origin(46, m_canvas->height() - 46);
    const std::array<QPointF, 3> axes = m_scene.axes();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setFont(Style::monoFont(12));
    painter.setPen(QPen(theme.ink2, 1.5));
    for (std::size_t k = 0; k < axes.size(); ++k)
    {
        const QPointF along(axes[k].x(), -axes[k].y());
        const double  length = std::hypot(along.x(), along.y());
        painter.drawLine(origin, origin + LENGTH * along);
        if (length < 0.15)  // points at the viewer
            continue;
        const QPointF name = origin + LENGTH * along + 9.0 * along / length;
        painter.drawText(QRectF(name.x() - 8, name.y() - 8, 16, 16), Qt::AlignCenter,
                         QString("xyz"[k]));
    }
}
