#include "mesh/ShapeMesher.hpp"

#include "mesh/GmshSession.hpp"
#include "mesh/RectangleMesher.hpp"

#ifdef LGFLOW_HAS_GMSH
#include <gmsh.h>
#endif

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <fstream>
#include <mutex>
#include <numbers>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>

namespace
{
constexpr int    CIRCLE_POINTS      = 96;   ///< Polygon that stands for a circle.
constexpr double DEFAULT_REFINEMENT = 4.0;
/// Outward corners that turn by more than this get a fan of thin cells.
constexpr double SHARP_TURN   = std::numbers::pi / 6.0;
constexpr int    FAN_ELEMENTS = 10;
/// Smallest distance to the edges of the domain, relative to its shorter side.
constexpr double EDGE_GAP = 1e-3;
constexpr double SMALLEST_ANGLE = 1e-9;  ///< [degrees]

using Points = std::vector<Eigen::Vector2d>;

std::string shapeType(const Config& config)
{
    std::string type = config.get<std::string>("shape.type", std::string("none"));
    std::transform(type.begin(), type.end(), type.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return type;
}

double positive(const Config& config, const std::string& key, double fallback)
{
    const double value = config.get<double>(key, fallback);
    if (!(value > 0.0) || !std::isfinite(value))
        throw std::invalid_argument("ShapeMesher: " + key + " must be > 0");
    return value;
}

Points readOutline(const std::string& path)
{
    std::ifstream in(path);
    if (!in)
        throw std::invalid_argument("ShapeMesher: cannot open shape.file '" + path + "'");
    Points      points;
    std::string line;
    while (std::getline(in, line))
    {
        line = line.substr(0, line.find('#'));
        std::replace(line.begin(), line.end(), ',', ' ');
        std::istringstream fields(line);
        double             x = 0.0, y = 0.0;
        if (fields >> x >> y)  // headers and empty lines have no two numbers
            if (points.empty() || (points.back() - Eigen::Vector2d(x, y)).norm() > 0.0)
                points.emplace_back(x, y);
    }
    if (points.size() > 1 && (points.front() - points.back()).norm() <= 0.0)
        points.pop_back();
    if (points.size() < 3)
        throw std::invalid_argument("ShapeMesher: shape.file '" + path
                                    + "' has fewer than 3 points");
    return points;
}

double cross(const Eigen::Vector2d& a, const Eigen::Vector2d& b)
{
    return a.x() * b.y() - a.y() * b.x();
}

double signedArea(const Points& points)
{
    double sum = 0.0;
    for (std::size_t k = 0; k < points.size(); ++k)
        sum += 0.5 * cross(points[k], points[(k + 1) % points.size()]);
    return sum;
}

bool crossesItself(const Points& p)
{
    const std::size_t n = p.size();
    const auto side = [](const Eigen::Vector2d& a, const Eigen::Vector2d& b,
                         const Eigen::Vector2d& c) { return cross(b - a, c - a); };
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t j = i + 2; j < n; ++j)
        {
            if (i == 0 && j == n - 1)
                continue;  // neighbours through the end of the list
            const Eigen::Vector2d &a = p[i], &b = p[i + 1], &c = p[j], &d = p[(j + 1) % n];
            if (side(a, b, c) * side(a, b, d) <= 0.0 && side(c, d, a) * side(c, d, b) <= 0.0)
                return true;
        }
    return false;
}

#ifdef LGFLOW_HAS_GMSH
UnstructuredMesh copyMesh(int surface,
                          const std::vector<std::pair<int, std::string>>& curvePatches)
{
    UnstructuredMesh                        mesh;
    std::vector<std::size_t>                tags;
    std::vector<double>                     coordinates, unused;
    std::unordered_map<std::size_t, NodeId> nodeOf;

    std::vector<int>                      types;
    std::vector<std::vector<std::size_t>> elements, nodes;
    gmsh::model::mesh::getNodes(tags, coordinates, unused, 2, surface, true);
    for (std::size_t k = 0; k < tags.size(); ++k)
        if (!nodeOf.contains(tags[k]))  // corners are listed once per curve
            nodeOf[tags[k]] = mesh.addNode({Eigen::Vector2d(coordinates[3 * k], coordinates[3 * k + 1])});

    gmsh::model::mesh::getElements(types, elements, nodes, 2, surface);
    for (std::size_t t = 0; t < types.size(); ++t)
    {
        constexpr int TRIANGLE = 2, QUADRILATERAL = 3;
        if (types[t] != TRIANGLE && types[t] != QUADRILATERAL)
            throw std::runtime_error("ShapeMesher: Gmsh returned an unexpected element");
        const std::size_t   count = types[t] == TRIANGLE ? 3 : 4;
        std::vector<NodeId> corners;
        for (std::size_t k = 0; k + count <= nodes[t].size(); k += count)
        {
            // The innermost quadrilaterals of a fan have the same corner twice.
            corners.clear();
            for (std::size_t n = 0; n < count; ++n)
                if (nodes[t][k + n] != nodes[t][k + (n + 1) % count])
                    corners.push_back(nodeOf.at(nodes[t][k + n]));
            mesh.addCell(corners);
        }
    }

    std::unordered_map<std::pair<int, int>, int, PairHash> edges;
    for (const auto& [curve, patch] : curvePatches)
    {
        const int id = mesh.addPatch(patch);
        gmsh::model::mesh::getElements(types, elements, nodes, 1, curve);
        for (const std::vector<std::size_t>& ends : nodes)
            for (std::size_t k = 0; k + 1 < ends.size(); k += 2)
            {
                const int a = toInt(nodeOf.at(ends[k]));
                const int b = toInt(nodeOf.at(ends[k + 1]));
                edges[{std::min(a, b), std::max(a, b)}] = id;
            }
    }
    mesh.buildConnectivity(edges);
    return mesh;
}
#endif
}  // namespace

bool ShapeMesher::hasShape(const Config& config)
{
    const std::string type = shapeType(config);
    return !type.empty() && type != "none";
}

bool ShapeMesher::isAvailable()
{
#ifdef LGFLOW_HAS_GMSH
    return true;
#else
    return false;
#endif
}

bool ShapeMesher::touchesEdge(const Config& config)
{
    if (shapeType(config) != "rectangle"
        || std::abs(config.get<double>("shape.angle", 0.0)) > SMALLEST_ANGLE)
        return false;
    const double lx  = config.get<double>("mesh.Lx", 1.0);
    const double ly  = config.get<double>("mesh.Ly", 1.0);
    const double gap = EDGE_GAP * std::min(lx, ly);
    const auto   reaches = [&](const char* place, const char* size, double length) {
        const double centre = config.get<double>(place, 0.5 * length);
        const double half   = 0.5 * config.get<double>(size, 0.2);
        return centre - half <= gap || centre + half >= length - gap;
    };
    return reaches("shape.x", "shape.width", lx) || reaches("shape.y", "shape.height", ly);
}

std::vector<Eigen::Vector2d> ShapeMesher::outline(const Config& config)
{
    const double lx = positive(config, "mesh.Lx", 1.0);
    const double ly = positive(config, "mesh.Ly", 1.0);
    const std::string type = shapeType(config);

    Points points;
    if (type == "circle")
    {
        const double radius = 0.5 * positive(config, "shape.width", 0.2);
        for (int k = 0; k < CIRCLE_POINTS; ++k)
        {
            const double angle = 2.0 * std::numbers::pi * k / CIRCLE_POINTS;
            points.emplace_back(radius * std::cos(angle), radius * std::sin(angle));
        }
    }
    else if (type == "rectangle")
    {
        const double a = 0.5 * positive(config, "shape.width", 0.2);
        const double b = 0.5 * positive(config, "shape.height", 0.2);
        points         = {{-a, -b}, {a, -b}, {a, b}, {-a, b}};
    }
    else if (type == "outline")
    {
        points             = readOutline(config.get<std::string>("shape.file", std::string()));
        const double scale = positive(config, "shape.scale", 1.0);
        for (Eigen::Vector2d& p : points)
            p *= scale;
        if (signedArea(points) < 0.0)
            std::reverse(points.begin(), points.end());
    }
    else
        throw std::invalid_argument(
            "ShapeMesher: shape.type must be none, circle, rectangle or outline");

    const Eigen::Vector2d centre(config.get<double>("shape.x", 0.5 * lx),
                                 config.get<double>("shape.y", 0.5 * ly));
    const Eigen::Rotation2Dd turn(config.get<double>("shape.angle", 0.0) * std::numbers::pi
                                  / 180.0);
    const double gap = EDGE_GAP * std::min(lx, ly);
    if (touchesEdge(config))
    {
        // Cut off at the edges. The mesh around it is a grid without the cells of the rectangle.
        for (Eigen::Vector2d& p : points)
            for (const auto& [axis, length] : {std::pair{0, lx}, std::pair{1, ly}})
            {
                p[axis] += centre[axis];
                p[axis] = p[axis] <= gap ? 0.0 : p[axis] >= length - gap ? length : p[axis];
            }
        const Eigen::Vector2d size = points[2] - points[0];
        if (!(size.minCoeff() > 0.0))
            throw std::invalid_argument("ShapeMesher: the shape must lie inside the domain");
        if (size.x() >= lx || size.y() >= ly)
            throw std::invalid_argument(
                "ShapeMesher: the shape must not reach from one side of the domain to the other");
        return points;
    }
    for (Eigen::Vector2d& p : points)
    {
        p = centre + turn * p;
        if (!(p.x() > gap && p.x() < lx - gap && p.y() > gap && p.y() < ly - gap))
            throw std::invalid_argument(
                "ShapeMesher: the shape must lie inside the domain without touching its edges. Only "
                "a rectangle at 0 degrees may touch them");
    }
    if (crossesItself(points))
        throw std::invalid_argument("ShapeMesher: the outline of the shape crosses itself");
    return points;
}

UnstructuredMesh ShapeMesher::mesh(const Config& config)
{
    return meshes(config, false).fluid;
}

ShapeMesher::Meshes ShapeMesher::meshes(const Config& config, bool withSolid)
{
    const Points points = outline(config);
    if (touchesEdge(config))
    {
        if (withSolid)
            throw std::invalid_argument("ShapeMesher: a shape that conducts heat must not touch "
                                        "the edges of the domain");
        return {rectangleMeshAround(config, points[0], points[2]), {}};
    }
#ifdef LGFLOW_HAS_GMSH
    const double lx         = config.get<double>("mesh.Lx", 1.0);
    const double ly         = config.get<double>("mesh.Ly", 1.0);
    const int    nx         = config.get<int>("mesh.Nx", 16);
    const int    ny         = config.get<int>("mesh.Ny", 16);
    const double refinement = config.get<double>("shape.refinement", DEFAULT_REFINEMENT);
    if (nx < 1 || ny < 1)
        throw std::invalid_argument("ShapeMesher: mesh.Nx and mesh.Ny must be > 0");
    if (!(refinement >= 1.0))
        throw std::invalid_argument("ShapeMesher: shape.refinement must be 1 or more");
    const double coarse = std::min(lx / nx, ly / ny);
    const double fine   = coarse / refinement;

    try
    {
        namespace geo = gmsh::model::geo;
        const GmshSession session;

        std::vector<std::pair<int, std::string>> patches;
        const std::array<int, 4> corners{geo::addPoint(0, 0, 0), geo::addPoint(lx, 0, 0),
                                         geo::addPoint(lx, ly, 0), geo::addPoint(0, ly, 0)};
        const std::array<const char*, 4> names{"bottom", "right", "top", "left"};
        std::vector<int>                 box;
        for (std::size_t k = 0; k < 4; ++k)
        {
            box.push_back(geo::addLine(corners[k], corners[(k + 1) % 4]));
            patches.emplace_back(box.back(), names[k]);
        }

        std::vector<int>    hole;
        std::vector<double> holeTags;
        std::vector<double> sharp;  // corners that thin wall cells go around in a fan
        if (shapeType(config) == "circle")
        {
            // True arcs, so the wall nodes lie on the circle for every cell size.
            Eigen::Vector2d centre = Eigen::Vector2d::Zero();
            for (const Eigen::Vector2d& p : points)
                centre += p / static_cast<double>(points.size());
            const int          middle = geo::addPoint(centre.x(), centre.y(), 0);
            std::array<int, 4> ends{};
            for (std::size_t k = 0; k < 4; ++k)
            {
                const Eigen::Vector2d& p = points[k * points.size() / 4];
                ends[k]                  = geo::addPoint(p.x(), p.y(), 0);
            }
            for (std::size_t k = 0; k < 4; ++k)
                hole.push_back(geo::addCircleArc(ends[k], middle, ends[(k + 1) % 4]));
        }
        else
        {
            std::vector<int> ends;
            for (const Eigen::Vector2d& p : points)
                ends.push_back(geo::addPoint(p.x(), p.y(), 0));
            for (std::size_t k = 0; k < ends.size(); ++k)
            {
                const std::size_t     n   = points.size();
                const Eigen::Vector2d in  = points[k] - points[(k + n - 1) % n];
                const Eigen::Vector2d out = points[(k + 1) % n] - points[k];
                if (std::atan2(cross(in, out), in.dot(out)) > SHARP_TURN)
                    sharp.push_back(ends[k]);
            }
            for (std::size_t k = 0; k < ends.size(); ++k)
                hole.push_back(geo::addLine(ends[k], ends[(k + 1) % ends.size()]));
        }
        for (const int curve : hole)
        {
            patches.emplace_back(curve, "shape");
            holeTags.push_back(curve);
        }
        const int loop    = geo::addCurveLoop(hole);
        const int around  = geo::addPlaneSurface({geo::addCurveLoop(box), loop});
        const int inside  = withSolid ? geo::addPlaneSurface({loop}) : 0;
        geo::synchronize();

        // Cell size from the distance to the shape: `fine` on it, `coarse` far away.
        namespace field = gmsh::model::mesh::field;
        Eigen::Vector2d low = points.front(), high = points.front();
        for (const Eigen::Vector2d& p : points)
        {
            low  = low.cwiseMin(p);
            high = high.cwiseMax(p);
        }
        const double size     = (high - low).maxCoeff();
        const int    distance = field::add("Distance");
        field::setNumbers(distance, "CurvesList", holeTags);
        field::setNumber(distance, "Sampling", 200);
        const int threshold = field::add("Threshold");
        field::setNumber(threshold, "InField", distance);
        field::setNumber(threshold, "SizeMin", fine);
        field::setNumber(threshold, "SizeMax", coarse);
        field::setNumber(threshold, "DistMin", 0.1 * size);
        field::setNumber(threshold, "DistMax", std::max(1.5 * size, 0.1 * size + 6.0 * coarse));
        field::setAsBackgroundMesh(threshold);
        if (const double first = wallCell(config); first > 0.0)
        {
            // Quadrilaterals along the walls that grow to the size of the triangles there.
            const auto addLayers = [&](const std::vector<double>& curves,
                                       const std::vector<double>& ends,
                                       const std::vector<double>& fans, double last) {
                const int layers = field::add("BoundaryLayer");
                field::setNumbers(layers, "CurvesList", curves);
                field::setNumbers(layers, "PointsList", ends);
                field::setNumbers(layers, "FanPointsList", fans);
                field::setNumbers(layers, "ExcludedSurfacesList", {static_cast<double>(inside)});
                field::setNumber(layers, "Size", first);
                field::setNumber(layers, "Ratio", WALL_GROWTH);
                field::setNumber(layers, "Quads", 1);
                // Sum of the layers from `first` to `last`.
                field::setNumber(layers, "Thickness",
                                 std::max(last - first, first) / (WALL_GROWTH - 1.0));
                field::setAsBoundaryLayer(layers);
            };
            gmsh::option::setNumber("Mesh.BoundaryLayerFanElements", FAN_ELEMENTS);
            addLayers(holeTags, {}, sharp, fine);
            for (const std::size_t k : {std::size_t{0}, std::size_t{2}})  // bottom and top
                if (isWallSide(config, names[k]))
                    addLayers({static_cast<double>(box[k])},
                              {static_cast<double>(corners[k]),
                               static_cast<double>(corners[(k + 1) % 4])}, {}, coarse);
        }
        gmsh::option::setNumber("Mesh.MeshSizeExtendFromBoundary", 0);
        gmsh::option::setNumber("Mesh.MeshSizeFromPoints", 0);
        gmsh::option::setNumber("Mesh.Algorithm", 6);  // frontal Delaunay
        gmsh::model::mesh::generate(2);
        Meshes result;
        result.fluid = copyMesh(around, patches);
        if (withSolid)
            result.solid = copyMesh(inside, {patches.begin() + 4, patches.end()});  // no box
        return result;
    }
    catch (const std::invalid_argument&)
    {
        throw;
    }
    catch (const std::exception& e)
    {
        throw std::runtime_error(std::string("ShapeMesher: Gmsh could not mesh the domain: ")
                                 + e.what());
    }
#else
    (void)withSolid;
    throw std::runtime_error("ShapeMesher: this build has no mesh generator; install Gmsh and "
                             "build again to run cases with a shape");
#endif
}
