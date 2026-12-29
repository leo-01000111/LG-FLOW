// Stands in for VolumeScene.cpp in a build without VTK.
#ifndef LGFLOW_HAS_VTK

#include "ui/VolumeScene.hpp"

struct VolumeScene::Parts
{
};

VolumeScene::VolumeScene()  = default;
VolumeScene::~VolumeScene() = default;

bool VolumeScene::isAvailable() { return false; }

void VolumeScene::setDomain(std::shared_ptr<const VolumeSurface>) {}
void VolumeScene::setResult(std::shared_ptr<const VolumeResult>) {}
void VolumeScene::setField(FieldKind) {}
void VolumeScene::setColourRanges(const ColourRanges&) {}
void VolumeScene::setSlice(int, double) {}
void VolumeScene::setStreamlines(bool) {}
void VolumeScene::setMesh(bool) {}
void VolumeScene::setSide(const QString&) {}
std::pair<double, double> VolumeScene::range() const { return {0.0, 1.0}; }
void VolumeScene::turn(double, double) {}
void VolumeScene::move(const QPointF&) {}
void VolumeScene::zoom(double) {}
void VolumeScene::resetView() {}
std::pair<Eigen::Vector3d, Eigen::Vector3d> VolumeScene::lineOfSight(const QPointF&) const
{
    return {Eigen::Vector3d::Zero(), Eigen::Vector3d::UnitZ()};
}
std::array<QPointF, 3> VolumeScene::axes() const { return {}; }
QImage VolumeScene::render(const QSize&, const Theme&) { return {}; }

#endif
