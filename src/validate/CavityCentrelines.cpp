#include "validate/CavityCentrelines.hpp"

#include "core/Mesh.hpp"

#include <algorithm>
#include <cmath>
#include <istream>
#include <sstream>
#include <stdexcept>

namespace
{
/// Linear interpolation in a profile with ascending coord.
double valueAt(const std::vector<CentrelinePoint>& profile, double coord)
{
    const auto upper = std::upper_bound(
        profile.begin() + 1, profile.end() - 1, coord,
        [](double c, const CentrelinePoint& p) { return c < p.coord; });
    const CentrelinePoint& b = *upper;
    const CentrelinePoint& a = *(upper - 1);
    const double t = std::clamp((coord - a.coord) / (b.coord - a.coord), 0.0, 1.0);
    return a.value + t * (b.value - a.value);
}
}  // namespace

CavityCentrelines sampleCavityCentrelines(const Field<Eigen::Vector2d>& velocity, double lidSpeed)
{
    const Mesh& mesh = velocity.mesh();
    const int   nx   = mesh.Nx();
    const int   ny   = mesh.Ny();

    // The two cells around the middle; the same cell twice for an odd count.
    const int iLow  = (nx - 1) / 2;
    const int iHigh = nx / 2;
    const int jLow  = (ny - 1) / 2;
    const int jHigh = ny / 2;

    CavityCentrelines lines;
    lines.u.reserve(static_cast<std::size_t>(ny + 2));
    lines.u.push_back({0.0, 0.0});
    for (int j = 0; j < ny; ++j)
        lines.u.push_back({(j + 0.5) / ny,
                           0.5 * (velocity(iLow, j).x() + velocity(iHigh, j).x())});
    lines.u.push_back({1.0, lidSpeed});

    lines.v.reserve(static_cast<std::size_t>(nx + 2));
    lines.v.push_back({0.0, 0.0});
    for (int i = 0; i < nx; ++i)
        lines.v.push_back({(i + 0.5) / nx,
                           0.5 * (velocity(i, jLow).y() + velocity(i, jHigh).y())});
    lines.v.push_back({1.0, 0.0});
    return lines;
}

std::vector<CavityReferencePoint> readCavityReference(std::istream& in)
{
    std::vector<CavityReferencePoint> points;
    std::string                       line;
    while (std::getline(in, line))
    {
        std::istringstream   row(line);
        CavityReferencePoint p;
        char                 comma{};
        // Comment and header lines do not parse as a data row.
        if (std::getline(row, p.axis, ',') && row >> p.coord >> comma >> p.value)
            points.push_back(p);
    }
    return points;
}

CentrelineError centrelineError(const std::vector<CentrelinePoint>&      profile,
                                const std::vector<CavityReferencePoint>& reference,
                                const std::string&                       axis)
{
    if (profile.size() < 2)
        throw std::invalid_argument("centrelineError: the profile needs at least two points");

    CentrelineError error;
    double          sum = 0.0;
    for (const CavityReferencePoint& ref : reference)
    {
        if (ref.axis != axis)
            continue;
        const double e = std::abs(valueAt(profile, ref.coord) - ref.value);
        sum += e * e;
        error.linf = std::max(error.linf, e);
        ++error.n;
    }
    if (error.n > 0)
        error.l2 = std::sqrt(sum / error.n);
    return error;
}
