#include "ui/FrameBar.hpp"

#include "ui/Style.hpp"
#include "ui/Widgets.hpp"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace
{
constexpr int FRAME_MS    = 40;    ///< Between two frames.
constexpr int SHORTEST_MS = 3000;  ///< Few frames are shown longer, so that the film takes this long.

/// A time with a unit and digits that suit the length of the run.
QString timeText(double time, double end)
{
    const auto [factor, unit] = end < 1e-3   ? std::pair{1e6, "µs"}
                                : end < 1.0 ? std::pair{1e3, "ms"}
                                            : std::pair{1.0, "s"};
    const double length = end * factor;
    const int    digits = length > 0.0 ? std::clamp(3 - static_cast<int>(std::floor(std::log10(length))), 0, 6) : 0;
    return QString("%1 %2").arg(time * factor, 0, 'f', digits).arg(unit);
}
}  // namespace

FrameBar::FrameBar(QWidget* parent) : QWidget(parent)
{
    auto* outer = makeOwned<QVBoxLayout>(this);
    outer->setContentsMargins(0, 0, 0, 0);
    QHBoxLayout* row = nullptr;
    outer->addWidget(Widgets::strip("view", 38, &row));
    m_play = Widgets::iconButton("play", "Play the frames", "Play or pause the run");
    m_play->setObjectName("playFrames");
    m_play->setCheckable(true);
    connect(m_play, &QPushButton::toggled, this, &FrameBar::setPlaying);
    row->addWidget(m_play);
    m_slider = makeOwned<QSlider>(Qt::Horizontal);
    m_slider->setObjectName("frame");
    m_slider->setAccessibleName("Time shown");
    m_slider->setToolTip("Time shown. The arrow keys go from frame to frame.");
    connect(m_slider, &QSlider::valueChanged, this, [this](int index) {
        describe();
        emit frameChosen(index);
    });
    connect(m_slider, &QSlider::sliderPressed, this, [this] { setPlaying(false); });
    row->addWidget(m_slider, 1);
    m_time = Widgets::label(QString(), "secondary");
    m_time->setObjectName("frameTime");
    row->addWidget(m_time);
    auto* save = Widgets::button("Export frames…", "Write all frames as files that ParaView plays");
    save->setObjectName("exportFrames");
    save->setProperty("kind", "small");
    connect(save, &QPushButton::clicked, this, &FrameBar::exportRequested);
    row->addWidget(save);
    connect(&m_timer, &QTimer::timeout, this, &FrameBar::advance);
    hide();
}

void FrameBar::setFrames(std::shared_ptr<const FrameStore> frames)
{
    setPlaying(false);
    m_frames = frames && frames->size() > 1 ? std::move(frames) : nullptr;
    if (!m_frames)
        return;
    const QSignalBlocker quiet(m_slider);
    m_slider->setRange(0, m_frames->size() - 1);
    m_slider->setPageStep(std::max(1, m_frames->size() / 20));
    m_slider->setValue(m_slider->maximum());
    // The widest text, so that the slider keeps its length.
    describe();
    m_time->setMinimumWidth(m_time->sizeHint().width() + 4);
}

bool FrameBar::hasFrames() const { return m_frames != nullptr; }

bool FrameBar::isPlaying() const { return m_timer.isActive(); }

void FrameBar::setPlaying(bool playing)
{
    playing = playing && m_frames;
    {
        const QSignalBlocker quiet(m_play);
        m_play->setChecked(playing);
    }
    if (playing == isPlaying())
        return;
    if (!playing)
    {
        m_timer.stop();
        return;
    }
    if (m_slider->value() == m_slider->maximum())
        m_slider->setValue(0);
    m_sinceFrame.start();
    m_timer.start(std::max(FRAME_MS, SHORTEST_MS / m_frames->size()));
}

void FrameBar::advance()
{
    // Where drawing takes longer than a frame is shown, some are left out to keep the pace.
    const int passed = std::max(1, static_cast<int>(m_sinceFrame.restart() / m_timer.interval()));
    const int next   = m_slider->value() + passed;
    m_slider->setValue(next <= m_slider->maximum() ? next : m_slider->value() < m_slider->maximum()
                                                                ? m_slider->maximum()
                                                                : 0);
}

void FrameBar::describe()
{
    const double end = m_frames->time(m_frames->size() - 1);
    m_time->setText(timeText(m_frames->time(m_slider->value()), end) + " of " + timeText(end, end));
}
