#include "ui/Widgets.hpp"

#include "ui/Style.hpp"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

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

QLabel* Widgets::label(const QString& text, const char* role)
{
    auto* l = makeOwned<QLabel>(text);
    l->setProperty("role", role);
    return l;
}
