#include "solver/WallForces.hpp"

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <stdexcept>

Eigen::Vector2d WallForce::total() const { return pressure + viscous; }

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

void writeWallForces(const std::filesystem::path& path, std::span<const WallForce> forces)
{
    std::ofstream out(path);
    out << "wall,pressure_x,pressure_y,viscous_x,viscous_y,total_x,total_y\n"
        << std::scientific << std::setprecision(8);
    const auto row = [&out](const WallForce& f) {
        const Eigen::Vector2d total = f.total();
        out << f.wall << ',' << f.pressure.x() << ',' << f.pressure.y() << ',' << f.viscous.x()
            << ',' << f.viscous.y() << ',' << total.x() << ',' << total.y() << '\n';
    };
    for (const WallForce& f : forces)
        row(f);
    row(sumWallForces(forces));
    out.close();
    if (!out)
        throw std::runtime_error("Cannot write '" + path.string() + "'");
}
