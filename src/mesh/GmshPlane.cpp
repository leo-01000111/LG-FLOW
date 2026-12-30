#include "mesh/GmshPlane.hpp"

#ifdef LGFLOW_HAS_GMSH
#include <gmsh.h>

#include <algorithm>
#include <stdexcept>
#include <unordered_map>

UnstructuredMesh copyPlaneMesh(const std::vector<int>&                         surfaces,
                               const std::vector<std::pair<int, std::string>>& curvePatches,
                               const std::set<std::string>&                    sheets,
                               const std::map<std::string, Eigen::Vector2d>&   passages)
{
    UnstructuredMesh                        mesh;
    std::vector<std::size_t>                tags;
    std::vector<double>                     coordinates, unused;
    std::unordered_map<std::size_t, NodeId> nodeOf;

    std::vector<int>                      types;
    std::vector<std::vector<std::size_t>> elements, nodes;
    for (const int surface : surfaces)
    {
        gmsh::model::mesh::getNodes(tags, coordinates, unused, 2, surface, true);
        for (std::size_t k = 0; k < tags.size(); ++k)
            if (!nodeOf.contains(tags[k]))  // corners are listed once per curve
                nodeOf[tags[k]] =
                    mesh.addNode({Eigen::Vector2d(coordinates[3 * k], coordinates[3 * k + 1])});

        gmsh::model::mesh::getElements(types, elements, nodes, 2, surface);
        for (std::size_t t = 0; t < types.size(); ++t)
        {
            constexpr int TRIANGLE = 2, QUADRILATERAL = 3;
            if (types[t] != TRIANGLE && types[t] != QUADRILATERAL)
                throw std::runtime_error("Gmsh returned an unexpected element");
            const std::size_t   count = types[t] == TRIANGLE ? 3 : 4;
            std::vector<NodeId> corners;
            for (std::size_t k = 0; k + count <= nodes[t].size(); k += count)
            {
                // The innermost quadrilaterals of a fan have the same corner twice.
                corners.clear();
                for (std::size_t n = 0; n < count; ++n)
                    if (const std::size_t tag = nodes[t][k + n]; !nodeOf.contains(tag))
                    {
                        // On a curve in the surface, which is not part of its boundary.
                        int dimension = 0, entity = 0;
                        gmsh::model::mesh::getNode(tag, coordinates, unused, dimension, entity);
                        nodeOf[tag] = mesh.addNode({Eigen::Vector2d(coordinates[0], coordinates[1])});
                    }
                for (std::size_t n = 0; n < count; ++n)
                    if (nodes[t][k + n] != nodes[t][k + (n + 1) % count])
                        corners.push_back(nodeOf.at(nodes[t][k + n]));
                mesh.addCell(corners);
            }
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
    std::set<int>                  walls;
    std::map<int, Eigen::Vector2d> open;
    for (const std::string& name : sheets)
        walls.insert(mesh.addPatch(name));
    for (const auto& [name, across] : passages)
        open[mesh.addPatch(name)] = across;
    mesh.buildConnectivity(edges, walls, open);
    return mesh;
}
#endif
