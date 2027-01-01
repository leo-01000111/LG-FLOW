// Changes of settings with undo, and the search box.
#include "ui/BottomPane.hpp"
#include "ui/CentrePane.hpp"
#include "ui/FrameBar.hpp"
#include "ui/CommandPalette.hpp"
#include "ui/MainWindow.hpp"
#include "ui/SettingsForm.hpp"
#include "ui/Updater.hpp"

#include <QAbstractButton>
#include <QPushButton>

void MainWindow::change(const QString& key, const QString& value)
{
    const QString before = m_document.value(key);
    m_document.setValue(key, value);
    if (const auto closed = m_history.record(key, before, m_document.value(key)))
        recorded(*closed);
    // A scale set by hand starts as the one on show, so that it can be kept for the next run.
    if (key.startsWith("colours.") && key.endsWith(".range") && value == "hand" && m_snapshot)
    {
        const auto [low, high] = m_centre->colourRange();
        const QString prefix   = key.chopped(5);
        for (const auto& [end, now] : {std::pair{"low", low}, std::pair{"high", high}})
            if (!m_document.isEdited(prefix + end))
                change(prefix + end, QString::number(now, 'g', 3));
        return;
    }
    documentChanged();
}

void MainWindow::seal()
{
    if (const auto closed = m_history.seal())
        recorded(*closed);
}

void MainWindow::recorded(const EditStep& step)
{
    m_dock->echo(step.key + " = " + step.after);
    if (const Setting* setting = m_document.find(step.key))
        if (const QString problem = m_document.problem(*setting); !problem.isEmpty())
            m_dock->warn(m_document.label(*setting) + ": " + problem);
}

void MainWindow::setSetting(const QString& key, const QString& value)
{
    change(key, value);
    seal();
}

void MainWindow::apply(const QString& key, const QString& value)
{
    if (const Setting* setting = m_document.find(key))
        selectObject(setting->objectId);
    m_document.setValue(key, value);
    documentChanged();
    m_form->reload(key);
}

void MainWindow::undo()
{
    if (showsSketch())
    {
        m_sketch.undo();
        return;
    }
    seal();
    if (const auto step = m_history.undo())
    {
        apply(step->key, step->before);
        recorded({step->key, step->after, step->before});
    }
}

void MainWindow::redo()
{
    if (showsSketch())
    {
        m_sketch.redo();
        return;
    }
    seal();
    if (const auto step = m_history.redo())
    {
        apply(step->key, step->after);
        recorded(*step);
    }
}

void MainWindow::showSetting(const QString& key)
{
    if (const Setting* setting = m_document.find(key))
    {
        m_panelToggle->setChecked(true);
        selectObject(setting->objectId);
        m_form->focusSetting(key);
    }
}

void MainWindow::openSearch()
{
    seal();
    m_search->open(searchEntries());
}

std::vector<SearchEntry> MainWindow::searchEntries()
{
    std::vector<SearchEntry> entries;
    const auto command = [&](const QString& name, std::function<void()> run,
                             const QString& keywords = {}) {
        entries.push_back({name, "Command", {}, {}, keywords, std::move(run)});
    };
    const auto press = [this](const QString& id) {
        return [this, id] { m_centre->press(id); };
    };

    if (isRunning())
        command("Stop the run", [this] { stopRun(); });
    else
        command("Run the case", [this] { startRun(); }, "solve start");
    if (canContinue())
        command("Continue the run", [this] { continueRun(); }, "resume restart go on more steps");
    command("Undo the last change", [this] { undo(); });
    command("Redo the change", [this] { redo(); });
    if (!m_document.is3D())
        command("Edit the shape as a sketch", [this] { editSketch(); }, "draw geometry cad line circle");
    command("New case…", [this] { newCase(); }, "create start empty begin");
    command("Save the case", [this] { saveCase(); }, "write file");
    command("Save the case as…", [this] { saveAs(); }, "write file");
    command("Export results…", [this] { chooseExport(); }, "vtu vtk paraview history csv write");
    if (m_centre->frameBar()->hasFrames())
    {
        command("Play the run", [this] {
            setStage(Stage::RESULTS);
            m_centre->frameBar()->setPlaying(true);
        }, "frames film animation time video");
        command("Export frames…", [this] { chooseFramesExport(); }, "vtu vtk paraview film animation time series");
    }
    command("Write a report…", [this] { chooseReport(); }, "html pdf print page document");
    command("Open a case file…", [this] { openFile(); });
    for (const Stage stage : STAGES)
        command("Go to " + stageName(stage).toLower(), [this, stage] { setStage(stage); }, "stage");
    command("Show only the picture", [this] { toggleOnlyPicture(); }, "full large panels");
    command("Show no colours", press("field:none"), "field geometry");
    command("Show speed", press("field:speed"), "field velocity magnitude");
    command("Show horizontal velocity, u", press("field:u"), "field");
    command("Show vertical velocity, v", press("field:v"), "field");
    if (m_document.is3D())
        command("Show velocity to the front, w", press("field:w"), "field");
    command("Show pressure", press("field:pressure"), "field");
    command("Show vorticity", press("field:vorticity"), "field rotation curl");
    command("Show or hide vectors", press("vectors"), "arrows velocity");
    command("Show or hide streamlines", press("streamlines"));
    command("Show or hide the mesh", press("mesh"), "cells grid");
    command("Show or hide the section plot", press("sectionPlot"), "profile");
    command("Show or hide the case-file keys", [this] {
        if (auto* b = findChild<QAbstractButton*>("showKeys"))
            b->toggle();
    });
    command("Use cool colours", [this] { setColours(PaletteId::COOL); }, "palette theme");
    command("Use warm colours", [this] { setColours(PaletteId::WARM); }, "palette theme");
    command("Light appearance", [this] { setAppearance(Appearance::LIGHT); }, "theme");
    command("Dark appearance", [this] { setAppearance(Appearance::DARK); }, "theme");
    command("Follow the system appearance",
            [this] { setAppearance(Appearance::SYSTEM); }, "theme");
    const auto tab = [this](int index) {
        return [this, index] { showTab(index); };
    };
    command("Show the residual plot", tab(BottomPane::RESIDUAL), "tab convergence");
    command("Show the console", tab(BottomPane::CONSOLE), "tab log");
    command("Show the forces", tab(BottomPane::FORCES), "tab drag lift walls friction");
    command("Show the runs", tab(BottomPane::RUNS), "tab compare history");
    command("Show the problems", tab(BottomPane::PROBLEMS), "tab errors");
    command("Show or hide the residual, forces and runs", press("tables"), "panel plots");
    command("Show or hide the settings", [this] { m_panelToggle->toggle(); }, "panel left");
    command("Look for a new version", [this] { m_updater->check(true); }, "update upgrade");
    command("Open preferences", [this] { choosePreferences(); }, "settings appearance");

    for (const auto& [title, path] : m_cases)
        entries.push_back({title, "Case", {}, {}, "open " + path, [this, path = path] {
                               if (path != m_document.path() && confirmDiscard())
                                   openCase(path);
                           }});

    for (const SettingObject& object : m_document.objects())
    {
        if (!m_document.isShown(object))
            continue;
        const QString id = object.id;
        entries.push_back({m_document.objectName(object), "Object", {}, {},
                           object.name + ' ' + object.group,
                           [this, id] {
                               m_panelToggle->setChecked(true);
                               selectObject(id);
                           }});
    }

    for (const Setting& setting : m_document.settings())
    {
        if (setting.type == SettingType::DERIVED || !m_document.isVisible(setting))
            continue;
        QString owner;
        for (const SettingObject& object : m_document.objects())
            if (object.id == setting.objectId)
                owner = m_document.objectName(object);
        QString value = m_document.value(setting.key);
        for (const Choice& c : setting.choices)
            if (c.value.compare(value, Qt::CaseInsensitive) == 0)
                value = c.label;
        const QString key = setting.key;
        entries.push_back({m_document.label(setting), owner, value, key, setting.help,
                           [this, key] { showSetting(key); }});
    }
    return entries;
}

void MainWindow::choosePreferences()
{
    PreferencesDialog* dialog = createPreferences();
    dialog->exec();
    dialog->deleteLater();
}
