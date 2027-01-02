#include "mesh/VolumeQuality.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

VolumeQuality VolumeQuality::of(const VolumeMesh& mesh)
{
    VolumeQuality quality;
    for (int f = 0; f < mesh.numInteriorFaces(); ++f)
    {
        const VolumeFace&     face = mesh.face(FaceId{f});
        const Eigen::Vector3d line = mesh.cell(face.neighbour).centre - mesh.cell(face.owner).centre;
        const double          cosine = std::clamp(line.normalized().dot(face.normal), -1.0, 1.0);
        const double          angle  = std::acos(cosine) * 180.0 / std::numbers::pi;
        quality.steep += angle > STEEP ? 1 : 0;
        if (angle > quality.angle)
        {
            quality.angle = angle;
            quality.worst = face.centre;
        }
    }
    return quality;
}
