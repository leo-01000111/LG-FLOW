#include "ui/StageBar.hpp"

#include "ui/Style.hpp"

#include <QAbstractButton>
#include <QHBoxLayout>
#include <QPainter>

namespace
{
constexpr int BUTTON_WIDTH     = 152;
constexpr int BUTTON_MIN_WIDTH = 88;
constexpr int INSET            = 12;

/// Name above, state below. The current one looks like a tab of the panel under it.
class StageButton : public QAbstractButton
{
public:
    explicit StageButton(const QString& name)
    {
        setText(name);
        setAccessibleName(name);
        setCheckable(true);
        setAttribute(Qt::WA_Hover);
        setFocusPolicy(Qt::TabFocus);
        setMinimumWidth(BUTTON_MIN_WIDTH);
        setMaximumWidth(BUTTON_WIDTH);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }

    [[nodiscard]] QSize sizeHint() const override { return {BUTTON_WIDTH, 52}; }

    [[nodiscard]] const QString& state() const { return m_state; }

    void setState(const QString& state, bool bad)
    {
        if (m_state == state && m_bad == bad)
            return;
        m_state = state;
        m_bad   = bad;
        setAccessibleDescription(state);
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        const Theme& theme = Style::theme();
        QPainter painter(this);
        if (isChecked())
        {
            painter.fillRect(rect(), theme.panel);
            painter.fillRect(QRect(0, 0, width(), 3), theme.ink);
        }
        else if (underMouse())
            painter.fillRect(rect(), theme.hover);
        painter.fillRect(QRect(width() - 1, 0, 1, height()), theme.line);

        const QRect text = rect().adjusted(INSET, 0, -INSET + 4, 0);
        const auto  line = [&](const QRect& where, const QString& words) {
            painter.drawText(where, Qt::AlignVCenter,
                             painter.fontMetrics().elidedText(words, Qt::ElideRight,
                                                              where.width()));
        };
        painter.setPen(theme.ink);
        painter.setFont(Style::uiFont(15, isChecked()));
        line(QRect(text.left(), 7, text.width(), 20), this->text());
        painter.setPen(m_bad ? theme.bad : theme.ink2);
        painter.setFont(Style::uiFont(13));
        line(QRect(text.left(), 27, text.width(), 18), m_state);
        if (hasFocus())
        {
            painter.setPen(QPen(theme.dye, 2));
            painter.drawRect(rect().adjusted(1, 1, -2, -1));
        }
    }

private:
    QString m_state;
    bool    m_bad{false};
};
}  // namespace

StageBar::StageBar(QWidget* parent) : QWidget(parent)
{
    setProperty("movesWindow", true);
    auto* layout = makeOwned<QHBoxLayout>(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    for (const Stage stage : STAGES)
    {
        auto* b = makeOwned<StageButton>(stageName(stage));
        b->setObjectName("stage:" + stageName(stage).toLower());
        b->setToolTip(QString("%1 (Ctrl+%2)").arg(stageName(stage)).arg(indexOf(stage) + 1));
        connect(b, &QAbstractButton::clicked, this, [this, stage] { emit chosen(stage); });
        layout->addWidget(b);
        m_buttons[indexOf(stage)] = b;
    }
}

void StageBar::setCurrent(Stage stage)
{
    // Not a QButtonGroup, which takes all but one of them out of the reach of Tab.
    for (const Stage each : STAGES)
        m_buttons[indexOf(each)]->setChecked(each == stage);
}

void StageBar::setState(Stage stage, const QString& text, bool bad)
{
    static_cast<StageButton*>(m_buttons[indexOf(stage)])->setState(text, bad);
}

QString StageBar::state(Stage stage) const
{
    return static_cast<const StageButton*>(m_buttons[indexOf(stage)])->state();
}
