#include "mesh/DrawingMesher.hpp"

#include "core/RotatingZone.hpp"
#include "mesh/FineRegion.hpp"
#include "mesh/GmshPlane.hpp"
#include "mesh/GmshSession.hpp"
#include "mesh/PlaneLayers.hpp"
#include "mesh/RectangleMesher.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <fstream>
#include <limits>
#include <map>
#include <numbers>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace
{
constexpr double RADIANS = std::numbers::pi / 180.0;
constexpr double SAME_POINT = 1e-6;  ///< Relative to the size of a loop.
constexpr int    MAX_COPIES = 10000;
constexpr double TOUCHING   = 1e-3;   ///< Lines may cross this close to where a thin one ends, over the size.
constexpr double CELLS_ALONG = 40.0;  ///< Without `mesh.cell`, along the longer side.
constexpr double MAX_CELLS   = 3e6;
constexpr double SIZE_GROWTH = 0.2;   ///< Change of the cell size per distance.
/// Outward corners that turn by more than this get a fan of thin cells.
constexpr double SHARP_TURN   = std::numbers::pi / 6.0;
constexpr int    FAN_ELEMENTS = 10;
/// Depth of the thin cells at walls over the cell size.
constexpr double LAYERS_DEPTH = 1.5;
constexpr double TIP_CELL = 5.0;  ///< Length of cells at the end of a thin wall over the thickness there.
/// Part of the narrowest gap that they may fill, from each side.
/// How often thin cells at walls are tried, each time with this part of the depth before.
constexpr int    LAYER_ATTEMPTS = 8;
constexpr double LAYER_RETREAT  = 0.85;
constexpr double GAP_SHARE = 0.4;
/// Cells that overlap make their areas add up to more than this times the domain.
constexpr double OVERLAP = 1.01;
constexpr int    ARC_PIECES = 64;  ///< Short lines per arc that stand for it where sides may cross.
constexpr int    DISTANCE_SAMPLES = 200;  ///< Points per curve from which distances are measured.
constexpr int    REGION_PIECES = 40;  ///< Per direction, to count the cells of a fine region.
constexpr int    GROWTH_PIECES = 20;  ///< The same for each strip around it.
constexpr int    SAMPLES = 16;  ///< Points per curve that stand for it when gaps are measured.

Eigen::Vector2d turned(const Eigen::Vector2d& point, const Eigen::Vector2d& centre, double angle)
{
    return centre + Eigen::Rotation2Dd(angle) * (point - centre);
}

/// Reads the statements one by one and complains with the line number.
class Reader
{
public:
    void read(std::istream& in, Drawing::Loop& outline, std::vector<Drawing::Loop>& holes,
              std::vector<Drawing::Loop>& thin)
    {
        m_thin    = &thin;
        m_outline = &outline;
        m_holes   = &holes;
        std::string line;
        while (std::getline(in, line))
        {
            ++m_line;
            m_fields.clear();
            m_fields.str(line.substr(0, line.find('#')));
            std::string word;
            if (!(m_fields >> word))
                continue;
            statement(word);
            std::string rest;
            if (m_fields >> rest)
                fail("'" + rest + "' does not belong here");
        }
        finish();
        if (outline.empty())
            throw std::invalid_argument("Drawing: there is no outline");
    }

private:
    [[noreturn]] void fail(const std::string& message) const
    {
        throw std::invalid_argument("Drawing: line " + std::to_string(m_line) + ": " + message);
    }

    double number(const char* what)
    {
        double value = 0.0;
        if (!(m_fields >> value) || !std::isfinite(value))
            fail(std::string("needs a number for ") + what);
        return value;
    }

    Eigen::Vector2d point(const char* x, const char* y)
    {
        const double first = number(x);
        return m_unit * Eigen::Vector2d(first, number(y));
    }

    std::string patch()
    {
        std::string name;
        if (!(m_fields >> name))
            fail("needs the name of the patch at the end");
        return name;
    }

    void statement(const std::string& word)
    {
        if (word == "unit")
        {
            if (m_loop || !m_outline->empty() || !m_holes->empty() || !m_thin->empty())
                fail("the unit must come first");
            m_unit = number("the unit");
            if (!(m_unit > 0.0))
                fail("the unit must be > 0");
        }
        else if (word == "outline" || word == "hole" || word == "thin")
        {
            finish();
            if (word == "outline" && !m_outline->empty())
                fail("there is an outline already");
            m_loop   = Drawing::Loop{};
            m_isHole = word == "hole";
            m_isThin = word == "thin";
        }
        else if (word == "from")
        {
            if (!m_loop || m_pen)
                fail("'from' starts an outline, a hole or a thin line");
            m_pen = point("x", "y");
        }
        else if (word == "line" || word == "arc")
            curve(word == "arc");
        else if (word == "circle")
            circle();
        else if (word == "repeat")
            repeat();
        else
            fail("unknown word '" + word + "'");
    }

    void curve(bool arc)
    {
        if (!m_loop || !m_pen)
            fail("give the first point with 'from' before this");
        DrawnCurve c;
        c.start = *m_pen;
        c.end   = point("x", "y");
        if (arc)
        {
            c.centre = c.end;
            c.angle  = RADIANS * number("the angle");
            if (!(std::abs(c.angle) > 0.0) || std::abs(c.angle) >= 2.0 * std::numbers::pi)
                fail("the angle must lie between 0 and 360 degrees, or -360 for clockwise");
            c.end = turned(c.start, c.centre, c.angle);
        }
        if (!((arc ? c.centre - c.start : Eigen::Vector2d(c.end - c.start)).norm() > 0.0))
            fail("this has no length");
        c.patch = patch();
        m_loop->push_back(c);
        m_pen = c.end;
    }

    void circle()
    {
        // `outline` followed by a circle is a round domain. Without either it is a hole.
        const bool started = m_loop && m_loop->empty() && !m_pen;
        if (started && m_isThin)
            fail("a thin line cannot be a circle");
        const bool outside = started && !m_isHole;
        if (started)
            m_loop.reset();
        finish();
        const Eigen::Vector2d centre = point("x", "y");
        const double          radius = m_unit * number("the radius");
        if (!(radius > 0.0))
            fail("the radius must be > 0");
        const std::string name = patch();
        const Drawing::Loop loop = Drawing::circle(centre, radius, name);
        m_isThin                 = false;
        (outside ? *m_outline : m_holes->emplace_back()) = loop;
    }

    void repeat()
    {
        finish();
        std::vector<Drawing::Loop>& them = m_isThin ? *m_thin : *m_holes;
        if (them.empty())
            fail("there is no hole or thin line to repeat");
        const double          count  = number("how many there are");
        const Eigen::Vector2d centre = point("x", "y");
        if (count < 2.0 || count > MAX_COPIES || std::abs(count - std::round(count)) > 0.0)
            fail("the count must be a whole number of 2 or more");
        const Drawing::Loop first = them.back();
        for (int k = 1; k < static_cast<int>(count); ++k)
            them.push_back(
                Drawing::turned(first, centre, 2.0 * std::numbers::pi * k / count));
    }

    /// Puts the loop that was being drawn away.
    void finish()
    {
        if (!m_loop)
            return;
        if (m_loop->empty())
            fail("an outline, a hole or a thin line without lines ends here");
        if (m_isThin)
        {
            m_thin->push_back(*m_loop);
            m_loop.reset();
            m_pen.reset();
            return;
        }
        double size = 0.0;
        for (const DrawnCurve& c : *m_loop)
            size = std::max({size, (c.end - c.start).norm(), (c.end - m_loop->front().start).norm()});
        if (!((m_loop->back().end - m_loop->front().start).norm() <= SAME_POINT * size))
            fail("the outline or hole that ends here is not closed");
        m_loop->back().end = m_loop->front().start;
        (m_isHole ? m_holes->emplace_back() : *m_outline) = *m_loop;
        m_loop.reset();
        m_pen.reset();
    }

    std::istringstream             m_fields;
    int                            m_line{0};
    double                         m_unit{1.0};
    std::optional<Drawing::Loop>   m_loop;
    std::optional<Eigen::Vector2d> m_pen;
    bool                           m_isHole{false};
    Drawing::Loop*                 m_outline{nullptr};
    std::vector<Drawing::Loop>*    m_holes{nullptr};
    std::vector<Drawing::Loop>*    m_thin{nullptr};
    bool                           m_isThin{false};
};

/// Where an end of a thin line touches another line.
struct Joint
{
    Eigen::Vector2d place;
    std::size_t     thin, other;  ///< Numbers of the lines: the outline, the holes, the thin ones.
};

std::vector<const Drawing::Loop*> allLines(const Drawing& drawing)
{
    std::vector<const Drawing::Loop*> all{&drawing.outline()};
    for (const Drawing::Loop& hole : drawing.holes())
        all.push_back(&hole);
    for (const Drawing::Loop& thin : drawing.thin())
        all.push_back(&thin);
    return all;
}

double sizeOf(const Drawing& drawing)
{
    double size = 0.0;
    for (const DrawnCurve& c : drawing.outline())
        size = std::max({size, (c.end - c.start).norm(), (c.end - drawing.outline().front().start).norm()});
    return size;
}

/// Where the ends of thin lines touch others.
std::vector<Joint> joints(const Drawing& drawing)
{
    const auto         all    = allLines(drawing);
    const double       same   = SAME_POINT * sizeOf(drawing);
    std::vector<Joint> result;
    for (std::size_t k = 1 + drawing.holes().size(); k < all.size(); ++k)
        for (const Eigen::Vector2d& end : {all[k]->front().start, all[k]->back().end})
            for (std::size_t other = 0; other < all.size(); ++other)
                if (other != k && std::ranges::any_of(*all[other], [&](const DrawnCurve& c) {
                        return nearest(c, end).second < same;
                    }))
                    result.push_back({end, k, other});
    return result;
}

/// The same drawing with a corner wherever a thin line touches another one, so both can share it.
Drawing withCorners(const Drawing& drawing)
{
    if (drawing.thin().empty())
        return drawing;
    const double                 same = SAME_POINT * sizeOf(drawing);
    std::vector<Eigen::Vector2d> places;
    for (const Joint& joint : joints(drawing))
        places.push_back(joint.place);
    const auto split = [&](const Drawing::Loop& loop) {
        Drawing::Loop result;
        for (const DrawnCurve& c : loop)
        {
            std::vector<double> shares;
            for (const Eigen::Vector2d& p : places)
                if (const auto [share, distance] = nearest(c, p);
                    distance < same && (p - c.start).norm() >= same && (p - c.end).norm() >= same)
                    shares.push_back(share);
            std::ranges::sort(shares);
            double done = 0.0;
            shares.push_back(1.0);
            for (const double share : shares)
            {
                const Eigen::Vector2d from = result.empty() || !(done > 0.0) ? c.start : result.back().end;
                const Eigen::Vector2d to   = share < 1.0 ? along(c, share) : c.end;
                if ((to - from).norm() < same)
                    continue;  // two lines end at one place
                result.push_back({from, to, c.centre, (share - done) * c.angle, c.patch});
                done = share;
            }
        }
        return result;
    };
    std::vector<Drawing::Loop> holes, thin;
    for (const Drawing::Loop& hole : drawing.holes())
        holes.push_back(split(hole));
    for (const Drawing::Loop& line : drawing.thin())
        thin.push_back(split(line));
    return Drawing(split(drawing.outline()), holes, thin);
}

/// Unit vector along a curve at one of its ends.
[[maybe_unused]] Eigen::Vector2d direction(const DrawnCurve& c, const Eigen::Vector2d& end)
{
    if (!(std::abs(c.angle) > 0.0))
        return (c.end - c.start).normalized();
    const Eigen::Vector2d r = (end - c.centre).normalized();
    return (c.angle > 0.0 ? 1.0 : -1.0) * Eigen::Vector2d(-r.y(), r.x());
}

std::vector<Eigen::Vector2d> samples(const Drawing::Loop& loop, int perCurve = SAMPLES)
{
    std::vector<Eigen::Vector2d> points;
    for (const DrawnCurve& c : loop)
        for (int k = 0; k < perCurve; ++k)
        {
            const double part = static_cast<double>(k) / perCurve;
            points.push_back(std::abs(c.angle) > 0.0
                                 ? turned(c.start, c.centre, part * c.angle)
                                 : Eigen::Vector2d(c.start + part * (c.end - c.start)));
        }
    return points;
}

/// Smallest distance from a point to a loop, whose arcs become short lines.
double distance(const Eigen::Vector2d& p, const std::vector<Eigen::Vector2d>& loop)
{
    double nearest = std::numeric_limits<double>::max();
    for (std::size_t k = 0; k < loop.size(); ++k)
    {
        const Eigen::Vector2d a = loop[k], along = loop[(k + 1) % loop.size()] - a;
        const double t = std::clamp((p - a).dot(along) / along.squaredNorm(), 0.0, 1.0);
        nearest        = std::min(nearest, (p - a - t * along).norm());
    }
    return nearest;
}

/// Narrowest gap between two loops, or between a loop and a circle of the rotor zone.
[[maybe_unused]] double narrowestGap(const Drawing&                     drawing,
                                     const std::optional<RotatingZone>& rotor)
{
    std::vector<std::vector<Eigen::Vector2d>> loops{samples(drawing.outline())};
    for (const Drawing::Loop& hole : drawing.holes())
        loops.push_back(samples(hole));
    double gap = std::numeric_limits<double>::max();
    for (std::size_t a = 0; a < loops.size(); ++a)
        for (const Eigen::Vector2d& p : loops[a])
        {
            for (std::size_t b = 0; b < loops.size(); ++b)
                if (a != b)
                    gap = std::min(gap, distance(p, loops[b]));
            if (!rotor)
                continue;
            const double r = (p - rotor->axis()).norm();
            gap            = std::min(gap, std::abs(r - rotor->radius()));
            if (rotor->innerRadius() > 0.0)
                gap = std::min(gap, std::abs(r - rotor->innerRadius()));
        }
    return gap;
}

double positive(const Config& config, const std::string& key, double fallback)
{
    const double value = config.get<double>(key, fallback);
    if (!(value > 0.0) || !std::isfinite(value))
        throw std::invalid_argument("Drawing: " + key + " must be > 0");
    return value;
}
/// Cell sizes away from the rotor zone and in it.
struct CellSizes
{
    double coarse;
    double fine;
};

/// The rectangle around a drawing.
Eigen::AlignedBox2d bounds(const Drawing& drawing)
{
    Eigen::AlignedBox2d box;
    for (const Eigen::Vector2d& p : samples(drawing.outline()))
        box.extend(p);
    return box;
}

CellSizes cellSizes(const Drawing& drawing, const Config& config)
{
    const double coarse =
        positive(config, "mesh.cell", bounds(drawing).sizes().maxCoeff() / CELLS_ALONG);
    return {coarse,
            RotatingZone::read(config) ? positive(config, "rotor.cell", coarse) : coarse};
}

/// The sides with cells of their own, smaller than elsewhere, and their size.
std::map<std::string, double> sideSizes(const Drawing& drawing, const Config& config, double coarse)
{
    std::map<std::string, double> sizes;
    const auto                    take = [&](const Drawing::Loop& loop) {
        for (const DrawnCurve& c : loop)
            if (const std::string key = "mesh.cell." + c.patch; config.has(key))
                if (const double size = positive(config, key, coarse); size < coarse)
                    sizes[c.patch] = size;
    };
    take(drawing.outline());
    for (const Drawing::Loop& hole : drawing.holes())
        take(hole);
    for (const Drawing::Loop& line : drawing.thin())
        take(line);
    return sizes;
}

/// Whether a point lies within a loop, whose arcs become short lines.
bool contains(const std::vector<Eigen::Vector2d>& loop, const Eigen::Vector2d& p)
{
    bool in = false;
    for (std::size_t k = 0; k < loop.size(); ++k)
    {
        const Eigen::Vector2d &a = loop[k], &b = loop[(k + 1) % loop.size()];
        if ((a.y() > p.y()) != (b.y() > p.y())
            && p.x() < a.x() + (p.y() - a.y()) / (b.y() - a.y()) * (b.x() - a.x()))
            in = !in;
    }
    return in;
}

/// Where two short lines cross, if they do. Ends that only touch count too.
std::optional<Eigen::Vector2d> meeting(const Eigen::Vector2d& a, const Eigen::Vector2d& b,
                                       const Eigen::Vector2d& c, const Eigen::Vector2d& d)
{
    const Eigen::Vector2d u = b - a, v = d - c, w = c - a;
    const double          turn = u.x() * v.y() - u.y() * v.x();
    if (!(std::abs(turn) > 0.0))
        return std::nullopt;
    const double s = (w.x() * v.y() - w.y() * v.x()) / turn;
    const double t = (w.x() * u.y() - w.y() * u.x()) / turn;
    if (s < 0.0 || s > 1.0 || t < 0.0 || t > 1.0)
        return std::nullopt;
    return a + s * u;
}

/// The regions with cells that are smaller than elsewhere.
std::vector<FineRegion> fineRegions(const Drawing& drawing, const Config& config, double coarse)
{
    std::vector<FineRegion> regions = FineRegion::read(config, bounds(drawing), coarse);
    std::erase_if(regions, [coarse](const FineRegion& r) { return !(r.cell < coarse); });
    return regions;
}

/// Places in one direction that cut a region and the strips in which its cells grow into pieces.
std::vector<double> cuts(double centre, double half, double cell, double coarse)
{
    std::vector<double> places;
    const auto away = [&](int k) {  // grows like the cells do
        return cell / SIZE_GROWTH
               * (std::pow(coarse / cell, static_cast<double>(k) / GROWTH_PIECES) - 1.0);
    };
    for (int k = GROWTH_PIECES; k > 0; --k)
        places.push_back(centre - half - away(k));
    for (int k = 0; k <= REGION_PIECES; ++k)
        places.push_back(centre - half + 2.0 * half * k / REGION_PIECES);
    for (int k = 1; k <= GROWTH_PIECES; ++k)
        places.push_back(centre + half + away(k));
    return places;
}

/// True if the fluid can get from every cell to every other one.
[[maybe_unused]] bool isInOnePiece(const UnstructuredMesh& mesh)
{
    std::vector<bool> seen(static_cast<std::size_t>(mesh.numCells()), false);
    std::vector<int>  open{0};
    seen[0]   = true;
    int count = 0;
    while (!open.empty())
    {
        const int cell = open.back();
        open.pop_back();
        ++count;
        for (const FaceId f : mesh.cell(CellId{cell}).faces)
        {
            if (mesh.isBoundaryFace(f))
                continue;
            const MeshFace& face  = mesh.face(f);
            const int       other = toInt(toInt(face.owner) == cell ? face.neighbour : face.owner);
            if (!seen[static_cast<std::size_t>(other)])
            {
                seen[static_cast<std::size_t>(other)] = true;
                open.push_back(other);
            }
        }
    }
    return count == mesh.numCells();
}

/// Notes a piece of a fan and the direction in which it blows: right, or up if it lies flat.
[[maybe_unused]] void addFan(const Config& config, const DrawnCurve& c,
                             std::map<std::string, Eigen::Vector2d>& fans)
{
    std::string type = config.get<std::string>("bc." + c.patch + ".type", std::string());
    std::ranges::transform(type, type.begin(),
                           [](unsigned char l) { return static_cast<char>(std::toupper(l)); });
    if (type != "FAN")
        throw std::invalid_argument("Drawing: the thin line '" + c.patch + "' can only be a WALL or a FAN");
    if (std::abs(c.angle) > 0.0)
        throw std::invalid_argument("Drawing: the fan '" + c.patch + "' must be straight");
    const Eigen::Vector2d along = (c.end - c.start).normalized();
    Eigen::Vector2d       across(along.y(), -along.x());
    if (across.x() < -SAME_POINT || (std::abs(across.x()) <= SAME_POINT && across.y() < 0.0))
        across = -across;
    const auto [fan, isNew] = fans.emplace(c.patch, across);
    if (!isNew && (fan->second - across).norm() > SAME_POINT)
        throw std::invalid_argument("Drawing: the fan '" + c.patch + "' must be straight");
}

/// Whether a side of the outline or of a hole has this name.
[[maybe_unused]] bool isOnLoop(const Drawing& drawing, const std::string& name)
{
    const auto has = [&](const Drawing::Loop& loop) {
        return std::ranges::find(loop, name, &DrawnCurve::patch) != loop.end();
    };
    return has(drawing.outline()) || std::ranges::any_of(drawing.holes(), has);
}

/// Area of the fluid.
double fluidArea(const Drawing& drawing)
{
    double sum = std::abs(Drawing::area(drawing.outline()));
    for (const Drawing::Loop& hole : drawing.holes())
        sum -= std::abs(Drawing::area(hole));
    return sum;
}
}  // namespace

Eigen::Vector2d along(const DrawnCurve& c, double share)
{
    return std::abs(c.angle) > 0.0 ? turned(c.start, c.centre, share * c.angle)
                                   : Eigen::Vector2d(c.start + share * (c.end - c.start));
}

std::pair<double, double> nearest(const DrawnCurve& c, const Eigen::Vector2d& p)
{
    double share = 0.0;
    if (std::abs(c.angle) > 0.0)
    {
        const Eigen::Vector2d from = c.start - c.centre, to = p - c.centre;
        double angle = std::atan2(from.x() * to.y() - from.y() * to.x(), from.dot(to));
        if (c.angle > 0.0 && angle < 0.0)
            angle += 2.0 * std::numbers::pi;
        else if (c.angle < 0.0 && angle > 0.0)
            angle -= 2.0 * std::numbers::pi;
        share = angle / c.angle;
        if (share > 1.0)  // beyond one of its ends
            share = (p - c.start).norm() < (p - c.end).norm() ? 0.0 : 1.0;
    }
    else
        share = std::clamp((p - c.start).dot(c.end - c.start) / (c.end - c.start).squaredNorm(),
                           0.0, 1.0);
    return {share, (along(c, share) - p).norm()};
}

Drawing::Drawing(Loop outline, std::vector<Loop> holes, std::vector<Loop> thin)
    : m_outline(std::move(outline)), m_holes(std::move(holes)), m_thin(std::move(thin))
{
    if (m_outline.empty())
        throw std::invalid_argument("Drawing: there is no outline");
}

Drawing::Loop Drawing::circle(const Eigen::Vector2d& centre, double radius,
                              const std::string& patch)
{
    const double          angle = 0.5 * std::numbers::pi;
    const Eigen::Vector2d right = centre + Eigen::Vector2d(radius, 0.0);
    Loop                  loop;
    for (int k = 0; k < 4; ++k)
        loop.push_back({::turned(right, centre, k * angle), ::turned(right, centre, (k + 1) * angle),
                        centre, angle, patch});
    return loop;
}

Drawing::Loop Drawing::turned(Loop loop, const Eigen::Vector2d& centre, double angle)
{
    for (DrawnCurve& c : loop)
        for (Eigen::Vector2d* p : {&c.start, &c.end, &c.centre})
            *p = ::turned(*p, centre, angle);
    return loop;
}

double Drawing::area(const Loop& loop)
{
    double sum = 0.0;
    for (const DrawnCurve& c : loop)
    {
        const double r = (c.start - c.centre).norm();
        sum += 0.5 * (c.start.x() * c.end.y() - c.start.y() * c.end.x());
        if (std::abs(c.angle) > 0.0)  // the piece between the arc and its chord
            sum += 0.5 * r * r * (c.angle - std::sin(c.angle));
    }
    return sum;
}

std::string Drawing::problem() const
{
    struct Piece
    {
        Eigen::Vector2d a, b;
        std::size_t     loop, index, count;
    };
    std::vector<std::vector<Eigen::Vector2d>> loops;
    std::vector<Piece>                        pieces;
    const auto                                take = [&](const Loop& loop, bool open) {
        std::vector<Eigen::Vector2d> points;
        for (const DrawnCurve& c : loop)
        {
            const auto part = samples({c}, std::abs(c.angle) > 0.0 ? ARC_PIECES : 1);
            points.insert(points.end(), part.begin(), part.end());
        }
        const std::size_t count = points.size();
        if (open)
            points.push_back(loop.back().end);
        for (std::size_t k = 0; k < count; ++k)  // the ends of an open one are no neighbours
            pieces.push_back({points[k], points[(k + 1) % points.size()], loops.size(), k,
                              open ? count + 1 : count});
        loops.push_back(std::move(points));
    };
    take(m_outline, false);
    for (const Loop& hole : m_holes)
        take(hole, false);
    for (const Loop& line : m_thin)
        take(line, true);
    const std::vector<Joint> touching = joints(*this);
    const double             close    = TOUCHING * sizeOf(*this);

    // Sorted by their left ends, each piece only meets those that begin before it ends.
    const auto left  = [](const Piece& p) { return std::min(p.a.x(), p.b.x()); };
    const auto right = [](const Piece& p) { return std::max(p.a.x(), p.b.x()); };
    std::sort(pieces.begin(), pieces.end(),
              [&](const Piece& p, const Piece& q) { return left(p) < left(q); });
    for (std::size_t i = 0; i < pieces.size(); ++i)
        for (std::size_t j = i + 1; j < pieces.size() && left(pieces[j]) <= right(pieces[i]); ++j)
        {
            const Piece &p = pieces[i], &q = pieces[j];
            if (p.loop == q.loop
                && ((p.index + 1) % p.count == q.index || (q.index + 1) % q.count == p.index))
                continue;  // neighbours share a point
            if (const auto at = meeting(p.a, p.b, q.a, q.b))
            {
                if (std::ranges::any_of(touching, [&](const Joint& joint) {
                        return (joint.place - *at).norm() < close
                               && ((joint.thin == p.loop && joint.other == q.loop)
                                   || (joint.thin == q.loop && joint.other == p.loop));
                    }))
                    continue;
                std::ostringstream text;
                text.precision(4);
                text << "sides cross near (" << at->x() << ", " << at->y() << ")";
                return text.str();
            }
        }
    for (std::size_t k = 0; k < m_thin.size(); ++k)
    {
        const Eigen::Vector2d middle = along(m_thin[k].front(), 0.5);
        if (!contains(loops[0], middle))
            return "a thin line lies outside the outline";
        for (std::size_t hole = 1; hole <= m_holes.size(); ++hole)
            if (contains(loops[hole], middle))
                return "a thin line lies in a hole";
    }
    loops.resize(1 + m_holes.size());
    for (std::size_t k = 1; k < loops.size(); ++k)
    {
        if (!contains(loops[0], loops[k].front()))
            return "a hole lies outside the outline";
        for (std::size_t other = 1; other < loops.size(); ++other)
            if (other != k && contains(loops[other], loops[k].front()))
                return "a hole lies in another one";
    }
    return {};
}

bool Drawing::isDrawing(const std::filesystem::path& file) { return file.extension() == ".draw"; }

Drawing Drawing::read(std::istream& in)
{
    Drawing drawing;
    Reader().read(in, drawing.m_outline, drawing.m_holes, drawing.m_thin);
    return drawing;
}

Drawing Drawing::read(const std::filesystem::path& file)
{
    std::ifstream in(file);
    if (!in)
        throw std::invalid_argument("Drawing: cannot open '" + file.string() + "'");
    return read(in);
}

double expectedCells(const Drawing& drawing, const Config& config)
{
    const double    triangle = 0.25 * std::sqrt(3.0);  // area for sides of length 1
    const CellSizes size     = cellSizes(drawing, config);
    const double    whole    = fluidArea(drawing);
    const auto      rotor    = RotatingZone::read(config);
    const double    zone     = rotor ? std::min(whole, std::numbers::pi * rotor->radius()
                                                           * rotor->radius())
                                     : 0.0;
    double sum = zone / (size.fine * size.fine) + (whole - zone) / (size.coarse * size.coarse);

    // Along a side the size s grows with the distance d as s + g d. The sum over that strip is the
    // integral of 1 / (s + g d)^2, less what was counted above.
    const double                        g     = SIZE_GROWTH;
    const double                        c     = size.coarse;
    const std::map<std::string, double> sides = sideSizes(drawing, config, c);
    const auto                          strip = [&](const Drawing::Loop& loop) {
        for (const DrawnCurve& curve : loop)
            if (const auto side = sides.find(curve.patch); side != sides.end())
            {
                const double s      = side->second;
                const double length = std::abs(curve.angle) > 0.0
                                          ? std::abs(curve.angle) * (curve.start - curve.centre).norm()
                                          : (curve.end - curve.start).norm();
                sum += length * ((1.0 / s - 1.0 / c) / g - (c - s) / (g * c * c));
            }
    };
    strip(drawing.outline());
    for (const Drawing::Loop& hole : drawing.holes())
        strip(hole);
    for (const Drawing::Loop& line : drawing.thin())  // it has two sides
    {
        strip(line);
        strip(line);
    }

    // Regions may overlap and reach out of the domain, so they are summed up piece by piece.
    const std::vector<FineRegion> regions = fineRegions(drawing, config, c);
    if (regions.empty())
        return sum / triangle;
    const std::vector<Eigen::Vector2d>        outline = samples(drawing.outline());
    std::vector<std::vector<Eigen::Vector2d>> holes;
    for (const Drawing::Loop& hole : drawing.holes())
        holes.push_back(samples(hole));
    for (std::size_t n = 0; n < regions.size(); ++n)
    {
        const FineRegion& region = regions[n];
        const auto        sizeAt = [g](const FineRegion& r, const Eigen::Vector2d& p) {
            return r.cell + g * r.distance(p);
        };
        const std::vector<double> x = cuts(region.centre.x(), region.half.x(), region.cell, c);
        const std::vector<double> y = cuts(region.centre.y(), region.half.y(), region.cell, c);
        for (std::size_t i = 0; i + 1 < x.size(); ++i)
            for (std::size_t j = 0; j + 1 < y.size(); ++j)
            {
                const Eigen::Vector2d p(0.5 * (x[i] + x[i + 1]), 0.5 * (y[j] + y[j + 1]));
                const double          s = sizeAt(region, p);
                const double          normal = rotor && rotor->contains(p) ? size.fine : c;
                bool                  counts = s < normal;
                for (std::size_t other = 0; counts && other < regions.size(); ++other)
                    if (const double theirs = sizeAt(regions[other], p); other != n)
                        counts = other < n ? s < theirs : s <= theirs;
                if (!counts || !contains(outline, p)
                    || std::ranges::any_of(holes, [&](const auto& hole) { return contains(hole, p); }))
                    continue;
                sum += (x[i + 1] - x[i]) * (y[j + 1] - y[j])
                       * (1.0 / (s * s) - 1.0 / (normal * normal));
            }
    }
    return sum / triangle;
}

UnstructuredMesh drawingMesh(const Drawing& given, const Config& config)
{
    if (const std::string problem = given.problem(); !problem.empty())
        throw std::invalid_argument("Drawing: " + problem);
    const Drawing drawing = withCorners(given);
    if (!(expectedCells(drawing, config) < MAX_CELLS))
        throw std::invalid_argument("Drawing: one of the cell sizes is so small that there would "
                                    "be more than 3 million cells");
#ifdef LGFLOW_HAS_GMSH
    const auto [coarse, fine] = cellSizes(drawing, config);
    const auto rotor          = RotatingZone::read(config);
    const auto sides          = sideSizes(drawing, config, coarse);
    const auto regions        = fineRegions(drawing, config, coarse);

    try
    {
        namespace geo   = gmsh::model::geo;
        namespace field = gmsh::model::mesh::field;
        using Eigen::Vector2d;
        const GmshSession session;

        std::vector<std::pair<int, std::string>> patches;
        std::vector<double> walls, ends, corners;  // of the thin cells; corners get a fan
        const auto isWall = [&](const std::string& name) {
            std::string type = config.get<std::string>("bc." + name + ".type", std::string("WALL"));
            std::transform(type.begin(), type.end(), type.begin(),
                           [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
            return type == "WALL";
        };
        std::vector<std::pair<Vector2d, int>> known;  // corners, for thin lines to share
        const double                          same    = SAME_POINT * sizeOf(drawing);
        const auto                            pointAt = [&](const Vector2d& p) {
            if (!drawing.thin().empty())
                for (const auto& [place, tag] : known)
                    if ((place - p).norm() < same)
                        return tag;
            known.emplace_back(p, geo::addPoint(p.x(), p.y(), 0));
            return known.back().second;
        };
        const auto addLoop = [&](const Drawing::Loop& loop) {
            std::vector<int>  points, curves;
            const std::size_t size = loop.size();
            for (const DrawnCurve& c : loop)
                points.push_back(pointAt(c.start));
            const double turning = Drawing::area(loop) > 0.0 ? 1.0 : -1.0;
            const double inside  = &loop == &drawing.outline() ? -turning : turning;
            for (std::size_t k = 0; k < size; ++k)
            {
                const DrawnCurve& before = loop[(k + size - 1) % size];
                const DrawnCurve& c      = loop[k];
                const bool        wall   = isWall(c.patch);
                if (wall != isWall(before.patch))
                    ends.push_back(points[k]);
                else if (wall)
                {
                    // Does the wall turn away from the fluid here?
                    const Eigen::Vector2d in = direction(before, before.end);
                    const Eigen::Vector2d out = direction(c, c.start);
                    const double turn = std::atan2(in.x() * out.y() - in.y() * out.x(), in.dot(out));
                    if (inside * turn > SHARP_TURN)
                        corners.push_back(points[k]);
                }
                const int         last = points[(k + 1) % points.size()];
                if (!(std::abs(c.angle) > 0.0))
                    curves.push_back(geo::addLine(points[k], last));
                else
                {
                    // Gmsh draws arcs of less than half a circle.
                    const int parts =
                        static_cast<int>(std::ceil(std::abs(c.angle) / (0.6 * std::numbers::pi)));
                    const int middle = geo::addPoint(c.centre.x(), c.centre.y(), 0);
                    int       from   = points[k];
                    for (int n = 1; n <= parts; ++n)
                    {
                        const Eigen::Vector2d p = turned(c.start, c.centre, n * c.angle / parts);
                        const int to = n == parts ? last : geo::addPoint(p.x(), p.y(), 0);
                        curves.push_back(geo::addCircleArc(from, middle, to));
                        patches.emplace_back(curves.back(), c.patch);
                        from = to;
                    }
                    continue;
                }
                patches.emplace_back(curves.back(), c.patch);
            }
            for (std::size_t k = patches.size() - curves.size(); k < patches.size(); ++k)
                if (isWall(patches[k].second))
                    walls.push_back(patches[k].first);
            return geo::addCurveLoop(curves);
        };
        const int outer = addLoop(drawing.outline());
        // The circles of the zone separate surfaces, so that edges of cells follow them.
        std::vector<int>                 circles;
        std::array<std::vector<int>, 3>  holes;  // outside, in the zone, within its inner circle
        const auto                       region = [&](const Eigen::Vector2d& p) {
            if (!rotor)
                return std::size_t{0};
            const double r = (p - rotor->axis()).norm();
            return r >= rotor->radius() ? std::size_t{0}
                   : r >= rotor->innerRadius() ? std::size_t{1} : std::size_t{2};
        };
        for (const Drawing::Loop& hole : drawing.holes())
        {
            const std::size_t where = region(hole.front().start);
            for (const DrawnCurve& c : hole)
                if (region(c.start) != where
                    || region(std::abs(c.angle) > 0.0 ? turned(c.start, c.centre, 0.5 * c.angle)
                                                      : Eigen::Vector2d(0.5 * (c.start + c.end)))
                           != where)
                    throw std::invalid_argument(
                        "Drawing: a hole lies across the edge of the rotor zone. Change "
                        "rotor.radius or rotor.inner_radius");
            holes[where].push_back(addLoop(hole));
        }
        const auto addCircle = [&](double radius) {
            const int          middle = geo::addPoint(rotor->axis().x(), rotor->axis().y(), 0);
            std::array<int, 4> points{};
            for (std::size_t k = 0; k < 4; ++k)
            {
                const Eigen::Vector2d p =
                    turned(rotor->axis() + Eigen::Vector2d(radius, 0.0), rotor->axis(),
                           0.5 * std::numbers::pi * static_cast<double>(k));
                points[k] = geo::addPoint(p.x(), p.y(), 0);
            }
            std::vector<int> arcs;
            for (std::size_t k = 0; k < 4; ++k)
                arcs.push_back(geo::addCircleArc(points[k], middle, points[(k + 1) % 4]));
            return geo::addCurveLoop(arcs);
        };
        std::vector<int> surfaces;
        const auto       addSurface = [&](int around, const std::vector<int>& without) {
            std::vector<int> loops{around};
            loops.insert(loops.end(), without.begin(), without.end());
            surfaces.push_back(geo::addPlaneSurface(loops));
        };
        if (rotor)
        {
            const int edge = addCircle(rotor->radius());
            if (rotor->innerRadius() > 0.0)
            {
                const int core = addCircle(rotor->innerRadius());
                addSurface(core, holes[2]);
                holes[1].push_back(core);
            }
            addSurface(edge, holes[1]);
            holes[0].push_back(edge);
        }
        addSurface(outer, holes[0]);

        // Thin lines, by the surface that they lie in. They share points with what they touch.
        std::set<std::string>           thinWalls;
        std::map<std::string, Vector2d> fans;
        std::vector<std::pair<int, int>> within;  // surface and curve
        for (const Drawing::Loop& line : drawing.thin())
        {
            const std::size_t where = region(along(line.front(), 0.5));
            for (const DrawnCurve& c : line)
            {
                if (region(along(c, 1e-3)) != where || region(along(c, 0.5)) != where
                    || region(along(c, 0.999)) != where)
                    throw std::invalid_argument("Drawing: a thin line lies across the edge of the rotor "
                                                "zone. Change rotor.radius or rotor.inner_radius");
                const bool wall = isWall(c.patch);
                (wall ? static_cast<void>(thinWalls.insert(c.patch))
                      : addFan(config, c, fans));
                const int parts = std::abs(c.angle) > 0.0 ? static_cast<int>(std::ceil(
                                      std::abs(c.angle) / (0.6 * std::numbers::pi)))
                                                          : 1;
                for (int n = 0; n < parts; ++n)
                {
                    const int from = pointAt(along(c, static_cast<double>(n) / parts));
                    const int to   = pointAt(along(c, (n + 1.0) / parts));
                    patches.emplace_back(parts == 1 && !(std::abs(c.angle) > 0.0)
                                             ? geo::addLine(from, to)
                                             : geo::addCircleArc(from, geo::addPoint(c.centre.x(), c.centre.y(), 0), to),
                                         c.patch);
                    // Surfaces were made from the inside out.
                    const std::size_t surface = surfaces.size() - 1 - where;
                    within.emplace_back(surfaces[surface], patches.back().first);
                }
            }
        }
        for (const auto& [name, across] : fans)
            if (thinWalls.contains(name) || isOnLoop(drawing, name))
                throw std::invalid_argument("Drawing: only thin lines can be fans, and '" + name
                                            + "' is also something else");
        geo::synchronize();
        for (const auto& [surface, curve] : within)
            gmsh::model::mesh::embed(1, {curve}, 2, surface);

        // `fine` in the zone, changing by a fifth of the distance outside it.
        const int everywhere = field::add("Ball");
        field::setNumber(everywhere, "VIn", fine);
        field::setNumber(everywhere, "VOut", coarse);
        field::setNumber(everywhere, "Radius", rotor ? rotor->radius() : 0.0);
        field::setNumber(everywhere, "Thickness", std::abs(coarse - fine) / SIZE_GROWTH);
        field::setNumber(everywhere, "XCenter", rotor ? rotor->axis().x() : 0.0);
        field::setNumber(everywhere, "YCenter", rotor ? rotor->axis().y() : 0.0);
        std::vector<double> sizes{static_cast<double>(everywhere)};
        double              smallest = std::min(coarse, fine);
        for (const auto& [name, size] : sides)
        {
            std::vector<double> curves;
            for (const auto& [curve, patch] : patches)
                if (patch == name)
                    curves.push_back(curve);
            const int distance = field::add("Distance");
            field::setNumbers(distance, "CurvesList", curves);
            field::setNumber(distance, "Sampling", DISTANCE_SAMPLES);
            const int growing = field::add("Threshold");
            field::setNumber(growing, "InField", distance);
            field::setNumber(growing, "SizeMin", size);
            field::setNumber(growing, "SizeMax", coarse);
            field::setNumber(growing, "DistMin", 0.0);
            field::setNumber(growing, "DistMax", (coarse - size) / SIZE_GROWTH);
            sizes.push_back(growing);
            smallest = std::min(smallest, size);
        }
        const auto reachesWall = [&](const FineRegion& fineRegion) {
            const auto touches = [&](const Drawing::Loop& loop) {
                return std::ranges::any_of(loop, [&](const DrawnCurve& c) {
                    return isWall(c.patch)
                           && std::ranges::any_of(samples({c}, DISTANCE_SAMPLES), [&](const auto& p) {
                                  return !(fineRegion.distance(p) > 0.0);
                              });
                });
            };
            return touches(drawing.outline()) || std::ranges::any_of(drawing.holes(), touches)
                   || std::ranges::any_of(drawing.thin(), touches);
        };
        for (const FineRegion& fineRegion : regions)
        {
            const int inside = field::add(fineRegion.round ? "Ball" : "Box");
            field::setNumber(inside, "VIn", fineRegion.cell);
            field::setNumber(inside, "VOut", coarse);
            field::setNumber(inside, "Thickness", (coarse - fineRegion.cell) / SIZE_GROWTH);
            if (fineRegion.round)
            {
                field::setNumber(inside, "Radius", fineRegion.half.x());
                field::setNumber(inside, "XCenter", fineRegion.centre.x());
                field::setNumber(inside, "YCenter", fineRegion.centre.y());
            }
            else
            {
                field::setNumber(inside, "XMin", fineRegion.centre.x() - fineRegion.half.x());
                field::setNumber(inside, "XMax", fineRegion.centre.x() + fineRegion.half.x());
                field::setNumber(inside, "YMin", fineRegion.centre.y() - fineRegion.half.y());
                field::setNumber(inside, "YMax", fineRegion.centre.y() + fineRegion.half.y());
            }
            sizes.push_back(inside);
            if (reachesWall(fineRegion))  // the thin cells there must not be thicker than the others
                smallest = std::min(smallest, fineRegion.cell);
        }
        // Flow turns sharply around the end of a thin wall. Long thin cells cannot follow it there.
        const double tip = TIP_CELL * wallCell(config);
        if (std::vector<double> tips; tip > 0.0 && tip < smallest)
        {
            const std::vector<Joint> touching = joints(drawing);
            for (const Drawing::Loop& line : drawing.thin())
                for (const auto& [end, patch] : {std::pair(line.front().start, line.front().patch),
                                                 std::pair(line.back().end, line.back().patch)})
                    if (isWall(patch) && std::ranges::none_of(touching, [&, tipAt = end](const Joint& joint) {
                            return (joint.place - tipAt).norm() < same;
                        }))
                        tips.push_back(pointAt(end));
            if (!tips.empty())
            {
                const int distance = field::add("Distance");
                field::setNumbers(distance, "PointsList", tips);
                const int growing = field::add("Threshold");
                field::setNumber(growing, "InField", distance);
                field::setNumber(growing, "SizeMin", tip);
                field::setNumber(growing, "SizeMax", coarse);
                field::setNumber(growing, "DistMin", 0.0);
                field::setNumber(growing, "DistMax", (coarse - tip) / SIZE_GROWTH);
                sizes.push_back(growing);
            }
        }
        if (sizes.size() == 1)
            field::setAsBackgroundMesh(everywhere);
        else
        {
            const int finest = field::add("Min");
            field::setNumbers(finest, "FieldsList", sizes);
            field::setAsBackgroundMesh(finest);
        }

        int    layers = 0;
        double depth  = 0.0;
        if (const double first = wallCell(config); first > 0.0 && !walls.empty() && drawing.thin().empty())
        {
            layers = field::add("BoundaryLayer");
            field::setNumbers(layers, "CurvesList", walls);
            field::setNumbers(layers, "PointsList", ends);
            field::setNumbers(layers, "FanPointsList", corners);
            field::setNumber(layers, "Size", first);
            field::setNumber(layers, "Ratio", WALL_GROWTH);
            field::setNumber(layers, "Quads", 1);
            depth = std::max(first, std::min(LAYERS_DEPTH * smallest,
                                             GAP_SHARE * narrowestGap(drawing, rotor)));
            field::setNumber(layers, "Thickness", depth);
            field::setAsBoundaryLayer(layers);
            gmsh::option::setNumber("Mesh.BoundaryLayerFanElements", FAN_ELEMENTS);
        }
        gmsh::option::setNumber("Mesh.MeshSizeExtendFromBoundary", 0);
        gmsh::option::setNumber("Mesh.MeshSizeFromPoints", 0);
        gmsh::option::setNumber("Mesh.Algorithm", 6);  // frontal Delaunay
        // At some corners the thin cells of two walls cross ("Edge not recovered"), which depends on
        // where the last layer ends. A little less of them then works.
        for (int attempt = 1;; ++attempt)
        {
            try
            {
                gmsh::model::mesh::generate(2);
                break;
            }
            catch (const std::exception&)
            {
                if (layers == 0 || attempt == LAYER_ATTEMPTS)
                    throw;
                gmsh::model::mesh::clear();
                depth *= LAYER_RETREAT;
                field::setNumber(layers, "Thickness", depth);
            }
        }
        UnstructuredMesh mesh = copyPlaneMesh(surfaces, patches, thinWalls, fans);
        if (!drawing.thin().empty() && !isInOnePiece(mesh))
            throw std::invalid_argument("Drawing: thin walls close off a part of the domain, so no "
                                        "fluid can get there");

        if (const double first = wallCell(config); first > 0.0 && !drawing.thin().empty())
        {
            // Gmsh cannot do this where thin lines touch something.
            std::set<std::string> names;
            for (const auto& [curve, name] : patches)
                if (isWall(name))
                    names.insert(name);
            const auto isOnEdge = [&](const Vector2d& p) {
                const double r = rotor ? (p - rotor->axis()).norm() : 0.0;
                return rotor && (std::abs(r - rotor->radius()) < same
                                 || std::abs(r - rotor->innerRadius()) < same);
            };
            mesh = addPlaneLayers(mesh, names, {first, WALL_GROWTH, smallest, LAYERS_DEPTH * smallest},
                                  isOnEdge);
        }

        double covered = 0.0;
        for (int c = 0; c < mesh.numCells(); ++c)
            covered += mesh.cell(CellId{c}).volume;
        if (covered > OVERLAP * fluidArea(drawing))
            throw std::runtime_error("cells overlap. Make the cells smaller or leave out "
                                     "mesh.wall_cell");
        return mesh;
    }
    catch (const std::invalid_argument&)
    {
        throw;
    }
    catch (const std::exception& e)
    {
        throw std::runtime_error(std::string("Drawing: Gmsh could not mesh the domain: ")
                                 + e.what());
    }
#else
    (void)drawing;
    (void)config;
    throw std::runtime_error("Drawing: this build has no mesh generator; install Gmsh and build "
                             "again to run cases with a drawing");
#endif
}
