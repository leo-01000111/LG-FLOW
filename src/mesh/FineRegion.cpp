#include "mesh/FineRegion.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

double FineRegion::distance(const Eigen::Vector2d& point) const
{
    const Eigen::Vector2d from = point - centre;
    if (round)
        return std::max(0.0, from.norm() - half.x());
    return (from.cwiseAbs() - half).cwiseMax(0.0).norm();
}

std::vector<FineRegion> FineRegion::read(const Config& config, const Eigen::AlignedBox2d& domain,
                                         double coarse)
{
    const Eigen::Vector2d   middle = domain.center(), size = domain.sizes();
    std::vector<FineRegion> regions;
    for (int k = 1; k <= MAX_COUNT; ++k)
    {
        const std::string prefix = "mesh.region." + std::to_string(k) + ".";
        const std::string shape  = config.get<std::string>(prefix + "shape", std::string("none"));
        if (shape == "none")
            continue;
        if (shape != "box" && shape != "circle")
            throw std::invalid_argument("FineRegion: " + prefix + "shape must be box, circle or none");
        const auto number = [&](const char* name, double fallback) {
            const double value = config.get<double>(prefix + name, fallback);
            if (!std::isfinite(value))
                throw std::invalid_argument("FineRegion: " + prefix + name + " must be finite");
            return value;
        };
        const auto positive = [&](const char* name, double fallback) {
            const double value = number(name, fallback);
            if (!(value > 0.0))
                throw std::invalid_argument("FineRegion: " + prefix + name + " must be > 0");
            return value;
        };
        FineRegion region;
        region.round  = shape == "circle";
        region.centre = {number("x", middle.x()), number("y", middle.y())};
        if (region.round)
            region.half.setConstant(positive("radius", 0.25 * size.minCoeff()));
        else
            region.half = {0.5 * positive("width", 0.5 * size.x()),
                           0.5 * positive("height", 0.5 * size.y())};
        region.cell = positive("cell", 0.5 * coarse);
        regions.push_back(region);
    }
    return regions;
}
