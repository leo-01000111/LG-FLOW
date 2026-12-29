// Draws in the sketch editor of the app window with clicks and key presses (offscreen platform).
#include "AppWindowHelpers.hpp"
#include "ui/FlowView.hpp"
#include "ui/MainWindow.hpp"
#include "ui/SketchView.hpp"

#include <QComboBox>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPushButton>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTest>
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <numbers>

namespace
{
using Eigen::Vector2d;

/// A window with an empty sketch and the drawing surface to click on.
struct Drawing2D
{
    std::unique_ptr<MainWindow> window = openWindow();
    SketchView*                 view{nullptr};

    explicit Drawing2D(bool empty = true)
    {
        EXPECT_TRUE(window->editSketch());
        view = window->findChild<SketchView*>();
        if (empty)
            window->sketch().start(Sketch{});
        view->fit();
        QCoreApplication::processEvents();
    }
    [[nodiscard]] const Sketch& sketch() const { return window->sketch().sketch(); }
    [[nodiscard]] QPoint at(double x, double y) const { return view->pixelOf(Vector2d(x, y)).toPoint(); }
    void click(double x, double y, Qt::KeyboardModifiers keys = {}) const
    {
        QTest::mouseMove(view, at(x, y));
        QTest::mouseClick(view, Qt::LeftButton, keys, at(x, y));
    }
    void drag(double x1, double y1, double x2, double y2) const
    {
        QTest::mousePress(view, Qt::LeftButton, {}, at(x1, y1));
        for (int k = 1; k <= 4; ++k)
        {
            const QPointF p = view->pixelOf(Vector2d(x1 + 0.25 * k * (x2 - x1), y1 + 0.25 * k * (y2 - y1)));
            QMouseEvent move(QEvent::MouseMove, p, view->mapToGlobal(p), Qt::NoButton, Qt::LeftButton, {});
            QCoreApplication::sendEvent(view, &move);
        }
        QTest::mouseRelease(view, Qt::LeftButton, {}, at(x2, y2));
    }
    [[nodiscard]] int rules(SketchRule::Kind kind) const
    {
        return static_cast<int>(std::ranges::count_if(
            sketch().rules(), [kind](const auto& r) { return r.second.kind == kind; }));
    }
    [[nodiscard]] double area() const
    {
        return std::abs(::Drawing::area(sketch().drawing().outline()));
    }
};
}  // namespace

TEST(SketchEditing, Lines_ClickedAround_CloseAndGetTheirRules)
{
    Drawing2D d;
    QTest::keyClick(d.view, Qt::Key_L);
    d.click(0.0, 0.0);
    d.click(0.8, 0.0);
    d.click(0.8, 0.5);
    d.click(0.2, 0.6);
    EXPECT_FALSE(d.window->sketch().problem().isEmpty());
    d.click(0.0, 0.0);
    EXPECT_TRUE(d.window->sketch().problem().isEmpty()) << d.window->sketch().problem().toStdString();
    EXPECT_EQ(d.sketch().curves().size(), 4U);
    EXPECT_EQ(d.sketch().points().size(), 4U) << "the origin is a corner";
    EXPECT_EQ(d.rules(SketchRule::Kind::HORIZONTAL), 1);
    EXPECT_EQ(d.rules(SketchRule::Kind::VERTICAL), 1);
    // The row has ended, so the next click begins another one.
    d.click(0.5, 0.2);
    EXPECT_EQ(d.sketch().curves().size(), 4U);
}

TEST(SketchEditing, TypedSizes_RectangleAndCircle_AreKept)
{
    Drawing2D d;
    QTest::keyClick(d.view, Qt::Key_R);
    d.click(0.0, 0.0);
    QTest::mouseMove(d.view, d.at(0.3, 0.2));
    QTest::keyClicks(d.view, "0.9");
    QTest::keyClick(d.view, Qt::Key_Tab);
    QTest::keyClicks(d.view, "0.6");
    QTest::keyClick(d.view, Qt::Key_Return);
    ASSERT_EQ(d.sketch().curves().size(), 4U);
    EXPECT_NEAR(d.area(), 0.54, 1e-9);
    EXPECT_EQ(d.window->sketch().freedom(), 0) << "one corner is the origin";
    QTest::keyClick(d.view, Qt::Key_C);
    d.click(0.4, 0.3);
    QTest::mouseMove(d.view, d.at(0.5, 0.35));
    QTest::keyClicks(d.view, "0.25");
    QTest::keyClick(d.view, Qt::Key_Return);
    ASSERT_EQ(d.sketch().curves().size(), 5U);
    EXPECT_NEAR(d.sketch().radius(d.sketch().curves().rbegin()->first), 0.125, 1e-9);
    EXPECT_EQ(d.sketch().drawing().holes().size(), 1U);
}

TEST(SketchEditing, SizeTool_LineThenEmptyPlace_AsksForTheSize)
{
    Drawing2D d;
    QTest::keyClick(d.view, Qt::Key_R);
    d.click(0.0, 0.0);
    d.click(0.8, 0.4);
    QTest::keyClick(d.view, Qt::Key_D);
    d.click(0.4, 0.0);
    d.click(0.4, -0.12);
    auto* box = d.window->findChild<QLineEdit*>("sketchSize");
    ASSERT_NE(box, nullptr);
    ASSERT_TRUE(box->isVisible());
    box->selectAll();
    QTest::keyClicks(box, "length = 1.0");
    QTest::keyClick(box, Qt::Key_Return);
    EXPECT_FALSE(box->isVisible());
    ASSERT_EQ(d.rules(SketchRule::Kind::DISTANCE), 1);
    EXPECT_EQ(d.sketch().rules().rbegin()->second.name, "length");
    EXPECT_NEAR(d.area(), 0.4, 1e-9);
    // A size that cannot be leaves the sketch alone and says so.
    d.view->editSize(d.sketch().rules().rbegin()->first);
    box->selectAll();
    QTest::keyClicks(box, "-1");
    QTest::keyClick(box, Qt::Key_Return);
    EXPECT_NEAR(d.area(), 0.4, 1e-9);
    EXPECT_TRUE(d.window->findChild<QLabel*>("sketchMessage")->isVisible());
    QTest::keyClick(box, Qt::Key_Escape);
    EXPECT_FALSE(box->isVisible());
}

TEST(SketchEditing, Drag_CornerAndCircle_MoveAndUndoAsOneStep)
{
    Drawing2D d;
    QTest::keyClick(d.view, Qt::Key_R);
    d.click(0.0, 0.0);
    d.click(0.8, 0.4);
    QTest::keyClick(d.view, Qt::Key_C);
    d.click(0.4, 0.2);
    d.click(0.5, 0.2);
    QTest::keyClick(d.view, Qt::Key_Escape);
    EXPECT_EQ(d.view->tool(), SketchTool::SELECT);
    d.drag(0.8, 0.4, 1.0, 0.6);
    EXPECT_NEAR(d.area(), 0.6, 0.02);
    d.window->undo();
    EXPECT_NEAR(d.area(), 0.32, 1e-9);
    d.window->redo();
    EXPECT_NEAR(d.area(), 0.6, 0.02);
}

TEST(SketchEditing, FilletAndTrim_ClickedOnTheDrawing_ChangeTheOutline)
{
    Drawing2D d;
    QTest::keyClick(d.view, Qt::Key_R);
    d.click(0.0, 0.0);
    d.click(0.8, 0.4);
    QTest::keyClick(d.view, Qt::Key_F);
    d.click(0.8, 0.4);
    auto* box = d.window->findChild<QLineEdit*>("sketchSize");
    ASSERT_TRUE(box->isVisible());
    box->selectAll();
    QTest::keyClicks(box, "0.1");
    QTest::keyClick(box, Qt::Key_Return);
    EXPECT_NEAR(d.area(), 0.32 - (1.0 - 0.25 * std::numbers::pi) * 0.01, 1e-6);
    // A circle over the left side, and all but one outline cut away.
    QTest::keyClick(d.view, Qt::Key_C);
    d.click(0.0, 0.2);
    d.click(0.1, 0.2);
    QTest::keyClick(d.view, Qt::Key_T);
    d.click(0.0, 0.25);
    d.click(0.1, 0.2);
    EXPECT_TRUE(d.window->sketch().problem().isEmpty()) << d.window->sketch().problem().toStdString();
    EXPECT_NEAR(d.area(), 0.32 - (1.0 - 0.25 * std::numbers::pi) * 0.01 + 0.5 * std::numbers::pi * 0.01, 1e-3);
}

TEST(SketchEditing, Arc_FromALineNearlySmooth_IsTangent)
{
    Drawing2D d;
    QTest::keyClick(d.view, Qt::Key_L);
    d.click(0.0, 0.0);
    d.click(0.5, 0.0);
    QTest::keyClick(d.view, Qt::Key_A);
    d.click(0.5, 0.0);
    d.click(0.5, 0.4);
    d.click(0.7, 0.2);
    ASSERT_EQ(d.sketch().curves().size(), 2U);
    EXPECT_EQ(d.rules(SketchRule::Kind::TANGENT), 1);
    EXPECT_NEAR(d.sketch().radius(d.sketch().curves().rbegin()->first), 0.2, 1e-6);
}

TEST(SketchEditing, Panel_SelectedLines_OffersRulesAndRenames)
{
    Drawing2D d;
    QTest::keyClick(d.view, Qt::Key_L);
    d.click(0.0, 0.0);
    d.click(0.8, 0.1);
    d.click(0.7, 0.5);
    d.click(0.1, 0.6);
    d.click(0.0, 0.0);
    QTest::keyClick(d.view, Qt::Key_S);
    d.click(0.4, 0.05);
    d.click(0.4, 0.55, Qt::ShiftModifier);
    ASSERT_EQ(d.window->sketch().selection().curves.size(), 2U);
    auto* parallel = d.window->findChild<QPushButton*>("rule:parallel");
    ASSERT_NE(parallel, nullptr);
    parallel->click();
    EXPECT_EQ(d.rules(SketchRule::Kind::PARALLEL), 1);
    EXPECT_EQ(d.window->sketch().rulesOfSelection().size(), 1U);
    auto* side = d.window->findChild<QLineEdit*>("side:wall");
    ASSERT_NE(side, nullptr);
    side->setFocus();
    side->selectAll();
    QTest::keyClicks(side, "hull");
    QTest::keyClick(side, Qt::Key_Return);
    EXPECT_EQ(d.sketch().curves().begin()->second.side, "hull");
}

TEST(SketchEditing, Finish_CavityWithARenamedSide_KeepsItsConditions)
{
    const QTemporaryDir folder;
    Drawing2D           d(false);
    ASSERT_TRUE(d.window->sketch().renameSide("top", "lid"));
    QTest::keyClick(d.view, Qt::Key_C);
    d.click(0.5, 0.5);
    d.click(0.6, 0.5);
    // An open sketch is not computed, and nothing of it is lost.
    d.window->setStage(Stage::PHYSICS);
    d.window->startRun();
    EXPECT_FALSE(d.window->isRunning());
    EXPECT_EQ(d.window->stage(), Stage::GEOMETRY);
    ASSERT_TRUE(d.window->isSketching());
    const QString file = folder.filePath("shape.sketch");
    ASSERT_TRUE(d.window->finishSketch(file));
    EXPECT_FALSE(d.window->isSketching());
    EXPECT_TRUE(QFileInfo::exists(file));
    d.window->setStage(Stage::PHYSICS);
    EXPECT_NE(row(*d.window, "patch:lid"), nullptr);
    d.window->selectObject("patch:lid");
    auto* speed = d.window->findChild<QLineEdit*>("bc.lid.value_x");
    ASSERT_NE(speed, nullptr);
    EXPECT_EQ(speed->text().toDouble(), 1.0);
    runSteps(*d.window, 3);
    EXPECT_FALSE(d.window->isRunning());
    // Opened again it is the same sketch.
    ASSERT_TRUE(d.window->editSketch());
    EXPECT_EQ(d.sketch().curves().size(), 5U);
}

TEST(SketchEditing, Finish_OpenOutline_StaysOpen)
{
    const QTemporaryDir folder;
    Drawing2D           d;
    QTest::keyClick(d.view, Qt::Key_L);
    d.click(0.0, 0.0);
    d.click(0.8, 0.0);
    EXPECT_FALSE(d.window->finishSketch(folder.filePath("shape.sketch")));
    EXPECT_TRUE(d.window->isSketching());
    EXPECT_FALSE(QFileInfo::exists(folder.filePath("shape.sketch")));
    EXPECT_TRUE(d.window->findChild<QLabel*>("sketchMessage")->isVisible());
}

TEST(SketchEditing, Panel_ManySizes_ScrollsInsteadOfSqueezing)
{
    Drawing2D d;
    ASSERT_TRUE(d.window->sketch().change([](Sketch& s) {
        for (int k = 0; k < 24; ++k)
        {
            const CurveId line = s.addLine(s.addPoint({0.1 * k, 0.2}), s.addPoint({0.1 * k, 0.5 + 0.01 * k}), "wall");
            static_cast<void>(s.add({.kind = SketchRule::Kind::DISTANCE, .curves = {line}}));
        }
        return SketchChange::DONE;
    }));
    QTest::qWait(50);
    const auto fields = d.window->findChildren<QLineEdit*>(QRegularExpression("^size:"));
    ASSERT_EQ(fields.size(), 24);
    for (int k = 1; k < fields.size(); ++k)
        EXPECT_GE(fields[k]->mapTo(d.window.get(), QPoint()).y()
                      - fields[k - 1]->mapTo(d.window.get(), QPoint()).y(),
                  fields[k]->height());
}

TEST(SketchEditing, CreateCase_DrawnNozzle_RunsAfterTheInletGetsItsSpeed)
{
    const QTemporaryDir folder;
    Drawing2D           d(false);
    NewCase             wanted;
    wanted.name   = "My nozzle";
    wanted.width  = 0.4;
    wanted.height = 0.2;
    ASSERT_TRUE(d.window->createCase(wanted, folder.path()));
    ASSERT_TRUE(d.window->isSketching());
    EXPECT_EQ(d.view->tool(), SketchTool::LINE);
    EXPECT_GT(d.at(0.4, 0.0).x(), d.view->width() / 2) << "the scale fits the size";
    const auto side = [&](double x, double y, const QString& name) {
        QTest::keyClick(d.view, Qt::Key_S);
        d.click(x, y);
        auto* box = d.window->findChild<QComboBox*>("sketchSide");
        ASSERT_NE(box, nullptr);
        box->setFocus();
        box->lineEdit()->selectAll();
        QTest::keyClicks(box->lineEdit(), name);
        QTest::keyClick(box->lineEdit(), Qt::Key_Return);
    };
    d.click(0.0, 0.0);
    d.click(0.4, 0.05);
    d.click(0.4, 0.15);
    d.click(0.0, 0.2);
    d.click(0.0, 0.0);
    side(0.0, 0.1, "inlet");
    side(0.4, 0.1, "outlet");
    ASSERT_TRUE(d.window->finishSketch()) << "no question where to";
    EXPECT_TRUE(QFileInfo::exists(folder.filePath("My nozzle/My nozzle.sketch")));
    // Nothing moves yet.
    d.window->startRun();
    EXPECT_FALSE(d.window->isRunning());
    EXPECT_EQ(d.window->stage(), Stage::PHYSICS);
    d.window->selectObject("patch:inlet");
    auto* speed = d.window->findChild<QLineEdit*>("bc.inlet.value_x");
    ASSERT_NE(speed, nullptr);
    speed->setFocus();
    speed->selectAll();
    QTest::keyClicks(speed, "0.01");
    QTest::keyClick(speed, Qt::Key_Return);
    runSteps(*d.window, 3);
    // Ctrl+S writes the case without asking, since it is the user's own.
    QTest::keyClick(d.window.get(), Qt::Key_S, Qt::ControlModifier);
    QFile file(folder.filePath("My nozzle/My nozzle.lgflow"));
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const QByteArray text = file.readAll();
    EXPECT_TRUE(text.contains("mesh.file = My nozzle.sketch")) << text.toStdString();
    EXPECT_TRUE(text.contains("bc.outlet.type = OUTLET"));
}

TEST(MeshOnTheDrawing, Side_ClickedInGeometry_TakesACellSize)
{
    const auto window = openWindow();
    ASSERT_TRUE(window->openCase(casesRoot() + "/fan/case.cfg"));
    window->selectObject("mesh");
    auto*      view  = window->findChild<FlowView*>();
    const auto count = [&] {
        const auto* shown = window->findChild<QLineEdit*>("=cells");
        return shown ? shown->text().toInt() : 0;
    };
    const int cells = count();
    ASSERT_GT(cells, 0);
    // The inlet is a circle of 0.07 m around the axis, which is 0.4 m from the left and 0.37 up.
    QTest::mouseClick(view, Qt::LeftButton, {}, view->pixelOf({0.4, 0.44}).toPoint());
    auto* size = window->findChild<QLineEdit*>("mesh.cell.inlet");
    ASSERT_NE(size, nullptr);
    EXPECT_TRUE(size->hasFocus());
    size->selectAll();
    QTest::keyClicks(size, "0.002");
    QTest::keyClick(size, Qt::Key_Return);
    QTest::qWait(50);
    EXPECT_GT(count(), cells + 100);
    window->undo();
    // Gmsh may give a few cells more or less for the same settings.
    EXPECT_NEAR(count(), cells, 0.02 * cells);
}

TEST(MeshOnTheDrawing, MakeTheMesh_Pressed_ShowsThinCellsUntilAChange)
{
    const auto window = openWindow();
    ASSERT_TRUE(window->openCase(casesRoot() + "/fan/case.cfg"));
    window->selectObject("mesh");
    auto* make = window->findChild<QPushButton*>("makeMesh");
    ASSERT_NE(make, nullptr);
    ASSERT_TRUE(make->isVisible());
    const auto count = [&] { return window->findChild<QLineEdit*>("=cells")->text().toInt(); };
    const int  quick = count();
    QTest::mouseClick(make, Qt::LeftButton);
    EXPECT_FALSE(make->isEnabled());
    EXPECT_TRUE(QTest::qWaitFor([&] { return make->text() == "Mesh made"; }, 60000));
    EXPECT_GT(count(), 2 * quick);
    // Thicker first cells make another mesh.
    auto* first = window->findChild<QLineEdit*>("mesh.wall_cell");
    ASSERT_NE(first, nullptr);
    first->selectAll();
    QTest::keyClicks(first, "1e-5");
    QTest::keyClick(first, Qt::Key_Return);
    EXPECT_TRUE(make->isEnabled());
    EXPECT_NEAR(count(), quick, 0.02 * quick);
}
