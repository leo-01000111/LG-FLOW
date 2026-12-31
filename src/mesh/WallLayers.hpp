#pragma once

#include "mesh/VolumeMesh.hpp"

#include <set>
#include <string>

/** @brief Thickness of thin cells along a wall [m]. */
struct LayerSizes
{
    double first;      ///< Of the cells on the wall.
    double growth;     ///< Of each layer over the one below, > 1.
    double last;       ///< Layers are added until they have this thickness...
    double thickness;  ///< ...or all of them together this one.
};

/**
 * @brief Gives the flat cells of a mesh of tetrahedra a better shape.
 *
 * Interpolation goes wrong in flat cells, which then show speeds that are not there. Those that lie
 * on the wall with two faces are left out, which moves the wall by their thickness. Around the
 * others the nodes inside the fluid move to where the worst cell gets its best shape (Freitag &
 * Ollivier-Gooch 1997, Int. J. Numer. Meth. Eng. 40, 3979-4002).
 *
 * @param mesh  Tetrahedra.
 * @param patch The wall.
 * @return The new mesh with the same patches.
 * @throws std::invalid_argument for other cells.
 */
[[nodiscard]] VolumeMesh repairFlatCells(const VolumeMesh& mesh, const std::string& patch);

/**
 * @brief Puts layers of thin prisms between walls and the cells of a mesh of tetrahedra.
 *
 * The nodes on the walls move into the fluid along the direction that all triangles around them
 * face, and the nodes behind them make way: the displacement is smoothed over the mesh by a
 * discrete Laplace equation with stiff short edges (Löhner & Yang 1996, Comm. Numer. Meth. Eng.
 * 12, 599-608). Prisms then fill the gap. Where cells would turn inside out or become flat, such
 * as in a narrow gap or at a tip, the layers there grow more slowly, and the first keeps its
 * thickness as long as there is room.
 *
 * Walls may be without thickness, and meet each other. At a free edge the layers go around it. Where a
 * wall touches a flat side or a fan, the nodes move along that.
 *
 * Flat cells are repaired first, because they would turn over at the first touch. Those that lie on
 * one wall with two faces are left out, which moves the wall by their thickness.
 *
 * @param mesh  Tetrahedra. @param walls Patches that get layers.
 * @param sizes All > 0.
 * @return The new mesh with the same patches.
 * @throws std::invalid_argument when a patch has no faces.
 * @throws std::runtime_error when no thickness gives valid cells.
 */
[[nodiscard]] VolumeMesh addWallLayers(const VolumeMesh& mesh, const std::set<std::string>& walls,
                                       const LayerSizes& sizes);
