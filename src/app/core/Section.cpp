#include "core/Section.hpp"

#include "GhiaData.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>
#include <string>

#include <QStringList>

namespace
{
constexpr double SQUARE_TOLERANCE   = 1e-9;   ///< Relative difference of lx and ly.
constexpr double CENTRE_TOLERANCE   = 1e-6;   ///< Distance from the centreline, relative.
constexpr double REYNOLDS_TOLERANCE = 0.005;  ///< Relative distance from 100 or 1000.

bool wallAtRest(const SideCondition& c)
{
    return c.type == BoundaryType::WALL && std::abs(c.u) < 1e-12 && std::abs(c.v) < 1e-12;
}

const SideCondition& side(const ReferenceCase& facts, Side s)
{
    return facts.boundaries[static_cast<std::size_t>(s)];
}

/// Rows "axis,coord,value" of one velocity component.
std::vector<ProfilePoint> ghia(std::string_view csv, char axis, double length, double speed)
{
    std::vector<ProfilePoint> points;
    std::istringstream in{std::string(csv)};
    for (std::string line; std::getline(in, line);)
    {
        if (line.size() < 2 || line[0] != axis || line[1] != ',')
            continue;
        std::istringstream row(line.substr(2));
        double coord = 0.0;
        double value = 0.0;
        char   comma = 0;
        if (row >> coord >> comma >> value)
            points.push_back({coord * length, value * speed});
    }
    return points;
}

std::optional<Reference> cavity(const ReferenceCase& facts, const SectionSpec& spec)
{
    const SideCondition& lid = side(facts, Side::TOP);
    const bool square = std::abs(facts.lx - facts.ly) <= SQUARE_TOLERANCE * facts.lx;
    if (!square || lid.type != BoundaryType::WALL || !(lid.u > 0.0) || std::abs(lid.v) > 1e-12
        || !wallAtRest(side(facts, Side::LEFT)) || !wallAtRest(side(facts, Side::RIGHT))
        || !wallAtRest(side(facts, Side::BOTTOM)) || !(facts.nu > 0.0)
        || std::abs(spec.position - 0.5 * facts.lx) > CENTRE_TOLERANCE * facts.lx)
        return std::nullopt;

    const double re = lid.u * facts.lx / facts.nu;
    std::string_view csv;
    if (std::abs(re - 100.0) <= 100.0 * REYNOLDS_TOLERANCE)
        csv = APP_GHIA_RE100_CSV;
    else if (std::abs(re - 1000.0) <= 1000.0 * REYNOLDS_TOLERANCE)
        csv = APP_GHIA_RE1000_CSV;
    else
        return std::nullopt;
    const char axis = spec.axis == SectionAxis::VERTICAL ? 'u' : 'v';
    return Reference{"Ghia 1982", true, ghia(csv, axis, facts.lx, lid.u)};
}

std::optional<Reference> poiseuille(const ReferenceCase& facts, const SectionSpec& spec)
{
    const SideCondition& inlet = side(facts, Side::LEFT);
    const bool parabolic = inlet.type == BoundaryType::PARABOLIC_INLET;
    const bool uniform = inlet.type == BoundaryType::INLET && std::abs(inlet.v) < 1e-12;
    if (spec.axis != SectionAxis::VERTICAL || !(parabolic || uniform) || !(inlet.u > 0.0)
        || side(facts, Side::RIGHT).type != BoundaryType::OUTLET
        || !wallAtRest(side(facts, Side::TOP)) || !wallAtRest(side(facts, Side::BOTTOM)))
        return std::nullopt;

    Reference reference{"Poiseuille", false, {}};
    for (int j = 0; j < facts.ny; ++j)
    {
        const double y   = (j + 0.5) * facts.ly / facts.ny;
        const double eta = y / facts.ly;
        reference.points.push_back({y, 6.0 * inlet.u * eta * (1.0 - eta)});
    }
    return reference;
}
}  // namespace

FieldKind sectionField(const SectionSpec& spec)
{
    switch (spec.quantity)
    {
    case SectionQuantity::SPEED:
        return FieldKind::SPEED;
    case SectionQuantity::PRESSURE:
        return FieldKind::PRESSURE;
    case SectionQuantity::TEMPERATURE:
        return FieldKind::TEMPERATURE;
    case SectionQuantity::VELOCITY:
        break;
    }
    return spec.axis == SectionAxis::VERTICAL ? FieldKind::U : FieldKind::V;
}

double sectionLength(const SectionSpec& spec, double lx, double ly)
{
    return spec.axis == SectionAxis::VERTICAL ? ly : lx;
}

double sectionValue(const FlowGrid& grid, const SectionSpec& spec, double s)
{
    const bool vertical = spec.axis == SectionAxis::VERTICAL;
    return grid.sample(sectionField(spec), vertical ? spec.position : s,
                       vertical ? s : spec.position);
}

std::vector<ProfilePoint> sampleSection(const FlowGrid& grid, const SectionSpec& spec)
{
    const bool   vertical = spec.axis == SectionAxis::VERTICAL;
    const int    cells    = vertical ? grid.ny() : grid.nx();
    const double length   = sectionLength(spec, grid.lx(), grid.ly());
    std::vector<ProfilePoint> profile;
    profile.reserve(static_cast<std::size_t>(cells + 2));
    profile.push_back({0.0, sectionValue(grid, spec, 0.0)});
    for (int k = 0; k < cells; ++k)
    {
        const double s = (k + 0.5) * length / cells;
        profile.push_back({s, sectionValue(grid, spec, s)});
    }
    profile.push_back({length, sectionValue(grid, spec, length)});
    return profile;
}

std::optional<Reference> referenceFor(const ReferenceCase& facts, const SectionSpec& spec)
{
    if (facts.shape || !spec.reference || spec.quantity != SectionQuantity::VELOCITY)
        return std::nullopt;
    if (auto found = cavity(facts, spec))
        return found;
    return poiseuille(facts, spec);
}

double rmsDifference(const FlowGrid& grid, const SectionSpec& spec, const Reference& reference)
{
    if (reference.points.empty())
        return 0.0;
    double sum = 0.0;
    for (const ProfilePoint& p : reference.points)
    {
        const double difference = sectionValue(grid, spec, p.s) - p.value;
        sum += difference * difference;
    }
    return std::sqrt(sum / static_cast<double>(reference.points.size()));
}

QString referenceSummary(const FlowGrid& grid, const ReferenceCase& facts)
{
    QStringList parts;
    SectionSpec spec;
    for (const SectionAxis axis : {SectionAxis::VERTICAL, SectionAxis::HORIZONTAL})
    {
        spec.axis     = axis;
        spec.position = 0.5 * (axis == SectionAxis::VERTICAL ? facts.lx : facts.ly);
        const auto reference = referenceFor(facts, spec);
        if (reference && reference->markers)
            parts << QString("%1 %2")
                         .arg(axis == SectionAxis::VERTICAL ? "u" : "v")
                         .arg(rmsDifference(grid, spec, *reference), 0, 'f', 4);
    }
    if (!parts.isEmpty())
        return parts.join(", ");
    spec.axis     = SectionAxis::VERTICAL;
    spec.position = 0.75 * facts.lx;
    const auto reference = referenceFor(facts, spec);
    if (!reference)
        return {};
    return QString("u %1").arg(rmsDifference(grid, spec, *reference), 0, 'f', 4);
}
