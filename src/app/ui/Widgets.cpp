#include "ui/Widgets.hpp"

#include "ui/Style.hpp"

#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QStyleOptionComboBox>
#include <QStylePainter>
#include <QVBoxLayout>

namespace
{
class IconButton : public QPushButton
{
public:
    explicit IconButton(const QString& icon) : m_icon(icon) {}

protected:
    void paintEvent(QPaintEvent* event) override
    {
        QPushButton::paintEvent(event);
        QPainter painter(this);
        painter.setOpacity(!isEnabled() ? 0.35 : isCheckable() && !isChecked() ? 0.6 : 1.0);
        // A panel icon is filled while its panel is shown.
        Style::paintIcon(painter, isChecked() ? m_icon + ":on" : m_icon,
                         QRectF((width() - 16) / 2.0, (height() - 16) / 2.0, 16, 16));
    }

private:
    QString m_icon;
};
}  // namespace

void ComboBox::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QStylePainter painter(this);
    QStyleOptionComboBox option;
    initStyleOption(&option);
    painter.drawComplexControl(QStyle::CC_ComboBox, option);
    option.currentText = fontMetrics().elidedText(option.currentText, Qt::ElideRight, width() - 36);
    painter.drawControl(QStyle::CE_ComboBoxLabel, option);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(Style::theme().ink2, 1.5));
    const QPointF c(width() - 12.0, height() / 2.0);
    painter.drawPolyline(QPolygonF{c + QPointF(-4, -2), c + QPointF(0, 2), c + QPointF(4, -2)});
}

QWidget* Widgets::strip(const char* role, int height, QHBoxLayout** layout)
{
    auto* widget = makeOwned<QWidget>();
    widget->setProperty("role", role);
    widget->setAttribute(Qt::WA_StyledBackground);
    widget->setFixedHeight(height);
    *layout = makeOwned<QHBoxLayout>(widget);
    (*layout)->setContentsMargins(10, 0, 10, 0);
    (*layout)->setSpacing(8);
    return widget;
}

QWidget* Widgets::column(const char* role, QVBoxLayout** layout)
{
    auto* widget = makeOwned<QWidget>();
    widget->setProperty("role", role);
    widget->setAttribute(Qt::WA_StyledBackground);
    *layout = makeOwned<QVBoxLayout>(widget);
    (*layout)->setContentsMargins(0, 0, 0, 0);
    (*layout)->setSpacing(0);
    return widget;
}

QPushButton* Widgets::button(const QString& text, const QString& tip)
{
    auto* b = makeOwned<QPushButton>(text);
    b->setFocusPolicy(Qt::TabFocus);
    b->setToolTip(tip);
    return b;
}

QPushButton* Widgets::iconButton(const QString& icon, const QString& name, const QString& tip)
{
    auto* b = makeOwned<IconButton>(icon);
    b->setProperty("kind", "icon");
    b->setFocusPolicy(Qt::TabFocus);
    b->setAccessibleName(name);
    b->setToolTip(tip);
    return b;
}

QLabel* Widgets::label(const QString& text, const char* role)
{
    auto* l = makeOwned<QLabel>(text);
    l->setProperty("role", role);
    return l;
}
