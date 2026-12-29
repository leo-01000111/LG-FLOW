#include "ui/SketchPane.hpp"

#include "mesh/ShapeMesher.hpp"
#include "ui/SketchView.hpp"
#include "ui/Style.hpp"
#include "ui/Widgets.hpp"

#include <QButtonGroup>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include <exception>
#include <filesystem>

SketchPane::SketchPane(SketchEditor& editor, QWidget* parent) : QWidget(parent)
{
    setProperty("role", "view");
    setAttribute(Qt::WA_StyledBackground);
    auto* layout = makeOwned<QVBoxLayout>(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    m_view = makeOwned<SketchView>(editor);

    QHBoxLayout* row = nullptr;
    QWidget*     bar = Widgets::strip("view", 42, &row);
    row->setSpacing(2);
    struct Tool
    {
        SketchTool  tool;
        const char* icon;
        const char* name;
        const char* tip;
        bool        gap;  ///< Before it.
    };
    auto* group = makeOwned<QButtonGroup>(this);
    for (const Tool& t :
         {Tool{SketchTool::SELECT, "sketch:select", "Select", "Select and move (S)", false},
          Tool{SketchTool::LINE, "sketch:line", "Line", "Lines, one after the other (L)", true},
          Tool{SketchTool::ARC, "sketch:arc", "Arc", "Arc by its ends and a place on it (A)", false},
          Tool{SketchTool::CIRCLE, "sketch:circle", "Circle", "Circle (C)", false},
          Tool{SketchTool::RECTANGLE, "sketch:rectangle", "Rectangle", "Rectangle (R)", false},
          Tool{SketchTool::SIZE, "sketch:size", "Size", "Size of a line or a circle, or between two things (D)", true},
          Tool{SketchTool::FILLET, "sketch:fillet", "Fillet", "Round a corner (F)", true},
          Tool{SketchTool::TRIM, "sketch:trim", "Trim", "Cut away a piece up to where others cross (T)", false}})
    {
        if (t.gap)
            row->addSpacing(12);
        auto* b = Widgets::iconButton(t.icon, t.name, t.tip);
        b->setObjectName(QString("tool:") + t.name);
        b->setCheckable(true);
        b->setChecked(t.tool == SketchTool::SELECT);
        b->setProperty("kind", "tool");
        group->addButton(b, static_cast<int>(t.tool));
        connect(b, &QPushButton::clicked, this, [this, tool = t.tool] {
            m_view->setTool(tool);
            m_view->setFocus();
        });
        row->addWidget(b);
        if (t.tool == SketchTool::RECTANGLE)
        {
            auto* outline = Widgets::iconButton("sketch:outline", "Outline from a file",
                                                "Outline from a file of points, such as an airfoil");
            outline->setObjectName("insertOutline");
            outline->setProperty("kind", "tool");
            connect(outline, &QPushButton::clicked, this, [this] { insertOutline(); });
            row->addWidget(outline);
        }
    }
    connect(m_view, &SketchView::toolChanged, group,
            [group](SketchTool tool) { group->button(static_cast<int>(tool))->setChecked(true); });
    row->addSpacing(12);
    auto* rules = Widgets::iconButton("rule:perpendicular", "Constraints", "Show the constraints on the drawing");
    rules->setObjectName("showRules");
    rules->setCheckable(true);
    rules->setChecked(true);
    rules->setProperty("kind", "tool");
    connect(rules, &QPushButton::toggled, m_view, &SketchView::setRulesShown);
    row->addWidget(rules);
    auto* fit = Widgets::iconButton("sketch:fit", "Show all", "Show the whole sketch (Home)");
    fit->setProperty("kind", "tool");
    connect(fit, &QPushButton::clicked, m_view, &SketchView::fit);
    row->addWidget(fit);
    row->addSpacing(10);
    m_hint = Widgets::label(QString(), "secondary");
    m_hint->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    row->addWidget(m_hint, 1);
    layout->addWidget(bar);

    m_message = makeOwned<QLabel>();
    m_message->setObjectName("sketchMessage");
    m_message->setProperty("role", "refused");
    m_message->setWordWrap(true);
    m_message->hide();
    layout->addWidget(m_message);
    layout->addWidget(m_view, 1);

    connect(m_view, &SketchView::hintChanged, m_hint, [this](const QString& text) {
        m_hint->setText(text);
        m_hint->setToolTip(text);
    });
    connect(&editor, &SketchEditor::failed, this, &SketchPane::showMessage);
    connect(&editor, &SketchEditor::changed, m_message, &QWidget::hide);
}

void SketchPane::insertOutline(QString file)
{
    if (file.isEmpty())
        file = QFileDialog::getOpenFileName(this, "Outline from a file", QString(),
                                            "Points (*.txt *.dat *.csv);;All files (*)");
    if (file.isEmpty())
        return;
    try
    {
        m_view->insertOutline(ShapeMesher::readOutline(std::filesystem::path(file.toStdWString())));
        m_view->setFocus();
    }
    catch (const std::exception&)
    {
        showMessage("This file cannot be read as an outline. It needs one point per line, as two "
                    "numbers in metres, and at least 3 points.");
    }
}

void SketchPane::showMessage(const QString& text)
{
    m_message->setText(text);
    m_message->show();
}
