// The sketch editor: opening the shape of the case in it, and taking what was drawn.
#include "core/CaseSketch.hpp"
#include "mesh/ShapeMesher.hpp"
#include "ui/BottomPane.hpp"
#include "ui/CentrePane.hpp"
#include "ui/MainWindow.hpp"
#include "ui/SettingsForm.hpp"
#include "ui/SketchPane.hpp"
#include "ui/SketchView.hpp"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QStackedWidget>

#include <algorithm>
#include <cmath>
#include <sstream>
#include <stdexcept>

bool MainWindow::editSketch()
{
    if (m_sketching)
    {
        setStage(Stage::GEOMETRY);
        return true;
    }
    if (m_document.is3D())
    {
        showError("Sketches are for cases in two dimensions.");
        return false;
    }
    seal();
    const std::filesystem::path file(m_document.fileOf("mesh.file").toStdWString());
    try
    {
        Sketch sketch;
        if (!m_document.usesMeshFile())
            sketch = sketchOf(m_document);
        else if (Sketch::isSketch(file))
            sketch = Sketch::read(file);
        else if (isShape(file))
            sketch = Sketch::from(readShape(file));
        else
            throw std::invalid_argument("its mesh file has cells but no outline to edit. Clear "
                                        "the mesh file to draw a shape instead");
        m_sketch.start(std::move(sketch));
    }
    catch (const std::exception& e)
    {
        showError("The shape cannot be opened as a sketch: " + QString::fromStdString(e.what()) + ".");
        return false;
    }
    m_sketchPane->view()->setSheet(m_document.width(), m_document.height());
    showSketch();
    return true;
}

void MainWindow::showSketch()
{
    m_centre->hideError();
    m_sketching = true;
    setStage(Stage::GEOMETRY);
    m_sketchPane->view()->setTool(SketchTool::SELECT);
    m_sketchPane->view()->fit();
    m_sketchPane->view()->setFocus();
    updateStatus();
}

void MainWindow::closeSketch()
{
    m_sketching = false;
    m_sketchPane->view()->setTool(SketchTool::SELECT);
    setStage(m_stage);
    updateStatus();
}

void MainWindow::discardSketch()
{
    if (m_persistent && m_sketch.isChanged()
        && QMessageBox::question(this, "Close the sketch?",
                                 "What you changed in the sketch is not saved. Close it anyway?",
                                 QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Cancel)
               != QMessageBox::Discard)
        return;
    closeSketch();
}

QString MainWindow::sketchFile()
{
    // The one it came from, unless that belongs to the program.
    const QString now = m_document.usesMeshFile() ? m_document.fileOf("mesh.file") : QString();
    const QString own = userFolder();
    const bool    shipped = !own.isEmpty() && m_document.path().startsWith(m_casesRoot + '/');
    if (now.endsWith(".sketch") && !(shipped && now.startsWith(m_casesRoot + '/')))
        return now;
    const QFileInfo about(m_document.path());
    if (const QString beside = about.absolutePath() + '/' + about.completeBaseName() + ".sketch";
        now.isEmpty() && !m_document.path().startsWith(m_casesRoot + '/') && !QFileInfo::exists(beside))
        return beside;  // a case of the user's own, whose first sketch this is
    const QString   folder = shipped && QDir().mkpath(own) ? own : about.absolutePath();
    const QString   name   = about.completeBaseName() == "case" ? about.dir().dirName()
                                                                : about.completeBaseName();
    QString path = QFileDialog::getSaveFileName(this, "Save sketch as", folder + '/' + name + ".sketch",
                                                "Sketches (*.sketch)");
    if (!path.isEmpty() && !path.endsWith(".sketch"))
        path += ".sketch";
    return path;
}

bool MainWindow::finishSketch(const QString& file)
{
    if (!m_sketching)
        return false;
    m_sketchPane->view()->setTool(SketchTool::SELECT);  // takes a size that is still being typed
    if (!m_sketch.problem().isEmpty())
    {
        m_sketchPane->showMessage("The sketch is not a shape yet. " + m_sketch.problem());
        return false;
    }
    const QString path = QDir::cleanPath(file.isEmpty() ? sketchFile() : file);
    if (path.isEmpty() || path == ".")
        return false;
    std::ostringstream text;
    m_sketch.sketch().write(text);
    const std::string words = text.str();
    QSaveFile         out(path);
    if (!out.open(QIODevice::WriteOnly)
        || out.write(words.data(), static_cast<qint64>(words.size())) != static_cast<qint64>(words.size())
        || !out.commit())
    {
        m_sketchPane->showMessage("The sketch was not saved. Choose a folder you can write to. "
                                  + out.errorString());
        return false;
    }

    // Cells of about the size they had.
    const bool first = !m_document.usesMeshFile();
    if (first && !m_document.isEdited("mesh.cell"))
    {
        const double nx = m_document.value("mesh.Nx").toDouble(), ny = m_document.value("mesh.Ny").toDouble();
        if (nx > 0.0 && ny > 0.0)
            change("mesh.cell", QString::number(std::max(m_document.width() / nx, m_document.height() / ny), 'g', 3));
    }
    // What was set for a side stays with it under its new name.
    std::vector<std::pair<QString, QString>> moved;
    for (const auto& [before, now] : m_sketch.renamedSides())
    {
        const QString size = m_document.value("mesh.cell." + before);
        if (!size.isEmpty() && size != m_document.value("mesh.cell"))
            moved.emplace_back("mesh.cell." + now, size);
        for (const Setting& setting : m_document.settings())
            if (const QString start = "bc." + before + "."; setting.key.startsWith(start)
                                                            && setting.type != SettingType::DERIVED)
                moved.emplace_back("bc." + now + "." + setting.key.mid(start.size()),
                                   m_document.value(setting.key));
    }
    // The shape keeps its finer cells, if one of its sides still has that name.
    if (first && m_document.hasShape() && !ShapeMesher::touchesEdge(m_document.toConfig()))
        if (const double finer = m_document.value("shape.refinement").toDouble(); finer > 1.0)
            for (const auto& [from, now] : m_sketch.sideNames())
                if (from == "shape")
                    moved.emplace_back("mesh.cell." + now,
                                       QString::number(m_document.value("mesh.cell").toDouble() / finer, 'g', 3));
    if (m_document.hasShape())
        change("shape.type", "none");
    const QFileInfo about(path);
    const bool beside = about.absolutePath() == QFileInfo(m_document.path()).absolutePath();
    change("mesh.file", beside ? about.fileName() : path);
    m_document.reread();
    for (const auto& [key, value] : moved)
        if (m_document.find(key) && m_document.value(key) != value)
            change(key, value);
    // The schemes of a rectangular mesh do not all work with triangles.
    if (const Setting* scheme = m_document.find("solver.convection_scheme");
        scheme && !m_document.problem(*scheme).isEmpty())
        change(scheme->key, "linear_upwind");
    // Some names say what a side is. The user sees it in Physics and can change it.
    for (const auto& [side, count] : m_sketch.sides())
        for (const auto& [word, type] : {std::pair{"wall", "WALL"}, std::pair{"inlet", "INLET"},
                                         std::pair{"outlet", "OUTLET"},
                                         std::pair{"symmetry", "SYMMETRY"}})
        {
            const QString  key     = "bc." + side + ".type";
            const Setting* setting = m_document.find(key);
            if (side.startsWith(word) && setting && !m_document.problem(*setting).isEmpty())
                change(key, type);
        }
    seal();
    m_dock->say("Sketch saved in " + QDir::toNativeSeparators(path));
    closeSketch();
    documentChanged();
    return true;
}
