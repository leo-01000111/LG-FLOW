#pragma once

#include "core/FieldNames.hpp"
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

    /** @brief The outside of the domain; nullptr for a unit box. */
    void setDomain(std::shared_ptr<const VolumeSurface> surface);
    /** @brief Fields to show; nullptr returns to the empty box. */
    void setResult(std::shared_ptr<const VolumeResult> result);
    void setField(FieldKind field);
    /** @brief Fixes the ends of the colour bar for some quantities. */
    void setColourRanges(const ColourRanges& ranges);
    /** @brief Values at the ends of the colour bar. */
    [[nodiscard]] std::pair<double, double> colourRange() const { return m_scene.range(); }
    void setStreamlines(bool on);
    void setMesh(bool on);
    /** @brief Marks the selected side. */
    void setSide(const QString& side);

    /** @brief The picture without the slider. */
    [[nodiscard]] QWidget* canvas() const { return m_canvas; }
    /** @brief Direction across the slice, 0 to 2. */
    [[nodiscard]] int sliceAxis() const { return m_axis; }
    /** @brief Where the slice is on that axis [m]. */
    [[nodiscard]] double slicePosition() const;

    /** @brief The side a click selects, the next one behind if the nearest is selected already.
     *  @param point On the canvas. @return Empty beside the domain. */
    [[nodiscard]] QString sideAt(const QPointF& point) const;

signals:
    void sideClicked(const QString& side);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    /** @brief Hands the slice to the scene and writes its position beside the slider. */
    void placeSlice();
    /** @brief Moves the slice into the middle of the body, if there is one. */
    void sliceBody();
    /** @brief Draws the scene again the next time the canvas is painted. */
    void redraw();
    void paintCanvas();
    void paintColourBar(QPainter& painter) const;
    void paintAxes(QPainter& painter) const;

    VolumeScene           m_scene;
    QImage                m_image;
    bool                  m_stale{true};
    std::shared_ptr<const VolumeResult> m_result;
    QWidget*              m_sliceBar{nullptr};
    ColourRanges          m_ranges;
    std::array<double, 3> m_low{0.0, 0.0, 0.0};
    std::array<double, 3> m_size{1.0, 1.0, 1.0};
    std::shared_ptr<const VolumeSurface> m_surface;
    QString               m_side;
    FieldKind             m_field{FieldKind::SPEED};
    int                   m_axis{2};
    QPointF               m_pressed;
    QPointF               m_clickAt;
    bool                  m_isClick{false};  ///< The mouse has not moved since it was pressed.
    QWidget*              m_canvas{nullptr};
    QSlider*              m_slider{nullptr};
    QLabel*               m_position{nullptr};
};
