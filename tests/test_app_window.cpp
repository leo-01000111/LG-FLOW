// Drives the app window with clicks and key presses (offscreen platform).
#include "ui/MainWindow.hpp"
#include "ui/PreferencesDialog.hpp"
#include "ui/Style.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTreeWidget>
#include <gtest/gtest.h>

#include <memory>
#include <set>

namespace
{
constexpr int RUN_TIMEOUT_MS = 20000;

QString casesRoot() { return QString(LGFLOW_SOURCE_DIR) + "/cases"; }

/// A shown window with the default case (lid-driven cavity) loaded.
std::unique_ptr<MainWindow> openWindow(bool persistent = false)
{
    auto window = std::make_unique<MainWindow>(casesRoot(), persistent);
    window->resize(1200, 760);
    window->show();
    window->activateWindow();
    (void)QTest::qWaitForWindowActive(window.get());
    return window;
}

QPushButton* buttonNamed(const QWidget& window, const QString& text)
{
    for (QPushButton* b : window.findChildren<QPushButton*>())
        if (b->text() == text)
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

TEST(AppWindow, Tree_DownKey_ChangesTheForm)
{
    const auto window = openWindow();
    window->selectObject("top");
    auto* tree = window->findChild<QTreeWidget*>();
    ASSERT_NE(tree, nullptr);
    tree->setFocus();
    QTest::keyClick(tree, Qt::Key_Down);
    EXPECT_TRUE(showsText(*window, "Left wall"));
}

TEST(AppWindow, TabKey_Repeated_ReachesEveryPane)
{
    const auto window = openWindow();
    buttonNamed(*window, "Preferences")->setFocus();
    std::set<const QWidget*> reached;
    for (int k = 0; k < 60; ++k)
    {
        QWidget* focus = QApplication::focusWidget();
        ASSERT_NE(focus, nullptr);
        reached.insert(focus);
        QTest::keyClick(focus, Qt::Key_Tab);
    }
    EXPECT_TRUE(reached.contains(window->findChild<QTreeWidget*>()));
    EXPECT_TRUE(reached.contains(buttonNamed(*window, "Run")));
    EXPECT_TRUE(reached.contains(buttonNamed(*window, "Show keys")));
    EXPECT_TRUE(reached.contains(window->findChild<QCheckBox*>()));
    EXPECT_TRUE(reached.contains(window->findChild<QLineEdit*>("bc.top.value_x")));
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

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName("LG-Flow");
    QCoreApplication::setApplicationName("LG-Flow App Tests");
    Style::initialize();
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
