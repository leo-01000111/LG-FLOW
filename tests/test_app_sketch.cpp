// Draws in the sketch editor of the app window with clicks and key presses (offscreen platform).
#include "AppWindowHelpers.hpp"
#include "ui/FlowView.hpp"
#include "ui/MainWindow.hpp"
#include "ui/SketchPane.hpp"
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
#include <QWheelEvent>
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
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

TEST(SketchEditing, Arc_FromAnArcNearlySmooth_IsTangent)
{
    Drawing2D d;
    QTest::keyClick(d.view, Qt::Key_L);
    d.click(0.0, 0.0);
    d.click(0.5, 0.0);
    QTest::keyClick(d.view, Qt::Key_A);
    d.click(0.5, 0.0);
    d.click(0.5, 0.4);
    d.click(0.7, 0.2);
    // On from the top of the first arc with half its radius. The place is on no grid line.
    d.click(0.5, 0.4);
    d.click(0.5, 0.2);
    d.click(0.403, 0.303);
    EXPECT_EQ(d.sketch().curves().size(), 3U);
    EXPECT_EQ(d.rules(SketchRule::Kind::TANGENT), 2);
    EXPECT_NEAR(d.sketch().radius(d.sketch().curves().rbegin()->first), 0.1, 1e-6);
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

// Follows docs/tutorials/fan.md, so that its steps are known to work.
TEST(SketchTutorial, Fan_DrawnFromNothing_IsTheShippedOne)
{
    const QTemporaryDir folder;
    Drawing2D           d(false);
    NewCase             wanted;
    wanted.name      = "My fan";
    wanted.width     = 0.7;
    wanted.height    = 0.7;
    wanted.turbulent = true;
    ASSERT_TRUE(d.window->createCase(wanted, folder.path()));
    const auto key  = [&](Qt::Key k) { QTest::keyClick(d.view, k); };
    const auto pick = [&](const Vector2d& a, const Vector2d& b) {
        key(Qt::Key_S);
        key(Qt::Key_Escape);
        d.click(a.x(), a.y());
        d.click(b.x(), b.y(), Qt::ShiftModifier);
    };
    const auto press = [&](const char* name) {
        auto* b = d.window->findChild<QPushButton*>(name);
        ASSERT_NE(b, nullptr) << name;
        b->click();
    };
    // Clicks one or two things, then the place of the text, and types.
    const auto size = [&](const std::vector<Vector2d>& things, const Vector2d& text, const char* typed) {
        key(Qt::Key_D);
        for (const Vector2d& p : things)
            d.click(p.x(), p.y());
        d.click(text.x(), text.y());
        auto* box = d.window->findChild<QLineEdit*>("sketchSize");
        ASSERT_TRUE(box->isVisible()) << typed;
        box->selectAll();
        QTest::keyClicks(box, typed);
        QTest::keyClick(box, Qt::Key_Return);
        EXPECT_FALSE(box->isVisible()) << typed << ": "
            << d.window->findChild<QLabel*>("sketchMessage")->text().toStdString();
        key(Qt::Key_Escape);
    };
    const auto name = [&](const char* side) {  // of what is selected
        auto* box = d.window->findChild<QComboBox*>("sketchSide");
        ASSERT_NE(box, nullptr) << side;
        box->setFocus();
        box->lineEdit()->selectAll();
        QTest::keyClicks(box->lineEdit(), side);
        QTest::keyClick(box->lineEdit(), Qt::Key_Return);
    };
    const auto side = [&](const Vector2d& on, const char* called) {
        key(Qt::Key_S);
        key(Qt::Key_Escape);
        d.click(on.x(), on.y());
        name(called);
    };

    // The inlet around the origin, and room around it.
    key(Qt::Key_C);
    d.click(0.0, 0.0);
    QTest::mouseMove(d.view, d.at(0.1, 0.05));
    QTest::keyClicks(d.view, "0.14");
    key(Qt::Key_Return);
    key(Qt::Key_Home);
    for (int k = 0; k < 40 && d.at(0.0, -0.5).y() > d.view->height(); ++k)
    {
        const QPointF middle(0.5 * d.view->width(), 0.5 * d.view->height());
        QWheelEvent   turn(middle, d.view->mapToGlobal(middle), {}, {0, -120}, Qt::NoButton, {},
                           Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(d.view, &turn);
    }
    side({0.07, 0.0}, "inlet");

    // One blade, even about a line through the axis, and its copies.
    key(Qt::Key_L);
    d.click(0.0, 0.0);
    d.click(0.0, 0.3);
    key(Qt::Key_Escape);
    key(Qt::Key_S);
    d.click(0.0, 0.25);
    press("sketch:construction:do");
    key(Qt::Key_R);
    d.click(-0.05, 0.1);
    d.click(0.05, 0.2);
    pick({-0.05, 0.1}, {0.05, 0.1});
    d.click(0.0, 0.28, Qt::ShiftModifier);
    press("rule:symmetric");
    const auto axle = [&](CurveId id) { return d.sketch().point(d.sketch().curve(id).centre); };
    pick({0.05, 0.13}, {-0.05, 0.13});
    d.click(-0.028, 0.1, Qt::ShiftModifier);
    d.click(0.028, 0.2, Qt::ShiftModifier);
    EXPECT_EQ(d.window->sketch().selection().curves.size(), 4U);
    name("blade");
    size({{0.0, 0.0}, {0.03, 0.1}}, {0.15, 0.05}, "blade_in = 0.1");
    size({{0.05, 0.15}}, {0.12, 0.15}, "blade_length = 0.1");
    size({{0.03, 0.2}}, {0.03, 0.23}, "thickness = 0.01");

    // The housing, roughly.
    key(Qt::Key_L);
    d.click(0.2, -0.15);
    d.click(0.3, -0.15);
    d.click(0.3, -0.4);
    d.click(-0.05, -0.4);
    key(Qt::Key_Escape);
    const auto arc = [&](const Vector2d& a, const Vector2d& b, const Vector2d& through) {
        key(Qt::Key_A);
        for (const Vector2d& p : {a, b, through})
            d.click(p.x(), p.y());
        key(Qt::Key_Escape);
        return d.sketch().curves().rbegin()->first;
    };
    const CurveId large  = arc({-0.05, -0.4}, {-0.05, 0.35}, {-0.425, -0.025});
    const CurveId middle = arc({-0.05, 0.35}, {0.3, 0.0}, {0.1975, 0.2475});
    const CurveId small  = arc({0.3, 0.0}, {0.2, -0.15}, {0.278, -0.081});
    const auto on = [&](CurveId id, double degrees) {
        const double angle = degrees * std::numbers::pi / 180.0;
        return Vector2d(axle(id) + d.sketch().radius(id) * Vector2d(std::cos(angle), std::sin(angle)));
    };
    size({on(large, 180.0)}, {-0.5, 0.1}, "0.35");
    size({on(middle, 60.0)}, {0.3, 0.3}, "0.33");
    size({on(small, -15.0)}, {0.4, -0.05}, "0.25");
    // The centres of the arcs lie level with each other and with the axis.
    pick(axle(small), axle(middle));
    press("rule:horizontal");
    pick(axle(middle), axle(large));
    press("rule:vertical");
    pick(axle(middle), {0.0, 0.0});
    press("rule:horizontal");
    const auto corner = [&](double x, double y) {  // the nearest corner of the housing
        Vector2d best(1e3, 1e3);
        for (const auto& [id, c] : d.sketch().curves())
            if (c.side == "wall" && !c.construction && c.kind == SketchCurve::Kind::LINE)
                for (const PointId end : {c.start, c.end})
                    if ((d.sketch().point(end) - Vector2d(x, y)).norm() < (best - Vector2d(x, y)).norm())
                        best = d.sketch().point(end);
        return best;
    };
    size({axle(middle), {0.0, 0.0}}, {-0.02, 0.05}, "offset = 0.05");
    const auto half = [](const Vector2d& p, const Vector2d& q) { return Vector2d(0.5 * (p + q)); };
    size({half(corner(0.3, -0.15), corner(0.3, -0.4)) + Vector2d(0.0, 0.03)}, {0.4, -0.3}, "outlet = 0.23");
    size({{0.0, 0.0}, corner(0.3, -0.4)}, {0.15, -0.45}, "reach = 0.25");
    side(half(corner(0.3, -0.15), corner(0.3, -0.4)) + Vector2d(0.0, 0.03), "outlet");

    // Eleven blades.
    pick({-0.005, 0.17}, {0.0, 0.0});
    press("sketch:copies:do");
    auto* count = d.window->findChild<QLineEdit*>("copies:0");
    ASSERT_NE(count, nullptr);
    count->selectAll();
    QTest::keyClicks(count, "11");
    QTest::keyClick(count, Qt::Key_Return);
    const ::Drawing drawn   = d.sketch().drawing();
    const ::Drawing shipped = Sketch::read(std::filesystem::path(casesRoot().toStdString() + "/fan/fan.sketch")).drawing();
    ASSERT_EQ(drawn.holes().size(), shipped.holes().size());
    const auto areaOf = [](const auto& outline) { return std::abs(::Drawing::area(outline)); };
    const auto holes  = [&](const ::Drawing& drawing) {
        double all = 0.0;
        for (const auto& hole : drawing.holes())
            all += areaOf(hole);
        return all;
    };
    EXPECT_NEAR(areaOf(drawn.outline()), areaOf(shipped.outline()), 1e-9);
    EXPECT_NEAR(holes(drawn), holes(shipped), 1e-9);
    EXPECT_EQ(d.window->sketch().freedom(), 1) << "the length of the line through the axis";
    ASSERT_TRUE(d.window->sketch().renameSide("wall", "housing"));
    ASSERT_TRUE(d.window->finishSketch());
    for (const auto& [setting, value] : std::initializer_list<std::pair<const char*, const char*>>{
             {"bc.inlet.type", "PRESSURE_INLET"}, {"bc.housing.type", "WALL"},
             {"bc.blade.type", "WALL"}, {"rotor.speed", "300"}, {"rotor.radius", "0.21"},
             {"rotor.inner_radius", "0.09"}, {"rotor.cell", "0.01"}, {"mesh.cell", "0.018"},
             {"mesh.wall_cell", "4e-6"}, {"solver.alpha_u", "0.5"}, {"solver.alpha_p", "0.2"}})
        d.window->setSetting(setting, value);
    runSteps(*d.window, 2);
    EXPECT_FALSE(d.window->isRunning());
    EXPECT_EQ(d.window->stage(), Stage::SOLVE);
}

TEST(SketchEditing, OutlineFromAFile_DraggedByItsEnd_TurnsAndGetsAChord)
{
    Drawing2D d;
    auto*     pane = d.window->findChild<SketchPane*>();
    ASSERT_NE(pane, nullptr);
    pane->insertOutline(QString(LGFLOW_SOURCE_DIR) + "/README.md");
    EXPECT_TRUE(d.sketch().curves().empty());
    pane->insertOutline(QString(LGFLOW_SOURCE_DIR) + "/cases/airfoil/naca0012.txt");
    ASSERT_EQ(d.sketch().curves().size(), 1u);
    const CurveId     id   = d.sketch().curves().begin()->first;
    const SketchCurve wing = d.sketch().curve(id);
    ASSERT_EQ(wing.kind, SketchCurve::Kind::OUTLINE);
    EXPECT_TRUE(d.window->sketch().isSelected(id));
    d.view->fit();

    // By its edge it moves, by an end it turns.
    const Vector2d nose = d.sketch().point(wing.start), tail = d.sketch().point(wing.end);
    const Vector2d top  = nose + Vector2d(0.3, 0.06);
    d.drag(top.x(), top.y(), top.x(), top.y() + 0.2);
    EXPECT_NEAR((d.sketch().point(wing.start) - nose - Vector2d(0.0, 0.2)).norm(), 0.0, 0.01);
    EXPECT_NEAR((d.sketch().point(wing.end) - tail - Vector2d(0.0, 0.2)).norm(), 0.0, 0.01);
    const Vector2d now = d.sketch().point(wing.end);
    d.drag(now.x(), now.y(), now.x(), now.y() - 0.3);
    EXPECT_LT(d.sketch().point(wing.end).y(), d.sketch().point(wing.start).y() - 0.2);

    // The size tool measures its chord.
    QTest::keyClick(d.view, Qt::Key_D);
    const Vector2d a = d.sketch().point(wing.start), b = d.sketch().point(wing.end);
    const Vector2d along = (b - a).normalized(), across(-along.y(), along.x());
    const Vector2d on = a + 0.3 * (b - a) + 0.06 * (b - a).norm() * across;
    d.click(on.x(), on.y());
    d.click(0.5 * (a + b).x(), 0.5 * (a + b).y() + 0.3);
    ASSERT_EQ(d.sketch().rules().size(), 1u);
    EXPECT_TRUE(d.sketch().rules().begin()->second.isDimension());
}

TEST(SketchEditing, Airfoil_SavedAsSketch_KeepsItsFineCells)
{
    QTemporaryDir folder;
    ASSERT_TRUE(folder.isValid());
    auto window = openWindow();
    ASSERT_TRUE(window->openCase(casesRoot() + "/airfoil/case.cfg"));
    ASSERT_TRUE(window->editSketch());
    ASSERT_TRUE(window->finishSketch(folder.filePath("wing.sketch")));
    window->setStage(Stage::GEOMETRY);
    window->selectObject("mesh");
    const auto number = [&window](const char* key) {
        const auto* field = window->findChild<QLineEdit*>(key);
        return field ? field->text().toDouble() : 0.0;
    };
    EXPECT_NEAR(number("mesh.cell"), 0.15, 1e-6);
    EXPECT_NEAR(number("mesh.cell.shape"), 0.0125, 1e-6);
}
