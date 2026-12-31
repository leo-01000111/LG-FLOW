#include "solver/FaceGeometry.hpp"

#include "solver/FreeEdge.hpp"

#include <algorithm>
#include <format>
#include <stdexcept>
#include <string>

namespace
{
template <int Dim>
std::vector<FaceGeometryIn<Dim>> geometryOf(const typename MeshTraits<Dim>::Mesh& mesh)
{
    using Vector = typename MeshTraits<Dim>::Vector;
    const std::vector<FreeEdge<Dim>> freeEdge = freeEdges(mesh);
    std::vector<FaceGeometryIn<Dim>> geometry(static_cast<std::size_t>(mesh.numFaces()));
    for (int f = 0; f < mesh.numFaces(); ++f)
    {
        const auto&           face = mesh.face(FaceId{f});
        FaceGeometryIn<Dim>&  g    = geometry[static_cast<std::size_t>(f)];
        const Vector          xP   = mesh.cell(face.owner).centre;
        const bool            edge = toInt(face.neighbour) < 0;

        g.area = face.normal * face.area;
        g.d    = (edge ? face.centre : mesh.cell(face.neighbour).centre) - xP;
        if (!(g.area.dot(g.d) > 0.0))
        {
            std::string where = std::format("{:.6g}", face.centre[0]);
            for (int i = 1; i < Dim; ++i)
                where += std::format(", {:.6g}", face.centre[i]);
            throw std::invalid_argument(
                "faceGeometry: the mesh has an inverted or badly skewed cell at (" + where + ")");
        }
        g.diffusion = g.area.squaredNorm() / g.area.dot(g.d);
        g.oblique   = g.area - g.diffusion * g.d;
        if (!edge)
        {
            // Foot of the perpendicular from the face centre on the line P-N.
            g.weight = std::clamp((face.centre - xP).dot(g.d) / g.d.squaredNorm(), 0.0, 1.0);
            // If that line runs through a wall without thickness, the gradients next to it say nothing
            // about the face beyond its edge.
            const bool throughWall = std::ranges::any_of(face.nodes, [&](NodeId n) {
                return freeEdge[static_cast<std::size_t>(toInt(n))].isBetween(xP, xP + g.d);
            });
            if (!throughWall)
                g.skew = face.centre - (xP + g.weight * g.d);
        }
    }
    return geometry;
}
}  // namespace

std::vector<FaceGeometry> faceGeometry(const UnstructuredMesh& mesh) { return geometryOf<2>(mesh); }

std::vector<FaceGeometryIn<3>> faceGeometry(const VolumeMesh& mesh) { return geometryOf<3>(mesh); }
