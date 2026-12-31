#pragma once

#include "mesh/DrawingMesher.hpp"

#include <Eigen/Dense>
#include <filesystem>
#include <istream>
#include <map>
#include <optional>
#include <ostream>
#include <set>
#include <string>
#include <vector>

/** @brief Number of a point, a curve or a rule in a Sketch. It stays the same when others go. */
enum class PointId : int
{
};
enum class CurveId : int
{
};
enum class RuleId : int
{
};

/** @brief A line, arc, circle or outline between points of a sketch. */
struct SketchCurve
{
    enum class Kind
    {
        LINE,
        ARC,     ///< Counter-clockwise from start to end.
        CIRCLE,  ///< Only has a centre and a radius.
        /// Closed, through many corners, such as an airfoil. Start and end carry it: it moves, turns
        /// and scales with them.
        OUTLINE
    };

    Kind        kind{Kind::LINE};
    PointId     start{};
    PointId     end{};
    PointId     centre{};
    double      radius{0.0};          ///< Of a circle [m].
    std::string side{};               ///< Name of the patch it belongs to.
    bool        construction{false};  ///< Only helps to draw; not an edge of the fluid.
    bool        thin{false};          ///< A wall or fan without thickness, with fluid on both sides.
    /// Of an OUTLINE: its corners, where (0, 0) is the start and (1, 0) the end.
    std::vector<Eigen::Vector2d> corners{};

    /** @brief True if it goes straight from its start to its end, or stands on such a line. */
    [[nodiscard]] bool hasDirection() const { return kind == Kind::LINE || kind == Kind::OUTLINE; }
    /** @brief True if it has a centre and a radius. */
    [[nodiscard]] bool isRound() const { return kind == Kind::ARC || kind == Kind::CIRCLE; }
    /** @brief True if it is closed without other curves. */
    [[nodiscard]] bool isClosed() const { return kind == Kind::CIRCLE || kind == Kind::OUTLINE; }
    /** @brief True if it is a part of a closed outline: neither thin nor only a help. */
    [[nodiscard]] bool isEdge() const { return !construction && !thin; }
};

/** @brief Something that stays true while the sketch changes: a constraint or a dimension. */
struct SketchRule
{
    enum class Kind
    {
        HORIZONTAL,     ///< A line or two points. Here and below an outline can stand for the line
                        ///< between its ends, where only the direction or the length matters.
        VERTICAL,       ///< A line or two points.
        PARALLEL,       ///< Two lines.
        PERPENDICULAR,  ///< Two lines.
        TANGENT,        ///< Two curves, at most one of them a line.
        EQUAL,          ///< Two lines of the same length, or two round ones of the same radius.
        CONCENTRIC,     ///< Two round curves.
        ON_CURVE,       ///< A point on a curve or its extension.
        MIDPOINT,       ///< A point in the middle of a line.
        SYMMETRIC,      ///< Two points, on either side of a line.
        FIXED,          ///< A point stays where it is.
        DISTANCE,       ///< Two points, a point and a line, two lines, or the length of a line [m].
        DISTANCE_X,     ///< From the first point to the second, or along a line [m].
        DISTANCE_Y,     ///< From the first point to the second, or along a line [m].
        RADIUS,         ///< [m]
        DIAMETER,       ///< [m]
        ANGLE           ///< Between two lines [degrees].
    };

    Kind                 kind{Kind::HORIZONTAL};
    std::vector<PointId> points{};
    std::vector<CurveId> curves{};
    std::string          name{};          ///< Of a dimension; others can use it.
    std::string          size{};          ///< Of a dimension: a number or an expression.
    bool                 reference{false};  ///< Only shows its size, which follows from the rest.
    bool                 turned{false};     ///< Of an ANGLE: the second line counts from its end.
    Eigen::Vector2d      place{0.0, 0.0};   ///< Where a FIXED point is.
    std::optional<Eigen::Vector2d> label{};  ///< Of a dimension: its place on the drawing [m].

    /** @brief True if it has a size. */
    [[nodiscard]] bool isDimension() const { return kind >= Kind::DISTANCE; }
};

/** @brief Copies of a closed outline or of thin lines that hang together, evenly around a point. */
struct SketchPattern
{
    CurveId     curve{};      ///< Any curve of the outline.
    PointId     centre{};
    std::string count{"2"};  ///< How many in all: a number or an expression.
};

/** @brief What became of a change to a sketch. */
enum class SketchChange
{
    DONE,
    REFERENCE,  ///< The rest already gives this size. The dimension is there and shows it.
    REDUNDANT,  ///< Already true because of the rest. Nothing changed.
    CONFLICT    ///< It contradicts the rest, or has no solution. Nothing changed.
};

/**
 * @brief A 2D outline with holes, held together by constraints and dimensions.
 *
 * This is the geometry behind a drawing editor. Curves share points, so an outline is closed when
 * its last line ends in the first point. Every change that adds a rule or a size moves the points
 * until all rules hold, as little as possible, or leaves the sketch as it was.
 * Sketches are values: a copy is all that undo needs.
 *
 * Point 0 is the origin, which never moves.
 */
class Sketch
{
public:
    Sketch();

    /** @brief Of a loop whose corners are still handy to edit one by one. */
    static constexpr std::size_t MOST_CORNERS = 80;

    /** @brief The point (0, 0). */
    static constexpr PointId ORIGIN{0};

    /** @name What is in it */
    ///@{
    [[nodiscard]] const std::map<PointId, Eigen::Vector2d>& points() const { return m_points; }
    [[nodiscard]] const std::map<CurveId, SketchCurve>&     curves() const { return m_curves; }
    [[nodiscard]] const std::map<RuleId, SketchRule>&       rules() const { return m_rules; }
    [[nodiscard]] const std::vector<SketchPattern>&         patterns() const { return m_patterns; }
    [[nodiscard]] const Eigen::Vector2d& point(PointId id) const { return m_points.at(id); }
    [[nodiscard]] const SketchCurve&     curve(CurveId id) const { return m_curves.at(id); }
    /** @brief Radius of an arc or a circle [m]. */
    [[nodiscard]] double radius(CurveId id) const;
    /** @brief A curve as drawn from its start, or from its end. Not for circles and outlines. */
    [[nodiscard]] DrawnCurve drawn(CurveId id, bool forward) const;
    /** @brief A circle or an outline as drawn. */
    [[nodiscard]] Drawing::Loop loopOf(CurveId id) const;
    /** @brief The size that a dimension has as drawn now [m or degrees]. */
    [[nodiscard]] double measure(const SketchRule& rule) const;
    /** @brief The size that a dimension asks for. @throws std::invalid_argument for a bad one. */
    [[nodiscard]] double sizeOf(RuleId id) const;
    ///@}

    /** @name Drawing. New curves only follow the rules that are added to them. */
    ///@{
    PointId addPoint(const Eigen::Vector2d& position);
    /** @throws std::invalid_argument here and below for unknown points or a bad name. */
    CurveId addLine(PointId start, PointId end, const std::string& side);
    /** @brief Counter-clockwise. The end moves onto the circle through the start. */
    CurveId addArc(PointId centre, PointId start, PointId end, const std::string& side);
    CurveId addCircle(PointId centre, double radius, const std::string& side);
    /**
     * @brief A closed outline as one piece. The two corners that lie farthest apart become its ends,
     *        the left one first, so an airfoil is held by its chord.
     */
    CurveId addOutline(const std::vector<Eigen::Vector2d>& corners, const std::string& side);
    /** @brief Two horizontal and two vertical lines; the first one is at the bottom. */
    std::vector<CurveId> addRectangle(const Eigen::Vector2d& corner,
                                      const Eigen::Vector2d& opposite, const std::string& side);
    void setConstruction(CurveId id, bool construction);
    /**
     * @brief Makes a line or arc thin: a wall or a fan in the fluid, no part of an outline.
     * @throws std::invalid_argument for a curve that is closed.
     */
    void setThin(CurveId id, bool thin);
    /** @brief Removes a curve, with the rules and points that only it used. */
    void remove(CurveId id);
    void remove(RuleId id);
    ///@}

    /** @name Rules */
    ///@{
    /**
     * @brief Adds a constraint or a dimension. A dimension without a size gets the one it has now,
     *        and one without a name gets a free one. An angle is the one at the corner of its lines,
     *        whichever way they were drawn.
     * @param added Set to its number, unless nothing changed.
     * @throws std::invalid_argument if it does not fit what it points at.
     */
    [[nodiscard]] SketchChange add(SketchRule rule, RuleId* added = nullptr);

    /** @brief True if add() would accept what a rule points at. */
    [[nodiscard]] bool fits(const SketchRule& rule) const;

    /** @brief Puts the text of a dimension somewhere on the drawing. */
    void placeLabel(RuleId id, const Eigen::Vector2d& place);

    /** @brief Gives a dimension another size. @throws std::invalid_argument for a bad one. */
    [[nodiscard]] SketchChange setSize(RuleId id, const std::string& size);

    /** @brief Makes two points one. Not possible if a curve would lose its length. */
    [[nodiscard]] SketchChange join(PointId kept, PointId gone);

    /**
     * @brief Rounds the corner between two lines.
     *
     * The corner stays as a point on both lines, so that dimensions to it still hold.
     * @param size Radius: a number or an expression [m].
     */
    [[nodiscard]] SketchChange fillet(PointId corner, const std::string& size);

    /**
     * @brief Cuts away the piece of a curve between its neighbouring crossings with others.
     *
     * The ends that this leaves stay on the curves that were crossed. A curve that crosses nothing
     * goes as a whole, and a circle becomes an arc.
     * @param at A place on the piece.
     */
    [[nodiscard]] SketchChange trim(CurveId id, const Eigen::Vector2d& at);

    /** @brief Mirrors curves in a line, and keeps the two sides symmetric. */
    [[nodiscard]] SketchChange mirror(const std::vector<CurveId>& curves, CurveId axis);

    /** @brief Copies the outline that a curve is part of around a point; 1 for no copies. */
    void setPattern(CurveId curve, PointId centre, const std::string& count);
    /** @brief All copies as they come out, without the curves they are copies of. */
    [[nodiscard]] std::vector<DrawnCurve> copies() const;
    ///@}

    /** @name Names */
    ///@{
    /** @brief Renames one side everywhere. An existing name joins the two. */
    void renameSide(const std::string& from, const std::string& to);
    /** @brief Puts one curve on a side, new or not. */
    void setSide(CurveId id, const std::string& side);
    /** @brief Renames a dimension, also where other sizes use it. */
    void renameSize(RuleId id, const std::string& name);
    ///@}

    /** @name Moving and what is left to move */
    ///@{
    /** @brief Moves a point as near to a place as the rules allow. */
    void drag(PointId id, const Eigen::Vector2d& to);
    /** @brief Moves a circle's edge so that its radius changes, as far as the rules allow. */
    void dragRadius(CurveId id, double radius);
    /** @brief How many ways the sketch can still move; 0 if it is fully defined. */
    [[nodiscard]] int freedom() const;
    /** @brief Points that can still move. */
    [[nodiscard]] std::vector<PointId> freePoints() const;
    /** @brief Arcs and circles whose size, position or ends can still change, and free lines. */
    [[nodiscard]] std::vector<CurveId> freeCurves() const;
    ///@}

    /** @name Files and meshes */
    ///@{
    /**
     * @brief The closed outlines and the thin lines, copies included. The largest outline is the
     *        outside, the rest are holes.
     * @throws std::invalid_argument saying where an outline is open or splits up.
     */
    [[nodiscard]] Drawing drawing() const;

    /**
     * @brief A sketch of an existing drawing. Lines that run straight across or up, and curves
     *        that join smoothly, get rules that keep them so. A loop of more than MOST_CORNERS
     *        lines on one side becomes an outline in one piece.
     */
    [[nodiscard]] static Sketch from(const Drawing& drawing);

    /** @brief Reads what write() wrote. @throws std::invalid_argument with the line. */
    [[nodiscard]] static Sketch read(std::istream& in);
    [[nodiscard]] static Sketch read(const std::filesystem::path& file);
    /** @brief Writes it as text, one point, curve or rule per line, in metres. */
    void write(std::ostream& out) const;
    /** @brief True for the name of a sketch: it ends in `.sketch`. */
    [[nodiscard]] static bool isSketch(const std::filesystem::path& file);
    ///@}

private:
    friend class SketchSolver;

    /** @brief Checks that a rule points at the right things. */
    void check(const SketchRule& rule) const;
    /** @brief Checks the names and sizes of all dimensions. */
    void checkSizes() const;
    [[nodiscard]] double sizeOf(const std::string& expression) const;
    /// `known` keeps the sizes used so far, so that each is computed once.
    [[nodiscard]] double sizeOf(const std::string& expression, std::map<std::string, double>& known, int depth) const;
    [[nodiscard]] std::vector<std::vector<CurveId>> outlines() const;
    /** @brief All curves of its kind, thin or not, that hang together with this one. */
    [[nodiscard]] std::set<CurveId> outlineOf(CurveId id) const;
    /** @brief Removes those of the points that no curve and no copies use, with their rules. */
    void removeLoose(std::set<PointId> points);

    struct Crossing;
    /** @brief Where other curves cross or touch a curve, in its direction. */
    [[nodiscard]] std::vector<Crossing> crossings(CurveId id) const;

    std::map<PointId, Eigen::Vector2d> m_points;
    std::map<CurveId, SketchCurve>     m_curves;
    std::map<RuleId, SketchRule>       m_rules;
    std::vector<SketchPattern>         m_patterns;
    int                                m_nextPoint{1};
    int                                m_nextCurve{1};
    int                                m_nextRule{1};
};

/** @brief True for a 2D shape to mesh: a drawing or a sketch. */
[[nodiscard]] bool isShape(const std::filesystem::path& file);

/** @brief Reads either kind. @throws std::invalid_argument if it is not a closed shape. */
[[nodiscard]] Drawing readShape(const std::filesystem::path& file);
