#include "core/ResultExport.hpp"

#include "core/Field.hpp"
#include "core/Mesh.hpp"
#include "io/VTKWriter.hpp"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>

namespace
{
void writeHistory(const QString& folder, const std::vector<std::array<double, 3>>& residuals)
{
    const QString history = QDir(folder).filePath("history.csv");
    std::ofstream out{std::filesystem::path(history.toStdWString())};
    out << "iter,vel_residual,cont_residual,pressure_residual\n"
        << std::scientific << std::setprecision(8);
    for (std::size_t k = 0; k < residuals.size(); ++k)
        out << k + 1 << ',' << residuals[k][0] << ',' << residuals[k][1] << ',' << residuals[k][2]
            << '\n';
    out.close();
    if (!out)
        throw std::runtime_error("Cannot write '" + history.toStdString() + "'");
}

std::filesystem::path forcesFile(const QString& folder)
{
    return QDir(folder).filePath("forces.csv").toStdWString();
}

std::filesystem::path heatFile(const QString& folder)
{
    return QDir(folder).filePath("heat.csv").toStdWString();
}

/// Writes the fields of a result. @param path Of the file, without .vtk (3D) or .vtu (2D).
void writeFields(VTKWriter& writer, const QString& path, const FlowSnapshot& snapshot)
{
    if (snapshot.volume)
    {
        const VolumeResult& result = *snapshot.volume;
        const VolumeMesh&   mesh   = *result.mesh;
        UnstructuredField<double, VolumeMesh>          pressure(mesh, 0.0);
        UnstructuredField<Eigen::Vector3d, VolumeMesh> velocity(mesh, Eigen::Vector3d::Zero());
        UnstructuredField<double, VolumeMesh>          temperature(mesh, 0.0);
        const bool                                     heated = !result.temperature.empty();
        for (int c = 0; c < mesh.numCells(); ++c)
        {
            const auto k        = static_cast<std::size_t>(c);
            pressure[CellId{c}] = result.pressure.at(k);
            velocity[CellId{c}] = {result.velocity[0].at(k), result.velocity[1].at(k),
                                   result.velocity[2].at(k)};
            if (heated)
                temperature[CellId{c}] = result.temperature.at(k);
        }
        std::map<std::string, UnstructuredField<double, VolumeMesh>> more;
        for (const auto& [name, values] : {std::pair{"mach", &result.mach}, std::pair{"density", &result.density},
                                            std::pair{"eddy_viscosity_ratio", &result.eddy}})
            if (!values->empty())
            {
                UnstructuredField<double, VolumeMesh> field(mesh, 0.0);
                for (int c = 0; c < mesh.numCells(); ++c)
                    field[CellId{c}] = values->at(static_cast<std::size_t>(c));
                more.emplace(name, std::move(field));
            }
        writer.write((path + ".vtk").toLocal8Bit().toStdString(), mesh,
                     pressure, velocity, heated ? &temperature : nullptr, nullptr, more);
        return;
    }

    Mesh mesh;
    mesh.load(snapshot.nx, snapshot.ny, snapshot.lx, snapshot.ly);
    Field<double>          pressure(mesh);
    Field<Eigen::Vector2d> velocity(mesh);
    Field<double>          temperature(mesh);
    for (int c = 0; c < mesh.numCells(); ++c)
    {
        const auto k = static_cast<std::size_t>(c);
        pressure[c]  = snapshot.p.at(k);
        velocity[c]  = Eigen::Vector2d(snapshot.u.at(k), snapshot.v.at(k));
        if (!snapshot.t.empty())
            temperature[c] = snapshot.t.at(k);
    }
    std::map<std::string, Field<double>> more;
    for (const auto& [name, values] : {std::pair{"mach", &snapshot.mach}, std::pair{"density", &snapshot.density},
                                       std::pair{"eddy_viscosity_ratio", &snapshot.eddy},
                                       std::pair{"k", &snapshot.energy}})
        if (!values->empty())
        {
            Field<double> field(mesh);
            for (int c = 0; c < mesh.numCells(); ++c)
                field[c] = values->at(static_cast<std::size_t>(c));
            more.emplace(name, std::move(field));
        }
    writer.write((path + ".vtu").toLocal8Bit().toStdString(), mesh, pressure,
                 velocity, snapshot.t.empty() ? nullptr : &temperature, more);
}
}  // namespace

void exportResults(const QString& folder, const FlowSnapshot& snapshot,
                   const std::vector<std::array<double, 3>>& residuals, const QString& format)
{
    VTKWriter writer(VTKWriter::parseFormat(format.toStdString()));
    if (!QDir().mkpath(folder))
        throw std::runtime_error("Cannot create the folder '" + folder.toStdString() + "'");

    writeFields(writer, QDir(folder).filePath("result"), snapshot);
    writeHistory(folder, residuals);
    if (snapshot.volume)
        writeWallForces(forcesFile(folder), snapshot.volume->forces);
    else
        writeWallForces(forcesFile(folder), snapshot.forces);
    if (!snapshot.heat.empty())
        writeWallHeat(heatFile(folder), snapshot.heat,
                      snapshot.volume || (snapshot.massFlow && snapshot.axisDistance) ? 3 : 2);
}

QString seriesFile(const FlowSnapshot& snapshot)
{
    return snapshot.volume ? "frames.vtk.series" : "frames.vtu.series";
}

bool exportFrames(const QString& folder, const FrameStore& frames, const QString& format,
                  const std::function<bool(int)>& goOn)
{
    VTKWriter writer(VTKWriter::parseFormat(format.toStdString()));
    if (frames.size() == 0)
        throw std::runtime_error("The run has no frames");
    if (!QDir().mkpath(folder))
        throw std::runtime_error("Cannot create the folder '" + folder.toStdString() + "'");
    QJsonArray files;
    QString    series;
    for (int k = 0; k < frames.size(); ++k)
    {
        if (!goOn(k))
            return false;
        const SnapshotPtr frame = frames.at(k);
        const QString     name  = QString("frame_%1").arg(k, 5, 10, QChar('0'));
        writeFields(writer, QDir(folder).filePath(name), *frame);
        files.append(QJsonObject{{"name", name + (frame->volume ? ".vtk" : ".vtu")}, {"time", frames.time(k)}});
        series = seriesFile(*frame);
    }
    QSaveFile        out(QDir(folder).filePath(series));
    const QByteArray text =
        QJsonDocument(QJsonObject{{"file-series-version", "1.0"}, {"files", files}}).toJson();
    if (!out.open(QIODevice::WriteOnly) || out.write(text) != text.size() || !out.commit())
        throw std::runtime_error("Cannot write '" + series.toStdString() + "'");
    return true;
}
