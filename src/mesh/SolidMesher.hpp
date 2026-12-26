#pragma once

#include "mesh/SolidSurface.hpp"
#include "mesh/VolumeMesh.hpp"
#include "utils/Config.hpp"

/**
 * @brief Meshes a box with a solid in it, for 3D cases with a `shape.type`.
 *
 * Tetrahedra from Gmsh fill the box `mesh.Lx` x `mesh.Ly` x `mesh.Lz` around the solid. The
 * patches are those of a box, and `shape`. Cells have the size of the grid `mesh.Nx`, `mesh.Ny`,
 * `mesh.Nz` far away and are `shape.refinement` times smaller at the solid.
 */
class SolidMesher
{
public:
    /**
     * @brief The solid of a case where it stands in the domain [m].
     *
     * Reads `shape.file` (`shape.type = stl`), multiplies it by `shape.scale`, turns it by
     * `shape.angle_x`, `shape.angle_y` and `shape.angle` (about z) in this order, and puts the
     * middle of the box around it at `shape.x`, `shape.y`, `shape.z`, by default the middle of
     * the domain. STL files often have their origin somewhere arbitrary.
     *
     * @throws std::invalid_argument for bad settings, an unusable file, or a solid that touches
     *         the sides of the domain.
     */
    [[nodiscard]] static SolidSurface surface(const Config& config);

    /**
     * @brief The mesh of the fluid.
     * @throws std::invalid_argument as surface(). @throws std::runtime_error when Gmsh fails or
     *         is not part of this build.
     */
    [[nodiscard]] static VolumeMesh mesh(const Config& config);
};
