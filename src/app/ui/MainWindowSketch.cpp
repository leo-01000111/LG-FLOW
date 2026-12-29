// The sketch editor: opening the shape of the case in it, and taking what was drawn.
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

namespace
{
constexpr std::size_t MOST_CORNERS = 80;  ///< Of an outline that is still handy to edit.

/// The rectangle of a case without a mesh file, with its sides and its shape.
Sketch sketchOf(const CaseDocument& document)
{
    using Kind = SketchRule::Kind;
    Sketch       s;
    const double width = document.width(), height = document.height();
    const auto   text  = [](double size) { return QString::number(size, 'g', 10).toStdString(); };
    const std::vector<CurveId> box = s.addRectangle({0.0, 0.0}, {width, height}, "wall");
    for (const auto& [line, side] : {std::pair{0, "bottom"}, std::pair{1, "right"},
                                     std::pair{2, "top"}, std::pair{3, "left"}})
        s.setSide(box[static_cast<std::size_t>(line)], side);
    static_cast<void>(s.join(Sketch::ORIGIN, s.curve(box[0]).start));
    static_cast<void>(s.add({.kind = Kind::DISTANCE, .curves = {box[0]}, .name = "width", .size = text(width)}));
    static_cast<void>(s.add({.kind = Kind::DISTANCE, .curves = {box[1]}, .name = "height", .size = text(height)}));
    if (!document.hasShape())
        return s;

    if (document.value("shape.type").compare("circle", Qt::CaseInsensitive) == 0)
    {
        const double  size   = document.value("shape.width").toDouble();
        const PointId centre = s.addPoint({document.value("shape.x").toDouble(),
                                           document.value("shape.y").toDouble()});
        const CurveId circle = s.addCircle(centre, 0.5 * size, "shape");
        static_cast<void>(s.add({.kind = Kind::DIAMETER, .curves = {circle}, .name = "diameter", .size = text(size)}));
        for (const Kind kind : {Kind::DISTANCE_X, Kind::DISTANCE_Y})
            static_cast<void>(s.add({.kind = kind, .points = {Sketch::ORIGIN, centre}}));
        return s;
    }
    const std::vector<Eigen::Vector2d> outline = document.shapeOutline();
    if (outline.size() < 3)
        throw std::invalid_argument("the shape of this case is not complete");
    if (outline.size() > MOST_CORNERS)
        throw std::invalid_argument("the outline of its shape has " + std::to_string(outline.size())
                                    + " points, which is too many to edit here");
    std::vector<PointId> corners;
    for (const Eigen::Vector2d& p : outline)
        corners.push_back(s.addPoint(p));
    for (std::size_t k = 0; k < corners.size(); ++k)
        static_cast<void>(s.addLine(corners[k], corners[(k + 1) % corners.size()], "shape"));
    return s;
}
}  // namespace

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
