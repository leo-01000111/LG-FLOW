#pragma once

#include "core/FrameStore.hpp"

#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>

#include <memory>

class QLabel;
class QPushButton;
class QSlider;

/** @brief Plays the frames of a run in time, or goes to one of them. Hidden unless there are two or more. */
class FrameBar : public QWidget
{
    Q_OBJECT

public:
    explicit FrameBar(QWidget* parent = nullptr);

    /** @brief Takes over the frames of a run and goes to the last, without a signal. @param frames May be null. */
    void setFrames(std::shared_ptr<const FrameStore> frames);
    /** @brief Whether there is something to play. */
    [[nodiscard]] bool hasFrames() const;
    /** @brief Starts playing, from the start if the last frame is shown, or pauses. */
    void setPlaying(bool playing);
    [[nodiscard]] bool isPlaying() const;

signals:
    /** @brief Another frame is to be shown. @param index From 0. */
    void frameChosen(int index);
    /** @brief The user wants the frames as files. */
    void exportRequested();

private:
    void advance();
    void describe();

    std::shared_ptr<const FrameStore> m_frames;
    QPushButton*  m_play{nullptr};
    QSlider*      m_slider{nullptr};
    QLabel*       m_time{nullptr};
    QTimer        m_timer;
    QElapsedTimer m_sinceFrame;
};
