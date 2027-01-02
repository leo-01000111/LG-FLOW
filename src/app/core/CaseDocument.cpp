#include "core/CaseDocument.hpp"

#include "core/RotatingZone.hpp"
#include "io/GmshReader.hpp"
#include "mesh/FineRegion.hpp"
#include "mesh/ShapeMesher.hpp"
#include "mesh/Sheet.hpp"
#include "mesh/VolumeQuality.hpp"
#include "mesh/SheetMesher.hpp"
#include "mesh/SolidMesher.hpp"
#include "mesh/VolumeMesh.hpp"
#include "sketch/Sketch.hpp"
#include "solver/FanCurve.hpp"
#include "solver/InletProfile.hpp"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QSaveFile>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <numbers>
#include <stdexcept>

namespace
{
/// Cell size along a side; its name follows.
const QString SIDE_CELL = "mesh.cell.";
const QString REGION    = "mesh.region.";
const QString SHEET     = "sheet.";

/// "inlet" for "bc.inlet.type"; empty for other keys.
QString sideOf(const QString& key)
{
    return key.startsWith("bc.") ? key.mid(3, key.lastIndexOf('.') - 3) : QString();
}

std::string trimmed(const std::string& s)
{
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return {};
    return s.substr(first, s.find_last_not_of(" \t\r\n") - first + 1);
}

/// Key of a "key = value" line, empty for blank lines and comments.
std::string lineKey(const std::string& line)
{
    const std::string text = trimmed(line);
    if (text.empty() || text.front() == '#')
        return {};
    return trimmed(text.substr(0, text.find('=')));
}

/// "bc.top.value_x" -> "bc.top.value"; empty for every other key.
std::string aliasOf(const std::string& key)
{
    if (key.starts_with("bc.") && key.ends_with(".value_x"))
        return key.substr(0, key.size() - 2);
    return {};
}

bool sameValue(const Setting* setting, const QString& a, const QString& b)
{
    if (a == b)
        return true;
    if (!setting)
        return false;
    if (setting->type == SettingType::CHOICE)
        return a.compare(b, Qt::CaseInsensitive) == 0;
    if (setting->type == SettingType::REAL || setting->type == SettingType::INTEGER)
    {
        bool okA = false;
        bool okB = false;
        const double x = a.toDouble(&okA);
        const double y = b.toDouble(&okB);
        return okA && okB && SettingsTable::validate(*setting, a).isEmpty() && !(x < y)
               && !(y < x);
    }
    return false;
}

QString shortNumber(double v)
{
    if (!std::isfinite(v))
        return "–";
    return QString::number(v, 'g', 4);
}

std::optional<BoundaryType> parseType(const QString& text)
{
    const QString t = text.toUpper();
    if (t == "WALL")
        return BoundaryType::WALL;
    if (t == "INLET")
        return BoundaryType::INLET;
    if (t == "PARABOLIC_INLET")
        return BoundaryType::PARABOLIC_INLET;
    if (t == "PRESSURE_INLET")
        return BoundaryType::PRESSURE_INLET;
    if (t == "OUTLET")
        return BoundaryType::OUTLET;
    if (t == "SYMMETRY")
        return BoundaryType::SYMMETRY;
    return std::nullopt;
}
}  // namespace

void CaseDocument::load(const QString& path)
{
    // Config::load gives the same errors as the command-line solver.
    Config check;
    check.load(path.toLocal8Bit().toStdString());

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        throw std::runtime_error("Cannot read '" + path.toStdString() + "'");

    std::vector<std::string>           lines;
    std::map<std::string, std::string> entries;
    while (!file.atEnd())
    {
        std::string line = file.readLine().toStdString();
        while (!line.empty() && (line.back() == '\n' || line.back() == '\r'))
            line.pop_back();
        const std::string key = lineKey(line);
        if (!key.empty())
            entries[key] = trimmed(line.substr(line.find('=') + 1));
        lines.push_back(std::move(line));
    }

    m_path    = path;
    m_lines   = std::move(lines);
    m_entries = std::move(entries);
    m_edits.clear();
    refreshMesh();
    refreshSolid();
}

void CaseDocument::save(const QString& path)
{
    const std::string text = toText();
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)
        || file.write(text.data(), static_cast<qint64>(text.size()))
               != static_cast<qint64>(text.size())
        || !file.commit())
        throw std::runtime_error("Cannot write '" + path.toStdString()
                                 + "': " + file.errorString().toStdString());
    load(path);
}

QString CaseDocument::path() const { return m_path; }

std::vector<std::reference_wrapper<const SettingObject>> CaseDocument::objects() const
{
    std::vector<std::reference_wrapper<const SettingObject>> all;
    const auto addPatches = [&] {
        for (const QString& name : usesMeshFile() ? m_mesh.patches : m_solid.sheets)
            if (std::ranges::none_of(SettingsTable::objects(), [&](const SettingObject& object) {
                    return object.side == name;
                }))
                all.emplace_back(SettingsTable::patch(name).object);
    };
    QString group;
    for (const SettingObject& object : SettingsTable::objects())
    {
        if (group == "Boundaries" && object.group != group)
            addPatches();
        group = object.group;
        all.emplace_back(object);
    }
    return all;
}

std::vector<std::reference_wrapper<const Setting>> CaseDocument::settings() const
{
    std::vector<std::reference_wrapper<const Setting>> all(SettingsTable::settings().begin(),
                                                           SettingsTable::settings().end());
    for (const SettingObject& object : objects())
        if (object.id.startsWith("patch:"))
            for (const Setting& setting : SettingsTable::patch(object.side).settings)
                all.emplace_back(setting);
    return all;
}

const Setting* CaseDocument::find(const QString& key) const
{
    // A patch called "shape" has the keys of the shape, which 3D cases do not have.
    if (const QString side = key.startsWith(SIDE_CELL) ? key.mid(SIDE_CELL.size()) : sideOf(key);
        !side.isEmpty())
        for (const SettingObject& object : objects())
            if (object.side == side && object.id.startsWith("patch:"))
                for (const Setting& setting : SettingsTable::patch(side).settings)
                    if (setting.key == key)
                        return &setting;
    return SettingsTable::find(key);
}

std::string CaseDocument::fileKey(const std::string& key) const
{
    if (m_entries.contains(key))
        return key;
    const std::string alias = aliasOf(key);
    return !alias.empty() && m_entries.contains(alias) ? alias : key;
}

QString CaseDocument::defaultValue(const Setting& setting) const
{
    if (setting.key == "shape.x" || setting.key == "shape.y" || setting.key == "shape.z")
        return QString::number(0.5 * number("mesh.L" + setting.key.right(1)), 'g', 10);
    if (setting.key == "mesh.cell")
        return m_mesh.drawing && m_mesh.plane
                   ? QString::number(std::max(m_mesh.plane->lx(), m_mesh.plane->ly()) / 40.0, 'g', 6)
                   : QString("0.025");
    if (setting.key == "rotor.cell" || setting.key.startsWith(SIDE_CELL))
        return value("mesh.cell");
    // The normal size of the cells in 3D, as in SolidMesher.
    const auto coarse = [this] {
        return std::min({number("mesh.Lx") / std::max(number("mesh.Nx"), 1.0),
                         number("mesh.Ly") / std::max(number("mesh.Ny"), 1.0),
                         number("mesh.Lz") / std::max(number("mesh.Nz"), 1.0)});
    };
    if (setting.key.startsWith(SHEET) && setting.key.endsWith(".cell"))
    {
        const auto length = m_solid.lengths.find(value(setting.key.chopped(4) + "name").trimmed());
        return QString::number(length == m_solid.lengths.end()
                                   ? coarse()
                                   : std::min(coarse(), length->second / Sheet::DEFAULT_CELLS),
                               'g', 4);
    }
    if (setting.key.startsWith("bc.") && setting.key.endsWith(".type") && is3D()
        && isSheet(sideOf(setting.key)))
        return "WALL";
    if (setting.key.startsWith(REGION) && setting.type == SettingType::REAL)
    {
        // As in FineRegion.
        const PlaneMesh* mesh = m_mesh.plane.get();
        Eigen::Vector3d  size = Eigen::Vector3d::Ones(), middle = 0.5 * size;
        double           cell = value("mesh.cell").toDouble();
        if (mesh)
        {
            size.head<2>()   = Eigen::Vector2d(mesh->lx(), mesh->ly());
            middle.head<2>() = 0.5 * size.head<2>() + mesh->origin();
        }
        else if (is3D())
        {
            size   = {number("mesh.Lx"), number("mesh.Ly"), number("mesh.Lz")};
            middle = 0.5 * size;
            cell   = coarse();
        }
        const double smallest = is3D() ? size.minCoeff() : size.head<2>().minCoeff();
        const QString         name   = setting.key.section('.', 3);
        const double          number = name == "x"        ? middle.x()
                                       : name == "y"      ? middle.y()
                                       : name == "z"      ? middle.z()
                                       : name == "width"  ? 0.5 * size.x()
                                       : name == "height" ? 0.5 * size.y()
                                       : name == "depth"  ? 0.5 * size.z()
                                       : name == "radius" ? 0.25 * smallest
                                                          : 0.5 * cell;
        return QString::number(std::abs(number) < 1e-9 * size.maxCoeff() ? 0.0 : number, 'g', 4);
    }
    if (setting.key.endsWith(".thermal"))
    {
        // The solver goes by the keys present when this one is absent.
        const auto given = [&](const char* name) {
            const QString key = setting.key.chopped(7) + name;
            return m_entries.contains(key.toStdString()) || m_edits.contains(key);
        };
        return given("temperature") ? "temperature" : given("heat_flux") ? "heat_flux" : "insulated";
    }
    if (setting.key.endsWith(".temperature"))
        return value("heat.reference_temperature");
    if (setting.key != "section.position")
        return setting.defaultValue;
    const double length = value("section.axis") == "horizontal" ? height() : width();
    return QString::number(length > 0.0 ? length / 2.0 : 0.5, 'g', 6);
}

QString CaseDocument::loadedValue(const QString& key) const
{
    const Setting* view = find(key);
    if (view && view->view)
        return defaultValue(*view);
    const auto it = m_entries.find(fileKey(key.toStdString()));
    if (it != m_entries.end())
        return QString::fromStdString(it->second);
    const Setting* setting = find(key);
    return setting ? defaultValue(*setting) : QString();
}

QString CaseDocument::value(const QString& key) const
{
    if (key.startsWith('='))
        return derived(key);
    if (const auto shown = m_view.find(key); shown != m_view.end())
        return shown->second;
    const auto edit = m_edits.find(key);
    return edit != m_edits.end() ? edit->second : loadedValue(key);
}

void CaseDocument::setValue(const QString& key, const QString& text)
{
    const Setting* setting = find(key);
    auto& changes = setting && setting->view ? m_view : m_edits;
    if (sameValue(setting, text, loadedValue(key)))
        changes.erase(key);
    else
        changes[key] = text;
    if (movesSurface(key))
    {
        refreshMesh();
        refreshSolid();
    }
}

void CaseDocument::reset(const QString& key)
{
    m_edits.erase(key);
    m_view.erase(key);
    if (movesSurface(key))
    {
        refreshMesh();
        refreshSolid();
    }
}

bool CaseDocument::isEdited(const QString& key) const
{
    return m_edits.contains(key) || m_view.contains(key);
}

bool CaseDocument::hasEdits() const { return !m_edits.empty(); }

bool CaseDocument::is3D() const { return value("mesh.dimensions").trimmed() == "3"; }

bool CaseDocument::usesMeshFile() const
{
    return !value("mesh.file").trimmed().isEmpty() && (is3D() || !namesShape());
}

bool CaseDocument::hasFreeMesh() const { return usesMeshFile() || !m_solid.sheets.empty(); }

QString CaseDocument::resolved(const QString& file) const
{
    if (file.isEmpty() || QFileInfo::exists(file))
        return file;
    // Older cases name the file from the folder of the program, hence the bare name.
    for (const QString& name : {file, QFileInfo(file).fileName()})
        if (const QFileInfo beside(QFileInfo(m_path).dir(), name); beside.exists())
            return beside.absoluteFilePath();
    return file;
}

QString CaseDocument::fileOf(const QString& key) const { return resolved(value(key).trimmed()); }

std::string CaseDocument::fingerprint() const { return toText() + m_mesh.stamp.toStdString(); }

void CaseDocument::reread() { refreshMesh(); }

void CaseDocument::refreshMesh()
{
    if (!usesMeshFile())
    {
        m_mesh = {};
        return;
    }
    const QString   path = resolved(value("mesh.file").trimmed());
    const QFileInfo file(path);
    if (!file.isFile())
    {
        m_mesh         = {};
        m_mesh.problem = "There is no such file, here or beside the case.";
        return;
    }
    const bool drawing = !is3D() && isShape(path.toStdString());
    QString    stamp = QString("%1|%2|%3|%4").arg(file.absoluteFilePath()).arg(file.size())
                        .arg(file.lastModified().toMSecsSinceEpoch()).arg(is3D());
    const std::vector<QString> thin = drawing ? thinSides(path.toLocal8Bit().toStdString())
                                              : std::vector<QString>{};
    if (drawing)
    {
        for (const QString& side : thin)  // a fan has other cells than a wall
            stamp += "|" + rawValue("bc." + side + ".type").toUpper();
        stamp += hasRotor() ? "|turns" : "|still";
        for (const char* key : {"mesh.cell", "rotor.x", "rotor.y", "rotor.radius",
                                "rotor.inner_radius", "rotor.cell"})
            if (const auto edit = m_edits.find(key); edit != m_edits.end())
                stamp += "|" + edit->second;
            else if (const auto entry = m_entries.find(key); entry != m_entries.end())
                stamp += "|" + QString::fromStdString(entry->second);
            else
                stamp += "|";
        for (const auto& [key, text] : keysFrom({SIDE_CELL, REGION}))
            stamp += "|" + key + "=" + text;
    }
    if (stamp == m_mesh.stamp)
        return;
    m_mesh       = {};
    m_mesh.stamp   = stamp;
    m_mesh.drawing = drawing;
    m_mesh.thin    = thin;
    try
    {
        GmshReader        reader;
        const std::string name = path.toLocal8Bit().toStdString();
        if (!is3D())
        {
            UnstructuredMesh mesh;
            if (drawing)
                mesh = previewMesh(name);
            else
                reader.read(name, mesh);
            for (int f = mesh.numInteriorFaces(); f < mesh.numFaces(); ++f)
                if (mesh.face(FaceId{f}).patchId < 0)
                    throw std::runtime_error("A part of its boundary has no name.");
            m_mesh.plane = std::make_shared<const PlaneMesh>(mesh);
            if (m_mesh.cells == 0)
                m_mesh.cells = mesh.numCells();
            for (const PlaneMesh::Patch& patch : m_mesh.plane->patches())
                m_mesh.patches.push_back(patch.name);
            return;
        }
        VolumeMesh mesh;
        reader.read(name, mesh);
        m_mesh.surface = std::make_shared<const VolumeSurface>(mesh);
        m_mesh.cells   = mesh.numCells();
        m_mesh.steepest = VolumeQuality::of(mesh).angle;
        for (const VolumeSurface::Side& side : m_mesh.surface->sides())
            m_mesh.patches.push_back(QString::fromStdString(side.name));
    }
    catch (const std::exception& e)
    {
        m_mesh.problem = "Not a mesh the solver can read. " + QString::fromStdString(e.what());
    }
}

std::map<QString, QString> CaseDocument::keysFrom(const std::vector<QString>& beginnings) const
{
    const auto belongs = [&](const QString& key) {
        return std::ranges::any_of(beginnings, [&](const QString& b) { return key.startsWith(b); });
    };
    std::map<QString, QString> found;
    for (const auto& [key, text] : m_entries)
        if (const QString name = QString::fromStdString(key); belongs(name))
            found[name] = QString::fromStdString(text);
    for (const auto& [key, text] : m_edits)
        if (belongs(key))
            found[key] = text;
    return found;
}

QString CaseDocument::rawValue(const QString& key) const
{
    if (const auto edit = m_edits.find(key); edit != m_edits.end())
        return edit->second.trimmed();
    const auto entry = m_entries.find(key.toStdString());
    return entry == m_entries.end() ? QString() : QString::fromStdString(entry->second).trimmed();
}

std::vector<QString> CaseDocument::thinSides(const std::string& file)
{
    std::vector<QString> names;
    try
    {
        const Drawing drawing = readShape(file);
        for (const Drawing::Loop& line : drawing.thin())
            for (const DrawnCurve& c : line)
                if (const QString name = QString::fromStdString(c.patch);
                    std::ranges::find(names, name) == names.end())
                    names.push_back(name);
    }
    catch (const std::exception&)
    {
        // refreshMesh() reads it again and says what is wrong.
    }
    return names;
}

UnstructuredMesh CaseDocument::previewMesh(const std::string& file)
{
    constexpr double MOST_CELLS = 8000.0;
    const Drawing    drawing    = readShape(file);
    Config           config     = toConfig();
    config.set("mesh.wall_cell", 0.0);
    try
    {
        const double cells = expectedCells(drawing, config);
        if (cells > MOST_CELLS)
        {
            // All sizes grow by the same factor.
            const double factor = std::sqrt(cells / MOST_CELLS);
            std::vector<std::string> keys{"mesh.cell", "rotor.cell"};
            for (const auto& [key, text] : keysFrom({SIDE_CELL, REGION}))
                if (key.startsWith(SIDE_CELL) || key.endsWith(".cell"))
                    keys.push_back(key.toStdString());
            for (const std::string& key : keys)
                if (config.has(key))
                    config.set(key, factor * config.get<double>(key));
            m_mesh.cells = static_cast<int>(std::min(cells, 1e9));
        }
        return drawingMesh(drawing, config);
    }
    catch (const std::invalid_argument& e)
    {
        // Half-typed settings must not take the walls out of the tree.
        m_mesh.drawingProblem = QString::fromStdString(e.what()).section(": ", 1);
        m_mesh.drawingProblem = m_mesh.drawingProblem.left(1).toUpper() + m_mesh.drawingProblem.mid(1)
                                + ".";
        m_mesh.cells = 0;
        Config plain;
        for (const QString& side : m_mesh.thin)
            if (rawValue("bc." + side + ".type").compare("fan", Qt::CaseInsensitive) == 0)
                plain.set("bc." + side.toStdString() + ".type", std::string("FAN"));
        return drawingMesh(drawing, plain);
    }
}

bool CaseDocument::movesSurface(const QString& key)
{
    return key == "mesh.cell" || key.startsWith(SIDE_CELL) || key.startsWith(REGION)
           || key.startsWith("rotor.") || (key.startsWith("bc.") && key.endsWith(".type"))
           || key == "mesh.file" || key == "mesh.dimensions"
           || key.startsWith("mesh.L") || key.startsWith("shape.") || key.startsWith(SHEET);
}

bool CaseDocument::offers(const Setting& setting, const QString& choice) const
{
    if (setting.key == "shape.type" && choice != "none")
        return is3D() == (choice == "stl");
    if (setting.key.startsWith(REGION) && (choice == "circle" || choice == "sphere"))
        return is3D() == (choice == "sphere");
    if (setting.key.startsWith("bc.") && setting.key.endsWith(".type"))
    {
        const bool fan = choice.compare("fan", Qt::CaseInsensitive) == 0;
        return isSheet(sideOf(setting.key)) ? (fan && !isCompressible()) || choice.compare("wall", Qt::CaseInsensitive) == 0
                                            : !fan;
    }
    if (setting.key == "solver.turbulence" && isCompressible())
        return choice.compare("laminar", Qt::CaseInsensitive) == 0
               || choice.compare("SST", Qt::CaseInsensitive) == 0;
    if (setting.key == "mesh.adapt_by")
        return choice.compare("temperature", Qt::CaseInsensitive) != 0 || isCompressible() || hasHeat();
    return (!is3D() && !isCompressible()) || setting.key != "bc.shape.thermal" || choice != "solid";
}

void CaseDocument::refreshSolid()
{
    m_solid.sheets.clear();
    if (is3D() && !usesMeshFile())
        for (int k = 1; k <= Sheet::MAX_COUNT; ++k)
            if (const QString prefix = SHEET + QString::number(k) + ".",
                name = value(prefix + "name").trimmed();
                !value(prefix + "file").trimmed().isEmpty() && !name.isEmpty()
                && std::ranges::find(m_solid.sheets, name) == m_solid.sheets.end())
                m_solid.sheets.push_back(name);
    const Config config = toConfig();
    if (!is3D() || usesMeshFile() || (!ShapeMesher::hasShape(config) && !Sheet::any(config)))
    {
        m_solid = {};
        return;
    }
    if (Sheet::any(config))
    {
        refreshSheets(config);
        return;
    }
    const QFileInfo file(resolved(value("shape.file").trimmed()));
    QString stamp = QString("%1|%2|%3").arg(file.absoluteFilePath()).arg(file.size())
                        .arg(file.lastModified().toMSecsSinceEpoch());
    for (const char* key : {"shape.type", "shape.scale", "shape.x", "shape.y", "shape.z",
                            "shape.angle_x", "shape.angle_y", "shape.angle", "mesh.Lx", "mesh.Ly",
                            "mesh.Lz"})
        stamp += "|" + value(key);
    if (stamp == m_solid.stamp)
        return;
    m_solid       = {};
    m_solid.stamp = stamp;
    try
    {
        const SolidSurface  solid = SolidMesher::surface(config);
        const VolumeSurface box   = VolumeSurface::box({number("mesh.Lx"), number("mesh.Ly"),
                                                        number("mesh.Lz")});
        auto surface = std::make_shared<VolumeSurface>(box);
        surface->addBody("shape", solid.points, solid.triangles);
        m_solid.surface = std::move(surface);
    }
    catch (const std::exception& e)
    {
        const QString message = QString::fromStdString(e.what());
        m_solid.problem       = message.startsWith("SolidMesher: ")
                                    ? message.mid(13, 1).toUpper() + message.mid(14) + "."
                                    : message;
    }
}

void CaseDocument::refreshSheets(const Config& config)
{
    QString stamp;
    for (const auto& [key, text] : keysFrom({SHEET, REGION, "mesh.L", "mesh.N", "shape."}))
        stamp += key + "=" + text + "|";
    const bool hasSolid = ShapeMesher::hasShape(config);
    if (const QFileInfo file(fileOf("shape.file")); hasSolid && file.isFile())
        stamp += QString("%1|%2|").arg(file.size()).arg(file.lastModified().toMSecsSinceEpoch());
    for (int k = 1; k <= Sheet::MAX_COUNT; ++k)
        if (const QFileInfo file(fileOf(SHEET + QString::number(k) + ".file")); file.isFile())
            stamp += QString("%1|%2|").arg(file.size()).arg(file.lastModified().toMSecsSinceEpoch());
    if (stamp == m_solid.stamp)
        return;
    m_solid.stamp = stamp;
    m_solid.problem.clear();
    m_solid.surface.reset();
    m_solid.lengths.clear();
    try
    {
        auto surface = std::make_shared<VolumeSurface>(VolumeSurface::box(
            {number("mesh.Lx"), number("mesh.Ly"), number("mesh.Lz")}));
        for (const Sheet& sheet : Sheet::read(config, number("mesh.Lx")))
        {
            // Any triangles will do to show it.
            const UnstructuredMesh          flat = drawingMesh(sheet.drawing, Config{});
            std::vector<Eigen::Vector3d>    points;
            std::vector<std::array<int, 3>> triangles;
            for (int n = 0; n < flat.numNodes(); ++n)
                points.push_back(sheet.place(flat.position(NodeId{n})));
            for (int c = 0; c < flat.numCells(); ++c)
            {
                const std::vector<NodeId>& nodes = flat.cell(CellId{c}).nodes;
                for (std::size_t k = 2; k < nodes.size(); ++k)
                    triangles.push_back({toInt(nodes[0]), toInt(nodes[k - 1]), toInt(nodes[k])});
            }
            surface->addBody(sheet.name, points, triangles);
            m_solid.lengths[QString::fromStdString(sheet.name)] = sheet.length;
        }
        if (hasSolid)
        {
            const SolidSurface solid = SolidMesher::surface(config);
            surface->addBody("shape", solid.points, solid.triangles);
            (void)expectedSheetCells(config);  // throws when they touch
        }
        m_solid.surface = std::move(surface);
    }
    catch (const std::exception& e)
    {
        const QString message = QString::fromStdString(e.what()).section(": ", 1);
        m_solid.problem       = message.left(1).toUpper() + message.mid(1) + ".";
    }
}

bool CaseDocument::isSheet(const QString& side) const
{
    const std::vector<QString>& thin = usesMeshFile() ? m_mesh.thin : m_solid.sheets;
    return !side.isEmpty() && std::ranges::find(thin, side) != thin.end();
}

int CaseDocument::meshFileCells() const
{
    return hasRunMesh() ? m_runMesh->cells() : m_mesh.cells;
}

std::shared_ptr<const PlaneMesh> CaseDocument::planeMesh() const
{
    return hasRunMesh() ? m_runMesh : m_mesh.plane;
}

ColourRanges CaseDocument::colourRanges() const
{
    ColourRanges ranges;
    for (const FieldName& field : FIELD_NAMES)
    {
        const QString prefix = QString("colours.") + field.id + ".";
        if (value(prefix + "range") != "hand")
            continue;
        bool         lowOk = false, highOk = false;
        const double low = value(prefix + "low").toDouble(&lowOk);
        const double high = value(prefix + "high").toDouble(&highOk);
        if (lowOk && highOk && std::isfinite(low) && std::isfinite(high) && high > low)
            ranges[field.kind] = {low, high};
    }
    return ranges;
}

QString CaseDocument::meshKey() const
{
    // Walls get thin cells, other sides do not.
    QString key = m_mesh.stamp + "|" + value("mesh.wall_cell");
    for (const QString& side : m_mesh.patches)
        key += "|" + value("bc." + side + ".type");
    return key;
}

void CaseDocument::takeRunMesh(const QString& key, std::shared_ptr<const PlaneMesh> mesh)
{
    m_runMeshKey = key;
    m_runMesh    = std::move(mesh);
}

bool CaseDocument::hasRunMesh() const
{
    return m_runMesh && usesDrawing() && m_runMeshKey == meshKey();
}


std::vector<Guide> CaseDocument::guides(const QString& objectId) const
{
    std::vector<Guide> found;
    if (is3D() || !m_mesh.plane)
        return found;
    const auto add = [&](bool round, const QString& x, const QString& y, double width, double height) {
        const Eigen::Vector2d at = Eigen::Vector2d(number(x), number(y)) - m_mesh.plane->origin();
        const QRectF          box(at.x() - 0.5 * width, at.y() - 0.5 * height, width, height);
        if (width > 0.0 && height > 0.0 && std::isfinite(at.norm() + width + height))
            found.push_back({box, round});
    };
    if (objectId == "rotor" && hasRotor())
        for (const char* key : {"rotor.radius", "rotor.inner_radius"})
            add(true, "rotor.x", "rotor.y", 2.0 * number(key), 2.0 * number(key));
    if (objectId == "mesh" && usesDrawing())
        for (int k = 1; k <= FineRegion::MAX_COUNT; ++k)
        {
            const QString prefix = REGION + QString::number(k) + ".", shape = value(prefix + "shape");
            if (shape == "circle")
                add(true, prefix + "x", prefix + "y", 2.0 * number(prefix + "radius"),
                    2.0 * number(prefix + "radius"));
            else if (shape == "box")
                add(false, prefix + "x", prefix + "y", number(prefix + "width"),
                    number(prefix + "height"));
        }
    return found;
}

double CaseDocument::width() const
{
    return m_mesh.plane ? m_mesh.plane->lx() : number("mesh.Lx");
}

double CaseDocument::height() const
{
    return m_mesh.plane ? m_mesh.plane->ly() : number("mesh.Ly");
}

std::shared_ptr<const VolumeSurface> CaseDocument::surface() const
{
    if (!is3D())
        return nullptr;
    if (usesMeshFile())
        return m_mesh.surface;
    if (m_solid.surface)
        return m_solid.surface;
    const Eigen::Vector3d size(number("mesh.Lx"), number("mesh.Ly"), number("mesh.Lz"));
    return size.minCoeff() > 0.0 ? std::make_shared<const VolumeSurface>(VolumeSurface::box(size))
                                 : nullptr;
}

std::vector<QString> CaseDocument::sides() const
{
    if (usesMeshFile())
        return m_mesh.patches;
    std::vector<QString> names{"left", "right", "bottom", "top"};
    if (is3D())
        names.insert(names.end(), {"back", "front"});
    names.insert(names.end(), m_solid.sheets.begin(), m_solid.sheets.end());
    return names;
}

bool CaseDocument::isShown(const SettingObject& object) const
{
    if (usesMeshFile() && !object.side.isEmpty())
        return std::ranges::find(m_mesh.patches, object.side) != m_mesh.patches.end();
    if (object.id == "back" || object.id == "front")
        return is3D();
    if (object.id == "shape")
        return !usesMeshFile();
    if (object.id.startsWith("sheet:"))
    {
        // One more than there are.
        const int  k     = object.id.mid(6).toInt();
        const auto given = [this](int n) {
            return !value(SHEET + QString::number(n) + ".file").trimmed().isEmpty();
        };
        return is3D() && !usesMeshFile() && (k == 1 || given(k) || given(k - 1));
    }
    if (object.id == "heat")
        return !isCompressible();
    if (object.id == "rotor")
        return !is3D() && !isCompressible() && (usesMeshFile() || hasRotor());
    return !is3D() || object.id != "section";  // a line in a plane
}

bool CaseDocument::isVisible(const Setting& setting) const
{
    for (const SettingObject& object : objects())
        if (object.id == setting.objectId && !isShown(object))
            return false;
    if (setting.key == "mesh.file")
        return is3D() || !namesShape();
    // The file has them.
    if (usesMeshFile()
        && (setting.key.startsWith("mesh.N") || setting.key.startsWith("mesh.L")
            || (setting.key == "mesh.wall_cell" && !m_mesh.drawing) || setting.key == "=aspect"
            || setting.key == "=peclet"))
        return false;
    if (setting.key == "mesh.cell" || setting.key.startsWith(SIDE_CELL))
        return usesMeshFile() && m_mesh.drawing;
    if (setting.key.startsWith(SHEET))
        return setting.key.endsWith(".file")
               || !value(setting.key.section('.', 0, 1) + ".file").trimmed().isEmpty();
    if (setting.key.startsWith(REGION))
    {
        if (!usesDrawing() && m_solid.sheets.empty())
            return false;
        const auto shapeOf = [this](int k) { return value(REGION + QString::number(k) + ".shape"); };
        const int     k     = setting.key.section('.', 2, 2).toInt();
        const QString shape = shapeOf(k), name = setting.key.section('.', 3);
        if (name == "shape")  // one more than there are
            return k == 1 || shape != "none" || shapeOf(k - 1) != "none";
        if ((name == "z" || name == "depth") && !is3D())
            return false;
        const bool round = shape == "circle" || shape == "sphere";
        return shape != "none" && (round || name != "radius")
               && (shape == "box" || (name != "width" && name != "height" && name != "depth"));
    }
    if (setting.key == "=steepest")
        return is3D() && m_mesh.surface != nullptr;
    if (setting.key == "=angle")
        return m_mesh.plane != nullptr;
    if (setting.objectId == "colours")
    {
        const QString shown = QString("colours.") + nameOf(m_shownField).id + ".range";
        return setting.key == shown
               || (setting.key.startsWith(shown.chopped(5)) && value(shown) == "hand");
    }
    const bool gas = isCompressible();
    if (setting.key.startsWith("bc.") && setting.key.endsWith(".sound"))
        return gas && value("solver.time_scheme").compare("bdf2", Qt::CaseInsensitive) == 0
               && parseType(value("bc." + sideOf(setting.key) + ".type")) == BoundaryType::OUTLET;
    if (setting.key.startsWith("gas.") || setting.key == "solver.cfl")
        return gas;
    if (setting.key == "mesh.adapt")
        return canAdapt() || adapts();  // left on, it has to be there to turn it off
    if (setting.key.startsWith("mesh.adapt_"))
        return adapts();
    if (gas)
    {
        if (setting.key == "solver.rho" || setting.key == "solver.nu" || setting.key == "=mu"
            || setting.key == "=peclet" || setting.key == "solver.alpha_u"
            || setting.key == "solver.alpha_p" || setting.key == "solver.tolerance_continuity"
            || setting.key.endsWith(".profile"))
            return false;
        if (setting.section == "Heat" && setting.key.startsWith("bc."))
        {
            const QString name  = sideOf(setting.key);
            const bool    shape = setting.objectId == "shape";
            const auto    type  = parseType(value("bc." + name + ".type"));
            const bool    wall  = shape ? this->hasShape() : type == BoundaryType::WALL;
            if (!wall)
                return setting.key.endsWith(".temperature") && !shape
                       && (type == BoundaryType::INLET || type == BoundaryType::PRESSURE_INLET);
            const QString thermal = value("bc." + name + ".thermal");
            return setting.key.endsWith(".thermal")
                   || thermal == (setting.key.endsWith(".temperature") ? "temperature" : "heat_flux");
        }
        if (setting.key.startsWith("bc.") && setting.key.endsWith(".pressure"))
        {
            const auto type = parseType(value("bc." + sideOf(setting.key) + ".type"));
            return type == BoundaryType::INLET || type == BoundaryType::OUTLET
                   || type == BoundaryType::PRESSURE_INLET;
        }
    }
    if (setting.key.startsWith("rotor.") && setting.key != "rotor.speed")
        return hasRotor() && (setting.key != "rotor.cell" || m_mesh.drawing);
    const QString side = sideOf(setting.key);
    if (setting.key == "mesh.Nz" || setting.key == "mesh.Lz")
        return is3D();
    const bool vx = setting.key.endsWith(".value_x");
    const bool vy = setting.key.endsWith(".value_y");
    const bool vz = setting.key.endsWith(".value_z");
    if ((vz || setting.key == "heat.gravity_z") && !is3D())
        return false;
    const QString shape    = value("shape.type").toLower();
    const bool    hasShape = this->hasShape();
    if (setting.key.startsWith("shape.") && setting.key != "shape.type")
    {
        if (setting.key == "shape.file" || setting.key == "shape.scale")
            return shape == "outline" || shape == "stl";
        if (setting.key == "shape.z" || setting.key == "shape.angle_x"
            || setting.key == "shape.angle_y")
            return hasShape && is3D();
        if (setting.key == "shape.width")
            return shape == "circle" || shape == "rectangle";
        if (setting.key == "shape.height")
            return shape == "rectangle";
        if (setting.key == "shape.refinement" && !is3D() && ShapeMesher::touchesEdge(toConfig()))
            return false;  // a regular grid
        return hasShape && !(setting.key == "shape.angle" && shape == "circle");
    }
    if (setting.objectId == "heat" && setting.key != "heat.enabled")
        return hasHeat();
    if (setting.key == "solver.alpha_t")
        return hasHeat();
    if (setting.key == "section.file")
        return value("section.reference") == "file";
    if (setting.key == "turbulence.wall_treatment" || setting.key == "turbulence.hydraulic_diameter")
        return usesKEpsilon();
    if (setting.key == "turbulence.inlet_ratio" && usesKEpsilon())
        return !(number("turbulence.hydraulic_diameter") > 0.0);
    if (setting.key == "turbulence.intensity")
        return usesKEpsilon()
               || value("solver.turbulence").compare("SST", Qt::CaseInsensitive) == 0;
    if (setting.key == "mesh.axis")
        return !is3D();
    if (setting.key.endsWith(".profile"))
        return !is3D() && parseType(value("bc." + side + ".type")) == BoundaryType::INLET;
    if (setting.key.startsWith("turbulence."))
        return isTurbulent();
    if (setting.key == "mesh.wall_cell")
        return usesUnstructured();
    if (setting.key.startsWith("solid."))
    {
        const bool transient =
            value("solver.time_scheme").compare("bdf2", Qt::CaseInsensitive) == 0;
        return hasHeat() && hasShape && value("bc.shape.thermal") == "solid"
               && (transient || (setting.key != "solid.density"
                                 && setting.key != "solid.specific_heat"));
    }
    if (setting.section == "Heat" && setting.key.startsWith("bc."))
    {
        const bool shapeWall = setting.objectId == "shape";
        const auto type      = parseType(value("bc." + side + ".type"));
        const bool inlet = type == BoundaryType::INLET || type == BoundaryType::PARABOLIC_INLET
                           || type == BoundaryType::PRESSURE_INLET;
        if (!hasHeat() || (shapeWall ? !hasShape : !inlet && type != BoundaryType::WALL))
            return false;
        if (setting.key.endsWith(".thermal"))
            return shapeWall || !inlet;
        const bool temperature = setting.key.endsWith(".temperature");
        if (!shapeWall && inlet)
            return temperature;
        return value("bc." + side + ".thermal")
               == (temperature ? "temperature" : "heat_flux");
    }
    // The two solvers do not share these.
    const bool unstructured = usesUnstructured();
    if (setting.key == "solver.time_scheme")
        return unstructured;
    if (setting.key == "solver.dt")
        return !unstructured || value("solver.time_scheme").compare("bdf2", Qt::CaseInsensitive) == 0;
    if (setting.key.startsWith("solver.max_cfl")
        || setting.key == "solver.pressure_corrections_per_step")
        return !unstructured;
    const bool isFan =
        isSheet(side) && value("bc." + side + ".type").compare("fan", Qt::CaseInsensitive) == 0;
    if (setting.key.endsWith(".curve"))
        return isFan;
    if (setting.key.endsWith(".pressure_jump"))
        return isFan && value("bc." + side + ".curve").trimmed().isEmpty();
    const bool pressure = setting.key.startsWith("bc.") && setting.key.endsWith(".pressure");
    if (!vx && !vy && !vz && !pressure)
        return true;
    const auto type = parseType(value("bc." + side + ".type"));
    if (pressure)
        return type == BoundaryType::OUTLET || type == BoundaryType::PRESSURE_INLET;
    if (type == BoundaryType::INLET && !is3D() && !value("bc." + side + ".profile").trimmed().isEmpty())
        return false;  // the file has the speeds
    if (type == BoundaryType::WALL || type == BoundaryType::INLET)
        return true;
    return vx && type == BoundaryType::PARABOLIC_INLET;
}

QString CaseDocument::problem(const Setting& setting) const
{
    if (setting.type == SettingType::DERIVED || !isVisible(setting))
        return {};
    const QString current = value(setting.key);
    const QString basic   = SettingsTable::validate(setting, current);
    if (!basic.isEmpty())
        return basic;
    if (setting.key == "section.position")
    {
        const double length =
            value("section.axis") == "horizontal" ? height() : width();
        const double at = current.toDouble();
        if (length > 0.0 && (at < 0.0 || at > length))
            return QString("Must lie inside the domain, 0 to %1 m.").arg(length);
    }
    if (setting.objectId == "colours" && setting.key.endsWith(".high")
        && !(current.toDouble() > value(setting.key.chopped(4) + "low").toDouble()))
        return "Must be above the lowest value.";
    if (setting.key == "section.file")
    {
        const SectionSpec spec = section();
        if (!current.trimmed().isEmpty() && !readReference(spec.file, spec.axis))
            return "Cannot read points from this file.";
    }
    if (setting.key == "mesh.file" && usesMeshFile())
        return m_mesh.problem;
    if (setting.key == (hasRotor() ? "rotor.radius" : "mesh.cell") && usesMeshFile()
        && !m_mesh.drawingProblem.isEmpty())
        return m_mesh.drawingProblem;
    if (setting.key == "rotor.speed" && hasRotor()
        && value("solver.time_scheme").compare("bdf2", Qt::CaseInsensitive) == 0)
        return "A rotor only works in a steady run.";
    if (setting.key == "rotor.inner_radius" && !(number(setting.key) < number("rotor.radius")))
        return "Must be smaller than the radius.";
    const bool hasShape = this->hasShape();
    if (setting.key == "bc.shape.thermal" && !offers(setting, current))
        return isCompressible() ? "A shape that conducts heat does not work with a gas."
                                : "A shape that conducts heat only works in 2D.";
    if (setting.key == "solver.convection_scheme")
    {
        const QString scheme = current.toLower();
        const bool unstructured = usesUnstructured();
        if (unstructured && scheme != "upwind" && scheme != "linear_upwind")
            return "In 3D or with a mesh file, a shape, heat or turbulence, use Upwind or Linear "
                   "upwind.";
        if (!unstructured && scheme == "linear_upwind")
            return "Linear upwind needs 3D, a mesh file, a shape, heat or turbulence. Use Van Leer "
                   "for second order.";
    }
    if (setting.key == "mesh.adapt" && adapts() && !canAdapt())
        return "Only works for steady flow in 2D, without a rotor or a solid that conducts heat, and for a steady gas in 3D. "
               "Turn it off.";
    if (setting.key == "mesh.adapt_by" && !offers(setting, current))
        return "There is no temperature without heat.";
    if (setting.key == "mesh.adapt_coarsen" && !(current.toDouble() < number("mesh.adapt_refine")))
        return "Must be smaller than the value above which cells are split.";
    if (isCompressible())
    {
        if (setting.key == "solver.turbulence" && !offers(setting, current))
            return "A gas works with k-omega SST or without turbulence.";
        if (setting.key.startsWith("bc.") && setting.key.endsWith(".pressure")
            && !(current.toDouble() > 0.0))
            return "Pressures are absolute here and must be above 0. The air around us has 101325 Pa.";
        if (setting.key.startsWith("bc.") && setting.key.endsWith(".temperature")
            && !(current.toDouble() > 0.0))
            return "Must be above 0 K.";
        if (setting.key.startsWith("bc.") && setting.key.endsWith(".type")
            && parseType(current) == BoundaryType::PARABOLIC_INLET)
            return "A parabolic inlet does not work with a gas. Use a pressure inlet.";
    }
    if (setting.key == "solver.turbulence" && isTurbulent())
    {
        if (hasHeat())
            return "Turbulence does not work together with heat yet.";
        if (!isCompressible() && value("solver.time_scheme").compare("bdf2", Qt::CaseInsensitive) == 0)
            return "Turbulence only works in a steady run, except in a gas.";
    }
    if (setting.key == "mesh.axis" && isAxisymmetric())
    {
        if (hasRotor())
            return "A rotor does not work around an axis.";
        if (!usesMeshFile() && !hasShape && parseType(value("bc.bottom.type")) != BoundaryType::SYMMETRY)
            return "The side on the axis, Bottom, must be of the type Symmetry.";
    }
    if ((setting.key.endsWith(".profile") || setting.key.endsWith(".curve"))
        && !current.trimmed().isEmpty())
    {
        try
        {
            const std::filesystem::path file = resolved(current.trimmed()).toStdWString();
            if (setting.key.endsWith(".curve"))
                (void)FanCurve::read(file);
            else
                (void)InletProfile::read(file);
        }
        catch (const std::invalid_argument& e)
        {
            return QString::fromUtf8(e.what()).section(": ", 1);
        }
    }
    if (setting.key == "heat.enabled" && hasHeat()
        && value("solver.time_scheme").compare("bdf2", Qt::CaseInsensitive) != 0)
    {
        bool given = givenTemperature("shape").has_value();
        for (const QString& side : sides())
            given = given || givenTemperature(side).has_value();
        if (!given)
            return "Give at least one wall or inlet a temperature. Otherwise a steady run has "
                   "no answer.";
    }
    if (setting.key.startsWith(SHEET) && setting.key.endsWith(".file"))
    {
        const bool last = QString("%1%2.file").arg(SHEET).arg(m_solid.sheets.size()) == setting.key;
        if (current.trimmed().isEmpty())
            return {};
        if (!QFileInfo(fileOf(setting.key)).isFile())
            return "There is no such file, here or beside the case.";
        if (!ShapeMesher::isAvailable())
            return "This build has no mesh generator, so it cannot run cases with thin surfaces.";
        return last ? m_solid.problem : QString();
    }
    if (setting.key == "shape.type" && hasShape)
    {
        if (!ShapeMesher::isAvailable())
            return "This build has no mesh generator, so it cannot run cases with a shape.";
        if (!offers(setting, current.toLower()))
            return is3D() ? "In 3D a shape comes from an STL file." : "An STL file needs 3D.";
        if (is3D())
            return m_solid.problem;
        try
        {
            (void)ShapeMesher::outline(toConfig());
        }
        catch (const std::exception& e)
        {
            QString message = QString::fromStdString(e.what()).section(": ", 1);
            return message.left(1).toUpper() + message.mid(1) + ".";
        }
    }
    if ((is3D() || usesMeshFile()) && setting.key.startsWith("bc.")
        && setting.key.endsWith(".type") && !(is3D() && isSheet(sideOf(setting.key))))
    {
        const bool fan = isSheet(sideOf(setting.key)) && current.compare("fan", Qt::CaseInsensitive) == 0;
        if (fan && isCompressible())
            return "Fast flow has no fans yet. Make it a wall.";
        if (!fan && !parseType(current) && (is3D() || setting.key != "bc.shape.type"))
            return is3D() ? "Choose what this side is. In 3D every side needs a type."
                          : "Choose what this side is. In a mesh file every side needs a type.";
        if (is3D() && parseType(current) == BoundaryType::PARABOLIC_INLET)
            return "A parabolic inlet only works in 2D. Use an inlet.";
    }
    if (setting.key.endsWith(".type")
        && parseType(current) == BoundaryType::PARABOLIC_INLET
        && (setting.objectId == "top" || setting.objectId == "bottom"))
        return "A parabolic inlet only works on the left or right side.";
    return {};
}

std::vector<Problem> CaseDocument::problems() const
{
    std::vector<Problem> found;
    for (const Setting& s : settings())
    {
        const QString message = problem(s);
        if (!message.isEmpty())
            found.push_back({&s, message});
    }
    return found;
}

std::vector<Problem> CaseDocument::blockingProblems() const
{
    std::vector<Problem> found = problems();
    std::erase_if(found, [](const Problem& p) { return p.setting->view; });
    return found;
}

bool CaseDocument::isDriven() const
{
    if (hasRotor() || hasHeat())
        return true;
    for (const Setting& s : settings())
        if ((s.key.endsWith(".profile") || s.key.endsWith(".curve")) && isVisible(s)
            && !value(s.key).trimmed().isEmpty())
            return true;
    for (const Setting& s : settings())
        if (s.key.startsWith("bc.") && (s.key.contains(".value_") || s.key.endsWith(".pressure")
                                        || s.key.endsWith(".pressure_jump"))
            && isVisible(s) && std::abs(value(s.key).toDouble()) > 0.0)
            return true;
    return false;
}

SectionSpec CaseDocument::section() const
{
    SectionSpec spec;
    spec.axis = value("section.axis") == "horizontal" ? SectionAxis::HORIZONTAL
                                                      : SectionAxis::VERTICAL;
    bool ok = false;
    const double at = value("section.position").toDouble(&ok);
    const double length = spec.axis == SectionAxis::HORIZONTAL ? height() : width();
    spec.position = std::clamp(ok && std::isfinite(at) ? at : length / 2.0, 0.0,
                               std::max(length, 0.0));
    const QString quantity = value("section.quantity");
    spec.quantity = quantity == "speed"      ? SectionQuantity::SPEED
                    : quantity == "along"    ? SectionQuantity::ALONG
                    : quantity == "pressure" ? SectionQuantity::PRESSURE
                    : quantity == "friction" ? SectionQuantity::FRICTION
                    : quantity == "mach" && isCompressible() ? SectionQuantity::MACH
                    : quantity == "energy" && hasTurbulentEnergy() ? SectionQuantity::ENERGY
                    : quantity == "temperature" && (hasHeat() || isCompressible())
                        ? SectionQuantity::TEMPERATURE
                                             : SectionQuantity::VELOCITY;
    // The reference flows have no body in them, and no heat.
    spec.reference =
        value("section.reference") != "none" && !usesUnstructured();
    if (value("section.reference") == "file")
        spec.file = resolved(value("section.file").trimmed());
    if (m_mesh.plane && usesMeshFile())
        spec.fileStart = spec.axis == SectionAxis::HORIZONTAL ? m_mesh.plane->origin().x()
                                                              : m_mesh.plane->origin().y();
    if (const double speed = number("section.speed"); speed > 0.0)
        spec.divisor = spec.quantity == SectionQuantity::VELOCITY
                               || spec.quantity == SectionQuantity::ALONG
                               || spec.quantity == SectionQuantity::SPEED
                           ? speed
                       : spec.quantity == SectionQuantity::ENERGY ? speed * speed
                       : spec.quantity == SectionQuantity::TEMPERATURE
                           ? 0.0
                           : 0.5 * number("solver.rho") * speed * speed;
    return spec;
}

QString CaseDocument::label(const Setting& setting) const
{
    if (setting.key == "section.position")
        return value("section.axis") == "horizontal" ? "At y" : "At x";
    if (setting.key.endsWith(".value_x")
        && parseType(value("bc." + sideOf(setting.key) + ".type")) == BoundaryType::PARABOLIC_INLET)
        return "Mean speed";
    if (setting.key.startsWith("bc.") && setting.key.endsWith(".pressure")
        && parseType(value("bc." + sideOf(setting.key) + ".type")) == BoundaryType::PRESSURE_INLET)
        return "Total pressure";
    return setting.label;
}

QString CaseDocument::objectName(const SettingObject& object) const
{
    if (object.id.startsWith("sheet:"))
    {
        const QString prefix = SHEET + object.id.mid(6) + ".";
        return value(prefix + "file").trimmed().isEmpty() ? object.name : value(prefix + "name");
    }
    if (object.side.isEmpty())
        return object.name;
    if (object.id.startsWith("patch:"))
        return object.name;
    const auto type = parseType(value("bc." + object.side + ".type"));
    if (!type)
        return object.name + " edge";
    switch (*type)
    {
    case BoundaryType::WALL:
    {
        const BoundarySet set = boundaries();
        const bool moving = std::abs(set[static_cast<std::size_t>(Side::TOP)].u) > 0.0;
        if (object.side == "top" && moving)
            return "Lid";
        return object.side == "bottom" ? QString("Floor") : object.name + " wall";
    }
    case BoundaryType::INLET:
    case BoundaryType::PARABOLIC_INLET:
    case BoundaryType::PRESSURE_INLET:
        return object.name + " inlet";
    case BoundaryType::OUTLET:
        return object.name + " outlet";
    case BoundaryType::SYMMETRY:
        break;
    }
    return object.name + " symmetry";
}

QString CaseDocument::choiceLabel(const QString& key) const
{
    const QString  current = value(key);
    const Setting* setting = find(key);
    if (setting)
        for (const Choice& c : setting->choices)
            if (c.value.compare(current, Qt::CaseInsensitive) == 0)
                return c.label;
    return current;
}

QString CaseDocument::sideSummary(const QString& side) const
{
    const QString prefix = "bc." + side + ".";
    const auto    type   = parseType(value(prefix + "type"));
    const double  speed  = std::hypot(number(prefix + "value_x"), number(prefix + "value_y"),
                                      is3D() ? number(prefix + "value_z") : 0.0);
    QString text = choiceLabel(prefix + "type");
    if (isSheet(side) && !type)
    {
        const QString curve = value(prefix + "curve").trimmed();
        text += ", " + (curve.isEmpty() ? value(prefix + "pressure_jump") + " Pa" : QFileInfo(curve).fileName());
    }
    else if (type == BoundaryType::WALL && speed > 0.0)
        text = QString("Moving wall, %1 m/s").arg(speed, 0, 'g', 4);
    else if (const QString file = value(prefix + "profile").trimmed();
             type == BoundaryType::INLET && !is3D() && !file.isEmpty())
        text += ", " + QFileInfo(file).fileName();
    else if (type == BoundaryType::INLET || type == BoundaryType::PARABOLIC_INLET)
        text += QString(", %1 m/s").arg(speed, 0, 'g', 4);
    else if (type == BoundaryType::PRESSURE_INLET || type == BoundaryType::OUTLET)
        text += ", " + value(prefix + "pressure") + " Pa";
    const auto given = [&](const char* key) {
        const Setting* setting = find(prefix + key);
        return setting && isVisible(*setting);
    };
    if (given("temperature"))
        text += ", " + value(prefix + "temperature") + " K";
    else if (given("heat_flux"))
        text += ", " + value(prefix + "heat_flux") + " W/m²";
    return text;
}

QString CaseDocument::summary(const SettingObject& object) const
{
    const auto with = [this](const QString& key, const QString& unit) {
        return value(key) + ' ' + unit;
    };
    const QString& id = object.id;
    if (!object.side.isEmpty())
        return sideSummary(object.side);
    if (id == "domain")
    {
        if (usesMeshFile())
            return is3D() ? QString("From the mesh file")
                          : QString("%1 by %2 m").arg(width(), 0, 'g', 4).arg(height(), 0, 'g', 4);
        return value("mesh.Lx") + " by " + value("mesh.Ly")
               + (is3D() ? " by " + value("mesh.Lz") : QString()) + " m";
    }
    if (id == "mesh")
    {
        if (usesMeshFile())
            return QFileInfo(value("mesh.file")).fileName() + ", " + value("=cells") + " cells";
        if (hasFreeMesh())
            return value("=cells") + " cells";
        return value("mesh.Nx") + " by " + value("mesh.Ny")
               + (is3D() ? " by " + value("mesh.Nz") : QString()) + " cells";
    }
    if (id.startsWith("sheet:"))
    {
        const QString file = value(SHEET + id.mid(6) + ".file").trimmed();
        return file.isEmpty() ? QString("None") : QFileInfo(file).fileName();
    }
    if (id == "shape")
    {
        const QString type = value("shape.type");
        if (type == "circle")
            return "Circle, " + with("shape.width", "m");
        if (type == "rectangle")
            return "Rectangle, " + value("shape.width") + " by " + with("shape.height", "m");
        if (hasShape())
            return QFileInfo(value("shape.file")).fileName();
        return choiceLabel("shape.type");
    }
    if (id == "fluid")
        return isCompressible() ? "Gas, " + with("gas.constant", "J/(kg·K)")
                                :  with("solver.rho", "kg/m³") + ", " + with("solver.nu", "m²/s");
    if (id == "turbulence")
        return choiceLabel("solver.turbulence");
    if (id == "rotor")
        return hasRotor() ? with("rotor.speed", "rad/s") : QString("None");
    if (id == "heat")
        return hasHeat() ? "On, Ra " + value("=ra") : QString("Off");
    if (id == "schemes")
        return choiceLabel("solver.convection_scheme");
    if (id == "relaxation" && isCompressible())
        return isTurbulent() ? value("turbulence.alpha") + " for turbulence" : QString("None");
    if (id == "relaxation")
        return value("solver.alpha_u") + " for velocity, " + value("solver.alpha_p")
               + " for pressure";
    if (id == "timestep")
    {
        const Setting* scheme = find("solver.time_scheme");
        const Setting* step   = find("solver.dt");
        if (!isVisible(*step))
            return choiceLabel("solver.time_scheme");
        return (isVisible(*scheme) ? choiceLabel("solver.time_scheme") + ", steps"
                                   : QString("Steps"))
               + " of " + with("solver.dt", "s");
    }
    if (id == "stopping")
        return "After " + value("solver.max_iter") + " steps or below "
               + value("solver.tolerance");
    if (id == "colours")
    {
        const FieldName& field  = nameOf(m_shownField);
        const QString    prefix = QString("colours.") + field.id + ".";
        return value(prefix + "range") == "hand"
                   ? QString("%1 to %2").arg(value(prefix + "low"), with(prefix + "high", field.unit))
                   : QString("Automatic");
    }
    if (id == "section")
    {
        const bool across = value("section.axis") == "horizontal";
        return choiceLabel("section.quantity") + (across ? " at y = " : " at x = ")
               + with("section.position", "m");
    }
    return "ParaView, CSV and a page to print";  // export
}

double CaseDocument::number(const QString& key) const
{
    bool ok = false;
    const double v = value(key).toDouble(&ok);
    return ok && std::isfinite(v) ? v : 0.0;
}

double CaseDocument::largestBoundarySpeed() const
{
    double speed = 0.0;
    const bool byName = is3D() || usesMeshFile();
    for (const SideCondition& c : byName ? BoundarySet{} : boundaries())
    {
        if (c.type == BoundaryType::WALL || c.type == BoundaryType::INLET)
            speed = std::max(speed, std::hypot(c.u, c.v));
        else if (c.type == BoundaryType::PARABOLIC_INLET)
            speed = std::max(speed, std::abs(c.u));  // mean speed
    }
    if (byName)
        for (const QString& side : sides())
        {
            const QString prefix = "bc." + side + ".";
            const auto    type   = parseType(value(prefix + "type"));
            if (type == BoundaryType::WALL || type == BoundaryType::INLET)
                speed = std::max(speed, std::hypot(number(prefix + "value_x"),
                                                   number(prefix + "value_y"),
                                                   is3D() ? number(prefix + "value_z") : 0.0));
            else if (type == BoundaryType::PARABOLIC_INLET)
                speed = std::max(speed, std::hypot(number(prefix + "value_x"),
                                                   number(prefix + "value_y")));
        }
    for (const QString& key : fileKeys())
        if (const Setting* setting = find(key); setting && key.endsWith(".profile")
                                                && isVisible(*setting) && !fileOf(key).isEmpty())
        {
            try
            {
                speed = std::max(speed, InletProfile::read(std::filesystem::path(
                                            fileOf(key).toStdWString())).largestSpeed());
            }
            catch (const std::invalid_argument&)
            {
                // problem() says what is wrong with the file.
            }
        }
    if (hasRotor())  // of the edge of the zone, a little more than that of the blades
        speed = std::max(speed, std::abs(number("rotor.speed")) * number("rotor.radius"));
    // Between a pressure inlet and an outlet: the speed that a fluid without friction reaches.
    std::optional<double> in, out;
    for (const QString& side : sides())
    {
        const auto   type     = parseType(value("bc." + side + ".type"));
        const double pressure = number("bc." + side + ".pressure");
        if (type == BoundaryType::PRESSURE_INLET)
            in = std::max(in.value_or(pressure), pressure);
        else if (type == BoundaryType::OUTLET)
            out = std::min(out.value_or(pressure), pressure);
    }
    if (isCompressible())
    {
        // The speed that the gas reaches without friction and shocks.
        const GasEnds ends  = gasEnds();
        const double  gamma = number("gas.gamma");
        if (ends.outlet > 0.0 && ends.inlet > ends.outlet && gamma > 1.0)
            speed = std::max(speed, std::sqrt(2.0 * gamma / (gamma - 1.0) * number("gas.constant")
                                              * ends.temperature
                                              * (1.0 - std::pow(ends.outlet / ends.inlet,
                                                                (gamma - 1.0) / gamma))));
        return speed;
    }
    const double rho = number("solver.rho");
    if (in && out && *in > *out && rho > 0.0)
        speed = std::max(speed, std::sqrt(2.0 * (*in - *out) / rho));
    return speed;
}

QString CaseDocument::derived(const QString& key) const
{
    const double nx = number("mesh.Nx");
    const double ny = number("mesh.Ny");
    const double lx = number("mesh.Lx");
    const double ly = number("mesh.Ly");
    const double nu = kinematicViscosity();
    if (usesMeshFile() ? m_mesh.cells == 0 : !(nx > 0 && ny > 0 && lx > 0 && ly > 0))
        return "–";
    if (key == "=cells" && usesMeshFile())
        return QString::number(meshFileCells());
    if (key == "=cells" && !m_solid.sheets.empty())
    {
        try
        {
            // Two digits are all the estimate is good for.
            const double cells = expectedSheetCells(toConfig());
            const double unit  = std::pow(10.0, std::floor(std::log10(std::max(cells, 1.0))) - 1.0);
            const auto   round = static_cast<qlonglong>(std::round(cells / unit) * unit);
            return "about " + QLocale(QLocale::English).toString(round);
        }
        catch (const std::exception&)
        {
            return "–";
        }
    }
    if (key == "=cells")
        return QString::number(static_cast<qint64>(nx * ny * (is3D() ? number("mesh.Nz") : 1.0)));
    if (key == "=steepest")
        return QString::number(m_mesh.steepest, 'f', 0);
    if (key == "=angle")
    {
        const auto mesh = planeMesh();
        return mesh ? QString::number(mesh->smallestAngle(), 'f', 0) : QString("–");
    }
    if (key == "=aspect")
        return shortNumber((lx / nx) / (ly / ny));
    if (key == "=peclet")
        return shortNumber(largestBoundarySpeed() * (lx / nx) / nu);
    if (key == "=mu")
        return shortNumber(nu * number("solver.rho"));
    if (key == "=re")
        return shortNumber(largestBoundarySpeed() * flowLength() / nu);
    const double diffusivity = number("heat.conductivity")
                               / (number("solver.rho") * number("heat.specific_heat"));
    if (key == "=pr")
        return shortNumber(nu / diffusivity);
    if (key == "=ra")
    {
        double low = number("heat.reference_temperature"), high = low;
        bool   first = true;
        std::vector<QString> objects = sides();
        objects.emplace_back("shape");
        for (const QString& object : objects)
            if (const auto given = givenTemperature(object))
            {
                low   = first ? *given : std::min(low, *given);
                high  = first ? *given : std::max(high, *given);
                first = false;
            }
        const double gravity = std::hypot(number("heat.gravity_x"), number("heat.gravity_y"),
                                          is3D() ? number("heat.gravity_z") : 0.0);
        const double size    = characteristicSize();
        return shortNumber(gravity * std::abs(number("heat.expansion")) * (high - low)
                           * size * size * size / (nu * diffusivity));
    }
    return {};
}

double CaseDocument::characteristicSize() const
{
    if (usesMeshFile())
        return m_mesh.surface ? m_mesh.surface->characteristicSize()
               : m_mesh.plane ? m_mesh.plane->characteristicSize()
                              : 0.0;
    if (m_solid.surface)
        return m_solid.surface->characteristicSize();
    const std::vector<Eigen::Vector2d> outline = shapeOutline();
    double low = 0.0, high = number("mesh.Ly");
    for (std::size_t k = 0; k < outline.size(); ++k)
    {
        low  = k == 0 ? outline[k].y() : std::min(low, outline[k].y());
        high = k == 0 ? outline[k].y() : std::max(high, outline[k].y());
    }
    return high - low;
}

double CaseDocument::flowLength() const
{
    if (usesMeshFile() || is3D() || value("shape.type").compare("outline", Qt::CaseInsensitive) != 0)
        return characteristicSize();
    // The chord of an aerofoil, however it is tilted: the largest width in any direction.
    constexpr int DIRECTIONS = 180;
    const std::vector<Eigen::Vector2d> outline = shapeOutline();
    double length = 0.0;
    for (int k = 0; k < DIRECTIONS && !outline.empty(); ++k)
    {
        const double          angle = std::numbers::pi * k / DIRECTIONS;
        const Eigen::Vector2d along(std::cos(angle), std::sin(angle));
        double low = outline.front().dot(along), high = low;
        for (const Eigen::Vector2d& p : outline)
        {
            low  = std::min(low, p.dot(along));
            high = std::max(high, p.dot(along));
        }
        length = std::max(length, high - low);
    }
    return length > 0.0 ? length : characteristicSize();
}

bool CaseDocument::namesShape() const
{
    const QString shape = value("shape.type").toLower();
    return shape != "none" && !shape.isEmpty();
}

bool CaseDocument::isCompressible() const
{
    return value("solver.compressible").compare("true", Qt::CaseInsensitive) == 0;
}

double CaseDocument::kinematicViscosity() const
{
    if (!isCompressible())
        return number("solver.nu");
    const GasEnds ends = gasEnds();
    return ends.outlet > 0.0 && ends.temperature > 0.0
               ? number("gas.viscosity") * number("gas.constant") * ends.temperature / ends.outlet
               : 0.0;
}

CaseDocument::GasEnds CaseDocument::gasEnds() const
{
    GasEnds ends;
    for (const QString& side : sides())
    {
        const QString prefix = "bc." + side + ".";
        const auto    type   = parseType(value(prefix + "type"));
        if (type == BoundaryType::PRESSURE_INLET || type == BoundaryType::INLET)
            ends.temperature = number(prefix + "temperature");
        if (type == BoundaryType::PRESSURE_INLET)
            ends.inlet = std::max(ends.inlet, number(prefix + "pressure"));
        if (type == BoundaryType::OUTLET && (!(ends.outlet > 0.0) || number(prefix + "pressure") < ends.outlet))
            ends.outlet = number(prefix + "pressure");
    }
    return ends;
}

bool CaseDocument::hasRotor() const { return !is3D() && !isCompressible() && std::abs(number("rotor.speed")) > 0.0; }

bool CaseDocument::hasShape() const { return !usesMeshFile() && namesShape(); }

bool CaseDocument::hasHeat() const
{
    return !isCompressible() && value("heat.enabled").compare("true", Qt::CaseInsensitive) == 0;
}

bool CaseDocument::isTurbulent() const
{
    const QString model = value("solver.turbulence").toUpper();
    return model == "SA" || model == "SST" || model == "SPALART-ALLMARAS" || usesKEpsilon();
}

bool CaseDocument::hasTurbulentEnergy() const
{
    return !is3D()
           && (usesKEpsilon() || value("solver.turbulence").compare("SST", Qt::CaseInsensitive) == 0);
}

bool CaseDocument::usesKEpsilon() const
{
    const QString model = value("solver.turbulence").toUpper();
    return model == "KE" || model == "K-EPSILON";
}

bool CaseDocument::isAxisymmetric() const
{
    return !is3D() && value("mesh.axis").compare("x", Qt::CaseInsensitive) == 0;
}

std::vector<QString> CaseDocument::fileKeys() const
{
    std::vector<QString> keys{"shape.file", "mesh.file"};
    for (const QString& side : sides())
    {
        keys.push_back("bc." + side + ".profile");
        if (isSheet(side))
            keys.push_back("bc." + side + ".curve");
    }
    for (int k = 1; k <= Sheet::MAX_COUNT; ++k)
        keys.push_back(SHEET + QString::number(k) + ".file");
    return keys;
}

bool CaseDocument::adapts() const
{
    return value("mesh.adapt").compare("true", Qt::CaseInsensitive) == 0;
}

bool CaseDocument::canAdapt() const
{
    const bool solid = hasHeat() && hasShape() && value("bc.shape.thermal") == "solid";
    return (isCompressible() || (!is3D() && !hasRotor() && !solid))
           && value("solver.time_scheme").compare("bdf2", Qt::CaseInsensitive) != 0;
}

bool CaseDocument::usesUnstructured() const
{
    if (isCompressible() || is3D() || adapts() || usesMeshFile() || hasHeat() || isTurbulent() || hasShape() || hasRotor()
        || isAxisymmetric())
        return true;
    const std::vector<QString> all = sides();
    return std::any_of(all.begin(), all.end(), [this](const QString& side) {
        return parseType(value("bc." + side + ".type")) == BoundaryType::PRESSURE_INLET
               || std::abs(number("bc." + side + ".pressure")) > 0.0
               || !value("bc." + side + ".profile").trimmed().isEmpty();
    });
}

std::optional<double> CaseDocument::givenTemperature(const QString& object) const
{
    const Setting* setting = find("bc." + object + ".temperature");
    return setting && isVisible(*setting) ? std::optional(number(setting->key)) : std::nullopt;
}

std::string CaseDocument::toText() const
{
    std::vector<std::string> lines = m_lines;
    std::vector<std::string> added;

    for (const auto& [key, value] : m_edits)
    {
        const std::string name   = key.toStdString();
        const std::string stored = fileKey(name);
        const std::string entry  = name + " = " + value.trimmed().toStdString();
        bool replaced = false;
        for (std::string& line : lines)
        {
            if (lineKey(line) != stored)
                continue;
            if (value.isEmpty())
                line = "# " + line;
            else if (stored == name)
                line = line.substr(0, line.find('=') + 1) + " " + value.trimmed().toStdString();
            else
                line = entry;  // bc.side.value written out as value_x
            replaced = true;
        }
        if (!replaced && !value.isEmpty())
            added.push_back(entry);
    }

    if (!added.empty())
    {
        lines.emplace_back();
        lines.emplace_back("# Added by the LG-Flow app");
        lines.insert(lines.end(), added.begin(), added.end());
    }

    std::string text;
    for (const std::string& line : lines)
        text += line + "\n";
    return text;
}

std::vector<Eigen::Vector2d> CaseDocument::shapeOutline() const
{
    const Config config = toConfig();
    if (is3D() || !ShapeMesher::hasShape(config))
        return {};
    try
    {
        return ShapeMesher::outline(config);
    }
    catch (const std::exception&)  // problem() tells the user why
    {
        return {};
    }
}

Config CaseDocument::toConfig() const
{
    Config config;
    for (const auto& [key, value] : m_entries)
    {
        const auto edit = m_edits.find(QString::fromStdString(key));
        if (edit == m_edits.end())
            config.set<std::string>(key, value);
    }
    for (const auto& [key, value] : m_edits)
    {
        const Setting* setting = find(key);
        // An invalid value in a field the boundary type ignores must not reach the solver.
        const bool ignored = setting && !isVisible(*setting)
                             && !SettingsTable::validate(*setting, value).isEmpty();
        if (!value.isEmpty() && !ignored)
            config.set<std::string>(key.toStdString(), value.trimmed().toStdString());
        else if (ignored && m_entries.contains(key.toStdString()))
            config.set<std::string>(key.toStdString(), m_entries.at(key.toStdString()));
    }
    for (const QString& key : fileKeys())
        if (const QString file = value(key).trimmed(); resolved(file) != file)
            config.set<std::string>(key.toStdString(), resolved(file).toStdString());
    return config;
}

int CaseDocument::maxIterations() const { return value("solver.max_iter").toInt(); }

double CaseDocument::timeStep() const { return number("solver.dt"); }

BoundarySet CaseDocument::boundaries() const
{
    BoundarySet set;
    std::array<QString, 4> names{"left", "right", "bottom", "top"};  // Side order
    if (m_mesh.plane)
        for (std::size_t k = 0; k < names.size(); ++k)
        {
            // A wall may cover a part of the side, for example beside a step. The fluid is at rest
            // beyond it as well, but an inlet or outlet must not go on there.
            const PlaneMesh::SidePatch& patch = m_mesh.plane->sides()[k];
            const auto type = parseType(value("bc." + patch.name + ".type"));
            names[k] = patch.whole || type == BoundaryType::WALL ? patch.name : QString();
        }
    for (std::size_t k = 0; k < names.size(); ++k)
    {
        if (names[k].isEmpty())
            continue;
        const QString prefix = "bc." + names[k] + ".";
        set[k] = {parseType(value(prefix + "type")), number(prefix + "value_x"),
                  number(prefix + "value_y"), givenTemperature(names[k]),
                  number(prefix + "pressure")};
    }
    return set;
}
