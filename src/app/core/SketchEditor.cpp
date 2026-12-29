#include "core/SketchEditor.hpp"

#include <algorithm>
#include <array>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace
{
using Kind = SketchRule::Kind;

constexpr std::size_t MAX_STEPS = 300;  ///< Of undo.

struct KindText
{
    Kind        kind;
    const char* name;
    const char* icon;
};

constexpr std::array<KindText, 17> KINDS{{
    {Kind::HORIZONTAL, "Horizontal", "rule:horizontal"},
    {Kind::VERTICAL, "Vertical", "rule:vertical"},
    {Kind::PARALLEL, "Parallel", "rule:parallel"},
    {Kind::PERPENDICULAR, "Perpendicular", "rule:perpendicular"},
    {Kind::TANGENT, "Tangent", "rule:tangent"},
    {Kind::EQUAL, "Equal", "rule:equal"},
    {Kind::CONCENTRIC, "Concentric", "rule:concentric"},
    {Kind::ON_CURVE, "On the curve", "rule:on"},
    {Kind::MIDPOINT, "In the middle", "rule:middle"},
    {Kind::SYMMETRIC, "Symmetric", "rule:symmetric"},
    {Kind::FIXED, "Fixed", "rule:fixed"},
    {Kind::DISTANCE, "Length", "sketch:size"},
    {Kind::DISTANCE_X, "Width", "sketch:size"},
    {Kind::DISTANCE_Y, "Height", "sketch:size"},
    {Kind::RADIUS, "Radius", "sketch:size"},
    {Kind::DIAMETER, "Diameter", "sketch:size"},
    {Kind::ANGLE, "Angle", "sketch:size"},
}};

const KindText& textOf(Kind kind) { return *std::ranges::find(KINDS, kind, &KindText::kind); }

/// "Sketch: the outline is open" as a sentence.
QString sentence(const std::exception& e)
{
    QString text = QString::fromStdString(e.what());
    if (text.startsWith("Sketch: "))
        text.remove(0, 8);
    return text.left(1).toUpper() + text.mid(1) + (text.endsWith('.') ? "" : ".");
}

template <typename Id>
bool has(const std::vector<Id>& ids, Id id)
{
    return std::ranges::find(ids, id) != ids.end();
}

template <typename Id>
void toggle(std::vector<Id>& ids, Id id)
{
    if (std::erase(ids, id) == 0)
        ids.push_back(id);
}

std::string written(const Sketch& sketch)
{
    std::ostringstream out;
    sketch.write(out);
    return out.str();
}
}  // namespace

QString SketchEditor::ruleName(Kind kind) { return textOf(kind).name; }

QString SketchEditor::ruleIcon(Kind kind) { return textOf(kind).icon; }

void SketchEditor::start(Sketch sketch)
{
    m_now = {std::move(sketch), {}};
    for (const auto& [id, c] : m_now.sketch.curves())
        m_now.names.emplace(c.side, c.side);
    m_done.clear();
    m_undone.clear();
    m_dragged.reset();
    m_selection = {};
    refresh();
    emit selectionChanged();
    emit changed();
}

void SketchEditor::push(State before)
{
    m_done.push_back(std::move(before));
    if (m_done.size() > MAX_STEPS)
        m_done.erase(m_done.begin());
    m_undone.clear();
}

bool SketchEditor::change(const std::function<SketchChange(Sketch&)>& action)
{
    State before = m_now;
    try
    {
        const SketchChange result = action(m_now.sketch);
        if (result == SketchChange::CONFLICT || result == SketchChange::REDUNDANT)
        {
            m_now = std::move(before);
            emit failed(result == SketchChange::REDUNDANT
                            ? "That is so already because of the other rules."
                            : "That contradicts the other rules, or leaves no room.");
            return false;
        }
    }
    catch (const std::invalid_argument& e)
    {
        m_now = std::move(before);
        emit failed(sentence(e));
        return false;
    }
    push(std::move(before));
    refresh();
    emit changed();
    return true;
}

void SketchEditor::beginDrag() { m_dragged = m_now; }

void SketchEditor::dragTo(const std::function<void(Sketch&)>& action)
{
    if (!m_dragged)
        return;
    action(m_now.sketch);
    // Moving things does not change what is free, only whether sides cross.
    emit changed();
}

void SketchEditor::endDrag()
{
    if (!m_dragged)
        return;
    State before = std::move(*m_dragged);
    m_dragged.reset();
    if (written(before.sketch) == written(m_now.sketch))
        return;
    push(std::move(before));
    refresh();
    emit changed();
}

void SketchEditor::removeSelected()
{
    if (m_selection.isEmpty())
        return;
    const Selection gone = m_selection;
    const bool done = change([&gone](Sketch& sketch) {
        for (const RuleId id : gone.rules)
            if (sketch.rules().contains(id))
                sketch.remove(id);
        for (const CurveId id : gone.curves)
            if (sketch.curves().contains(id))
                sketch.remove(id);
        // A point goes with the curves that end in it, but a centre belongs to its curve.
        for (const PointId id : gone.points)
        {
            std::vector<CurveId> ending;
            for (const auto& [curve, c] : sketch.curves())
                if ((c.kind != SketchCurve::Kind::CIRCLE && (c.start == id || c.end == id))
                    || (c.isRound() && c.centre == id))
                    ending.push_back(curve);
            for (const CurveId curve : ending)
                sketch.remove(curve);
        }
        return SketchChange::DONE;
    });
    if (done)
        select({});
}

std::vector<Kind> SketchEditor::offeredRules() const
{
    std::vector<Kind> offered;
    if (m_selection.isEmpty())
        return offered;
    for (const KindText& text : KINDS)
    {
        SketchRule rule{.kind = text.kind, .points = m_selection.points, .curves = m_selection.curves};
        if (rule.isDimension())
            continue;
        const bool level = text.kind == Kind::HORIZONTAL || text.kind == Kind::VERTICAL;
        const bool each  = level && m_selection.points.empty() && !m_selection.curves.empty()
                          && std::ranges::all_of(m_selection.curves, [&](CurveId id) {
                                 return sketch().fits({.kind = text.kind, .curves = {id}});
                             });
        // Not what holds already, and nothing horizontal that is vertical.
        const auto has = [this](Kind kind, const std::vector<PointId>& points,
                                const std::vector<CurveId>& curves) {
            return std::ranges::any_of(sketch().rules(), [&](const auto& r) {
                return r.second.kind == kind && r.second.points == points && r.second.curves == curves;
            });
        };
        if (each)
        {
            const Kind across = text.kind == Kind::HORIZONTAL ? Kind::VERTICAL : Kind::HORIZONTAL;
            const auto line   = [&](Kind kind) { return [&has, kind](CurveId id) { return has(kind, {}, {id}); }; };
            if (std::ranges::all_of(m_selection.curves, line(text.kind))
                || std::ranges::any_of(m_selection.curves, line(across)))
                continue;
        }
        else if (has(text.kind, rule.points, rule.curves))
            continue;
        if (each || sketch().fits(rule))
            offered.push_back(text.kind);
    }
    return offered;
}

bool SketchEditor::addRule(Kind kind)
{
    const Selection chosen = m_selection;
    return change([&chosen, kind](Sketch& sketch) {
        if (kind != Kind::HORIZONTAL && kind != Kind::VERTICAL)
            return sketch.add({.kind = kind, .points = chosen.points, .curves = chosen.curves});
        if (!chosen.points.empty())
            return sketch.add({.kind = kind, .points = chosen.points});
        SketchChange result = SketchChange::REDUNDANT;
        for (const CurveId id : chosen.curves)
        {
            const SketchChange one = sketch.add({.kind = kind, .curves = {id}});
            if (one == SketchChange::CONFLICT)
                return one;
            if (one == SketchChange::DONE)
                result = one;
        }
        return result;
    });
}

bool SketchEditor::setSize(RuleId id, const QString& text)
{
    const auto        equals = text.indexOf('=');
    const std::string name   = equals < 0 ? "" : text.left(equals).trimmed().toStdString();
    // A comma is how some languages write the decimal point.
    const std::string size = text.mid(equals + 1).trimmed().replace(',', '.').toStdString();
    const SketchRule  was  = sketch().rules().at(id);
    if (size.empty() || ((name.empty() || name == was.name) && size == was.size))
        return true;
    return change([&](Sketch& sketch) {
        if (!name.empty())
            sketch.renameSize(id, name);
        return was.reference || size == was.size ? SketchChange::DONE : sketch.setSize(id, size);
    });
}

bool SketchEditor::renameSide(const QString& from, const QString& to)
{
    if (from == to)
        return true;
    const std::string old = from.toStdString(), name = to.trimmed().toStdString();
    return change([&](Sketch& sketch) {
        sketch.renameSide(old, name);
        for (auto& [first, now] : m_now.names)
            if (now == old)
                now = name;
        return SketchChange::DONE;
    });
}

void SketchEditor::undo()
{
    endDrag();
    if (m_done.empty())
        return;
    m_undone.push_back(std::move(m_now));
    m_now = std::move(m_done.back());
    m_done.pop_back();
    refresh();
    emit selectionChanged();
    emit changed();
}

void SketchEditor::redo()
{
    endDrag();
    if (m_undone.empty())
        return;
    m_done.push_back(std::move(m_now));
    m_now = std::move(m_undone.back());
    m_undone.pop_back();
    refresh();
    emit selectionChanged();
    emit changed();
}

void SketchEditor::select(const Selection& selection)
{
    m_selection = selection;
    emit selectionChanged();
}

void SketchEditor::pick(PointId id, bool more)
{
    Selection next = more ? m_selection : Selection{};
    toggle(next.points, id);
    select(next);
}

void SketchEditor::pick(CurveId id, bool more)
{
    Selection next = more ? m_selection : Selection{};
    toggle(next.curves, id);
    select(next);
}

void SketchEditor::pick(RuleId id, bool more)
{
    Selection next = more ? m_selection : Selection{};
    toggle(next.rules, id);
    select(next);
}

bool SketchEditor::isSelected(PointId id) const { return has(m_selection.points, id); }
bool SketchEditor::isSelected(CurveId id) const { return has(m_selection.curves, id); }
bool SketchEditor::isSelected(RuleId id) const { return has(m_selection.rules, id); }
bool SketchEditor::isFree(PointId id) const { return has(m_freePoints, id); }
bool SketchEditor::isFree(CurveId id) const { return has(m_freeCurves, id); }

std::vector<RuleId> SketchEditor::rulesOfSelection() const
{
    std::vector<RuleId> found;
    for (const auto& [id, rule] : sketch().rules())
        if (isSelected(id)
            || std::ranges::any_of(rule.curves, [&](CurveId c) { return isSelected(c); })
            || std::ranges::any_of(rule.points, [&](PointId p) { return isSelected(p); }))
            found.push_back(id);
    return found;
}

std::vector<std::pair<QString, int>> SketchEditor::sides() const
{
    std::map<std::string, int> count;
    for (const auto& [id, c] : sketch().curves())
        if (!c.construction)
            ++count[c.side];
    std::vector<std::pair<QString, int>> result;
    for (const auto& [name, curves] : count)
        result.emplace_back(QString::fromStdString(name), curves);
    return result;
}

std::vector<std::pair<QString, QString>> SketchEditor::sideNames() const
{
    std::vector<std::pair<QString, QString>> result;
    for (const auto& [first, now] : m_now.names)
        result.emplace_back(QString::fromStdString(first), QString::fromStdString(now));
    return result;
}

std::vector<std::pair<QString, QString>> SketchEditor::renamedSides() const
{
    std::vector<std::pair<QString, QString>> result;
    for (const auto& [first, now] : m_now.names)
        if (first != now && !m_now.names.contains(now))
            result.emplace_back(QString::fromStdString(first), QString::fromStdString(now));
    return result;
}

void SketchEditor::refresh()
{
    const Sketch& s = sketch();
    std::erase_if(m_selection.points, [&](PointId id) { return !s.points().contains(id); });
    std::erase_if(m_selection.curves, [&](CurveId id) { return !s.curves().contains(id); });
    std::erase_if(m_selection.rules, [&](RuleId id) { return !s.rules().contains(id); });
    m_freedom    = s.freedom();
    m_freePoints = m_freedom > 0 ? s.freePoints() : std::vector<PointId>{};
    m_freeCurves = m_freedom > 0 ? s.freeCurves() : std::vector<CurveId>{};

    std::map<PointId, int> meeting;
    for (const auto& [id, c] : s.curves())
        if (!c.construction && !c.isClosed())
        {
            ++meeting[c.start];
            ++meeting[c.end];
        }
    m_openEnds.clear();
    for (const auto& [id, count] : meeting)
        if (count == 1)
            m_openEnds.push_back(id);

    m_problem.clear();
    if (sides().empty())
        m_problem = "Nothing is drawn yet.";
    else if (!m_openEnds.empty())
        m_problem = QString("The outline is open at %1 marked place%2.")
                        .arg(m_openEnds.size())
                        .arg(m_openEnds.size() > 1 ? "s" : "");
    else
        try
        {
            const std::string crossing = s.drawing().problem();
            if (!crossing.empty())
                m_problem = sentence(std::invalid_argument(crossing));
        }
        catch (const std::invalid_argument& e)
        {
            m_problem = sentence(e);
        }
}
