#include "solver/WallForces.hpp"

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <stdexcept>

std::vector<WallForce>
computeWallForces(std::span<const VelocityBoundaryFace> velocityFaces,
                  std::span<const PressureBoundaryFace> pressureFaces,
                  const Field<Eigen::Vector2d>&         velocity,
                  const Field<double>&                  pressure,
                  double                                rho,
                  double                                nu)
{
    if (velocityFaces.size() != pressureFaces.size())
        throw std::invalid_argument(
            "computeWallForces: velocity and pressure face lists differ in size");

    std::vector<WallForce> forces;
    for (std::size_t k = 0; k < velocityFaces.size(); ++k)
    {
        const VelocityBoundaryFace& vf = velocityFaces[k];
        const PressureBoundaryFace& pf = pressureFaces[k];
        if (vf.face != pf.face)
            throw std::invalid_argument("computeWallForces: face lists are not in the same order");
        if (vf.wall.empty())
            continue;

        auto it = std::find_if(forces.begin(), forces.end(),
                               [&vf](const WallForce& f) { return f.wall == vf.wall; });
        if (it == forces.end())
        {
            WallForce added;
            added.wall = vf.wall;
            it         = forces.insert(forces.end(), added);
        }

        const double faceP =
            pf.kind == PressureBCKind::FIXED ? pf.value : pressure[vf.owner];
        it->pressure += faceP * vf.area * vf.normal;
        it->viscous += rho * nu * vf.area / vf.distance * (velocity[vf.owner] - vf.value);
    }
    return forces;
}

WallForce sumWallForces(std::span<const WallForce> forces)
{
    WallForce sum;
    sum.wall = "all";
    for (const WallForce& f : forces)
    {
        sum.pressure += f.pressure;
        sum.viscous += f.viscous;
    }
    return sum;
}

namespace
{
template <int Dim>
void write(const std::filesystem::path& path, std::span<const WallForceIn<Dim>> forces)
{
    std::ofstream out(path);
    out << (Dim == 2 ? "wall,pressure_x,pressure_y,viscous_x,viscous_y,total_x,total_y\n"
                     : "wall,pressure_x,pressure_y,pressure_z,viscous_x,viscous_y,viscous_z,"
                       "total_x,total_y,total_z\n")
        << std::scientific << std::setprecision(8);
    const auto row = [&out](const WallForceIn<Dim>& f) {
        out << f.wall;
        for (const auto& part : {f.pressure, f.viscous, f.total()})
            for (const double component : part)
                out << ',' << component;
        out << '\n';
    };
    WallForceIn<Dim> sum;
    sum.wall = "all";
    for (const WallForceIn<Dim>& f : forces)
    {
        row(f);
        sum.pressure += f.pressure;
        sum.viscous += f.viscous;
    }
    row(sum);
    out.close();
    if (!out)
        throw std::runtime_error("Cannot write '" + path.string() + "'");
}
}  // namespace

void writeWallForces(const std::filesystem::path& path, std::span<const WallForce> forces)
{
    write<2>(path, forces);
}

void writeWallForces(const std::filesystem::path& path, std::span<const WallForceIn<3>> forces)
{
    write<3>(path, forces);
}
