#pragma once

// What the tests that drive the app window have in common.
#include "ui/MainWindow.hpp"

#include <QAbstractButton>
#include <QSignalSpy>
#include <QString>
#include <QTest>
#include <gtest/gtest.h>

#include <memory>

constexpr int RUN_TIMEOUT_MS = 90000;  // the sanitizers make 3D steps slow

inline QString casesRoot() { return QString(LGFLOW_SOURCE_DIR) + "/cases"; }

/// A shown window with the default case (lid-driven cavity) loaded.
inline std::unique_ptr<MainWindow> openWindow(bool persistent = false)
{
    auto window = std::make_unique<MainWindow>(casesRoot(), persistent);
    window->resize(1200, 760);
    window->show();
    window->activateWindow();
    (void)QTest::qWaitForWindowActive(window.get());
    return window;
}

/// The row of an object in the settings, open or not.
inline QAbstractButton* row(const QWidget& window, const QString& object)
{
    return window.findChild<QAbstractButton*>("object:" + object);
}

/// Runs the open case for a number of steps and waits for the end.
inline void runSteps(MainWindow& window, int steps)
{
    QSignalSpy ended(&window, &MainWindow::runEnded);
    window.limitSteps(steps);
    window.startRun();
    ASSERT_TRUE(ended.count() > 0 || ended.wait(RUN_TIMEOUT_MS));
}
