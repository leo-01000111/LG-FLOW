#include "mesh/SolidSkin.hpp"

#include "mesh/GmshSession.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <map>
#include <numbers>
#include <numeric>
#include <queue>
#include <stdexcept>
#include <utility>

double solidRefinement(const Config& config)
{
    constexpr double DEFAULT_REFINEMENT = 4.0;
    const double     refinement = config.get<double>("shape.refinement", DEFAULT_REFINEMENT);
    if (!(refinement >= 1.0))
        throw std::invalid_argument("SolidMesher: shape.refinement must be 1 or more");
    return refinement;
}

#ifdef LGFLOW_HAS_GMSH
namespace
{
constexpr double DEGREES    = std::numbers::pi / 180.0;
constexpr double SHARP_EDGE = 40.0 * DEGREES;  ///< Faces that meet at more than this stay apart.
constexpr double PATCH_TURN = 60.0 * DEGREES;  ///< Most that a patch bends away from its seed.

/**
 * @brief Splits the skin into patches that can be flattened, one number per triangle.
 *
 * A patch grows from its largest triangle over smooth edges, as long as the triangles face
 * roughly the same way. Seen from there none is hidden or turned over, so the patch is a sheet
 * without handles. Gmsh can split surfaces too, but only when it is built with METIS.
 */
std::vector<int> flatPatches(const SolidSurface& solid, int& count)
{
    const std::size_t            n = solid.triangles.size();
    std::vector<Eigen::Vector3d> normals(n);
    std::vector<double>          areas(n);
    std::map<std::pair<int, int>, std::size_t> triangleOf;  // of each edge in its direction
    for (std::size_t t = 0; t < n; ++t)
    {
        const auto& [a, b, c] = solid.triangles[t];
        const auto point = [&](int k) { return solid.points[static_cast<std::size_t>(k)]; };
        const Eigen::Vector3d area = 0.5 * (point(b) - point(a)).cross(point(c) - point(a));
        areas[t]                   = area.norm();
        normals[t]                 = area.normalized();
        triangleOf[{a, b}] = triangleOf[{b, c}] = triangleOf[{c, a}] = t;
    }
    std::vector<std::size_t> order(n);
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::ranges::stable_sort(order, std::ranges::greater{}, [&](std::size_t t) { return areas[t]; });

    // The triangle that faces most like its seed is taken first, whichever patch it is in, so
    // that patches meet half way.
    struct Step
    {
        double      likeness;
        std::size_t triangle;
        int         patch;
        bool operator<(const Step& other) const { return likeness < other.likeness; }
    };
    std::vector<std::size_t> seeds;
    const auto grow = [&](std::vector<int>& patch, std::size_t firstSeed) {
        std::priority_queue<Step> open;
        for (std::size_t k = firstSeed; k < seeds.size(); ++k)
            open.push({1.0, seeds[k], static_cast<int>(k)});
        while (!open.empty())
        {
            const Step step = open.top();
            open.pop();
            const std::size_t t = step.triangle;
            if (patch[t] >= 0)
                continue;
            patch[t] = step.patch;
            const Eigen::Vector3d& facing = normals[seeds[static_cast<std::size_t>(step.patch)]];
            for (std::size_t k = 0; k < 3; ++k)
            {
                const auto&       corners  = solid.triangles[t];
                const std::size_t next     = triangleOf.at({corners[(k + 1) % 3], corners[k]});
                const double      likeness = normals[next].dot(facing);
                if (patch[next] < 0 && normals[next].dot(normals[t]) > std::cos(SHARP_EDGE)
                    && likeness > std::cos(PATCH_TURN))
                    open.push({likeness, next, step.patch});
            }
        }
    };
    // One patch after the other finds the seeds, then all of them grow together.
    std::vector<int> patch(n, -1);
    const auto       addSeeds = [&] {
        for (const std::size_t t : order)
            if (patch[t] < 0)
            {
                seeds.push_back(t);
                grow(patch, seeds.size() - 1);
            }
    };
    addSeeds();
    std::ranges::fill(patch, -1);
    grow(patch, 0);
    addSeeds();  // for triangles that were cut off from their patch by another one
    count = static_cast<int>(seeds.size());
    return patch;
}
}  // namespace

std::vector<int> addSolid(const SolidSurface& solid)
{
    int                    count = 0;
    const std::vector<int> patch = flatPatches(solid, count);

    std::vector<std::size_t> nodeTags;
    std::vector<double>      coordinates;
    for (std::size_t k = 0; k < solid.points.size(); ++k)
    {
        nodeTags.push_back(k + 1);
        coordinates.insert(coordinates.end(), solid.points[k].begin(), solid.points[k].end());
    }
    std::vector<std::vector<std::size_t>> corners(static_cast<std::size_t>(count));
    for (std::size_t t = 0; t < patch.size(); ++t)
        for (const int corner : solid.triangles[t])
            corners[static_cast<std::size_t>(patch[t])].push_back(static_cast<std::size_t>(corner) + 1);

    constexpr int    TRIANGLE = 2;
    std::vector<int> tags;
    for (int k = 0; k < count; ++k)
        tags.push_back(gmsh::model::addDiscreteEntity(2));
    // All nodes go to the first surface; reclassifyNodes hands each to the one that uses it.
    gmsh::model::mesh::addNodes(2, tags.front(), nodeTags, coordinates);
    for (std::size_t k = 0; k < tags.size(); ++k)
        gmsh::model::mesh::addElementsByType(tags[k], TRIANGLE, {}, corners[k]);
    gmsh::model::mesh::reclassifyNodes();
    gmsh::model::mesh::createTopology();
    gmsh::model::mesh::createGeometry();
    return tags;
}

int solidCells(const SolidSurface& solid, const std::vector<int>& skin, double coarse,
               double refinement)
{
    namespace field = gmsh::model::mesh::field;
    const auto   [low, high] = solid.bounds();
    const double extent      = (high - low).maxCoeff();
    const int    distance    = field::add("Distance");
    field::setNumbers(distance, "SurfacesList", std::vector<double>(skin.begin(), skin.end()));
    field::setNumber(distance, "Sampling", 40);
    const int threshold = field::add("Threshold");
    field::setNumber(threshold, "InField", distance);
    field::setNumber(threshold, "SizeMin", coarse / refinement);
    field::setNumber(threshold, "SizeMax", coarse);
    field::setNumber(threshold, "DistMin", 0.1 * extent);
    field::setNumber(threshold, "DistMax", std::max(1.5 * extent, 0.1 * extent + 4.0 * coarse));
    return threshold;
}
#endif
