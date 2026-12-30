#include "ui/SketchPanel.hpp"

#include "ui/SketchView.hpp"
#include "ui/Style.hpp"
#include "ui/Widgets.hpp"

#include <QApplication>
#include <QComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <sstream>

namespace
{
constexpr int NAME_WIDTH = 112;

QLabel* heading(const QString& text)
{
    QLabel* title = Widgets::label(text, "title");
    title->setContentsMargins(0, 14, 0, 4);
    return title;
}

/// A bare field in a list. Both ends of a rename need its text as it was.
QLineEdit* field(const QString& objectName, const QString& text, const QString& accessible)
{
    auto* edit = makeOwned<QLineEdit>(text);
    edit->setObjectName(objectName);
    edit->setAccessibleName(accessible);
    edit->setFixedHeight(26);
    edit->setCursorPosition(0);
    return edit;
}

/// Button with one of the icons of the editor and a word.
class RuleButton : public QPushButton
{
public:
    RuleButton(const QString& icon, const QString& text) : QPushButton(text), m_icon(icon)
    {
        setFocusPolicy(Qt::TabFocus);
        setStyleSheet("text-align: left; padding-left: 28px;");
    }

protected:
    void paintEvent(QPaintEvent* event) override
    {
        QPushButton::paintEvent(event);
        QPainter painter(this);
        painter.setOpacity(isEnabled() ? 1.0 : 0.35);
        Style::paintIcon(painter, m_icon, QRectF(8, (height() - 14) / 2.0, 14, 14));
    }

private:
    QString m_icon;
};
}  // namespace

SketchPanel::SketchPanel(SketchEditor& editor, SketchView& view, QWidget* parent)
    : QWidget(parent), m_editor(editor), m_view(view)
{
    setObjectName("sketchPanel");
    setProperty("role", "panel");
    setAttribute(Qt::WA_StyledBackground);
    auto* layout = makeOwned<QVBoxLayout>(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto* head = makeOwned<QWidget>();
    auto* top  = makeOwned<QVBoxLayout>(head);
    top->setContentsMargins(16, 10, 12, 4);
    top->setSpacing(2);
    top->addWidget(Widgets::label("Sketch", "title"));
    m_state = Widgets::label(QString(), "secondary");
    m_state->setObjectName("sketchState");
    m_state->setWordWrap(true);
    top->addWidget(m_state);
    layout->addWidget(head);

    auto* scroll = makeOwned<QScrollArea>();
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFocusPolicy(Qt::NoFocus);
    auto* holder = makeOwned<QWidget>();
    holder->setProperty("role", "panel");
    m_pageHolder = makeOwned<QVBoxLayout>(holder);
    m_pageHolder->setContentsMargins(16, 0, 12, 16);
    m_pageHolder->setSpacing(0);
    m_pageHolder->addStretch(1);
    scroll->setWidget(holder);
    layout->addWidget(scroll, 1);

    QHBoxLayout* foot = nullptr;
    QWidget*     bar  = Widgets::strip("panel", 48, &foot);
    auto* done = Widgets::button("Save sketch", "Save the sketch and use it as the shape of the case");
    done->setObjectName("sketchDone");
    done->setProperty("kind", "main");
    auto* discard = Widgets::button("Close", "Close the sketch without saving what was changed");
    discard->setObjectName("sketchDiscard");
    foot->addWidget(done);
    foot->addWidget(discard);
    foot->addStretch(1);
    layout->addWidget(bar);
    connect(done, &QPushButton::clicked, this, &SketchPanel::finished);
    connect(discard, &QPushButton::clicked, this, &SketchPanel::discarded);

    connect(&m_editor, &SketchEditor::changed, this, &SketchPanel::refresh);
    connect(&m_editor, &SketchEditor::selectionChanged, this, &SketchPanel::refresh);
    refresh();
}

QString SketchPanel::selectionName() const
{
    const SketchEditor::Selection& chosen = m_editor.selection();
    const Sketch&                  s      = m_editor.sketch();
    if (chosen.isEmpty())
        return "Nothing selected";
    QStringList parts;
    const auto  count = [&parts](std::size_t n, const QString& one, const QString& many) {
        if (n > 0)
            parts << (n == 1 ? one : QString("%1 %2").arg(n).arg(many));
    };
    std::array<std::size_t, 4> kinds{};
    for (const CurveId id : chosen.curves)
        ++kinds[static_cast<std::size_t>(s.curve(id).kind)];
    count(kinds[0], "Line", "lines");
    count(kinds[1], "Arc", "arcs");
    count(kinds[2], "Circle", "circles");
    count(kinds[3], "Outline", "outlines");
    count(chosen.points.size(), "Point", "points");
    if (chosen.rules.size() == 1)
    {
        const SketchRule& rule = s.rules().at(chosen.rules[0]);
        parts << SketchEditor::ruleName(rule.kind)
                     + (rule.isDimension() ? " " + QString::fromStdString(rule.name) : QString());
    }
    else
        count(chosen.rules.size(), "", "rules");
    QString text = parts.join(", ").toLower();
    if (!text.isEmpty())
        text[0] = text[0].toUpper();
    return text;
}

void SketchPanel::refresh()
{
    if (m_busy)
        return;
    const QString problem = m_editor.problem();
    const int     freedom = m_editor.freedom();
    m_state->setText(!problem.isEmpty() ? problem
                     : freedom == 0     ? QString("Closed and fully defined.")
                                        : QString("Closed. It can still move in %1 way%2.")
                                              .arg(freedom)
                                              .arg(freedom > 1 ? "s" : ""));
    // Dragging changes places only, which the lists do not show, apart from the text of sizes.
    std::ostringstream text;
    m_editor.sketch().write(text);
    QString now = QString::fromStdString(text.str());
    now.remove(QRegularExpression("^(point|#).*$", QRegularExpression::MultilineOption));
    now.remove(QRegularExpression("@.*$", QRegularExpression::MultilineOption));
    for (const PointId id : m_editor.selection().points)
        now += QString(" p%1").arg(static_cast<int>(id));
    for (const CurveId id : m_editor.selection().curves)
        now += QString(" c%1").arg(static_cast<int>(id));
    for (const RuleId id : m_editor.selection().rules)
        now += QString(" r%1").arg(static_cast<int>(id));
    if (now == m_built)
        return;
    m_built = now;

    QWidget* focused = QApplication::focusWidget();
    const QString name = focused && m_page && m_page->isAncestorOf(focused) ? focused->objectName()
                                                                            : QString();
    if (m_page)
    {
        // It may hold the field whose signal got us here.
        for (QLineEdit* edit : m_page->findChildren<QLineEdit*>())
            edit->disconnect(this);
        m_page->hide();
        m_pageHolder->removeWidget(m_page);
        m_page->setParent(nullptr);  // so that nothing finds its fields any more
        m_page->deleteLater();
    }
    m_page       = makeOwned<QWidget>();
    m_page->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);  // scrolled, never squeezed
    auto* layout = makeOwned<QVBoxLayout>(m_page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(3);
    fillSelection(*layout);
    fillSides(*layout);
    fillSizes(*layout);
    m_pageHolder->insertWidget(0, m_page);
    // At once, or the lists show squeezed into the old height for a moment.
    m_page->show();
    layout->activate();
    m_pageHolder->activate();
    QWidget* holder = m_pageHolder->parentWidget();
    holder->resize(holder->width(), std::max(holder->height(), m_pageHolder->minimumSize().height()));
    if (!name.isEmpty())
        if (auto* again = m_page->findChild<QWidget*>(name))
        {
            m_busy = true;
            again->setFocus();
            m_busy = false;
        }
}

void SketchPanel::fillSelection(QVBoxLayout& layout)
{
    const SketchEditor::Selection& chosen = m_editor.selection();
    const Sketch&                  s      = m_editor.sketch();
    layout.addWidget(heading(selectionName()));
    if (chosen.isEmpty())
    {
        auto* help = Widgets::label("Select lines, circles or points to give them constraints. "
                                    "Shift adds to the selection.",
                                    "secondary");
        help->setWordWrap(true);
        layout.addWidget(help);
        return;
    }
    if (!chosen.curves.empty())
    {
        auto* row  = makeOwned<QHBoxLayout>();
        auto* side = makeOwned<ComboBox>();
        side->setObjectName("sketchSide");
        side->setAccessibleName("Side");
        side->setToolTip("The side of the flow that these belong to. Type a name for a new one.");
        side->setEditable(true);
        side->setFixedHeight(26);
        side->setInsertPolicy(QComboBox::NoInsert);
        for (const auto& [name, count] : m_editor.sides())
            side->addItem(name);
        for (const char* usual : {"inlet", "outlet", "wall", "symmetry"})
            if (side->findText(usual) < 0)
                side->addItem(usual);
        const std::string first = s.curve(chosen.curves[0]).side;
        const bool same = std::ranges::all_of(
            chosen.curves, [&](CurveId id) { return s.curve(id).side == first; });
        side->setEditText(same ? QString::fromStdString(first) : QString());
        const auto take = [this, side] {
            const std::string name   = side->currentText().trimmed().toStdString();
            const auto        curves = m_editor.selection().curves;
            if (name.empty() || std::ranges::all_of(curves, [&](CurveId id) {
                    return m_editor.sketch().curve(id).side == name;
                }))
                return;
            m_editor.change([&](Sketch& sketch) {
                for (const CurveId id : curves)
                    sketch.setSide(id, name);
                return SketchChange::DONE;
            });
        };
        connect(side, &QComboBox::activated, this, take);
        connect(side->lineEdit(), &QLineEdit::editingFinished, this, take);
        row->addWidget(makeOwned<QLabel>("Side"));
        row->addWidget(side, 1);
        layout.addLayout(row);
    }

    // What can be done with it.
    auto* grid = makeOwned<QGridLayout>();
    grid->setContentsMargins(0, 6, 0, 2);
    grid->setSpacing(4);
    int        at  = 0;
    const auto put = [&](QPushButton* b) {
        grid->addWidget(b, at / 2, at % 2);
        ++at;
    };
    for (const SketchRule::Kind kind : m_editor.offeredRules())
    {
        auto* b = makeOwned<RuleButton>(SketchEditor::ruleIcon(kind), SketchEditor::ruleName(kind));
        b->setObjectName(SketchEditor::ruleIcon(kind));
        connect(b, &QPushButton::clicked, this, [this, kind] { m_editor.addRule(kind); });
        put(b);
    }
    const auto action = [&](const char* icon, const QString& text, const QString& tip, auto run) {
        auto* b = makeOwned<RuleButton>(icon, text);
        b->setObjectName(QString(icon) + ":do");
        b->setToolTip(tip);
        connect(b, &QPushButton::clicked, this, run);
        put(b);
    };
    if (!chosen.curves.empty())
    {
        const bool helper = s.curve(chosen.curves[0]).construction;
        action("sketch:construction", helper ? "Real line" : "Construction",
               "Construction lines only help to draw; the flow does not see them", [this, helper] {
                   const auto curves = m_editor.selection().curves;
                   m_editor.change([&](Sketch& sketch) {
                       for (const CurveId id : curves)
                           sketch.setConstruction(id, !helper);
                       return SketchChange::DONE;
                   });
               });
        if (std::ranges::none_of(chosen.curves, [&](CurveId id) { return s.curve(id).isClosed(); }))
        {
            const bool thin = s.curve(chosen.curves[0]).thin;
            action("sketch:thin", thin ? "Outline side" : "Thin wall",
                   "A thin wall stands in the flow, which passes it on both sides. It can also be a fan",
                   [this, thin] {
                       const auto curves = m_editor.selection().curves;
                       m_editor.change([&](Sketch& sketch) {
                           for (const CurveId id : curves)
                               sketch.setThin(id, !thin);
                           return SketchChange::DONE;
                       });
                   });
        }
        if (chosen.curves.size() > 1 && s.curve(chosen.curves.back()).kind == SketchCurve::Kind::LINE)
            action("sketch:mirror", "Mirror", "Mirror the others in the line that was selected last",
                   [this] { mirror(); });
        if (chosen.points.size() == 1)
            action("sketch:copies", "Copies around",
                   "Repeat this outline around the selected point", [this] { addCopies(); });
    }
    layout.addLayout(grid);

    // What holds it already.
    for (const RuleId id : m_editor.rulesOfSelection())
    {
        const SketchRule& rule = s.rules().at(id);
        auto*             row  = makeOwned<QHBoxLayout>();
        row->setSpacing(4);
        auto* name = makeOwned<RuleButton>(
            SketchEditor::ruleIcon(rule.kind),
            SketchEditor::ruleName(rule.kind)
                + (rule.isDimension() ? " " + QString::fromStdString(rule.name) : QString()));
        name->setProperty("kind", "quiet");
        name->setAccessibleName("Select " + name->text());
        connect(name, &QPushButton::clicked, this, [this, id] { m_editor.pick(id, false); });
        auto* gone = Widgets::button("✕", "Remove this rule");
        gone->setObjectName(QString("removeRule:%1").arg(static_cast<int>(id)));
        gone->setAccessibleName("Remove " + name->text());
        gone->setProperty("kind", "quiet");
        gone->setFixedWidth(30);
        connect(gone, &QPushButton::clicked, this, [this, id] {
            m_editor.change([id](Sketch& sketch) {
                sketch.remove(id);
                return SketchChange::DONE;
            });
        });
        row->addWidget(name, 1);
        row->addWidget(gone);
        layout.addLayout(row);
    }
}

void SketchPanel::fillSides(QVBoxLayout& layout)
{
    const auto sides = m_editor.sides();
    if (sides.empty())
        return;
    layout.addWidget(heading("Sides"));
    for (const auto& [name, count] : sides)
    {
        auto* row  = makeOwned<QHBoxLayout>();
        auto* edit = field("side:" + name, name, "Name of the side " + name);
        connect(edit, &QLineEdit::editingFinished, this, [this, edit, name = name] {
            if (edit->text() != name && !m_editor.renameSide(name, edit->text()))
                edit->setText(name);
        });
        auto* show = Widgets::button(QString("%1 curve%2").arg(count).arg(count > 1 ? "s" : ""),
                                     "Select what belongs to this side");
        show->setObjectName("showSide:" + name);
        show->setProperty("kind", "quiet");
        show->setFixedWidth(84);
        connect(show, &QPushButton::clicked, this, [this, name = name] {
            SketchEditor::Selection chosen;
            for (const auto& [id, c] : m_editor.sketch().curves())
                if (!c.construction && c.side == name.toStdString())
                    chosen.curves.push_back(id);
            m_editor.select(chosen);
        });
        row->addWidget(edit, 1);
        row->addWidget(show);
        layout.addLayout(row);
    }
}

void SketchPanel::fillSizes(QVBoxLayout& layout)
{
    const Sketch& s = m_editor.sketch();
    const bool    any =
        std::ranges::any_of(s.rules(), [](const auto& r) { return r.second.isDimension(); });
    if (!any && s.patterns().empty())
        return;
    layout.addWidget(heading("Sizes"));
    for (const auto& [id, rule] : s.rules())
    {
        if (!rule.isDimension())
            continue;
        const QString key  = QString::number(static_cast<int>(id));
        const QString name = QString::fromStdString(rule.name);
        auto*         row  = makeOwned<QHBoxLayout>();
        row->setSpacing(6);
        auto* title = field("sizeName:" + key, name, "Name of the size " + name);
        title->setFixedWidth(NAME_WIDTH);
        connect(title, &QLineEdit::editingFinished, this, [this, title, id = id, name] {
            const std::string text = title->text().trimmed().toStdString();
            if (title->text() != name && !m_editor.change([&](Sketch& sketch) {
                    sketch.renameSize(id, text);
                    return SketchChange::DONE;
                }))
                title->setText(name);
        });
        const QString value = QString::number(s.sizeOf(id), 'g', 6);
        const QString size  = rule.reference ? value : QString::fromStdString(rule.size);
        auto*         edit  = field("size:" + key, size, name);
        edit->setAlignment(Qt::AlignRight);
        edit->setFont(Style::monoFont());
        edit->setEnabled(!rule.reference);
        edit->setToolTip(rule.reference
                             ? QString("Follows from the other sizes")
                             : "A number or a formula, such as 2 * width. Now " + value
                                   + (rule.kind == SketchRule::Kind::ANGLE ? "°" : " m"));
        connect(edit, &QLineEdit::editingFinished, this, [this, edit, id = id, size] {
            if (edit->text() != size && !m_editor.setSize(id, edit->text()))
                edit->setText(size);
        });
        row->addWidget(title);
        row->addWidget(edit, 1);
        auto* unit = Widgets::label(rule.kind == SketchRule::Kind::ANGLE ? "°" : "m", "secondary");
        unit->setFixedWidth(14);
        row->addWidget(unit);
        layout.addLayout(row);
    }
    int number = 0;
    for (const SketchPattern& pattern : s.patterns())
    {
        auto* row  = makeOwned<QHBoxLayout>();
        row->setSpacing(6);
        auto* title = makeOwned<QLabel>("Copies of " + QString::fromStdString(s.curve(pattern.curve).side));
        const QString count = QString::fromStdString(pattern.count);
        auto* edit = field(QString("copies:%1").arg(number++), count, title->text());
        edit->setAlignment(Qt::AlignRight);
        edit->setFont(Style::monoFont());
        edit->setToolTip("How many in all; 1 for no copies");
        connect(edit, &QLineEdit::editingFinished, this, [this, edit, pattern, count] {
            const std::string text = edit->text().trimmed().toStdString();
            if (edit->text() != count && !m_editor.change([&](Sketch& sketch) {
                    sketch.setPattern(pattern.curve, pattern.centre, text);
                    return SketchChange::DONE;
                }))
                edit->setText(count);
        });
        row->addWidget(title, 1);
        row->addWidget(edit, 1);
        row->addSpacing(20);
        layout.addLayout(row);
    }
}

void SketchPanel::addCopies()
{
    const SketchEditor::Selection chosen = m_editor.selection();
    if (chosen.curves.empty() || chosen.points.size() != 1)
        return;
    if (!m_editor.change([&](Sketch& sketch) {
            sketch.setPattern(chosen.curves[0], chosen.points[0], "6");
            return SketchChange::DONE;
        }))
        return;
    const auto last = m_editor.sketch().patterns().size() - 1;
    if (auto* edit = findChild<QLineEdit*>(QString("copies:%1").arg(last)))
    {
        edit->setFocus();
        edit->selectAll();
    }
}

void SketchPanel::mirror()
{
    std::vector<CurveId> curves = m_editor.selection().curves;
    if (curves.size() < 2)
        return;
    const CurveId axis = curves.back();
    curves.pop_back();
    m_editor.change([&](Sketch& sketch) { return sketch.mirror(curves, axis); });
}
