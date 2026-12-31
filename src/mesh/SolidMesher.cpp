#include "mesh/SolidMesher.hpp"

#include "mesh/GmshSession.hpp"
#include "mesh/RectangleMesher.hpp"
#include "mesh/SolidSkin.hpp"
#include "mesh/WallLayers.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <map>
#include <numbers>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{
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
    const double refinement = solidRefinement(config);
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

        gmsh::model::mesh::field::setAsBackgroundMesh(solidCells(solid, skin, coarse, refinement));
        gmsh::option::setNumber("Mesh.MeshSizeExtendFromBoundary", 0);
        gmsh::option::setNumber("Mesh.MeshSizeFromPoints", 0);
        gmsh::option::setNumber("Mesh.Algorithm", 6);    // frontal Delaunay
        gmsh::option::setNumber("Mesh.Algorithm3D", 1);  // Delaunay
        gmsh::option::setNumber("Mesh.Optimize", 1);
        gmsh::model::mesh::generate(3);
        const VolumeMesh cells = copyVolume(fluid, faces);
        const double     first = wallCell(config);
        const auto [low, high] = solid.bounds();
        if (!(first > 0.0))
            return repairFlatCells(cells, "shape");
        return addWallLayers(cells, {"shape"},
                             {first, WALL_GROWTH, coarse / refinement, SOLID_LAYER_SHARE * (high - low).minCoeff()});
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
