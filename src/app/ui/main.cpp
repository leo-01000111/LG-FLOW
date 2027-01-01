/**
 * @file
 * @brief lgflow_app, the Qt desktop app.
 *
 * Developer option, renders the window to a PNG and exits without reading or
 * changing saved preferences:
 *
 *   lgflow_app --screenshot out.png [--case file.cfg] [--run steps]
 *              [--select object] [--set key=value]... [--theme light|dark]
 *              [--colours cool|warm] [--size WxH] [--preferences | --new]
 *              [--field speed|u|v|pressure|vorticity] [--keys] [--press name]...
 *              [--search text]
 *              [--frame number] [--tab name] [--command line]... [--compare run]
 *              [--section-share fraction] [--record folder --from step]
 *
 * --record writes every step of the run from --from on, in both colour sets, as
 * cool_00000.png and warm_00000.png. --press then acts before the run.
 *
 * Objects: domain, mesh, fluid, top, left, right, bottom, schemes, relaxation,
 * timestep, stopping, export.
 */
#include "ui/FlowView.hpp"
#include "ui/MainWindow.hpp"
#include "ui/NewCaseDialog.hpp"
#include "ui/PreferencesDialog.hpp"
#include "ui/ProgramFolder.hpp"
#include "ui/Style.hpp"
#include "ui/Updater.hpp"

#include <QAction>
#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QProcess>
#include <QPushButton>
#include <QSlider>
#include <QTabWidget>
#include <QTreeWidget>

#include <cstdio>
#include <string_view>

namespace
{
/// The folder holding cases/: beside the exe (an installed copy), working directory,
/// source tree, then up from the exe.
QString findCasesRoot()
{
    const QString installed = programFolder() + "/cases";
    if (QFileInfo(installed).isDir())
        return installed;
    if (QFileInfo("cases").isDir())
        return QDir("cases").absolutePath();
    const QString source = QString::fromUtf8(LGFLOW_SOURCE_DIR) + "/cases";
    if (QFileInfo(source).isDir())
        return source;
    QDir dir(QCoreApplication::applicationDirPath());
    do
    {
        if (dir.exists("cases"))
            return dir.absoluteFilePath("cases");
    } while (dir.cdUp());
    return QDir("cases").absolutePath();
}

/// The case named on the command line, with or without --case; empty without one.
QString caseToOpen(const QCommandLineParser& options)
{
    const QStringList files = options.positionalArguments();
    return QDir::fromNativeSeparators(files.isEmpty() ? options.value("case") : files.first());
}

int screenshot(const QCommandLineParser& options)
{
    MainWindow window(findCasesRoot(), false);
    window.setColours(options.value("colours") == "warm" ? PaletteId::WARM : PaletteId::COOL);
    window.setAppearance(options.value("theme") == "dark" ? Appearance::DARK : Appearance::LIGHT);
    window.setAttribute(Qt::WA_DontShowOnScreen);

    const QStringList size = options.value("size").split('x');
    if (size.size() == 2)
        window.resize(size[0].toInt(), size[1].toInt());
    window.show();

    if (const QString file = caseToOpen(options); !file.isEmpty() && !window.openCase(file))
        std::fputs("lgflow_app: could not open the case\n", stderr);
    for (const QString& assignment : options.values("set"))
        window.setSetting(assignment.section('=', 0, 0), assignment.section('=', 1));
    if (options.isSet("select"))
        window.selectObject(options.value("select"));
    const auto pressButtons = [&](const QStringList& names) {
        for (const QString& name : names)
            if (auto* action = window.findChild<QAction*>(name))
                action->trigger();
            else if (auto* button = window.findChild<QAbstractButton*>(name))
                button->click();
    };
    if (options.isSet("plot-share"))
        window.setPlotShare(options.value("plot-share").toDouble());
    if (const QStringList zoom = options.value("zoom").split(','); zoom.size() == 3)
    {
        auto* flow = window.findChild<FlowView*>();
        flow->zoomAt(flow->pixelOf({zoom[0].toDouble(), zoom[1].toDouble()}), zoom[2].toDouble());
    }
    const QString folder = options.value("record");
    if (!folder.isEmpty())
    {
        pressButtons(options.values("press"));
        window.showEvery(1);
        QObject::connect(&window, &MainWindow::stepShown, &window,
                         [&, first = options.value("from").toInt(), frame = 0](int step) mutable {
                             if (step < first || step == 0)
                                 return;
                             for (const char* set : {"cool", "warm"})
                             {
                                 window.setColours(set == std::string_view("warm")
                                                       ? PaletteId::WARM
                                                       : PaletteId::COOL);
                                 window.grab().save(QString("%1/%2_%3.png")
                                                        .arg(folder, set)
                                                        .arg(frame, 5, 10, QChar('0')));
                             }
                             ++frame;
                         });
    }
    if (options.isSet("run"))
    {
        QEventLoop loop;
        QObject::connect(&window, &MainWindow::runEnded, &loop, &QEventLoop::quit);
        window.limitSteps(options.value("run").toInt());
        window.startRun();
        if (window.isRunning())
            loop.exec();
    }
    QCoreApplication::processEvents();

    for (const QString& line : options.values("command"))
    {
        window.command(line);
        if (window.isRunning())
        {
            QEventLoop loop;
            QObject::connect(&window, &MainWindow::runEnded, &loop, &QEventLoop::quit);
            loop.exec();
        }
    }
    if (options.isSet("report") && !window.reportTo(options.value("report")))
        return 1;
    if (auto* dock = window.findChild<QTabWidget*>("dock"); dock && options.isSet("tab"))
        for (int k = 0; k < dock->count(); ++k)
            if (dock->tabText(k).startsWith(options.value("tab"), Qt::CaseInsensitive))
                window.showTab(k);
    if (auto* runs = window.findChild<QTreeWidget*>("runs"); runs && options.isSet("compare"))
        for (int k = 0; k < runs->topLevelItemCount(); ++k)
            if (runs->topLevelItem(k)->text(0) == options.value("compare"))
                runs->topLevelItem(k)->setCheckState(0, Qt::Checked);

    for (const Stage stage : STAGES)
        if (options.value("stage").compare(stageName(stage), Qt::CaseInsensitive) == 0)
            window.setStage(stage);
    // Press the named view buttons, as a user would.
    QStringList press = folder.isEmpty() ? options.values("press") : QStringList();
    if (options.isSet("field"))
        press << "field:" + options.value("field").toLower();
    pressButtons(press);
    if (const auto* make = window.findChild<QPushButton*>("makeMesh"))
        while (make->text().startsWith("Making"))
            QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents);
    for (QPushButton* button : window.findChildren<QPushButton*>())
        if (options.isSet("keys") && button->text() == "Show keys")
            button->click();
    QCoreApplication::processEvents();

    if (options.isSet("search"))
    {
        window.openSearch();
        if (auto* box = window.findChild<QLineEdit*>("paletteInput"))
            box->setText(options.value("search"));
        QCoreApplication::processEvents();
    }

    if (auto* slider = window.findChild<QSlider*>("frame"); slider && options.isSet("frame"))
    {
        slider->setValue(options.value("frame").toInt());
        QCoreApplication::processEvents();
    }

    QPixmap image = window.grab();
    if (options.isSet("preferences") || options.isSet("new"))
    {
        QDialog* dialog = options.isSet("new")
                              ? static_cast<QDialog*>(makeOwned<NewCaseDialog>("Documents/LG-Flow", &window))
                              : window.createPreferences();
        dialog->setAttribute(Qt::WA_DontShowOnScreen);
        dialog->show();
        QCoreApplication::processEvents();
        QPainter painter(&image);
        painter.fillRect(window.rect(), QColor(0, 0, 0, 100));
        painter.drawPixmap((window.width() - dialog->width()) / 2, 60, dialog->grab());
    }
    if (!image.save(options.value("screenshot"), "PNG"))
    {
        std::fputs("lgflow_app: could not write the screenshot\n", stderr);
        return 1;
    }
    return 0;
}
}  // namespace

int main(int argc, char* argv[])
{
    // A screenshot has the requested size in pixels, whatever the screen scaling.
    for (int i = 1; i < argc; ++i)
        if (std::string_view(argv[i]) == "--screenshot")
            qputenv("QT_ENABLE_HIGHDPI_SCALING", "0");

    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName("LG-Flow");
    QCoreApplication::setApplicationName("LG-Flow App");
    QCoreApplication::setApplicationVersion(LGFLOW_VERSION);

    QCommandLineParser options;
    options.addHelpOption();
    options.addVersionOption();
    options.addPositionalArgument("case", "Case file to open, as when it is double-clicked.", "[case]");
    options.addOption({"screenshot", "Developer: render the window to a PNG and exit.", "file"});
    options.addOption({"case", "Case file to open.", "cfg"});
    options.addOption({"run", "With --screenshot: run up to this many steps.", "steps"});
    options.addOption({"select", "With --screenshot: object to open.", "object"});
    options.addOption({"stage", "With --screenshot: geometry, physics, solve or results.", "name"});
    options.addOption({"set", "With --screenshot: change a setting.", "key=value"});
    options.addOption({"theme", "With --screenshot: light or dark.", "theme", "light"});
    options.addOption({"colours", "With --screenshot: cool or warm.", "set", "cool"});
    options.addOption({"size", "With --screenshot: window size.", "WxH"});
    options.addOption({"field", "With --screenshot: speed, u, v, pressure or vorticity.", "name"});
    options.addOption({"zoom", "With --screenshot: zoom in on a point.", "x,y,factor"});
    options.addOption({"press", "With --screenshot: press a view toggle or field button.", "name"});
    options.addOption({"plot-share", "With --screenshot: part of the room for the plots, 0 to 1.", "fraction"});
    options.addOption({"record", "With --screenshot: save every step in both colour sets.", "folder"});
    options.addOption({"from", "With --record: first step to save.", "step", "1"});
    options.addOption({"keys", "With --screenshot: show the case-file keys."});
    options.addOption({"tab", "With --screenshot: residual, console, forces, runs or problems.", "name"});
    options.addOption({"command", "With --screenshot: type a console line after the run.", "line"});
    options.addOption({"frame", "With --screenshot: show a frame of a run in time, from 0.", "number"});
    options.addOption({"report", "With --screenshot: also write the report of the run.", "html"});
    options.addOption({"compare", "With --screenshot: overlay a run.", "number"});
    options.addOption({"search", "With --screenshot: show the search box.", "text"});
    options.addOption({"new", "With --screenshot: show the dialog for a new case."});
    options.addOption({"preferences", "With --screenshot: show the preferences dialog."});
    options.process(app);

    Style::initialize();
    if (options.isSet("screenshot"))
        return screenshot(options);

    Updater::runsTwice();  // from now on other windows know of this one
    QString installer;
    bool    reopen = false;
    int     code   = 0;
    {
        MainWindow window(findCasesRoot(), true);
        window.show();
        if (const QString file = caseToOpen(options); !file.isEmpty())
            window.openCase(file);
        code      = app.exec();
        installer = window.updater().installOnExit();
        reopen    = window.updater().reopens();
    }
    // The solver has stopped as well by now, so no file is in use. With another window still
    // open the update waits for the next time.
    if (!installer.isEmpty() && !Updater::runsTwice()
        && !QProcess::startDetached(installer, installerArguments(reopen)))
        QMessageBox::warning(nullptr, "Update",
                             "The installer could not be started. It is in " + installer);
    return code;
}
