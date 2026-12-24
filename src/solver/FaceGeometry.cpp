#include "solver/FaceGeometry.hpp"

#include <algorithm>
#include <format>
#include <stdexcept>

std::vector<FaceGeometry> faceGeometry(const UnstructuredMesh& mesh)
{
    std::vector<FaceGeometry> geometry(static_cast<std::size_t>(mesh.numFaces()));
    for (int f = 0; f < mesh.numFaces(); ++f)
    {
        const MeshFace&       face = mesh.face(FaceId{f});
        FaceGeometry&         g    = geometry[static_cast<std::size_t>(f)];
        const Eigen::Vector2d xP   = mesh.cell(face.owner).centre;
        const bool            edge = toInt(face.neighbour) < 0;

        g.area = face.normal * face.area;
        g.d    = (edge ? face.centre : mesh.cell(face.neighbour).centre) - xP;
        if (!(g.area.dot(g.d) > 0.0))
            throw std::invalid_argument(std::format(
                "faceGeometry: the mesh has an inverted or badly skewed cell at ({:.6g}, {:.6g})",
                face.centre.x(), face.centre.y()));
        g.diffusion = g.area.squaredNorm() / g.area.dot(g.d);
        g.oblique   = g.area - g.diffusion * g.d;
        if (!edge)
        {
            // Foot of the perpendicular from the face centre on the line P-N.
            g.weight = std::clamp((face.centre - xP).dot(g.d) / g.d.squaredNorm(), 0.0, 1.0);
            g.skew   = face.centre - (xP + g.weight * g.d);
        }
    }
    return geometry;
}
