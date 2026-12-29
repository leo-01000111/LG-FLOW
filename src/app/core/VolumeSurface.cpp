#include "core/VolumeSurface.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

namespace
{
constexpr double FLAT_TOLERANCE = 1e-6;   ///< Distance to a side of the box, over its diagonal.
constexpr double PARALLEL       = 1e-14;  ///< Relative volume below which a line misses.

/// Distance along the line to a triangle, in lengths of direction (Möller & Trumbore, 1997).
std::optional<double> distanceTo(const Eigen::Vector3d& from, const Eigen::Vector3d& direction,
                                 const Eigen::Vector3d& a, const Eigen::Vector3d& b,
                                 const Eigen::Vector3d& c)
{
    const Eigen::Vector3d ab = b - a, ac = c - a;
    const Eigen::Vector3d p           = direction.cross(ac);
    const double          determinant = ab.dot(p);
    if (std::abs(determinant) <= PARALLEL * direction.norm() * ab.norm() * ac.norm())
        return std::nullopt;
    const Eigen::Vector3d s = from - a;
    const double          u = s.dot(p) / determinant;
    const Eigen::Vector3d q = s.cross(ab);
    const double          v = direction.dot(q) / determinant;
    const double          t = ac.dot(q) / determinant;
    if (u < 0.0 || v < 0.0 || u + v > 1.0 || t < 0.0)
        return std::nullopt;
    return t;
}
}  // namespace

VolumeSurface VolumeSurface::box(const Eigen::Vector3d& size)
{
    VolumeSurface surface;
    for (int k = 0; k < 8; ++k)
        surface.m_points.emplace_back((k & 1) != 0 ? size.x() : 0.0, (k & 2) != 0 ? size.y() : 0.0,
                                      (k & 4) != 0 ? size.z() : 0.0);
    const auto side = [&surface](const char* name, int a, int b, int c, int d) {
        surface.m_sides.push_back({name, Kind::FLAT, {{a, b, c}, {a, c, d}}});
    };
    side("left", 0, 4, 6, 2);
    side("right", 1, 3, 7, 5);
    side("bottom", 0, 1, 5, 4);
    side("top", 2, 6, 7, 3);
    side("back", 0, 2, 3, 1);
    side("front", 4, 5, 7, 6);
    surface.measure();
    return surface;
}

VolumeSurface::VolumeSurface(const VolumeMesh& mesh)
{
    m_points.reserve(static_cast<std::size_t>(mesh.numNodes()));
    for (int n = 0; n < mesh.numNodes(); ++n)
        m_points.push_back(mesh.position(NodeId{n}));
    measure();

    const double tolerance = FLAT_TOLERANCE * (m_high - m_low).norm();
    const auto   inSide    = [&](const VolumeFace& face) {
        for (Eigen::Index axis = 0; axis < 3; ++axis)
            for (const double plane : {m_low[axis], m_high[axis]})
                if (std::ranges::all_of(face.nodes, [&](NodeId node) {
                        return std::abs(mesh.position(node)[axis] - plane) <= tolerance;
                    }))
                    return true;
        return false;
    };
    for (int p = 0; p < mesh.numPatches(); ++p)
    {
        const std::vector<FaceId>& faces = mesh.patchFaces(p);
        if (faces.empty())
            continue;
        Side side{mesh.patchName(p), Kind::FLAT, {}};
        Eigen::Vector3d centre = Eigen::Vector3d::Zero();
        double          area   = 0.0;
        bool            flat   = true;
        for (const FaceId id : faces)
        {
            const VolumeFace& face = mesh.face(id);
            centre += face.area * face.centre;
            area += face.area;
            flat = flat && inSide(face);
            for (std::size_t k = 2; k < face.nodes.size(); ++k)
                side.triangles.push_back(
                    {toInt(face.nodes[0]), toInt(face.nodes[k - 1]), toInt(face.nodes[k])});
        }
        if (!flat)
        {
            // Normals point out of the fluid: into a body, but away from the axis of a pipe.
            centre /= area;
            double outwards = 0.0;
            for (const FaceId id : faces)
            {
                const VolumeFace& face = mesh.face(id);
                outwards += face.area * face.normal.dot(face.centre - centre);
            }
            // A flat wall without thickness faces both ways, and the two cancel.
            const double sheet = FLAT_TOLERANCE * area * (m_high - m_low).norm();
            side.kind          = outwards < sheet ? Kind::BODY : Kind::SHELL;
        }
        m_sides.push_back(std::move(side));
    }
}

void VolumeSurface::addBody(const std::string& name, const std::vector<Eigen::Vector3d>& points,
                            const std::vector<std::array<int, 3>>& triangles)
{
    const int first = static_cast<int>(m_points.size());
    m_points.insert(m_points.end(), points.begin(), points.end());
    Side side{name, Kind::BODY, triangles};
    for (auto& triangle : side.triangles)
        for (int& corner : triangle)
            corner += first;
    m_sides.push_back(std::move(side));
}

void VolumeSurface::measure()
{
    if (m_points.empty())
        return;
    m_low = m_high = m_points.front();
    for (const Eigen::Vector3d& p : m_points)
    {
        m_low  = m_low.cwiseMin(p);
        m_high = m_high.cwiseMax(p);
    }
}

const std::vector<Eigen::Vector3d>& VolumeSurface::points() const { return m_points; }

const std::vector<VolumeSurface::Side>& VolumeSurface::sides() const { return m_sides; }

const VolumeSurface::Side* VolumeSurface::find(const std::string& name) const
{
    const auto side = std::ranges::find(m_sides, name, &Side::name);
    return side != m_sides.end() ? &*side : nullptr;
}

const Eigen::Vector3d& VolumeSurface::low() const { return m_low; }

Eigen::Vector3d VolumeSurface::size() const { return m_high - m_low; }

std::optional<std::pair<Eigen::Vector3d, Eigen::Vector3d>> VolumeSurface::bodyBox() const
{
    constexpr double FAR  = std::numeric_limits<double>::infinity();
    Eigen::Vector3d  low  = Eigen::Vector3d::Constant(FAR);
    Eigen::Vector3d  high = Eigen::Vector3d::Constant(-FAR);
    for (const Side& side : m_sides)
        if (side.kind == Kind::BODY)
            for (const auto& triangle : side.triangles)
                for (const int point : triangle)
                {
                    low  = low.cwiseMin(m_points[static_cast<std::size_t>(point)]);
                    high = high.cwiseMax(m_points[static_cast<std::size_t>(point)]);
                }
    return high.x() >= low.x() ? std::optional(std::pair(low, high)) : std::nullopt;
}

double VolumeSurface::characteristicSize() const
{
    const auto body = bodyBox();
    return body ? (body->second - body->first).maxCoeff() : size().y();
}

std::vector<std::string> VolumeSurface::hits(const Eigen::Vector3d& from,
                                             const Eigen::Vector3d& direction) const
{
    struct Hit
    {
        const Side* side;
        double      distance;
    };
    std::vector<Hit> found;
    const auto point = [this](int k) -> const Eigen::Vector3d& {
        return m_points[static_cast<std::size_t>(k)];
    };
    for (const Side& side : m_sides)
    {
        std::optional<double> nearest;
        for (const auto& [a, b, c] : side.triangles)
            if (const auto t = distanceTo(from, direction, point(a), point(b), point(c)))
                nearest = std::min(nearest.value_or(*t), *t);
        if (nearest)
            found.push_back({&side, *nearest});
    }
    std::ranges::sort(found, [](const Hit& a, const Hit& b) {
        const bool bodyA = a.side->kind == Kind::BODY, bodyB = b.side->kind == Kind::BODY;
        return bodyA != bodyB ? bodyA : a.distance < b.distance;
    });
    std::vector<std::string> names;
    for (const Hit& hit : found)
        names.push_back(hit.side->name);
    return names;
}
