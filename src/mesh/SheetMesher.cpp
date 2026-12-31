#include "mesh/SheetMesher.hpp"

#include "mesh/FineRegion.hpp"
#include "mesh/GmshSession.hpp"
#include "mesh/RectangleMesher.hpp"
#include "mesh/Sheet.hpp"
#include "mesh/SolidMesher.hpp"
#include "mesh/SolidSkin.hpp"
#include "mesh/ShapeMesher.hpp"
#include "mesh/WallLayers.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <map>
#include <numbers>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{
using Eigen::Vector2d;
using Eigen::Vector3d;

constexpr double SAME       = 1e-6;  ///< Points this close are one, over the size of the box.
constexpr double GROWTH     = 0.2;   ///< Change of the cell size per distance.
constexpr double LAYER_CELLS = 1.5;  ///< Thickness of all thin cells over the size of those on the wall.
constexpr double MAX_CELLS  = 3e6;
constexpr double CELL_SHARE = 0.118;  ///< Volume of a regular tetrahedron over its side cubed.
constexpr double LARGEST_ARC = 0.6 * std::numbers::pi;  ///< Gmsh needs arcs below half a circle.

double positive(const Config& config, const std::string& key, double fallback)
{
    const double value = config.get<double>(key, fallback);
    if (!(value > 0.0) || !std::isfinite(value))
        throw std::invalid_argument("SheetMesher: " + key + " must be > 0");
    return value;
}

double cross(const Vector2d& a, const Vector2d& b) { return a.x() * b.y() - a.y() * b.x(); }

bool isArc(const DrawnCurve& c) { return std::abs(c.angle) > 0.0; }

/// A flat piece of the geometry, a sheet or a side of the box, with its curves in the plane.
struct Plane
{
    std::string                          name;
    Vector3d                             origin, right, up;
    std::vector<std::vector<DrawnCurve>> loops;  ///< The outline, then the holes.
    bool                                 isSide;

    [[nodiscard]] Vector3d normal() const { return right.cross(up); }
    [[nodiscard]] Vector3d place(const Vector2d& p) const
    {
        return origin + p.x() * right + p.y() * up;
    }
    [[nodiscard]] Vector2d local(const Vector3d& p) const
    {
        return {(p - origin).dot(right), (p - origin).dot(up)};
    }
    [[nodiscard]] double height(const Vector3d& p) const { return (p - origin).dot(normal()); }

    [[nodiscard]] bool onCurve(const Vector2d& p, double same) const
    {
        return std::ranges::any_of(loops, [&](const auto& loop) {
            return std::ranges::any_of(
                loop, [&](const DrawnCurve& c) { return nearest(c, p).second < same; });
        });
    }

    /// Whether the curves go around a point; not to be asked for points on them.
    [[nodiscard]] bool goesAround(const Vector2d& p) const
    {
        int inside = 0;
        for (const auto& loop : loops)
        {
            double turns = 0.0;
            for (const DrawnCurve& c : loop)
            {
                const Vector2d a = c.start - p, b = c.end - p;
                turns += std::atan2(cross(a, b), a.dot(b)) / (2.0 * std::numbers::pi);
                // Between an arc and its chord it is the arc that counts.
                const double beyond = cross(c.end - c.start, p - c.start) * c.angle;
                if (isArc(c) && beyond < 0.0
                    && (p - c.centre).norm() < (c.start - c.centre).norm())
                    turns += c.angle > 0.0 ? 1.0 : -1.0;
            }
            if (std::lround(turns) != 0)
                ++inside;
        }
        return inside == 1;  // within the outline and in none of the holes
    }

    [[nodiscard]] bool contains(const Vector2d& p, double same) const
    {
        return onCurve(p, same) || goesAround(p);
    }

    /// Where a line in this plane meets its curves, as distances from `start`.
    [[nodiscard]] std::vector<double> meets(const Vector2d& start, const Vector2d& direction,
                                            double same) const
    {
        std::vector<double> found;
        for (const auto& loop : loops)
            for (const DrawnCurve& c : loop)
            {
                const auto add = [&](const Vector2d& p) {
                    if (nearest(c, p).second < same)
                        found.push_back((p - start).dot(direction));
                };
                for (const Vector2d& end : {c.start, c.end})
                    if (std::abs(cross(direction, end - start)) < same)
                        add(end);
                if (isArc(c))
                {
                    const double radius = (c.start - c.centre).norm();
                    const double offset = cross(direction, c.centre - start);
                    const double middle = (c.centre - start).dot(direction);
                    if (std::abs(offset) < radius + same)
                    {
                        const double half =
                            std::sqrt(std::max(0.0, radius * radius - offset * offset));
                        add(start + (middle - half) * direction);
                        add(start + (middle + half) * direction);
                    }
                }
                else if (const double slope = cross(direction, c.end - c.start);
                         std::abs(slope) > 1e-9 * (c.end - c.start).norm())
                    add(start + cross(c.start - start, c.end - c.start) / slope * direction);
            }
        return found;
    }
};

/// Splits arcs that are too long for Gmsh.
std::vector<DrawnCurve> shortArcs(const std::vector<DrawnCurve>& loop)
{
    std::vector<DrawnCurve> result;
    for (const DrawnCurve& c : loop)
    {
        const int pieces = std::max(1, static_cast<int>(std::ceil(std::abs(c.angle) / LARGEST_ARC)));
        for (int k = 0; k < pieces; ++k)
            result.push_back({k == 0 ? c.start : along(c, static_cast<double>(k) / pieces),
                              k + 1 == pieces ? c.end : along(c, (k + 1.0) / pieces), c.centre,
                              c.angle / pieces, c.patch});
    }
    return result;
}

/// Points and lines where planes meet, so that the mesh of one fits to that of the other.
struct Joints
{
    double                                     same;
    std::vector<Vector3d>                      points;
    std::vector<std::pair<Vector3d, Vector3d>> lines;

    std::size_t add(const Vector3d& p)
    {
        for (std::size_t k = 0; k < points.size(); ++k)
            if ((points[k] - p).norm() < same)
                return k;
        points.push_back(p);
        return points.size() - 1;
    }

    void join(const Plane& a, const Plane& b)
    {
        const Vector3d direction = a.normal().cross(b.normal());
        if (direction.norm() < 1e-9)
        {
            if (std::abs(a.height(b.origin)) < same)
                refuseOverlap(a, b);
            return;
        }
        // A point on both planes: one step from the origin of `a` within `a`.
        const Vector3d along  = direction.normalized();
        const Vector3d within = along.cross(a.normal());
        const Vector3d start =
            a.origin - b.height(a.origin) / within.dot(b.normal()) * within;
        std::vector<double> cuts;
        for (const Plane* plane : {&a, &b})
        {
            const Vector2d localStart = plane->local(start);
            const Vector2d localAlong{along.dot(plane->right), along.dot(plane->up)};
            for (const double t : plane->meets(localStart, localAlong, same))
                cuts.push_back(t);
        }
        std::ranges::sort(cuts);
        const auto inBoth = [&](double t) {
            const Vector3d p = start + t * along;
            return a.contains(a.local(p), same) && b.contains(b.local(p), same);
        };
        for (std::size_t k = 0; k < cuts.size(); ++k)
        {
            if (inBoth(cuts[k]))
                add(start + cuts[k] * along);
            if (k + 1 < cuts.size() && cuts[k + 1] - cuts[k] > same
                && inBoth(0.5 * (cuts[k] + cuts[k + 1])))
                lines.emplace_back(start + cuts[k] * along, start + cuts[k + 1] * along);
        }
    }

    /// Where three planes meet, two of these lines cross.
    void crossLines()
    {
        for (std::size_t i = 0; i < lines.size(); ++i)
            for (std::size_t j = 0; j < i; ++j)
            {
                const auto& [a, b] = lines[i];
                const auto& [c, d] = lines[j];
                const Vector3d u = b - a, v = d - c, n = u.cross(v);
                if (n.norm() < 1e-9 * u.norm() * v.norm()
                    || std::abs((c - a).dot(n)) > same * n.norm())
                    continue;
                const double s = (c - a).cross(v).dot(n) / n.squaredNorm();
                const double t = (c - a).cross(u).dot(n) / n.squaredNorm();
                if (s > 0.0 && s < 1.0 && t > 0.0 && t < 1.0)
                    add(a + s * u);
            }
    }

private:
    void refuseOverlap(const Plane& a, const Plane& b) const
    {
        constexpr int PIECES = 32;  // per curve
        for (const auto& [one, other] : {std::pair(&a, &b), std::pair(&b, &a)})
            for (const auto& loop : one->loops)
                for (const DrawnCurve& c : loop)
                    for (int k = 0; k < PIECES; ++k)
                    {
                        const Vector2d p =
                            other->local(one->place(along(c, static_cast<double>(k) / PIECES)));
                        if (!other->onCurve(p, same) && other->goesAround(p))
                            throw std::invalid_argument("SheetMesher: " + a.name + " and " + b.name
                                                        + " lie in the same plane and overlap");
                    }
        if (a.isSide || b.isSide)
            throw std::invalid_argument("SheetMesher: a sheet must not lie on a side of the box");
    }
};

/// What the settings ask for, before anything is meshed.
struct Plan
{
    Vector3d                     size;    ///< Of the box [m].
    double                       coarse;  ///< Normal size of the cells [m].
    double                       same;    ///< Points this close are one [m].
    double                       expected;  ///< Number of cells.
    std::vector<Sheet>           sheets;
    std::vector<Plane>           planes;  ///< The six sides of the box, then the sheets.
    std::vector<FineRegionIn<3>> regions;
    std::optional<SolidSurface>  solid;
};

/// Whether a point is inside a solid: the triangles then cover the whole sphere around it.
bool isInside(const SolidSurface& solid, const Vector3d& p)
{
    double angle = 0.0;  // van Oosterom & Strackee 1983, IEEE Trans. Biomed. Eng. 30, 125-126
    for (const auto& corners : solid.triangles)
    {
        const auto     at = [&](std::size_t k) -> Vector3d {
            return solid.points[static_cast<std::size_t>(corners[k])] - p;
        };
        const Vector3d a = at(0), b = at(1), c = at(2);
        const double   la = a.norm(), lb = b.norm(), lc = c.norm();
        angle += 2.0 * std::atan2(a.dot(b.cross(c)),
                                  la * lb * lc + a.dot(b) * lc + b.dot(c) * la + c.dot(a) * lb);
    }
    return std::abs(angle) > 2.0 * std::numbers::pi;
}

/// Whether a line from `a` to `b` goes through a triangle.
bool pierces(const Vector3d& a, const Vector3d& b, const std::array<Vector3d, 3>& t)
{
    const Vector3d normal = (t[1] - t[0]).cross(t[2] - t[0]);
    const double   above = (a - t[0]).dot(normal), below = (b - t[0]).dot(normal);
    if (above * below > 0.0 || !(std::abs(above - below) > 0.0))
        return false;
    const Vector3d p = a + above / (above - below) * (b - a);
    for (std::size_t k = 0; k < 3; ++k)
        if ((t[(k + 1) % 3] - t[k]).cross(p - t[k]).dot(normal) < 0.0)
            return false;
    return true;
}

/// Sheets may cross each other, but a solid is only a set of triangles, which cannot be cut.
void refuseTouching(const SolidSurface& solid, const Plane& plane, double same)
{
    const auto refuse = [&] {
        throw std::invalid_argument("SheetMesher: " + plane.name
                                    + " goes through the solid; they must not touch");
    };
    if (isInside(solid, plane.place(plane.loops.front().front().start)))
        refuse();
    std::vector<std::pair<Vector3d, Vector3d>> rim;
    constexpr int                              PIECES = 32;  // per curve
    for (const auto& loop : plane.loops)
        for (const DrawnCurve& c : loop)
        {
            const int pieces = isArc(c) ? PIECES : 1;
            for (int k = 0; k < pieces; ++k)
                rim.emplace_back(plane.place(along(c, static_cast<double>(k) / pieces)),
                                 plane.place(along(c, (k + 1.0) / pieces)));
        }
    for (const auto& corners : solid.triangles)
    {
        std::array<Vector3d, 3> t;
        for (std::size_t k = 0; k < 3; ++k)
            t[k] = solid.points[static_cast<std::size_t>(corners[k])];
        for (const auto& [a, b] : rim)
            if (pierces(a, b, t))
                refuse();
        for (std::size_t k = 0; k < 3; ++k)
        {
            const Vector3d &a = t[k], &b = t[(k + 1) % 3];
            const double    above = plane.height(a), below = plane.height(b);
            if (above * below > 0.0)
                continue;
            const Vector3d p =
                std::abs(above - below) > 0.0 ? Vector3d(a + above / (above - below) * (b - a)) : a;
            if (plane.contains(plane.local(p), same))
                refuse();
        }
    }
}

Plan plan(const Config& config)
{
    const Vector3d size(positive(config, "mesh.Lx", 1.0), positive(config, "mesh.Ly", 1.0),
                        positive(config, "mesh.Lz", 1.0));
    const Vector3d number(positive(config, "mesh.Nx", 32), positive(config, "mesh.Ny", 32),
                          positive(config, "mesh.Nz", 32));
    const double   coarse = size.cwiseQuotient(number).minCoeff();
    const std::vector<Sheet> sheets = Sheet::read(config, coarse);

    std::vector<Plane> planes;
    const auto side = [&](const char* name, const Vector3d& origin, int right, int up) {
        const double w = size[right], h = size[up];
        const std::array<Vector2d, 4> c{Vector2d(0, 0), {w, 0}, {w, h}, {0, h}};
        std::vector<DrawnCurve>       loop;
        for (std::size_t k = 0; k < 4; ++k)
            loop.push_back({c[k], c[(k + 1) % 4], {}, 0.0, {}});
        planes.push_back({name, origin, Vector3d::Unit(right), Vector3d::Unit(up), {loop}, true});
    };
    side("left", Vector3d::Zero(), 1, 2);
    side("right", size.x() * Vector3d::UnitX(), 1, 2);
    side("bottom", Vector3d::Zero(), 0, 2);
    side("top", size.y() * Vector3d::UnitY(), 0, 2);
    side("back", Vector3d::Zero(), 0, 1);
    side("front", size.z() * Vector3d::UnitZ(), 0, 1);

    const double same     = SAME * size.maxCoeff();
    double       expected = size.prod() / (CELL_SHARE * std::pow(coarse, 3));
    for (const Sheet& sheet : sheets)
    {
        Plane plane{sheet.name, sheet.origin, sheet.right, sheet.up,
                    {shortArcs(sheet.drawing.outline())}, false};
        double area = std::abs(Drawing::area(sheet.drawing.outline()));
        for (const Drawing::Loop& hole : sheet.drawing.holes())
        {
            plane.loops.push_back(shortArcs(hole));
            area -= std::abs(Drawing::area(hole));
        }
        for (const auto& loop : plane.loops)
            for (const DrawnCurve& c : loop)
                for (int k = 0; k < 16; ++k)
                {
                    const Vector3d p = plane.place(along(c, k / 16.0));
                    if ((p.array() < -same).any() || (p.array() > size.array() + same).any())
                        throw std::invalid_argument("SheetMesher: " + sheet.name
                                                    + " reaches out of the domain");
                }
        planes.push_back(std::move(plane));
        // Cells of size h + GROWTH x at a distance x, on both sides.
        expected += area / (GROWTH * sheet.cell * sheet.cell * CELL_SHARE);
    }
    using Region = FineRegionIn<3>;
    const Eigen::AlignedBox3d box(Vector3d::Zero(), size);
    std::vector<Region>       regions = Region::read(config, box, coarse);
    std::erase_if(regions, [coarse](const Region& r) { return !(r.cell < coarse); });
    for (const Region& region : regions)
    {
        const Eigen::AlignedBox3d around(region.centre - region.half, region.centre + region.half);
        const double share = region.round ? std::numbers::pi / 6.0 : 1.0;
        if (around.intersects(box))
            expected += share * around.intersection(box).volume()
                        / (CELL_SHARE * std::pow(region.cell, 3));
    }
    std::optional<SolidSurface> solid;
    if (ShapeMesher::hasShape(config))
    {
        solid = SolidMesher::surface(config);
        for (const Plane& plane : planes)
            if (!plane.isSide)
                refuseTouching(*solid, plane, same);
        const auto [low, high] = solid->bounds();
        expected += (high - low).prod()
                    / (CELL_SHARE * std::pow(coarse / solidRefinement(config), 3));
    }
    return {size, coarse, same, expected, sheets, planes, regions, solid};
}

#ifdef LGFLOW_HAS_GMSH
/// Hands planes to Gmsh so that they share the curves where they meet.
class Builder
{
public:
    explicit Builder(const Joints& joints) : m_joints(joints)
    {
        for (const Vector3d& p : joints.points)
            m_points.push_back(gmsh::model::geo::addPoint(p.x(), p.y(), p.z()));
    }

    /// @return The tag of the surface.
    int add(const Plane& plane)
    {
        std::vector<int> loops;
        std::set<int>    edges;
        for (const auto& loop : plane.loops)
        {
            std::vector<int> curves;
            for (const DrawnCurve& c : loop)
                for (const int piece : pieces(plane, c))
                {
                    curves.push_back(piece);
                    edges.insert(std::abs(piece));
                }
            loops.push_back(gmsh::model::geo::addCurveLoop(curves));
        }
        const int surface = gmsh::model::geo::addPlaneSurface(loops);
        std::set<int> inside;
        for (const auto& [a, b] : m_joints.lines)
        {
            const Vector3d middle = 0.5 * (a + b);
            if (std::abs(plane.height(a)) > m_joints.same || std::abs(plane.height(b)) > m_joints.same
                || !plane.contains(plane.local(middle), m_joints.same))
                continue;
            const DrawnCurve line{plane.local(a), plane.local(b), {}, 0.0, {}};
            for (const int piece : pieces(plane, line))
                if (!edges.contains(std::abs(piece)))
                    inside.insert(std::abs(piece));
        }
        // Single points, such as the tip of a wing that touches a side.
        std::set<int> alone;
        for (std::size_t k = 0; k < m_points.size(); ++k)
        {
            const Vector3d& p = m_joints.points[k];
            if (std::abs(plane.height(p)) < m_joints.same
                && !plane.onCurve(plane.local(p), m_joints.same) && plane.goesAround(plane.local(p)))
                alone.insert(static_cast<int>(k));
        }
        for (const auto& [ends, tag] : m_lines)
            if (inside.contains(tag))
            {
                alone.erase(ends.first);
                alone.erase(ends.second);
            }
        std::vector<int> points;
        for (const int k : alone)
            points.push_back(m_points[static_cast<std::size_t>(k)]);
        m_embedded.push_back({surface, {inside.begin(), inside.end()}, points});
        return surface;
    }

    /// Puts the lines inside surfaces into them; after synchronize().
    void embed() const
    {
        for (const Embedded& e : m_embedded)
        {
            if (!e.lines.empty())
                gmsh::model::mesh::embed(1, e.lines, 2, e.surface);
            if (!e.points.empty())
                gmsh::model::mesh::embed(0, e.points, 2, e.surface);
        }
    }

private:
    struct Embedded
    {
        int              surface;
        std::vector<int> lines, points;
    };

    /// The curves of Gmsh that make up a curve, split at every joint on it, with signs.
    std::vector<int> pieces(const Plane& plane, const DrawnCurve& curve)
    {
        std::vector<std::pair<double, int>> cuts;
        for (std::size_t k = 0; k < m_points.size(); ++k)
        {
            const Vector3d& p = m_joints.points[k];
            if (std::abs(plane.height(p)) > m_joints.same)
                continue;
            if (const auto [share, distance] = nearest(curve, plane.local(p));
                distance < m_joints.same)
                cuts.emplace_back(share, static_cast<int>(k));
        }
        std::ranges::sort(cuts);
        std::vector<int> result;
        for (std::size_t k = 0; k + 1 < cuts.size(); ++k)
        {
            const auto [a, b]   = std::pair(cuts[k].second, cuts[k + 1].second);
            const Vector3d half = plane.place(along(curve, 0.5 * (cuts[k].first + cuts[k + 1].first)));
            result.push_back(piece(a, b, half, isArc(curve) ? std::optional(plane.place(curve.centre))
                                                           : std::nullopt));
        }
        return result;
    }

    int piece(int a, int b, const Vector3d& half, const std::optional<Vector3d>& centre)
    {
        const auto point = [&](int k) { return m_points[static_cast<std::size_t>(k)]; };
        for (const auto& [ends, tag] : m_lines)
            if ((m_middles.at(tag) - half).norm() < m_joints.same)
            {
                if (ends == std::pair(a, b))
                    return tag;
                if (ends == std::pair(b, a))
                    return -tag;
            }
        int tag = 0;
        if (centre)
            tag = gmsh::model::geo::addCircleArc(
                point(a), gmsh::model::geo::addPoint(centre->x(), centre->y(), centre->z()), point(b));
        else
            tag = gmsh::model::geo::addLine(point(a), point(b));
        m_lines.emplace_back(std::pair(a, b), tag);
        m_middles[tag] = half;
        return tag;
    }

    const Joints&                                    m_joints;
    std::vector<int>                                 m_points;
    std::vector<std::pair<std::pair<int, int>, int>> m_lines;
    std::map<int, Vector3d>                          m_middles;
    std::vector<Embedded>                            m_embedded;
};

VolumeMesh copyCells(int volume, const std::vector<int>& surfaces, const std::vector<Plane>& planes,
                     const std::vector<Sheet>& sheets, const std::vector<int>& skin)
{
    constexpr int TRIANGLE = 2, TETRAHEDRON = 4;
    std::vector<std::size_t> tags, elements, nodes;
    std::vector<double>      coordinates, unused;
    gmsh::model::mesh::getNodes(tags, coordinates, unused);
    std::unordered_map<std::size_t, std::size_t> placeOf;
    for (std::size_t k = 0; k < tags.size(); ++k)
        placeOf[tags[k]] = 3 * k;

    VolumeMesh                              mesh;
    std::unordered_map<std::size_t, NodeId> nodeOf;  // only those of cells
    gmsh::model::mesh::getElementsByType(TETRAHEDRON, elements, nodes, volume);
    if (elements.empty())
        throw std::runtime_error("no cells were made");
    for (std::size_t k = 0; k + 3 < nodes.size(); k += 4)
    {
        std::vector<NodeId> corners;
        for (std::size_t i = k; i < k + 4; ++i)
        {
            if (!nodeOf.contains(nodes[i]))
            {
                const std::size_t p = placeOf.at(nodes[i]);
                nodeOf[nodes[i]] =
                    mesh.addNode({coordinates[p], coordinates[p + 1], coordinates[p + 2]});
            }
            corners.push_back(nodeOf.at(nodes[i]));
        }
        mesh.addCell(corners);
    }

    std::map<VolumeMesh::FaceKey, int> patches;
    std::set<int>                      walls;
    std::map<int, Vector3d>            fans;
    const auto                         addTriangles = [&](int surface, int patch) {
        gmsh::model::mesh::getElementsByType(TRIANGLE, elements, nodes, surface);
        for (std::size_t k = 0; k + 2 < nodes.size(); k += 3)
            patches[VolumeMesh::keyOf(std::vector{nodeOf.at(nodes[k]), nodeOf.at(nodes[k + 1]),
                                                  nodeOf.at(nodes[k + 2])})] = patch;
    };
    for (const int surface : skin)
        addTriangles(surface, mesh.addPatch("shape"));
    for (std::size_t s = 0; s < surfaces.size(); ++s)
    {
        const int patch = mesh.addPatch(planes[s].name);
        for (const Sheet& sheet : sheets)
            if (sheet.name == planes[s].name)
            {
                if (sheet.isFan)
                    fans[patch] = sheet.across;
                else
                    walls.insert(patch);
            }
        addTriangles(surfaces[s], patch);
    }
    mesh.buildConnectivity(patches, walls, fans);
    return mesh;
}
#endif
}  // namespace

double expectedSheetCells(const Config& config) { return plan(config).expected; }

VolumeMesh sheetMesh(const Config& config)
{
    const auto [size, coarse, same, expected, sheets, planes, regions, solid] = plan(config);
    if (expected > MAX_CELLS)
        throw std::invalid_argument("SheetMesher: one of the cell sizes is so small that there would "
                                    "be more than 3 million cells");

    Joints joints{same, {}, {}};
    for (const Plane& plane : planes)
        for (const auto& loop : plane.loops)
            for (const DrawnCurve& c : loop)
                joints.add(plane.place(c.start));
    for (std::size_t i = 0; i < planes.size(); ++i)
        for (std::size_t j = 0; j < i; ++j)
            if (!planes[i].isSide || !planes[j].isSide)
                joints.join(planes[i], planes[j]);
    joints.crossLines();

#ifdef LGFLOW_HAS_GMSH
    try
    {
        const GmshSession session;
        namespace geo   = gmsh::model::geo;
        namespace field = gmsh::model::mesh::field;
        const std::vector<int> skin = solid ? addSolid(*solid) : std::vector<int>{};
        Builder                builder(joints);
        std::vector<int> surfaces;
        for (const Plane& plane : planes)
            surfaces.push_back(builder.add(plane));
        const std::vector<int> outside(surfaces.begin(), surfaces.begin() + 6);
        const std::vector<int> within(surfaces.begin() + 6, surfaces.end());
        std::vector<int>       around{geo::addSurfaceLoop(outside)};
        if (solid)
            around.push_back(geo::addSurfaceLoop(skin));
        const int fluid = geo::addVolume(around);
        geo::synchronize();
        builder.embed();
        gmsh::model::mesh::embed(2, within, 3, fluid);

        std::vector<double> sizes;
        for (std::size_t k = 0; k < sheets.size(); ++k)
        {
            Eigen::AlignedBox3d extent;
            for (const DrawnCurve& c : planes[k + 6].loops.front())
                extent.extend(planes[k + 6].place(c.start));
            const int distance = field::add("Distance");
            field::setNumbers(distance, "SurfacesList", {static_cast<double>(within[k])});
            field::setNumber(distance, "Sampling",
                             std::clamp(2.0 * extent.sizes().maxCoeff() / sheets[k].cell, 20.0, 200.0));
            const int growing = field::add("Threshold");
            field::setNumber(growing, "InField", distance);
            field::setNumber(growing, "SizeMin", sheets[k].cell);
            field::setNumber(growing, "SizeMax", coarse);
            field::setNumber(growing, "DistMin", 0.0);
            field::setNumber(growing, "DistMax",
                             std::max(coarse - sheets[k].cell, 1e-3 * coarse) / GROWTH);
            sizes.push_back(growing);
        }
        for (const FineRegionIn<3>& r : regions)
        {
            const int region = field::add(r.round ? "Ball" : "Box");
            field::setNumber(region, "VIn", r.cell);
            field::setNumber(region, "VOut", coarse);
            field::setNumber(region, "Thickness", (coarse - r.cell) / GROWTH);
            const std::array<std::string, 3> axis{"X", "Y", "Z"};
            for (int i = 0; i < 3; ++i)
            {
                const std::string& name = axis[static_cast<std::size_t>(i)];
                if (r.round)
                    field::setNumber(region, name + "Center", r.centre[i]);
                else
                {
                    field::setNumber(region, name + "Min", r.centre[i] - r.half[i]);
                    field::setNumber(region, name + "Max", r.centre[i] + r.half[i]);
                }
            }
            if (r.round)
                field::setNumber(region, "Radius", r.half.x());
            sizes.push_back(region);
        }
        if (solid)
            sizes.push_back(solidCells(*solid, skin, coarse, solidRefinement(config)));
        const int smallest = field::add("Min");
        field::setNumbers(smallest, "FieldsList", sizes);
        field::setAsBackgroundMesh(smallest);
        gmsh::option::setNumber("Mesh.MeshSizeExtendFromBoundary", 0);
        gmsh::option::setNumber("Mesh.MeshSizeFromPoints", 0);
        gmsh::option::setNumber("Mesh.Algorithm", 6);    // frontal Delaunay
        gmsh::option::setNumber("Mesh.Algorithm3D", 1);  // Delaunay
        gmsh::option::setNumber("Mesh.Optimize", 1);
        gmsh::model::mesh::generate(3);
        const VolumeMesh      cells = copyCells(fluid, surfaces, planes, sheets, skin);
        const double          first = wallCell(config);
        std::set<std::string> walls;
        // All walls get as many layers. More than the smallest cells need would be too thin there.
        double last = coarse;
        for (const Sheet& sheet : sheets)
            if (!sheet.isFan)
            {
                walls.insert(sheet.name);
                last = std::min(last, sheet.cell);
            }
        for (std::size_t k = 0; k < 6; ++k)
            if (isWallSide(config, planes[k].name))
                walls.insert(planes[k].name);
        double most = coarse;
        if (solid)
        {
            const auto [low, high] = solid->bounds();
            walls.insert("shape");
            last = std::min(last, coarse / solidRefinement(config));
            most = SOLID_LAYER_SHARE * (high - low).minCoeff();
        }
        if (!(first > 0.0) || walls.empty())
            return solid ? repairFlatCells(cells, "shape") : cells;
        return addWallLayers(cells, walls,
                             {first, WALL_GROWTH, last, std::min(LAYER_CELLS * last, most)});
    }
    catch (const std::exception& e)
    {
        throw std::runtime_error(std::string("SheetMesher: Gmsh could not mesh the domain: ")
                                 + e.what());
    }
#else
    throw std::runtime_error("SheetMesher: this build has no mesh generator; install Gmsh and build "
                             "again to run cases with sheets");
#endif
}
