#pragma once

#include "core/VolumeSurface.hpp"
#include "mesh/VolumeMesh.hpp"
#include "solver/WallForces.hpp"

#include <array>
#include <memory>
#include <vector>

/** @brief The fields of a 3D run; the mesh is shared by all results of the run. */
struct VolumeResult
{
    std::shared_ptr<const VolumeMesh>  mesh;
    std::shared_ptr<const VolumeSurface> surface;  ///< Of the mesh.
    std::array<std::vector<double>, 3> velocity;  ///< u, v and w of the cells [m/s].
    std::vector<double>                pressure;  ///< Of the cells [Pa].
    std::vector<double>                temperature;  ///< Of the cells [K]; empty without heat.
    std::vector<double>                mach;  ///< Of the cells; empty unless the fluid is a gas.
    std::vector<double>                density;  ///< Of the cells [kg/m³]; the same.
    std::vector<double>                eddy;  ///< Eddy viscosity over ν; empty in laminar flow.
    std::vector<WallForceIn<3>>        forces;    ///< One entry per wall [N].
};
