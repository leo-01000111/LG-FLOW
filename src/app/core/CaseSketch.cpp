#include "core/CaseSketch.hpp"

#include "core/CaseDocument.hpp"
#include "mesh/ShapeMesher.hpp"

#include <array>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace
{
using Eigen::Vector2d;
using Kind = SketchRule::Kind;

constexpr double      SAME         = 1e-9;  ///< Relative to the size of the domain.
constexpr std::array  SIDES{"bottom", "right", "top", "left"};

std::string text(double size) { return QString::number(size, 'g', 10).toStdString(); }

/// Adds a rule that is known to fit.
void hold(Sketch& s, SketchRule rule) { static_cast<void>(s.add(std::move(rule))); }

/// The rectangle of the domain, from the origin.
void addDomain(Sketch& s, double width, double height)
{
    const std::vector<CurveId> box = s.addRectangle({0.0, 0.0}, {width, height}, "wall");
    for (std::size_t k = 0; k < SIDES.size(); ++k)
        s.setSide(box[k], SIDES[k]);
    static_cast<void>(s.join(Sketch::ORIGIN, s.curve(box[0]).start));
    hold(s, {.kind = Kind::DISTANCE, .curves = {box[0]}, .name = "width", .size = text(width)});
    hold(s, {.kind = Kind::DISTANCE, .curves = {box[1]}, .name = "height", .size = text(height)});
}

/// The rectangle of the domain without a block that reaches one side of it, or two in a corner.
void addDomainWithout(Sketch& s, const Vector2d& size, const Vector2d& low, const Vector2d& high)
{
    struct Corner
    {
        Vector2d at;
        bool     block;  ///< The line that starts here belongs to the block.
        std::size_t side;
    };
    const double gap = SAME * size.maxCoeff();
    const std::array<Vector2d, 4> box{Vector2d(0.0, 0.0), Vector2d(size.x(), 0.0), size,
                                      Vector2d(0.0, size.y())};
    const auto reaches = [&](std::size_t side) {
        return side == 0   ? low.y() < gap
               : side == 1 ? high.x() > size.x() - gap
               : side == 2 ? high.y() > size.y() - gap
                           : low.x() < gap;
    };
    const Vector2d      block = high - low;
    std::vector<Corner> corners;
    for (std::size_t k = 0; k < 4; ++k)
    {
        const std::size_t before = (k + 3) % 4, after = (k + 1) % 4;
        const Vector2d    along = (box[after] - box[k]).normalized();
        const Vector2d    in(-along.y(), along.x());
        const double      length = std::abs(along.dot(block)), depth = std::abs(in.dot(block));
        if (reaches(k) && reaches(before))
        {
            corners.push_back({box[k] + depth * in, true, k});
            corners.push_back({box[k] + depth * in + length * along, true, k});
            corners.push_back({box[k] + length * along, false, k});
        }
        else
            corners.push_back({box[k], false, k});
        if (reaches(k) && !reaches(before) && !reaches(after))
        {
            const double   from  = std::min(along.dot(low - box[k]), along.dot(high - box[k]));
            const Vector2d start = box[k] + from * along;
            corners.push_back({start, true, k});
            corners.push_back({start + depth * in, true, k});
            corners.push_back({start + depth * in + length * along, true, k});
            corners.push_back({start + length * along, false, k});
        }
    }

    std::vector<PointId> points;
    for (const Corner& corner : corners)
        points.push_back(s.addPoint(corner.at));
    std::array<std::optional<CurveId>, 2> across, blockAcross;  // first lines along x and along y
    std::optional<CurveId>                offset;               // from a corner to the block
    for (std::size_t k = 0; k < corners.size(); ++k)
    {
        const Corner&     corner = corners[k];
        const std::size_t next   = (k + 1) % corners.size();
        const Vector2d    way    = corners[next].at - corner.at;
        const std::size_t axis   = std::abs(way.x()) > std::abs(way.y()) ? 0 : 1;
        const CurveId     line   = s.addLine(points[k], points[next],
                                             corner.block ? "shape" : SIDES[corner.side]);
        hold(s, {.kind = axis == 0 ? Kind::HORIZONTAL : Kind::VERTICAL, .curves = {line}});
        if (corner.block)
        {
            // Both ends of a block in the middle of a side go equally deep.
            if (blockAcross[axis])
                hold(s, {.kind = Kind::EQUAL, .curves = {*blockAcross[axis], line}});
            else
                blockAcross[axis] = line;
        }
        else if (way.norm() > size[static_cast<Eigen::Index>(axis)] - gap)
        {
            if (!across[axis])
                across[axis] = line;
        }
        else if (corners[next].block && corners[(next + 2) % corners.size()].block)
            offset = line;
    }
    for (std::size_t k = 0; k < corners.size(); ++k)
        if (corners[k].at.x() < gap)
        {
            hold(s, {.kind = Kind::VERTICAL, .points = {Sketch::ORIGIN, points[k]}});
            break;
        }
    for (std::size_t k = 0; k < corners.size(); ++k)
        if (corners[k].at.y() < gap)
        {
            hold(s, {.kind = Kind::HORIZONTAL, .points = {Sketch::ORIGIN, points[k]}});
            break;
        }
    const auto name = [&](const std::optional<CurveId>& line, const char* word, double length) {
        if (line)
            hold(s, {.kind = Kind::DISTANCE, .curves = {*line}, .name = word, .size = text(length)});
    };
    name(across[0], "width", size.x());
    name(across[1], "height", size.y());
    name(blockAcross[0], "block_width", block.x());
    name(blockAcross[1], "block_height", block.y());
    if (offset)
        hold(s, {.kind = Kind::DISTANCE, .curves = {*offset}});
}

/// A circle at its place.
void addCircle(Sketch& s, const Vector2d& place, double diameter)
{
    const PointId centre = s.addPoint(place);
    const CurveId circle = s.addCircle(centre, 0.5 * diameter, "shape");
    hold(s, {.kind = Kind::DIAMETER, .curves = {circle}, .name = "diameter", .size = text(diameter)});
    for (const Kind kind : {Kind::DISTANCE_X, Kind::DISTANCE_Y})
        hold(s, {.kind = kind, .points = {Sketch::ORIGIN, centre}});
}
}  // namespace

Sketch sketchOf(const CaseDocument& document)
{
    Sketch         s;
    const Vector2d size(document.width(), document.height());
    if (!document.hasShape())
    {
        addDomain(s, size.x(), size.y());
        return s;
    }
    const QString type = document.value("shape.type").toLower();
    if (type == "circle")
    {
        addDomain(s, size.x(), size.y());
        addCircle(s, {document.value("shape.x").toDouble(), document.value("shape.y").toDouble()},
                  document.value("shape.width").toDouble());
        return s;
    }

    const std::vector<Vector2d> outline = document.shapeOutline();
    if (outline.size() < 3)
        throw std::invalid_argument("the shape of this case is not complete");
    if (ShapeMesher::touchesEdge(document.toConfig()))
    {
        addDomainWithout(s, size, outline[0], outline[2]);
        return s;
    }
    addDomain(s, size.x(), size.y());
    const CurveId        floor = s.curves().begin()->first;
    if (outline.size() > Sketch::MOST_CORNERS)
    {
        // The chord and its angle. With the floor as the second line the nose goes up.
        const CurveId shape = s.addOutline(outline, "shape");
        hold(s, {.kind = Kind::DISTANCE, .curves = {shape}, .name = "chord"});
        hold(s, {.kind = Kind::ANGLE, .curves = {shape, floor}, .name = "angle"});
        for (const Kind kind : {Kind::DISTANCE_X, Kind::DISTANCE_Y})
            hold(s, {.kind = kind, .points = {Sketch::ORIGIN, s.curve(shape).start}});
        return s;
    }
    std::vector<PointId> corners;
    std::vector<CurveId> lines;
    for (const Vector2d& p : outline)
        corners.push_back(s.addPoint(p));
    for (std::size_t k = 0; k < corners.size(); ++k)
        lines.push_back(s.addLine(corners[k], corners[(k + 1) % corners.size()], "shape"));
    if (type != "rectangle")
        return s;

    if (const double angle = document.value("shape.angle").toDouble(); std::abs(angle) > 0.0)
    {
        for (std::size_t k = 0; k < 3; ++k)
            hold(s, {.kind = Kind::PERPENDICULAR, .curves = {lines[k], lines[k + 1]}});
        hold(s, {.kind = Kind::ANGLE, .curves = {floor, lines[0]}});
    }
    else
        for (std::size_t k = 0; k < 4; ++k)
            hold(s, {.kind = k % 2 == 0 ? Kind::HORIZONTAL : Kind::VERTICAL, .curves = {lines[k]}});
    hold(s, {.kind = Kind::DISTANCE, .curves = {lines[0]}, .name = "block_width",
             .size = text((outline[1] - outline[0]).norm())});
    hold(s, {.kind = Kind::DISTANCE, .curves = {lines[1]}, .name = "block_height",
             .size = text((outline[2] - outline[1]).norm())});
    for (const Kind kind : {Kind::DISTANCE_X, Kind::DISTANCE_Y})
        hold(s, {.kind = kind, .points = {Sketch::ORIGIN, corners[0]}});
    return s;
}
