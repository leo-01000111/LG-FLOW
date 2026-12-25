#pragma once

#include "ui/VolumeScene.hpp"

#include <QWidget>

class QButtonGroup;
class QLabel;
class QSlider;

/** @brief The 3D view: the scene with its colour bar, and a row that moves the slice. */
class VolumeView : public QWidget
{
    Q_OBJECT

public:
    explicit VolumeView(QWidget* parent = nullptr);

    /** @brief Size of the domain [m]. */
    void setBox(const std::array<double, 3>& size);
    /** @brief Fields to show; nullptr returns to the empty box. */
    void setResult(std::shared_ptr<const VolumeResult> result);
    void setField(FieldKind field);
    void setStreamlines(bool on);
    void setMesh(bool on);
    /** @brief Marks the selected side. */
    void setSide(const QString& side);

    /** @brief Direction across the slice, 0 to 2. */
    [[nodiscard]] int sliceAxis() const { return m_axis; }
    /** @brief Where the slice is on that axis [m]. */
    [[nodiscard]] double slicePosition() const;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    /** @brief Hands the slice to the scene and writes its position beside the slider. */
    void placeSlice();
    /** @brief Draws the scene again the next time the canvas is painted. */
    void redraw();
    void paintCanvas();
    void paintColourBar(QPainter& painter) const;
    void paintAxes(QPainter& painter) const;

    VolumeScene           m_scene;
    QImage                m_image;
    bool                  m_stale{true};
    bool                  m_hasResult{false};
    std::array<double, 3> m_size{1.0, 1.0, 1.0};
    FieldKind             m_field{FieldKind::SPEED};
    int                   m_axis{2};
    QPointF               m_pressed;
    QWidget*              m_canvas{nullptr};
    QSlider*              m_slider{nullptr};
    QLabel*               m_position{nullptr};
};
