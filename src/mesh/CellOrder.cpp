#include "mesh/CellOrder.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <utility>
#include <vector>

namespace
{
using Place = std::array<std::uint32_t, 3>;

constexpr int BITS = 20;  ///< Per direction, so that three of them fit in one number.

/// How far along the Hilbert curve a place is. @param x Coordinates from 0 to 2^BITS - 1.
std::uint64_t alongCurve(Place x)
{
    // Skilling (2004), AxestoTranspose.
    constexpr std::uint32_t TOP = 1u << (BITS - 1);
    for (std::uint32_t q = TOP; q > 1; q >>= 1)
        for (std::size_t i = 0; i < 3; ++i)
        {
            const std::uint32_t low = q - 1;
            if (x[i] & q)
                x[0] ^= low;
            else
            {
                const std::uint32_t swapped = (x[0] ^ x[i]) & low;
                x[0] ^= swapped;
                x[i] ^= swapped;
            }
        }
    for (std::size_t i = 1; i < 3; ++i)
        x[i] ^= x[i - 1];
    std::uint32_t turn = 0;
    for (std::uint32_t q = TOP; q > 1; q >>= 1)
        if (x[2] & q)
            turn ^= q - 1;
    std::uint64_t result = 0;
    for (int bit = BITS; bit-- > 0;)
        for (std::size_t i = 0; i < 3; ++i)
            result = result << 1 | ((x[i] ^ turn) >> bit & 1u);
    return result;
}
}  // namespace

VolumeMesh inSpatialOrder(const VolumeMesh& mesh)
{
    if (mesh.numCells() == 0)
        return mesh;
    Eigen::Vector3d low = mesh.cell(CellId{0}).centre, high = low;
    for (int c = 0; c < mesh.numCells(); ++c)
    {
        low  = low.cwiseMin(mesh.cell(CellId{c}).centre);
        high = high.cwiseMax(mesh.cell(CellId{c}).centre);
    }
    const double                               size = (high - low).maxCoeff();
    std::vector<std::pair<std::uint64_t, int>> order;
    order.reserve(static_cast<std::size_t>(mesh.numCells()));
    for (int c = 0; c < mesh.numCells(); ++c)
    {
        Place x{};
        for (int i = 0; i < 3; ++i)
            if (size > 0.0)
                x[static_cast<std::size_t>(i)] = static_cast<std::uint32_t>(
                    (mesh.cell(CellId{c}).centre[i] - low[i]) / size * ((1 << BITS) - 1));
        order.emplace_back(alongCurve(x), c);
    }
    std::ranges::sort(order);

    VolumeMesh result;
    for (int n = 0; n < mesh.numNodes(); ++n)
        result.addNode(mesh.position(NodeId{n}));
    for (const auto& [place, c] : order)
        result.addCell(mesh.cell(CellId{c}).nodes);
    std::map<int, Eigen::Vector3d> passages;
    for (int p = 0; p < mesh.numPatches(); ++p)
    {
        (void)result.addPatch(mesh.patchName(p));
        if (const auto across = mesh.passage(p))
            passages[p] = *across;
    }
    std::map<VolumeMesh::FaceKey, int> patches;
    for (int f = 0; f < mesh.numFaces(); ++f)
        if (const VolumeFace& face = mesh.face(FaceId{f}); face.patchId >= 0)
            patches[VolumeMesh::keyOf(face.nodes)] = face.patchId;
    result.buildConnectivity(patches, {}, passages);
    return result;
}
