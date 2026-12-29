#pragma once

#include "core/FieldNames.hpp"
#include "core/FlowGrid.hpp"
#include "core/Palette.hpp"
#include "core/VolumeSurface.hpp"

#include <QImage>
#include <QPointF>
#include <QSize>
#include <QString>

#include <Eigen/Dense>

#include <array>
#include <memory>
#include <utility>

/**
 * @brief The 3D picture of a result: box, slice, streamlines and the selected side.
 *
 * Drawn with VTK into an image, away from any window. In a build without VTK,
 * VolumeSceneStub.cpp takes its place and isAvailable() is false.
 */
class VolumeScene
{
public:
    VolumeScene();
    ~VolumeScene();
    VolumeScene(const VolumeScene&)            = delete;
    VolumeScene& operator=(const VolumeScene&) = delete;

    [[nodiscard]] static bool isAvailable();

    /** @brief The outside of the domain; another size turns the view back to the start. */
    void setDomain(std::shared_ptr<const VolumeSurface> surface);
    /** @brief Fields to show; nullptr leaves the empty domain. */
    void setResult(std::shared_ptr<const VolumeResult> result);
    void setField(FieldKind field);
    /** @brief Fixes the ends of the colour bar for some quantities. */
    void setColourRanges(const ColourRanges& ranges);
    /** @brief Places the slice. @param axis 0 to 2, across the slice. @param position [m]. */
    void setSlice(int axis, double position);
    void setStreamlines(bool on);
    /** @brief Draws the cell edges on the slice. */
    void setMesh(bool on);
    /** @brief Marks a side of the domain; empty for none. */
    void setSide(const QString& side);

    /** @brief Values at the ends of the colour bar. */
    [[nodiscard]] std::pair<double, double> range() const;

    /** @brief Turns the camera about the centre. @param right, up Angles [degrees]. */
    void turn(double right, double up);
    /** @brief Shifts the picture. @param by Fraction of its height. */
    void move(const QPointF& by);
    /** @brief Comes closer for a factor above 1. */
    void zoom(double factor);
    void resetView();

    /**
     * @brief The line through a point of the picture.
     * @param at Right and up from the middle, over the height of the picture.
     * @return Position of the camera [m] and the direction.
     */
    [[nodiscard]] std::pair<Eigen::Vector3d, Eigen::Vector3d> lineOfSight(const QPointF& at) const;

    /** @brief Where x, y and z point in the picture: right and up, at most 1 long. */
    [[nodiscard]] std::array<QPointF, 3> axes() const;

    /** @brief Draws the scene. @param pixels Size of the image.
     *  @return A null image if the graphics driver cannot do it. */
    [[nodiscard]] QImage render(const QSize& pixels, const Theme& theme);

private:
    struct Parts;
    std::unique_ptr<Parts> m_parts;
};
