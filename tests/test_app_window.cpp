// Drives the app window with clicks and key presses (offscreen platform).
#include "AppWindowHelpers.hpp"
#include "mesh/ShapeMesher.hpp"
#include "core/ConsoleCommand.hpp"
#include "ui/BottomPane.hpp"
#include "ui/CentrePane.hpp"
#include "ui/FlowView.hpp"
#include "ui/MainWindow.hpp"
#include "ui/SectionPlot.hpp"
#include "ui/SettingsForm.hpp"
#include "ui/StageBar.hpp"
#include "ui/PreferencesDialog.hpp"
#include "ui/Style.hpp"
#include "ui/VolumeView.hpp"

#include <QAction>
#include <QApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QListWidget>
#include <QMouseEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QSignalSpy>
#include <QSlider>
#include <QTemporaryDir>
#include <QTest>
#include <QTreeWidget>
#include <QWheelEvent>
#include <QXmlStreamReader>
#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>

#include <memory>
#include <set>

namespace
{
QPushButton* buttonNamed(const QWidget& window, const QString& text)
{
    for (QPushButton* b : window.findChildren<QPushButton*>())
        if (b->text() == text || b->accessibleName() == text)
            return b;
    return nullptr;
}

bool showsText(const QWidget& window, const QString& text)
{
    for (const QLabel* l : window.findChildren<QLabel*>())
        if (l->isVisible() && l->text().contains(text))
            return true;
    return false;
}

QAction* menuEntry(const QWidget& window, const QString& name)
{
    return window.findChild<QAction*>(name);
}

void retype(QLineEdit* input, const QString& text)
{
    QTest::mouseClick(input, Qt::LeftButton);
    QTest::keyClick(input, Qt::Key_A, Qt::ControlModifier);
    QTest::keyClicks(input, text);
}
}  // namespace

TEST(AppWindow, RunButton_ClickTwice_StartsAndStops)
{
    const auto window = openWindow();
    QSignalSpy ended(window.get(), &MainWindow::runEnded);
    QPushButton* run = buttonNamed(*window, "Run");
    ASSERT_NE(run, nullptr);

    QTest::mouseClick(run, Qt::LeftButton);
    EXPECT_TRUE(window->isRunning());
    EXPECT_EQ(run->text(), "Stop");
    QTest::mouseClick(run, Qt::LeftButton);
    ASSERT_TRUE(ended.count() > 0 || ended.wait(RUN_TIMEOUT_MS));
    EXPECT_FALSE(window->isRunning());
    EXPECT_EQ(run->text(), "Run");
}

TEST(AppWindow, ContinueRun_AfterTheStepLimit_TakesAsManyStepsAgain)
{
    const auto window = openWindow();
    EXPECT_FALSE(window->canContinue());
    runSteps(*window, 5);
    ASSERT_TRUE(window->canContinue());
    auto* button = window->findChild<QPushButton*>("continue");
    ASSERT_NE(button, nullptr);
    EXPECT_TRUE(button->isVisible());
    QSignalSpy steps(window.get(), &MainWindow::stepShown), ended(window.get(), &MainWindow::runEnded);
    button->click();
    EXPECT_FALSE(button->isVisible());
    ASSERT_TRUE(ended.count() > 0 || ended.wait(RUN_TIMEOUT_MS));
    EXPECT_EQ(steps.first().first().toInt(), 5);
    EXPECT_EQ(steps.last().first().toInt(), 10);
    EXPECT_TRUE(window->canContinue());

    runSteps(*window, 3);  // a new run starts from the beginning
    EXPECT_EQ(steps.last().first().toInt(), 3);
}

TEST(AppWindow, Shortcuts_F5AndShiftF5_StartAndStop)
{
    const auto window = openWindow();
    QSignalSpy ended(window.get(), &MainWindow::runEnded);
    QTest::keyClick(window.get(), Qt::Key_F5);
    EXPECT_TRUE(window->isRunning());
    QTest::keyClick(window.get(), Qt::Key_F5, Qt::ShiftModifier);
    ASSERT_TRUE(ended.count() > 0 || ended.wait(RUN_TIMEOUT_MS));
    EXPECT_FALSE(window->isRunning());
}

TEST(AppWindow, InvalidValue_Typed_BlocksRunUntilReset)
{
    const auto window = openWindow();
    window->selectObject("relaxation");
    auto* input = window->findChild<QLineEdit*>("solver.alpha_u");
    ASSERT_NE(input, nullptr);
    const QString before = input->text();

    retype(input, "1.5");
    EXPECT_FALSE(buttonNamed(*window, "Run")->isEnabled());
    EXPECT_TRUE(showsText(*window, "Must be at most 1"));
    QTest::keyClick(window.get(), Qt::Key_F5);
    EXPECT_FALSE(window->isRunning());

    auto* reset = window->findChild<QAbstractButton*>("reset:solver.alpha_u");
    ASSERT_NE(reset, nullptr);
    QTest::mouseClick(reset, Qt::LeftButton);
    EXPECT_EQ(window->findChild<QLineEdit*>("solver.alpha_u")->text(), before);
    EXPECT_TRUE(buttonNamed(*window, "Run")->isEnabled());
}

TEST(AppWindow, F5_WhileEditing_UsesTheTypedValue)
{
    const auto window = openWindow();
    window->selectObject("mesh");
    auto* input = window->findChild<QLineEdit*>("mesh.Nx");
    ASSERT_NE(input, nullptr);
    retype(input, "20");
    QSignalSpy ended(window.get(), &MainWindow::runEnded);
    window->limitSteps(3);
    QTest::keyClick(input, Qt::Key_F5);
    ASSERT_TRUE(ended.count() > 0 || ended.wait(RUN_TIMEOUT_MS));
    EXPECT_TRUE(showsText(*window, "20 × 64 cells"));
    EXPECT_TRUE(showsText(*window, "Stopped at the step limit"));
}

TEST(AppWindow, Stages_KeysAndClicks_ShowTheirSettings)
{
    const auto window = openWindow();
    EXPECT_EQ(window->stage(), Stage::GEOMETRY);
    EXPECT_NE(row(*window, "mesh"), nullptr);
    EXPECT_EQ(row(*window, "fluid"), nullptr);

    QTest::keyClick(window.get(), Qt::Key_3, Qt::ControlModifier);
    EXPECT_EQ(window->stage(), Stage::SOLVE);
    EXPECT_NE(row(*window, "stopping"), nullptr);
    QTest::mouseClick(window->findChild<QAbstractButton*>("stage:physics"), Qt::LeftButton);
    EXPECT_EQ(window->stage(), Stage::PHYSICS);
    EXPECT_NE(window->findChild<QLineEdit*>("solver.nu"), nullptr);
    QTest::mouseClick(window->findChild<QPushButton*>("next"), Qt::LeftButton);
    EXPECT_EQ(window->stage(), Stage::SOLVE);

    // A stage is found as it was left.
    window->selectObject("left");
    window->setStage(Stage::RESULTS);
    window->setStage(Stage::PHYSICS);
    EXPECT_EQ(window->selectedObject(), "left");
}

TEST(AppWindow, StageBar_ProblemAndRun_AreNamed)
{
    const auto window = openWindow();
    const auto* bar   = window->findChild<StageBar*>();
    EXPECT_EQ(bar->state(Stage::GEOMETRY), "64 × 64");
    EXPECT_EQ(bar->state(Stage::PHYSICS), "Re 100");
    EXPECT_EQ(bar->state(Stage::RESULTS), "Nothing yet");
    window->setSetting("solver.alpha_u", "7");
    EXPECT_EQ(bar->state(Stage::SOLVE), "1 to fix");
    window->undo();
    EXPECT_EQ(bar->state(Stage::SOLVE), "Ready");
}

TEST(AppWindow, ObjectRow_Clicked_OpensAndCloses)
{
    const auto window = openWindow();
    window->setStage(Stage::PHYSICS);
    QTest::mouseClick(row(*window, "top"), Qt::LeftButton);
    EXPECT_EQ(window->selectedObject(), "top");
    EXPECT_NE(window->findChild<QLineEdit*>("bc.top.value_x"), nullptr);
    EXPECT_EQ(window->findChild<QLineEdit*>("solver.nu"), nullptr) << "one row is open at a time";
    QTest::mouseClick(row(*window, "top"), Qt::LeftButton);
    EXPECT_EQ(window->selectedObject(), "");
    EXPECT_EQ(window->findChild<QLineEdit*>("bc.top.value_x"), nullptr);
}

TEST(AppWindow, ObjectRow_ArrowKeys_GoFromRowToRow)
{
    const auto window = openWindow();
    window->setStage(Stage::SOLVE);
    row(*window, "schemes")->setFocus();
    QTest::keyClick(QApplication::focusWidget(), Qt::Key_Down);
    EXPECT_EQ(QApplication::focusWidget(), row(*window, "relaxation"));
    QTest::keyClick(QApplication::focusWidget(), Qt::Key_Space);
    EXPECT_NE(window->findChild<QLineEdit*>("solver.alpha_u"), nullptr);
    EXPECT_EQ(QApplication::focusWidget(), row(*window, "relaxation"));
    QTest::keyClick(QApplication::focusWidget(), Qt::Key_Up);
    EXPECT_EQ(QApplication::focusWidget(), row(*window, "schemes"));
}

TEST(AppWindow, SeldomSettings_MoreOrSearch_ShowsThem)
{
    const auto window = openWindow();
    window->selectObject("schemes");
    const QString key = "solver.pressure_corrections_per_step";
    EXPECT_EQ(window->findChild<QLineEdit*>(key), nullptr);
    QTest::mouseClick(window->findChild<QPushButton*>("more"), Qt::LeftButton);
    EXPECT_NE(window->findChild<QLineEdit*>(key), nullptr);
    EXPECT_EQ(window->findChild<QPushButton*>("more"), nullptr);

    // A changed one is shown without asking.
    window->setSetting("solver.max_cfl_conv", "0.4");
    window->selectObject("timestep");
    EXPECT_NE(window->findChild<QLineEdit*>("solver.max_cfl_conv"), nullptr);
    EXPECT_EQ(window->findChild<QLineEdit*>("solver.max_cfl_diff"), nullptr);
}

TEST(AppWindow, Layers_SetInOneStage_StayThere)
{
    const auto window = openWindow();
    runSteps(*window, 3);
    EXPECT_EQ(window->stage(), Stage::SOLVE);
    EXPECT_TRUE(menuEntry(*window, "field:speed")->isChecked());
    menuEntry(*window, "vectors")->trigger();
    window->setStage(Stage::GEOMETRY);
    EXPECT_TRUE(menuEntry(*window, "field:none")->isChecked());
    EXPECT_FALSE(menuEntry(*window, "vectors")->isChecked());
    menuEntry(*window, "field:pressure")->trigger();
    EXPECT_FALSE(menuEntry(*window, "field:none")->isChecked());
    window->setStage(Stage::SOLVE);
    EXPECT_TRUE(menuEntry(*window, "vectors")->isChecked());
}

TEST(AppWindow, MenuButtons_Clicked_OpenTheirMenus)
{
    const auto window = openWindow();
    for (const char* name : {"case", "colour", "show"})
    {
        auto* button = window->findChild<QPushButton*>(name);
        ASSERT_NE(button, nullptr);
        QTest::mouseClick(button, Qt::LeftButton);
        auto* menu = button->findChild<QMenu*>();
        ASSERT_NE(menu, nullptr);
        EXPECT_TRUE(menu->isVisible()) << name;
        EXPECT_GT(menu->actions().size(), 3) << name;
        menu->close();
    }
}

TEST(AppWindow, CaseMenu_OtherCase_OpensIt)
{
    const auto window = openWindow();
    window->setStage(Stage::RESULTS);
    QAction* other = nullptr;
    const auto* button = window->findChild<QPushButton*>("case");
    for (QAction* action : button->findChild<QMenu*>()->actions())
        if (action->isCheckable() && !action->isChecked())
            other = action;
    ASSERT_NE(other, nullptr);
    const QString name = other->text();
    other->trigger();
    QCoreApplication::processEvents();
    EXPECT_EQ(button->accessibleName(), "Case: " + name);
    EXPECT_EQ(window->stage(), Stage::GEOMETRY) << "nothing is computed yet";
}

TEST(AppWindow, StaleResult_AfterAChange_OffersToRunAgain)
{
    const auto window = openWindow();
    runSteps(*window, 3);
    const auto* note = window->findChild<QWidget*>("note");
    EXPECT_FALSE(note->isVisible());
    window->setSetting("solver.nu", "0.02");
    window->setStage(Stage::RESULTS);
    EXPECT_TRUE(note->isVisible());
    window->undo();
    window->setStage(Stage::RESULTS);
    EXPECT_FALSE(note->isVisible());
}

TEST(AppWindow, Plots_LongAndSquareCase_AreBelowAndBeside)
{
    const auto window = openWindow();
    window->setStage(Stage::RESULTS);
    const auto* centre = window->findChild<CentrePane*>();
    const auto* dock   = window->findChild<BottomPane*>();
    const auto left = [&](const QWidget* w) { return w->mapTo(window.get(), QPoint(0, 0)).x(); };
    EXPECT_GT(left(dock), left(centre));
    ASSERT_TRUE(window->openCase(casesRoot() + "/channel_flow/case.cfg"));
    window->setStage(Stage::RESULTS);
    EXPECT_GT(dock->mapTo(window.get(), QPoint(0, 0)).y(),
              centre->mapTo(window.get(), QPoint(0, 0)).y());
    EXPECT_GT(centre->height(), dock->height());
}

TEST(AppWindow, OnlyPicture_F11Twice_HidesAndBringsBack)
{
    const auto window = openWindow();
    window->setStage(Stage::RESULTS);
    QTest::keyClick(window.get(), Qt::Key_F11);
    EXPECT_FALSE(window->findChild<SettingsForm*>()->isVisible());
    EXPECT_FALSE(window->findChild<BottomPane*>()->isVisible());
    EXPECT_FALSE(window->findChild<SectionPlot*>()->isVisible());
    QTest::keyClick(window.get(), Qt::Key_F11);
    EXPECT_TRUE(window->findChild<SettingsForm*>()->isVisible());
    EXPECT_TRUE(window->findChild<BottomPane*>()->isVisible());
    EXPECT_TRUE(window->findChild<SectionPlot*>()->isVisible());
}

TEST(AppWindow, TabKey_Repeated_ReachesEveryPane)
{
    const auto window = openWindow();
    window->selectObject("top");
    buttonNamed(*window, "Preferences")->setFocus();
    std::set<const QWidget*> reached;
    for (int k = 0; k < 60; ++k)
    {
        QWidget* focus = QApplication::focusWidget();
        ASSERT_NE(focus, nullptr);
        reached.insert(focus);
        QTest::keyClick(focus, Qt::Key_Tab);
    }
    EXPECT_TRUE(reached.contains(window->findChild<QAbstractButton*>("stage:physics")));
    EXPECT_TRUE(reached.contains(row(*window, "fluid")));
    EXPECT_TRUE(reached.contains(buttonNamed(*window, "Run")));
    EXPECT_TRUE(reached.contains(buttonNamed(*window, "Show keys")));
    EXPECT_TRUE(reached.contains(window->findChild<QLineEdit*>("bc.top.value_x")));
}

TEST(AppWindow, TabKey_Repeated_ReachesTheNewControls)
{
    const auto window = openWindow();
    window->setStage(Stage::RESULTS);
    buttonNamed(*window, "Preferences")->setFocus();
    std::set<QString> reached;
    for (int k = 0; k < 90; ++k)
    {
        QWidget* focus = QApplication::focusWidget();
        ASSERT_NE(focus, nullptr);
        EXPECT_TRUE(focus->inherits("QTabBar") || !focus->accessibleName().isEmpty()
                    || focus->inherits("QAbstractButton"))
            << focus->metaObject()->className();
        reached.insert(focus->inherits("QTabBar") ? QString("tabs") : focus->objectName());
        QTest::keyClick(focus, Qt::Key_Tab);
    }
    for (const char* name : {"find", "tabs", "colour", "show", "case", "stage:geometry"})
        EXPECT_TRUE(reached.contains(name)) << name;
}

TEST(AppWindow, OpenCase_DuringRun_ShowsOnlyTheNewCase)
{
    const auto window = openWindow();
    window->startRun();
    ASSERT_TRUE(window->openCase(casesRoot() + "/channel_flow/case.cfg"));
    EXPECT_FALSE(window->isRunning());
    QTest::qWait(300);
    EXPECT_TRUE(showsText(*window, "Ready"));
    EXPECT_TRUE(showsText(*window, "Step 0"));
}

TEST(AppWindow, Close_DuringRun_Finishes)
{
    auto window = openWindow();
    window->startRun();
    QTest::qWait(100);
    EXPECT_TRUE(window->close());
    window.reset();
    SUCCEED();
}

TEST(AppWindow, PanelToggles_ClickAndShortcut_HideAndShow)
{
    const auto window = openWindow();
    auto* form = window->findChild<SettingsForm*>();
    auto* dock = window->findChild<BottomPane*>();
    QTest::mouseClick(buttonNamed(*window, "Settings"), Qt::LeftButton);
    EXPECT_FALSE(form->isVisible());
    QTest::keyClick(window.get(), Qt::Key_B, Qt::ControlModifier);
    EXPECT_TRUE(form->isVisible());

    QTest::mouseClick(buttonNamed(*window, "Console"), Qt::LeftButton);
    EXPECT_TRUE(dock->isVisible());
    EXPECT_EQ(dock->currentIndex(), BottomPane::CONSOLE);
    QTest::mouseClick(buttonNamed(*window, "Console"), Qt::LeftButton);
    EXPECT_FALSE(dock->isVisible());

    // Asking for something in a hidden pane brings the pane back.
    window->setSetting("solver.alpha_u", "7");
    window->startRun();
    EXPECT_TRUE(dock->isVisible());
    EXPECT_EQ(dock->currentIndex(), BottomPane::PROBLEMS);
}

TEST(AppWindow, EditedMark_ChangeAndUndo_AppearsAndGoes)
{
    const auto window = openWindow();
    const auto* mark  = window->findChild<QLabel*>("edited");
    EXPECT_FALSE(mark->isVisible());
    window->setSetting("solver.nu", "0.02");
    EXPECT_TRUE(mark->isVisible());
    window->undo();
    EXPECT_FALSE(mark->isVisible());
}

TEST(AppWindow, TitleBar_ButtonsPresentOnlyWhereIntegrated)
{
    const auto window = openWindow();
    const auto buttons = window->findChildren<WindowButton*>();
    EXPECT_EQ(buttons.size(), WindowFrame::isIntegrated() ? 3 : 0);
    if (buttons.empty())
        return;
    QTest::mouseClick(buttons[1], Qt::LeftButton);
    EXPECT_TRUE(window->isMaximized());
    QTest::mouseClick(buttons[1], Qt::LeftButton);
    EXPECT_FALSE(window->isMaximized());
    QTest::mouseClick(buttons[2], Qt::LeftButton);
    EXPECT_FALSE(window->isVisible());
}

TEST(AppWindow, DropFile_OnlyCaseFiles_AreOpened)
{
    const auto window = openWindow();
    const auto drop = [&](const QString& file) {
        QMimeData data;
        data.setUrls({QUrl::fromLocalFile(file)});
        QDragEnterEvent enter({300, 300}, Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(window.get(), &enter);
        if (!enter.isAccepted())
            return;
        QDropEvent event({300, 300}, Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(window.get(), &event);
    };
    const QString before = window->windowTitle();
    drop(casesRoot() + "/lid_driven_cavity/ghia1982_re100.csv");
    EXPECT_EQ(window->windowTitle(), before);
    drop(casesRoot() + "/lid_driven_cavity/case_validate_re1000.cfg");
    EXPECT_TRUE(window->windowTitle().startsWith("case_validate_re1000.cfg"));

    QTemporaryDir dir;
    const QString own = dir.filePath("own.lgflow");
    ASSERT_TRUE(QFile::copy(casesRoot() + "/lid_driven_cavity/case.cfg", own));
    drop(own);
    EXPECT_TRUE(window->windowTitle().startsWith("own.lgflow"));
}

TEST(AppWindow, Close_NewWindow_RemembersPanesAndCase)
{
    QTemporaryDir dir;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
    {
        const auto window = openWindow(true);
        window->openCase(casesRoot() + "/lid_driven_cavity/case_validate_re1000.cfg");
        QTest::mouseClick(buttonNamed(*window, "Settings"), Qt::LeftButton);
        window->close();
    }
    const auto window = openWindow(true);
    EXPECT_TRUE(window->windowTitle().startsWith("case_validate_re1000.cfg"));
    EXPECT_FALSE(window->findChild<QPushButton*>("showKeys")->isVisible());
}

TEST(AppWindow, Preferences_NewWindow_KeepsTheChoice)
{
    // Own ini file, so the user's real preferences are not touched.
    QTemporaryDir dir;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
    {
        const auto window = openWindow(true);
        const std::unique_ptr<PreferencesDialog> dialog(window->createPreferences());
        dialog->show();
        for (QAbstractButton* b : dialog->findChildren<QAbstractButton*>())
            if (b->accessibleName() == "Appearance Dark" || b->accessibleName() == "Warm colours")
                QTest::mouseClick(b, Qt::LeftButton);
    }
    EXPECT_EQ(QSettings().value("colours").toString(), "warm");
    const auto window = openWindow(true);
    const std::unique_ptr<PreferencesDialog> dialog(window->createPreferences());
    int found = 0;
    for (const QAbstractButton* b : dialog->findChildren<QAbstractButton*>())
        if (b->accessibleName() == "Appearance Dark" || b->accessibleName() == "Warm colours")
        {
            EXPECT_TRUE(b->isChecked()) << b->accessibleName().toStdString();
            ++found;
        }
    EXPECT_EQ(found, 2);
}

namespace
{
void sendMouse(QWidget* widget, QEvent::Type type, const QPointF& at, Qt::MouseButtons held)
{
    QMouseEvent event(type, at, widget->mapToGlobal(at),
                      type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, held,
                      Qt::NoModifier);
    QApplication::sendEvent(widget, &event);
}

void drag(QWidget* widget, const QPointF& from, const QPointF& to)
{
    sendMouse(widget, QEvent::MouseButtonPress, from, Qt::LeftButton);
    sendMouse(widget, QEvent::MouseMove, (from + to) / 2, Qt::LeftButton);
    sendMouse(widget, QEvent::MouseMove, to, Qt::LeftButton);
    sendMouse(widget, QEvent::MouseButtonRelease, to, Qt::NoButton);
}
}  // namespace

TEST(AppWindow, SectionLine_DraggedWithTheMouse_MovesAndIsNotSaved)
{
    const auto window = openWindow();
    runSteps(*window, 20);
    window->setStage(Stage::RESULTS);
    auto* flow = window->findChild<FlowView*>();
    ASSERT_NE(flow, nullptr);
    auto* plot = window->findChild<SectionPlot*>();
    ASSERT_NE(plot, nullptr);
    EXPECT_TRUE(plot->rms().has_value());

    drag(flow, flow->pixelOf({0.5, 0.5}), flow->pixelOf({0.25, 0.5}));

    auto* input = window->findChild<QLineEdit*>("section.position");
    ASSERT_NE(input, nullptr) << "pressing the line selects the Section object";
    EXPECT_EQ(input->text(), "0.25");
    EXPECT_EQ(plot->title(), "Section at x = 0.25 m");
    EXPECT_FALSE(plot->rms().has_value()) << "Ghia data only hold on the centreline";
    EXPECT_TRUE(showsText(*window, "No reference data here"));
    EXPECT_FALSE(window->windowTitle().contains("edited"));
}

TEST(AppWindow, SectionLine_ArrowKeysAndForm_MoveIt)
{
    const auto window = openWindow();
    window->selectObject("section");
    auto* flow = window->findChild<FlowView*>();
    auto* plot = window->findChild<SectionPlot*>();
    flow->setFocus();
    QTest::keyClick(flow, Qt::Key_Right);
    EXPECT_EQ(plot->title(), "Section at x = 0.51 m");
    QTest::keyClick(flow, Qt::Key_Left, Qt::ShiftModifier);
    EXPECT_EQ(plot->title(), "Section at x = 0.41 m");

    retype(window->findChild<QLineEdit*>("section.position"), "0.8");
    EXPECT_EQ(plot->title(), "Section at x = 0.8 m");
}

TEST(AppWindow, SectionPlot_Toggle_HidesThePlot)
{
    const auto window = openWindow();
    auto* plot = window->findChild<SectionPlot*>();
    EXPECT_FALSE(plot->isVisible());
    window->setStage(Stage::RESULTS);
    EXPECT_TRUE(plot->isVisible());
    menuEntry(*window, "sectionPlot")->trigger();
    EXPECT_FALSE(plot->isVisible());
}

TEST(AppWindow, Search_TypedSetting_FocusesItsField)
{
    const auto window = openWindow();
    QTest::keyClick(window.get(), Qt::Key_K, Qt::ControlModifier);
    auto* box = window->findChild<QLineEdit*>("paletteInput");
    ASSERT_NE(box, nullptr);
    ASSERT_TRUE(box->isVisible());
    QTest::keyClicks(box, "viscosity kinematic");
    QTest::keyClick(box, Qt::Key_Return);
    EXPECT_FALSE(box->isVisible());
    auto* input = window->findChild<QLineEdit*>("solver.nu");
    ASSERT_NE(input, nullptr);
    EXPECT_EQ(QApplication::focusWidget(), input);

    QTest::keyClick(input, Qt::Key_K, Qt::ControlModifier);
    QTest::keyClicks(box, "warm col");
    QTest::keyClick(box, Qt::Key_Down);  // stays on the only hit
    QTest::keyClick(box, Qt::Key_Return);
    EXPECT_EQ(Style::theme().palette, PaletteId::WARM);
    window->setColours(PaletteId::COOL);

    QTest::keyClick(window.get(), Qt::Key_K, Qt::ControlModifier);
    QTest::keyClick(box, Qt::Key_Escape);
    EXPECT_FALSE(box->isVisible());
}

TEST(AppWindow, UndoRedo_TypedValue_IsOneStep)
{
    const auto window = openWindow();
    window->selectObject("mesh");
    auto* input = window->findChild<QLineEdit*>("mesh.Nx");
    const QString before = input->text();
    retype(input, "128");  // three characters, one step

    QTest::keyClick(input, Qt::Key_Z, Qt::ControlModifier);
    EXPECT_EQ(input->text(), before);
    EXPECT_FALSE(window->windowTitle().contains("edited"));
    EXPECT_FALSE(buttonNamed(*window, "Undo")->isEnabled());
    QTest::keyClick(input, Qt::Key_Y, Qt::ControlModifier);
    EXPECT_EQ(input->text(), "128");

    window->selectObject("top");  // undo goes back to the object of the change
    QTest::mouseClick(buttonNamed(*window, "Undo"), Qt::LeftButton);
    EXPECT_EQ(window->findChild<QLineEdit*>("mesh.Nx")->text(), before);
}

TEST(AppWindow, FlowView_Zoom_KeepsThePointAndCanBeDraggedAndUndone)
{
    const auto window = openWindow();
    auto* flow = window->findChild<FlowView*>();
    const QPointF at = flow->pixelOf({0.3, 0.6});
    QWheelEvent wheel(at, flow->mapToGlobal(at), {}, {0, 480}, Qt::NoButton, Qt::NoModifier,
                      Qt::NoScrollPhase, false);
    QApplication::sendEvent(flow, &wheel);
    EXPECT_NEAR(flow->zoom(), std::pow(1.25, 4), 1e-9);
    EXPECT_NEAR(QLineF(flow->pixelOf({0.3, 0.6}), at).length(), 0.0, 1e-6);

    const QPointF before = flow->pixelOf({0.35, 0.65});
    drag(flow, before, before + QPointF(-20.0, 15.0));
    EXPECT_NEAR(QLineF(flow->pixelOf({0.35, 0.65}), before + QPointF(-20.0, 15.0)).length(), 0.0,
                1.5);

    QTest::keyClick(flow, Qt::Key_0);
    EXPECT_NEAR(flow->zoom(), 1.0, 1e-12);
    EXPECT_NEAR(QLineF(flow->pixelOf({0.3, 0.6}), at).length(), 0.0, 1e-6);
}

TEST(AppWindow, Undo_AfterDrag_PutsTheLineBack)
{
    const auto window = openWindow();
    window->setStage(Stage::RESULTS);
    auto* flow = window->findChild<FlowView*>();
    auto* plot = window->findChild<SectionPlot*>();
    drag(flow, flow->pixelOf({0.5, 0.5}), flow->pixelOf({0.2, 0.5}));
    EXPECT_EQ(plot->title(), "Section at x = 0.2 m");
    window->undo();
    EXPECT_EQ(plot->title(), "Section at x = 0.5 m");
}

namespace
{
void typeLine(QWidget& window, const QString& line)
{
    auto* input = window.findChild<QLineEdit*>("command");
    input->setFocus();
    QTest::keyClicks(input, line);
    QTest::keyClick(input, Qt::Key_Return);
}
}  // namespace

TEST(AppWindow, Console_KeyValue_SetsAndEchoes)
{
    const auto window = openWindow();
    auto* dock = window->findChild<BottomPane*>();
    dock->setCurrentIndex(BottomPane::CONSOLE);

    typeLine(*window, "solver.nu = 0.002");
    window->selectObject("fluid");
    EXPECT_EQ(window->findChild<QLineEdit*>("solver.nu")->text(), "0.002");
    EXPECT_TRUE(dock->consoleText().contains("solver.nu = 0.002"));

    typeLine(*window, "solver.convection_scheme = Van Leer");
    typeLine(*window, "solver.nothing = 1");
    typeLine(*window, "solver.convection_scheme = quick");
    typeLine(*window, "solver.alpha_u = 2");
    EXPECT_TRUE(dock->consoleText().contains("solver.convection_scheme = van_leer"));
    EXPECT_TRUE(dock->consoleText().contains("No setting called solver.nothing."));
    EXPECT_TRUE(dock->consoleText().contains("Choose one of: upwind, van_leer, central, linear_upwind."));
    EXPECT_TRUE(dock->consoleText().contains("Must be at most 1."));

    auto* input = window->findChild<QLineEdit*>("command");
    QTest::keyClick(input, Qt::Key_Up);
    EXPECT_EQ(input->text(), "solver.alpha_u = 2");
    QTest::keyClick(input, Qt::Key_Up);
    EXPECT_EQ(input->text(), "solver.convection_scheme = quick");
    QTest::keyClick(input, Qt::Key_Down);
    QTest::keyClick(input, Qt::Key_Down);
    EXPECT_EQ(input->text(), "");

    typeLine(*window, "undo");
    EXPECT_EQ(window->findChild<QLineEdit*>("solver.alpha_u")->text(), "0.7");
    EXPECT_TRUE(buttonNamed(*window, "Run")->isEnabled());
}

TEST(AppWindow, Problems_Clicked_FocusesTheField)
{
    const auto window = openWindow();
    window->setSetting("solver.alpha_p", "0");
    auto* dock = window->findChild<BottomPane*>();
    EXPECT_EQ(dock->tabText(BottomPane::PROBLEMS), "Problems (1)");
    window->startRun();
    EXPECT_FALSE(window->isRunning());
    EXPECT_EQ(dock->currentIndex(), static_cast<int>(BottomPane::PROBLEMS));

    auto* list = window->findChild<QListWidget*>("problems");
    ASSERT_EQ(list->count(), 1);
    QTest::mouseClick(list->viewport(), Qt::LeftButton, {},
                      list->visualItemRect(list->item(0)).center());
    EXPECT_EQ(QApplication::focusWidget(), window->findChild<QLineEdit*>("solver.alpha_p"));
}

TEST(AppWindow, Runs_Selected_ShowsItsFieldsAgain)
{
    const auto window = openWindow();
    window->setSetting("mesh.Nx", "8");
    window->setSetting("mesh.Ny", "8");
    runSteps(*window, 5);
    window->setSetting("solver.nu", "0.02");
    runSteps(*window, 9);

    auto* dock = window->findChild<BottomPane*>();
    dock->setCurrentIndex(BottomPane::RUNS);
    auto* runs = window->findChild<QTreeWidget*>("runs");
    ASSERT_EQ(runs->topLevelItemCount(), 2);
    EXPECT_TRUE(runs->topLevelItem(1)->text(7).contains("solver.nu = 0.02"));
    QTest::mouseClick(runs->viewport(), Qt::LeftButton, {},
                      {10, runs->visualItemRect(runs->topLevelItem(0)).center().y()});
    EXPECT_TRUE(showsText(*window, "Step 5"));
    EXPECT_TRUE(showsText(*window, "Showing run 1"));
    QTest::keyClick(runs, Qt::Key_Down);
    EXPECT_TRUE(showsText(*window, "Step 9"));

    QTest::keyClick(runs, Qt::Key_Space);  // overlay the current run
    EXPECT_EQ(runs->topLevelItem(1)->checkState(0), Qt::Checked);
}

TEST(AppWindow, Forces_AfterARun_ListTheWallsAndTheirSum)
{
    const auto window = openWindow();
    auto* forces = window->findChild<QTreeWidget*>("forces");
    ASSERT_NE(forces, nullptr);
    EXPECT_EQ(forces->topLevelItemCount(), 0);
    window->setSetting("mesh.Nx", "8");
    window->setSetting("mesh.Ny", "8");
    runSteps(*window, 5);
    ASSERT_EQ(forces->topLevelItemCount(), 5);  // four walls of the cavity and the sum
    EXPECT_EQ(forces->topLevelItem(4)->text(0), "All walls");
    bool lid = false;
    for (int k = 0; k < 4; ++k)
        if (forces->topLevelItem(k)->text(0) == "Lid")
            lid = forces->topLevelItem(k)->text(3).toDouble() < 0.0;  // held back by the fluid
    EXPECT_TRUE(lid);
}

TEST(AppWindow, UnsavedRuns_FinishedRun_CountsUntilItIsExported)
{
    const auto window = openWindow();
    QTemporaryDir dir;
    EXPECT_TRUE(window->unsavedRuns(0).isEmpty());  // nothing computed yet
    window->setSetting("mesh.Nx", "8");
    window->setSetting("mesh.Ny", "6");
    runSteps(*window, 5);
    EXPECT_TRUE(window->unsavedRuns().isEmpty());  // too short to ask about
    EXPECT_FALSE(window->unsavedRuns(0).isEmpty());
    ASSERT_TRUE(window->exportTo(dir.filePath("out")));
    EXPECT_TRUE(window->unsavedRuns(0).isEmpty());
}

TEST(AppWindow, FrameBar_RunInTime_ShowsPlaysAndContinuesTheFrames)
{
    const auto window = openWindow();
    runSteps(*window, 3);
    auto* slider = window->findChild<QSlider*>("frame");
    ASSERT_NE(slider, nullptr);
    EXPECT_FALSE(slider->isVisible());  // a steady run

    ASSERT_TRUE(window->openCase(casesRoot() + "/cylinder/case_re100.cfg"));
    window->showEvery(1);
    runSteps(*window, 6);
    ASSERT_TRUE(slider->isVisible());
    ASSERT_EQ(slider->maximum(), 5);
    EXPECT_EQ(slider->value(), 5);
    auto* time = window->findChild<QLabel*>("frameTime");
    EXPECT_EQ(time->text(), "30.00 ms of 30.00 ms");
    slider->setValue(1);
    EXPECT_EQ(time->text(), "10.00 ms of 30.00 ms");

    QTemporaryDir dir;
    EXPECT_TRUE(window->exportFramesTo(dir.path()));
    EXPECT_TRUE(QFile::exists(dir.filePath("frame_00005.vtu")));
    EXPECT_TRUE(QFile::exists(dir.filePath("frames.vtu.series")));

    auto* play = window->findChild<QPushButton*>("playFrames");
    play->click();
    EXPECT_TRUE(QTest::qWaitFor([&] { return slider->value() > 2; }, 10000));
    window->setStage(Stage::GEOMETRY);
    EXPECT_FALSE(play->isChecked());
    EXPECT_FALSE(slider->isVisible());

    QSignalSpy ended(window.get(), &MainWindow::runEnded);
    window->limitSteps(2);
    window->continueRun();
    EXPECT_FALSE(slider->isVisible());
    ASSERT_TRUE(ended.count() > 0 || ended.wait(RUN_TIMEOUT_MS));
    EXPECT_TRUE(slider->isVisible());
    EXPECT_EQ(slider->maximum(), 7);  // with those from before
}

TEST(AppWindow, Export_AfterARun_WritesReadableFiles)
{
    const auto window = openWindow();
    QTemporaryDir dir;
    EXPECT_FALSE(window->exportTo(dir.path()));  // nothing computed yet
    window->setSetting("mesh.Nx", "8");
    window->setSetting("mesh.Ny", "6");
    runSteps(*window, 5);
    ASSERT_TRUE(window->exportTo(dir.filePath("out")));

    QFile history(dir.filePath("out/history.csv"));
    ASSERT_TRUE(history.open(QIODevice::ReadOnly | QIODevice::Text));
    const QStringList rows = QString::fromUtf8(history.readAll()).split('\n', Qt::SkipEmptyParts);
    ASSERT_EQ(rows.size(), 6);
    EXPECT_EQ(rows[0], "iter,vel_residual,cont_residual,pressure_residual");
    EXPECT_EQ(rows[5].split(',').size(), 4);
    EXPECT_TRUE(rows[5].startsWith("5,"));

    QFile forces(dir.filePath("out/forces.csv"));
    ASSERT_TRUE(forces.open(QIODevice::ReadOnly | QIODevice::Text));
    EXPECT_TRUE(forces.readAll().startsWith("wall,pressure_x"));

    QFile vtu(dir.filePath("out/result.vtu"));
    ASSERT_TRUE(vtu.open(QIODevice::ReadOnly));
    QXmlStreamReader xml(&vtu);
    bool cells = false;
    while (!xml.atEnd())
        if (xml.readNext() == QXmlStreamReader::StartElement && xml.name() == u"Piece")
            cells = xml.attributes().value("NumberOfCells") == u"48";
    EXPECT_FALSE(xml.hasError()) << xml.errorString().toStdString();
    EXPECT_TRUE(cells);
    window->selectObject("export");
    EXPECT_NE(window->findChild<QPushButton*>("exportResults"), nullptr);
}

TEST(AppWindow, CubeCase_AfterARun_ShowsTheVolumeAndItsForces)
{
    const auto window = openWindow();
    ASSERT_TRUE(window->openCase(casesRoot() + "/cube_cavity/case.cfg"));
    auto* volume = window->findChild<VolumeView*>();
    auto* flow   = window->findChild<FlowView*>();
    ASSERT_NE(volume, nullptr);
    EXPECT_TRUE(volume->isVisible());
    EXPECT_FALSE(flow->isVisible());
    EXPECT_TRUE(menuEntry(*window, "field:w")->isVisible());
    for (const char* n : {"mesh.Nx", "mesh.Ny", "mesh.Nz"})
        window->setSetting(n, "6");
    EXPECT_TRUE(showsText(*window, "6 × 6 × 6 cells"));
    runSteps(*window, 5);

    auto* forces = window->findChild<QTreeWidget*>("forces");
    ASSERT_EQ(forces->topLevelItemCount(), 7);  // six walls and the sum
    EXPECT_FALSE(forces->isColumnHidden(8));
    EXPECT_EQ(forces->headerItem()->text(1), "Force x, N");
    std::set<QString> names;
    for (int k = 0; k < 7; ++k)
        names.insert(forces->topLevelItem(k)->text(0));
    EXPECT_TRUE(names.contains("Back wall") && names.contains("Front wall"));

    window->findChild<QPushButton*>("slice:x")->click();
    EXPECT_EQ(volume->sliceAxis(), 0);
    window->findChild<QSlider*>("slicePosition")->setValue(50);
    EXPECT_NEAR(volume->slicePosition(), 0.25, 1e-12);

    QTemporaryDir dir;
    ASSERT_TRUE(window->exportTo(dir.filePath("out")));
    EXPECT_TRUE(QFile::exists(dir.filePath("out/result.vtk")));
    QFile file(dir.filePath("out/forces.csv"));
    ASSERT_TRUE(file.open(QIODevice::ReadOnly | QIODevice::Text));
    EXPECT_TRUE(file.readAll().contains("back"));

    ASSERT_TRUE(window->openCase(casesRoot() + "/channel_flow/case.cfg"));
    EXPECT_FALSE(volume->isVisible());
    EXPECT_TRUE(flow->isVisible());
    EXPECT_FALSE(menuEntry(*window, "field:w")->isVisible());
}

TEST(AppWindow, HeatedCube_AfterARun_OffersTheTemperatureAndTheHeat)
{
    const auto window = openWindow();
    ASSERT_TRUE(window->openCase(casesRoot() + "/heated_cube/case_ra1e5.cfg"));
    for (const char* n : {"mesh.Nx", "mesh.Ny", "mesh.Nz"})
        window->setSetting(n, "6");
    runSteps(*window, 5);
    auto* temperature = menuEntry(*window, "field:temperature");
    ASSERT_TRUE(temperature->isVisible());
    temperature->trigger();
    auto* forces = window->findChild<QTreeWidget*>("forces");
    EXPECT_EQ(forces->headerItem()->text(7), "Heat, W");
    EXPECT_FALSE(forces->isColumnHidden(7));
    QTemporaryDir dir;
    ASSERT_TRUE(window->exportTo(dir.filePath("out")));
    QFile heat(dir.filePath("out/heat.csv"));
    ASSERT_TRUE(heat.open(QIODevice::ReadOnly | QIODevice::Text));
    EXPECT_TRUE(heat.readLine().startsWith("wall,heat_w\n"));
    QFile fields(dir.filePath("out/result.vtk"));
    ASSERT_TRUE(fields.open(QIODevice::ReadOnly | QIODevice::Text));
    EXPECT_TRUE(fields.readAll().contains("SCALARS temperature"));
}

TEST(AppWindow, Report_AfterARun_HoldsPicturesForcesAndSettings)
{
    const auto window = openWindow();
    QTemporaryDir dir;
    const QString path = dir.filePath("report.html");
    EXPECT_FALSE(window->reportTo(path));  // nothing has run yet
    EXPECT_FALSE(QFile::exists(path));
    window->setSetting("mesh.Nx", "8");
    window->setSetting("mesh.Ny", "8");
    runSteps(*window, 5);
    menuEntry(*window, "field:v")->trigger();
    ASSERT_TRUE(window->reportTo(path));
    EXPECT_TRUE(menuEntry(*window, "field:v")->isChecked());  // as it was

    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const QString page = QString::fromUtf8(file.readAll());
    // Speed, v, pressure, the section plot and the residuals.
    EXPECT_EQ(page.count("data:image/png;base64,"), 5);
    EXPECT_TRUE(page.contains("8 × 8 cells"));
    EXPECT_TRUE(page.contains(QRegularExpression("mesh\\.Nx\\s*= 8\\s")));
    EXPECT_TRUE(page.contains("All walls"));
    EXPECT_TRUE(page.contains("did not converge"));
    EXPECT_FALSE(window->reportTo(dir.filePath("missing/report.html")));
    window->selectObject("export");
    EXPECT_NE(window->findChild<QPushButton*>("writeReport"), nullptr);
}

TEST(AppWindow, SphereCase_ClickInTheView_SelectsTheSide)
{
    const auto window = openWindow();
    ASSERT_TRUE(window->openCase(casesRoot() + "/sphere/case_re100.cfg"));
    auto*       volume = window->findChild<VolumeView*>();
    auto*       canvas = window->findChild<QWidget*>("volumeCanvas");
    const QPoint middle = canvas->rect().center();
    if (VolumeScene::isAvailable())
    {
        const QString first = "patch:" + volume->sideAt(middle);
        ASSERT_NE(first, "patch:");
        QTest::mouseClick(canvas, Qt::LeftButton, {}, middle);
        EXPECT_EQ(window->selectedObject(), first);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, middle);  // the one behind
        EXPECT_NE(window->selectedObject(), first);
        // A drag turns the view and selects nothing.
        const QString now = window->selectedObject();
        QTest::mousePress(canvas, Qt::LeftButton, {}, middle);
        QTest::mouseMove(canvas, middle + QPoint(60, 0));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, middle + QPoint(60, 0));
        EXPECT_EQ(window->selectedObject(), now);
    }
    window->findChild<BottomPane*>()->setCurrentIndex(BottomPane::CONSOLE);
    typeLine(*window, "bc.inlet.value_x = 0.5");
    runSteps(*window, 1);
    auto* forces = window->findChild<QTreeWidget*>("forces");
    ASSERT_GE(forces->topLevelItemCount(), 1);
    EXPECT_EQ(forces->topLevelItem(0)->text(0), "sphere");

    ASSERT_TRUE(window->openCase(casesRoot() + "/cube_cavity/case.cfg"));
    window->setStage(Stage::PHYSICS);
    EXPECT_FALSE(window->selectedObject().startsWith("patch:")) << "the box has no such side";
    EXPECT_EQ(row(*window, "patch:sphere"), nullptr);
    EXPECT_NE(row(*window, "front"), nullptr);
}

TEST(AppWindow, PlaneMeshCase_ClickOnASide_SelectsItAndRuns)
{
    const auto window = openWindow();
    ASSERT_TRUE(window->openCase(casesRoot() + "/channel_unstruct/case.cfg"));
    auto* flow = window->findChild<FlowView*>();
    sendMouse(flow, QEvent::MouseButtonPress, flow->pixelOf({0.0, 0.25}), Qt::LeftButton);
    EXPECT_EQ(window->selectedObject(), "patch:inlet");
    sendMouse(flow, QEvent::MouseButtonPress, flow->pixelOf({0.7, 0.5}), Qt::LeftButton);
    EXPECT_EQ(window->selectedObject(), "patch:wall_top");
    runSteps(*window, 2);
    auto* forces = window->findChild<QTreeWidget*>("forces");
    ASSERT_GE(forces->topLevelItemCount(), 2);
    EXPECT_EQ(forces->topLevelItem(0)->text(0), "wall_bottom");
}

TEST(VolumeScene, Render_BoxAlone_IsDrawnAndTurns)
{
    if (!VolumeScene::isAvailable())
        GTEST_SKIP() << "built without VTK";
    VolumeScene  scene;
    const Theme  theme = makeTheme(PaletteId::COOL, false);
    const QImage first = scene.render({200, 150}, theme);
    if (first.isNull())
        GTEST_SKIP() << "no OpenGL 3.2 on this computer";
    EXPECT_EQ(first.size(), QSize(200, 150));
    scene.turn(40.0, 0.0);
    const QImage second = scene.render({200, 150}, theme);
    EXPECT_NE(first, second);
    scene.resetView();
    EXPECT_EQ(first, scene.render({200, 150}, theme));
}

// The times a view update takes on a fine mesh. Printed, with a generous bound.
TEST(AppWindow, StlShape_AfterAStep_ShowsForcesAndTheRealCellCount)
{
    if (!ShapeMesher::isAvailable())
        GTEST_SKIP() << "built without Gmsh";
    const auto window = openWindow();
    ASSERT_TRUE(window->openCase(casesRoot() + "/doughnut/case.cfg"));
    window->findChild<BottomPane*>()->setCurrentIndex(BottomPane::CONSOLE);
    // A coarse mesh, since the sanitizers make this slow.
    for (const char* line : {"shape.refinement = 1", "mesh.Nx = 12", "mesh.Ny = 8", "mesh.Nz = 8"})
        typeLine(*window, line);
    runSteps(*window, 1);
    auto* forces = window->findChild<QTreeWidget*>("forces");
    ASSERT_GE(forces->topLevelItemCount(), 1);
    EXPECT_EQ(forces->topLevelItem(0)->text(0), "Shape");
    bool shown = false;
    for (const QLabel* label : window->findChildren<QLabel*>())
        shown = shown || label->text().endsWith("cells shown");
    EXPECT_TRUE(shown);
}

TEST(AppWindow, ViewUpdate_256Cells_StaysQuick)
{
#ifndef NDEBUG
    GTEST_SKIP() << "timings need an optimised build";
#endif
    const auto window = openWindow();
    window->setSetting("mesh.Nx", "256");
    window->setSetting("mesh.Ny", "256");
    window->selectObject("section");
    runSteps(*window, 2);
    auto* flow = window->findChild<FlowView*>();

    QElapsedTimer clock;
    flow->refresh();  // as for a new snapshot: field image, mesh and streamlines
    clock.start();
    flow->repaint();
    const double whole = clock.nsecsElapsed() / 1e6;

    clock.restart();
    constexpr int MOVES = 20;
    sendMouse(flow, QEvent::MouseButtonPress, flow->pixelOf({0.5, 0.5}), Qt::LeftButton);
    for (int k = 1; k <= MOVES; ++k)
    {
        sendMouse(flow, QEvent::MouseMove, flow->pixelOf({0.5 - 0.01 * k, 0.5}), Qt::LeftButton);
        window->repaint();
    }
    sendMouse(flow, QEvent::MouseButtonRelease, flow->pixelOf({0.3, 0.5}), Qt::NoButton);
    const double move = clock.nsecsElapsed() / 1e6 / MOVES;

    // The solver thread prepares these for every snapshot.
    FlowSnapshot synthetic;
    synthetic.nx = 256;
    synthetic.ny = 256;
    synthetic.u.assign(256 * 256, 0.1);
    synthetic.v.assign(256 * 256, -0.1);
    synthetic.p.assign(256 * 256, 0.0);
    StreamFunction stream;
    (void)streamlines(stream, FlowGrid(synthetic), synthetic.boundaries);  // factorises
    clock.restart();
    const FlowGrid grid(synthetic);
    (void)streamlines(stream, grid, synthetic.boundaries);
    std::printf("[ timing   ] 256x256: grid and streamlines off the window %.1f ms\n",
                clock.nsecsElapsed() / 1e6);

    std::printf("[ timing   ] 256x256: field redraw %.1f ms, drag step %.1f ms\n", whole, move);
    EXPECT_LT(move, 100.0);
}

TEST(AppWindow, SideNames_ClickedInPhysics_OpenTheSide)
{
    const auto window = openWindow();
    auto*      view   = window->findChild<CentrePane*>()->flow();
    window->setStage(Stage::PHYSICS);
    // The name of the left side stands inside, just right of its middle.
    QSignalSpy clicked(view, &FlowView::sideClicked);
    const QRectF domain = view->domainRect();
    QTest::mouseClick(view, Qt::LeftButton, {}, QPointF(domain.left() + 30.0, domain.center().y()).toPoint());
    ASSERT_EQ(clicked.count(), 1);
    EXPECT_EQ(clicked[0][0].toString(), "left");
    window->setStage(Stage::GEOMETRY);
    QTest::mouseClick(view, Qt::LeftButton, {}, QPointF(domain.left() + 30.0, domain.center().y()).toPoint());
    EXPECT_EQ(clicked.count(), 1) << "only in Physics";
}

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName("LG-Flow");
    QCoreApplication::setApplicationName("LG-Flow App Tests");
    Style::initialize();
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}

TEST(AppWindow, ColourRange_ByHand_StaysForTheNextRun)
{
    const auto window = openWindow();
    runSteps(*window, 3);
    window->setStage(Stage::RESULTS);
    menuEntry(*window, "colourRange")->trigger();
    auto* view = window->findChild<FlowView*>();
    const double before = view->colourRange().second;
    window->setSetting("colours.speed.range", "hand");
    EXPECT_NEAR(view->colourRange().second, before, 0.01 * before);
    window->setSetting("colours.speed.high", "0.5");
    EXPECT_EQ(view->colourRange(), (std::pair{0.0, 0.5}));
    auto* high = window->findChild<QLineEdit*>("colours.speed.high");
    ASSERT_NE(high, nullptr);
    EXPECT_TRUE(high->isVisible());
    // Another quantity has a scale of its own.
    menuEntry(*window, "field:pressure")->trigger();
    EXPECT_NE(view->colourRange(), (std::pair{0.0, 0.5}));
    EXPECT_NE(window->findChild<QWidget*>("colours.pressure.range"), nullptr);
    menuEntry(*window, "field:speed")->trigger();
    runSteps(*window, 3);
    EXPECT_EQ(view->colourRange(), (std::pair{0.0, 0.5}));
}

TEST(AppWindow, PlotPlace_Chosen_WinsOverTheShapeOfTheCase)
{
    const auto window = openWindow();
    window->setStage(Stage::RESULTS);
    auto* plot = window->findChild<SectionPlot*>();
    auto* view = window->findChild<FlowView*>();
    const auto top = [&](QWidget* w) { return w->mapTo(window.get(), QPoint(0, 0)).y(); };
    menuEntry(*window, "plots:below")->trigger();
    QCoreApplication::processEvents();
    EXPECT_GT(top(plot), top(view) + view->height());
    menuEntry(*window, "plots:beside")->trigger();
    QCoreApplication::processEvents();
    EXPECT_LT(top(plot), top(view) + view->height());
}
