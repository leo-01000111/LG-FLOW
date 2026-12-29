#include "mesh/FineRegion.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <string>

template <int Dim>
double FineRegionIn<Dim>::distance(const Vector& point) const
{
    const Vector from = point - centre;
    if (round)
        return std::max(0.0, from.norm() - half[0]);
    return (from.cwiseAbs() - half).cwiseMax(0.0).norm();
}

template <int Dim>
std::vector<FineRegionIn<Dim>>
FineRegionIn<Dim>::read(const Config& config, const Eigen::AlignedBox<double, Dim>& domain,
                        double coarse)
{
    constexpr std::array<const char*, 3> PLACE{"x", "y", "z"}, SIZE{"width", "height", "depth"};
    const std::string         ball   = Dim == 2 ? "circle" : "sphere";
    const Vector              middle = domain.center(), size = domain.sizes();
    std::vector<FineRegionIn> regions;
    for (int k = 1; k <= MAX_COUNT; ++k)
    {
        const std::string prefix = "mesh.region." + std::to_string(k) + ".";
        const std::string shape  = config.get<std::string>(prefix + "shape", std::string("none"));
        if (shape == "none")
            continue;
        if (shape != "box" && shape != ball)
            throw std::invalid_argument("FineRegion: " + prefix + "shape must be box, " + ball
                                        + " or none");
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
        FineRegionIn region;
        region.round = shape == ball;
        for (int i = 0; i < Dim; ++i)
            region.centre[i] = number(PLACE[static_cast<std::size_t>(i)], middle[i]);
        if (region.round)
            region.half.setConstant(positive("radius", 0.25 * size.minCoeff()));
        else
            for (int i = 0; i < Dim; ++i)
                region.half[i] = 0.5 * positive(SIZE[static_cast<std::size_t>(i)], 0.5 * size[i]);
        region.cell = positive("cell", 0.5 * coarse);
        regions.push_back(region);
    }
    return regions;
}

template struct FineRegionIn<2>;
template struct FineRegionIn<3>;
