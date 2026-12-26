#include "mesh/SolidMesher.hpp"

#include "mesh/GmshSession.hpp"
#include "mesh/RectangleMesher.hpp"
#include "mesh/WallLayers.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <map>
#include <numbers>
#include <numeric>
#include <queue>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{
constexpr double DEFAULT_REFINEMENT = 4.0;
constexpr double EDGE_GAP           = 1e-3;  ///< Least distance to a side, over the domain size.
constexpr double DEGREES            = std::numbers::pi / 180.0;

double positive(const Config& config, const std::string& key, double fallback)
{
    const double value = config.get<double>(key, fallback);
    if (!(value > 0.0) || !std::isfinite(value))
        throw std::invalid_argument("SolidMesher: " + key + " must be > 0");
    return value;
}

#ifdef LGFLOW_HAS_GMSH
constexpr double SHARP_EDGE = 40.0 * DEGREES;  ///< Faces that meet at more than this stay apart.
constexpr double LAYER_SHARE = 0.25;  ///< Thickness of all thin cells over the smallest side.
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

/// Hands the triangles to Gmsh, which can then mesh them anew with cells of any size.
/// @return The tags of the surfaces.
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

VolumeMesh copyVolume(int volume, const std::vector<std::pair<int, std::string>>& faces)
{
    VolumeMesh                              mesh;
    std::unordered_map<std::size_t, NodeId> nodeOf;
    std::vector<std::size_t>                tags, elements, nodes;
    std::vector<double>                     coordinates, unused;
    gmsh::model::mesh::getNodes(tags, coordinates, unused, 3, volume, true);
    for (std::size_t k = 0; k < tags.size(); ++k)
        if (!nodeOf.contains(tags[k]))
            nodeOf[tags[k]] = mesh.addNode(
                {coordinates[3 * k], coordinates[3 * k + 1], coordinates[3 * k + 2]});

    constexpr int TRIANGLE = 2, TETRAHEDRON = 4;
    gmsh::model::mesh::getElementsByType(TETRAHEDRON, elements, nodes, volume);
    if (elements.empty())
        throw std::runtime_error("no cells were made");
    for (std::size_t k = 0; k + 3 < nodes.size(); k += 4)
        mesh.addCell(std::vector{nodeOf.at(nodes[k]), nodeOf.at(nodes[k + 1]),
                                 nodeOf.at(nodes[k + 2]), nodeOf.at(nodes[k + 3])});

    std::map<VolumeMesh::FaceKey, int> patches;
    for (const auto& [face, name] : faces)
    {
        const int patch = mesh.addPatch(name);
        gmsh::model::mesh::getElementsByType(TRIANGLE, elements, nodes, face);
        for (std::size_t k = 0; k + 2 < nodes.size(); k += 3)
            patches[VolumeMesh::keyOf(std::vector{nodeOf.at(nodes[k]), nodeOf.at(nodes[k + 1]),
                                                  nodeOf.at(nodes[k + 2])})] = patch;
    }
    mesh.buildConnectivity(patches);
    return mesh;
}
#endif
}  // namespace

SolidSurface SolidMesher::surface(const Config& config)
{
    if (config.get<std::string>("shape.type", std::string("none")) != "stl")
        throw std::invalid_argument("SolidMesher: in 3D shape.type must be none or stl");
    const std::string file = config.get<std::string>("shape.file", std::string());
    if (file.empty())
        throw std::invalid_argument("SolidMesher: shape.file is missing");
    SolidSurface solid = readStl(file);

    const Eigen::Vector3d size(positive(config, "mesh.Lx", 1.0), positive(config, "mesh.Ly", 1.0),
                               positive(config, "mesh.Lz", 1.0));
    const Eigen::Vector3d place(config.get<double>("shape.x", 0.5 * size.x()),
                                config.get<double>("shape.y", 0.5 * size.y()),
                                config.get<double>("shape.z", 0.5 * size.z()));
    const auto turned = [&](const char* key, const Eigen::Vector3d& axis) {
        return Eigen::AngleAxisd(config.get<double>(key, 0.0) * DEGREES, axis);
    };
    const Eigen::Matrix3d turn = (turned("shape.angle", Eigen::Vector3d::UnitZ())
                                  * turned("shape.angle_y", Eigen::Vector3d::UnitY())
                                  * turned("shape.angle_x", Eigen::Vector3d::UnitX()))
                                     .toRotationMatrix();
    // About the middle of the box around it, before and after turning.
    const double scale  = positive(config, "shape.scale", 1.0);
    const auto   before = solid.bounds();
    const Eigen::Vector3d middle = 0.5 * (before[0] + before[1]);
    for (Eigen::Vector3d& p : solid.points)
        p = turn * (scale * (p - middle));
    const auto            after = solid.bounds();
    const Eigen::Vector3d shift = place - 0.5 * (after[0] + after[1]);
    for (Eigen::Vector3d& p : solid.points)
        p += shift;

    const double gap         = EDGE_GAP * size.minCoeff();
    const auto   [low, high] = solid.bounds();
    if ((low.array() < gap).any() || (high.array() > size.array() - gap).any())
        throw std::invalid_argument(
            "SolidMesher: the solid must lie inside the domain without touching its sides");
    return solid;
}

VolumeMesh SolidMesher::mesh(const Config& config)
{
    const SolidSurface solid = surface(config);
#ifdef LGFLOW_HAS_GMSH
    const double lx = config.get<double>("mesh.Lx", 1.0);
    const double ly = config.get<double>("mesh.Ly", 1.0);
    const double lz = config.get<double>("mesh.Lz", 1.0);
    const int    nx = config.get<int>("mesh.Nx", 16);
    const int    ny = config.get<int>("mesh.Ny", 16);
    const int    nz = config.get<int>("mesh.Nz", 16);
    if (nx < 1 || ny < 1 || nz < 1)
        throw std::invalid_argument("SolidMesher: mesh.Nx, mesh.Ny and mesh.Nz must be > 0");
    const double refinement = config.get<double>("shape.refinement", DEFAULT_REFINEMENT);
    if (!(refinement >= 1.0))
        throw std::invalid_argument("SolidMesher: shape.refinement must be 1 or more");
    const double coarse = std::min({lx / nx, ly / ny, lz / nz});

    try
    {
        const GmshSession      session;
        const std::vector<int> skin = addSolid(solid);

        namespace geo = gmsh::model::geo;
        std::array<int, 8> p{};
        for (std::size_t k = 0; k < 8; ++k)
            p[k] = geo::addPoint((k & 1) != 0 ? lx : 0.0, (k & 2) != 0 ? ly : 0.0,
                                 (k & 4) != 0 ? lz : 0.0);
        std::map<std::pair<std::size_t, std::size_t>, int> lines;
        const auto line = [&](std::size_t a, std::size_t b) {
            if (const auto known = lines.find({b, a}); known != lines.end())
                return -known->second;
            const auto [made, isNew] = lines.try_emplace({a, b}, 0);
            if (isNew)
                made->second = geo::addLine(p[a], p[b]);
            return made->second;
        };
        std::vector<std::pair<int, std::string>> faces;
        std::vector<int>                         box;
        const auto side = [&](const char* name, std::array<std::size_t, 4> c) {
            const int loop = geo::addCurveLoop(
                {line(c[0], c[1]), line(c[1], c[2]), line(c[2], c[3]), line(c[3], c[0])});
            box.push_back(geo::addPlaneSurface({loop}));
            faces.emplace_back(box.back(), name);
        };
        side("left", {0, 4, 6, 2});
        side("right", {1, 3, 7, 5});
        side("bottom", {0, 1, 5, 4});
        side("top", {2, 6, 7, 3});
        side("back", {0, 2, 3, 1});
        side("front", {4, 5, 7, 6});
        for (const int face : skin)
            faces.emplace_back(face, "shape");
        const int fluid =
            geo::addVolume({geo::addSurfaceLoop(box), geo::addSurfaceLoop(skin)});
        geo::synchronize();

        // Cell size from the distance to the solid: small on it, `coarse` far away.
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
        field::setAsBackgroundMesh(threshold);
        gmsh::option::setNumber("Mesh.MeshSizeExtendFromBoundary", 0);
        gmsh::option::setNumber("Mesh.MeshSizeFromPoints", 0);
        gmsh::option::setNumber("Mesh.Algorithm", 6);    // frontal Delaunay
        gmsh::option::setNumber("Mesh.Algorithm3D", 1);  // Delaunay
        gmsh::option::setNumber("Mesh.Optimize", 1);
        gmsh::model::mesh::generate(3);
        const VolumeMesh cells = copyVolume(fluid, faces);
        const double     first = wallCell(config);
        if (!(first > 0.0))
            return repairFlatCells(cells, "shape");
        return addWallLayers(cells, "shape",
                             {first, WALL_GROWTH, coarse / refinement, LAYER_SHARE * (high - low).minCoeff()});
    }
    catch (const std::exception& e)
    {
        throw std::runtime_error(std::string("SolidMesher: Gmsh could not mesh the domain: ")
                                 + e.what());
    }
#else
    throw std::runtime_error("SolidMesher: this build has no mesh generator; install Gmsh and "
                             "build again to run cases with a shape");
#endif
}
