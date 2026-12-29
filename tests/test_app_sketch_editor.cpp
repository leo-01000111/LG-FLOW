// The state of the sketch editor, without its widgets.
#include "core/SketchEditor.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <vector>

namespace
{
using Kind = SketchRule::Kind;

/// Four loose lines around a crooked square.
Sketch crooked()
{
    Sketch                     s;
    const std::vector<PointId> p{s.addPoint({0.0, 0.0}), s.addPoint({1.0, 0.1}),
                                 s.addPoint({1.1, 1.0}), s.addPoint({0.1, 0.9})};
    for (std::size_t k = 0; k < p.size(); ++k)
        static_cast<void>(s.addLine(p[k], p[(k + 1) % p.size()], k == 0 ? "inlet" : "wall"));
    return s;
}

std::vector<CurveId> curvesOf(const SketchEditor& editor)
{
    std::vector<CurveId> ids;
    for (const auto& [id, curve] : editor.sketch().curves())
        ids.push_back(id);
    return ids;
}

bool offers(const SketchEditor& editor, Kind kind)
{
    return std::ranges::count(editor.offeredRules(), kind) > 0;
}
}  // namespace

TEST(SketchEditor, AddRule_TwoLinesHorizontal_IsOneStepOfUndo)
{
    SketchEditor editor;
    editor.start(crooked());
    const auto ids = curvesOf(editor);
    editor.select({.curves = {ids[0], ids[2]}});
    ASSERT_TRUE(offers(editor, Kind::HORIZONTAL));
    EXPECT_TRUE(editor.addRule(Kind::HORIZONTAL));
    EXPECT_EQ(editor.sketch().rules().size(), 2U);
    EXPECT_FALSE(offers(editor, Kind::HORIZONTAL)) << "it holds already";
    editor.undo();
    EXPECT_TRUE(editor.sketch().rules().empty());
    EXPECT_FALSE(editor.isChanged());
    editor.redo();
    EXPECT_EQ(editor.sketch().rules().size(), 2U);
}

TEST(SketchEditor, Change_ThatThrows_LeavesTheSketchAndSaysWhy)
{
    SketchEditor editor;
    editor.start(crooked());
    int failures = 0;
    QObject::connect(&editor, &SketchEditor::failed, [&failures] { ++failures; });
    EXPECT_FALSE(editor.renameSide("wall", "two words"));
    EXPECT_EQ(failures, 1);
    EXPECT_FALSE(editor.canUndo());
    EXPECT_EQ(editor.sides().size(), 2U);
}

TEST(SketchEditor, RenamedSides_AfterTwoRenamesAndUndo_GoFromFirstToLast)
{
    using Names = std::vector<std::pair<QString, QString>>;
    SketchEditor editor;
    editor.start(crooked());
    EXPECT_TRUE(editor.renameSide("inlet", "door"));
    EXPECT_TRUE(editor.renameSide("door", "gate"));
    EXPECT_EQ(editor.renamedSides(), (Names{{"inlet", "gate"}}));
    editor.undo();
    EXPECT_EQ(editor.renamedSides(), (Names{{"inlet", "door"}}));
}

TEST(SketchEditor, RemoveSelected_OneLine_OpensTheOutline)
{
    SketchEditor editor;
    editor.start(crooked());
    EXPECT_TRUE(editor.problem().isEmpty());
    editor.pick(curvesOf(editor)[1], false);
    editor.removeSelected();
    EXPECT_TRUE(editor.selection().isEmpty());
    EXPECT_FALSE(editor.problem().isEmpty());
    EXPECT_EQ(editor.openEnds().size(), 2U);
}

TEST(SketchEditor, SetSize_NameAndFormula_ChangesBoth)
{
    SketchEditor editor;
    editor.start(crooked());
    const CurveId line = curvesOf(editor)[0];
    ASSERT_TRUE(editor.change([line](Sketch& s) {
        return s.add({.kind = Kind::DISTANCE, .points = {}, .curves = {line}});
    }));
    const RuleId size = editor.sketch().rules().begin()->first;
    EXPECT_LE(editor.sketch().rules().at(size).size.size(), 7U) << "it is rounded";
    EXPECT_TRUE(editor.setSize(size, "width = 3 / 2"));
    EXPECT_EQ(editor.sketch().rules().at(size).name, "width");
    EXPECT_NEAR(editor.sketch().sizeOf(size), 1.5, 1e-9);
    EXPECT_FALSE(editor.setSize(size, "3 / 0"));
    EXPECT_NEAR(editor.sketch().sizeOf(size), 1.5, 1e-9);
}
