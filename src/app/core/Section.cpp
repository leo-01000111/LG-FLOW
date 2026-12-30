#include "core/Section.hpp"

#include "GhiaData.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>
#include <string>

#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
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
    case SectionQuantity::ALONG:
        return spec.axis == SectionAxis::VERTICAL ? FieldKind::V : FieldKind::U;
    case SectionQuantity::SPEED:
        return FieldKind::SPEED;
    case SectionQuantity::PRESSURE:
        return FieldKind::PRESSURE;
    case SectionQuantity::TEMPERATURE:
        return FieldKind::TEMPERATURE;
    case SectionQuantity::ENERGY:
        return FieldKind::TURBULENT_ENERGY;
    case SectionQuantity::MACH:
        return FieldKind::MACH;
    case SectionQuantity::FRICTION:  // not a field
    case SectionQuantity::VELOCITY:
        break;
    }
    return spec.axis == SectionAxis::VERTICAL ? FieldKind::U : FieldKind::V;
}

double sectionLength(const SectionSpec& spec, double lx, double ly)
{
    return spec.axis == SectionAxis::VERTICAL ? ly : lx;
}

std::vector<ProfilePoint> wallFriction(const FlowGrid& grid, const SectionSpec& spec)
{
    struct Piece
    {
        double low, high, distance, friction;
    };
    const bool         vertical = spec.axis == SectionAxis::VERTICAL;
    std::vector<Piece> pieces;
    for (const WallPiece& wall : grid.walls())
    {
        const QPointF a = wall.edge.p1(), b = wall.edge.p2(), middle = wall.edge.center();
        const double  along  = vertical ? std::abs(b.y() - a.y()) : std::abs(b.x() - a.x());
        const double  across = vertical ? std::abs(b.x() - a.x()) : std::abs(b.y() - a.y());
        if (along < across)
            continue;
        const double at = vertical ? middle.y() : middle.x();
        pieces.push_back({at - 0.5 * along, at + 0.5 * along,
                          std::abs((vertical ? middle.x() : middle.y()) - spec.position),
                          vertical ? wall.friction.y() : wall.friction.x()});
    }
    std::ranges::sort(pieces, {}, &Piece::low);
    double longest = 0.0;
    for (const Piece& p : pieces)
        longest = std::max(longest, p.high - p.low);

    std::vector<ProfilePoint> profile;
    for (std::size_t k = 0; k < pieces.size(); ++k)
    {
        const double at     = 0.5 * (pieces[k].low + pieces[k].high);
        const auto   hidden = [&](const Piece& other) {
            return other.low < at && at < other.high && other.distance < pieces[k].distance;
        };
        bool isNearest = true;
        for (std::size_t n = k + 1; isNearest && n < pieces.size() && pieces[n].low < at; ++n)
            isNearest = !hidden(pieces[n]);
        for (std::size_t n = k; isNearest && n-- > 0 && pieces[n].low > at - longest;)
            isNearest = !hidden(pieces[n]);
        if (isNearest)
            profile.push_back({at, pieces[k].friction});
    }
    std::ranges::sort(profile, {}, &ProfilePoint::s);
    return profile;
}

std::vector<double> signChanges(const std::vector<ProfilePoint>& profile)
{
    std::vector<double> places;
    for (std::size_t k = 1; k < profile.size(); ++k)
    {
        const ProfilePoint &a = profile[k - 1], &b = profile[k];
        if (a.value * b.value < 0.0)
            places.push_back(a.s - a.value * (b.s - a.s) / (b.value - a.value));
    }
    return places;
}

double sectionValue(const FlowGrid& grid, const SectionSpec& spec, double s)
{
    if (spec.quantity == SectionQuantity::FRICTION)
    {
        const std::vector<ProfilePoint> profile = wallFriction(grid, spec);
        const auto after = std::ranges::lower_bound(profile, s, {}, &ProfilePoint::s);
        if (profile.empty())
            return 0.0;
        if (after == profile.begin() || after == profile.end())
            return after == profile.end() ? profile.back().value : after->value;
        const auto before = std::prev(after);
        return std::lerp(before->value, after->value, (s - before->s) / (after->s - before->s));
    }
    const bool vertical = spec.axis == SectionAxis::VERTICAL;
    return grid.sample(sectionField(spec), vertical ? spec.position : s,
                       vertical ? s : spec.position);
}

std::vector<ProfilePoint> sampleSection(const FlowGrid& grid, const SectionSpec& spec)
{
    if (spec.quantity == SectionQuantity::FRICTION)
        return wallFriction(grid, spec);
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

std::optional<Reference> readReference(const QString& file, SectionAxis axis)
{
    QFile input(file);
    if (!input.open(QIODevice::ReadOnly | QIODevice::Text))
        return std::nullopt;
    Reference                       reference{QFileInfo(file).completeBaseName(), true, {}};
    static const QRegularExpression separators("[\\s,;]+");
    while (!input.atEnd())
    {
        const QStringList parts =
            QString::fromUtf8(input.readLine()).split(separators, Qt::SkipEmptyParts);
        bool         isNumber = parts.size() >= 2;
        const double across   = isNumber ? parts[0].toDouble(&isNumber) : 0.0;
        const double up       = isNumber ? parts[1].toDouble(&isNumber) : 0.0;
        if (!isNumber || !std::isfinite(across) || !std::isfinite(up))
            continue;
        reference.points.push_back(axis == SectionAxis::VERTICAL ? ProfilePoint{up, across}
                                                                 : ProfilePoint{across, up});
    }
    if (reference.points.empty())
        return std::nullopt;
    return reference;
}

double rmsDifference(const FlowGrid& grid, const SectionSpec& spec, const Reference& reference)
{
    const double length = sectionLength(spec, grid.lx(), grid.ly());
    double       sum    = 0.0;
    int          count  = 0;
    for (const ProfilePoint& p : reference.points)
    {
        if (p.s < 0.0 || p.s > length)
            continue;  // a measured point outside the domain
        ++count;
        const double difference = sectionValue(grid, spec, p.s) - p.value;
        sum += difference * difference;
    }
    return count > 0 ? std::sqrt(sum / count) : 0.0;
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
