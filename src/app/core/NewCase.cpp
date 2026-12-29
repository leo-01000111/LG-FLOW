#include "core/NewCase.hpp"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTextStream>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace
{
constexpr double CELLS_ALONG_2D = 100.0;  ///< On the longest side; enough for a first look.
constexpr double CELLS_ALONG_3D = 40.0;
constexpr int    FEWEST_CELLS   = 8;

struct Matter
{
    double density;    ///< [kg/m3]
    double viscosity;  ///< Kinematic [m2/s]
};

/// At 20 degrees Celsius and 1 atm. White, Fluid Mechanics, tables A.1 and A.2.
Matter matterOf(NewCase::Fluid fluid)
{
    return fluid == NewCase::Fluid::WATER ? Matter{998.0, 1.005e-6} : Matter{1.20, 1.51e-5};
}

QString number(double value) { return QString::number(value, 'g', 10); }
}  // namespace

QString NewCase::problem() const
{
    if (fileName().isEmpty())
        return "Give the case a name.";
    if (turbulent && changing)
        return "Turbulent flow has to be steady for now.";
    if (shape == Shape::FILE)
        return QFileInfo(file).isFile() ? QString() : QString("Choose the file of the shape.");
    const auto isSize = [](double size) { return std::isfinite(size) && size > 0.0; };
    if (!isSize(width) || !isSize(height) || (shape == Shape::BOX && !isSize(depth)))
        return "Sizes must be numbers above 0.";
    return {};
}

QString NewCase::fileName() const
{
    QString text = name;
    text.replace(QRegularExpression("[<>:\"/\\\\|?*\\x00-\\x1f]"), " ");
    text = text.simplified();
    while (text.endsWith('.') || text.endsWith(' '))  // Windows drops them
        text.chop(1);
    while (text.startsWith('.'))  // hidden elsewhere
        text.remove(0, 1);
    // Names that Windows keeps for devices.
    static const QRegularExpression DEVICE("^(con|prn|aux|nul|com\\d|lpt\\d)$",
                                           QRegularExpression::CaseInsensitiveOption);
    return DEVICE.match(text).hasMatch() ? text + " case" : text;
}

QString NewCase::text() const
{
    QString     words;
    QTextStream out(&words);
    // A # would begin a comment.
    out << "case.title = " << QString(name).replace('#', ' ').simplified() << "\n\n";

    const bool   box     = shape == Shape::BOX;
    const double longest = std::max({width, height, box ? depth : 0.0});
    const double cell    = longest / (box ? CELLS_ALONG_3D : CELLS_ALONG_2D);
    const auto   cells   = [cell](double size) {
        return std::max(FEWEST_CELLS, static_cast<int>(std::lround(size / cell)));
    };
    if (shape == Shape::FILE)
        out << "mesh.file = " << QDir::fromNativeSeparators(file) << "\n";
    else
    {
        if (box)
            out << "mesh.dimensions = 3\n";
        out << "mesh.Lx = " << number(width) << "\nmesh.Ly = " << number(height) << '\n';
        if (box)
            out << "mesh.Lz = " << number(depth) << '\n';
        out << "mesh.Nx = " << cells(width) << "\nmesh.Ny = " << cells(height) << '\n';
        if (box)
            out << "mesh.Nz = " << cells(depth) << '\n';
    }

    const Matter matter = matterOf(fluid);
    out << "\n# " << (fluid == Fluid::WATER ? "Water" : "Air") << " at 20 degrees Celsius\n"
        << "solver.rho = " << number(matter.density) << "\nsolver.nu  = " << number(matter.viscosity)
        << "\n\n";
    if (shape == Shape::RECTANGLE)
    {
        for (const char* side : {"left", "right", "bottom", "top"})
            out << "bc." << side << ".type = WALL\n";
        out << '\n';
    }
    if (turbulent)
        out << "solver.turbulence = SA\n";
    if (changing)
        out << "solver.time_scheme = bdf2\n";
    // Second order where it is safe. Each kind of mesh has its own.
    const bool squares = !box && shape != Shape::FILE;
    out << "solver.convection_scheme = "
        << (turbulent ? "upwind" : squares ? "van_leer" : "linear_upwind") << '\n'
        << "solver.max_iter = 2000\n"
        << "solver.tolerance = 1e-5\n"
        << "solver.tolerance_continuity = 1e-4\n";
    return words;
}

QString NewCase::create(const QString& folder) const
{
    const QString base  = QDir::cleanPath(folder) + '/' + fileName();
    QString       place = base;
    for (int k = 2; QFileInfo::exists(place); ++k)
        place = base + ' ' + QString::number(k);
    const QString path  = place + '/' + fileName() + ".lgflow";
    const auto    bytes = text().toUtf8();
    QSaveFile     out(path);
    if (!QDir().mkpath(place) || !out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size()
        || !out.commit())
        throw std::runtime_error("Cannot write '" + QDir::toNativeSeparators(path).toStdString() + "'");
    return path;
}
